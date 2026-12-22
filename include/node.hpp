#pragma once

#include "protocol.hpp"
#include "vector_clock.hpp"
#include "wal.hpp"
#include "snapshot.hpp"
#include "lock_manager.hpp"

#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace dtxkv {

class KVNode {
public:
    KVNode(int id,
           const std::vector<int>& ports,
           const std::string& snap_dir,
           const std::string& log_dir,
           bool recover = false)
        : id_(id),
          ports_(ports),
          num_nodes_(static_cast<int>(ports.size())),
          vclock_(ports.size()),
          wal_(log_dir + "/node_" + std::to_string(id) + ".wal"),
          snap_mgr_(id, static_cast<int>(ports.size()), snap_dir),
          log_path_(log_dir + "/node_" + std::to_string(id) + ".log") {
        log_file_.open(log_path_, std::ios::app);
        if (recover) {
            recover_from_disk();
        }
    }

    ~KVNode() {
        stop();
        if (log_file_.is_open()) log_file_.close();
    }

    void run() {
        running_ = true;
        int port = ports_[id_];

        listen_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (listen_fd_ < 0) {
            log("ERROR: failed to create listen socket");
            return;
        }
        int opt = 1;
        ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port = htons(static_cast<uint16_t>(port));

        if (::bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
            log("ERROR: bind failed on port " + std::to_string(port));
            ::close(listen_fd_);
            return;
        }
        if (::listen(listen_fd_, 64) < 0) {
            log("ERROR: listen failed");
            ::close(listen_fd_);
            return;
        }

        log("READY node=" + std::to_string(id_) + " port=" + std::to_string(port));

        while (running_) {
            sockaddr_in caddr{};
            socklen_t clen = sizeof(caddr);
            int cfd = ::accept(listen_fd_, reinterpret_cast<sockaddr*>(&caddr), &clen);
            if (cfd < 0) {
                if (!running_) break;
                continue;
            }
            std::thread(&KVNode::handle_connection, this, cfd).detach();
        }
    }

    void stop() {
        if (running_.exchange(false)) {
            if (listen_fd_ >= 0) {
                ::shutdown(listen_fd_, SHUT_RDWR);
                ::close(listen_fd_);
                listen_fd_ = -1;
            }
        }
    }

private:
    void log(const std::string& msg) {
        std::lock_guard<std::mutex> lock(log_mu_);
        auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::system_clock::now().time_since_epoch()).count();
        std::string line = "[" + std::to_string(now) + "][N" + std::to_string(id_) + "] " + msg;
        std::cout << line << std::endl;
        if (log_file_.is_open()) {
            log_file_ << line << "\n";
            log_file_.flush();
        }
    }

    int key_owner(const std::string& key) const {
        size_t h = 0;
        for (unsigned char c : key) h = h * 31 + c;
        return static_cast<int>(h % static_cast<size_t>(num_nodes_));
    }

    void recover_from_disk() {
        SnapshotState st;
        uint64_t base_lsn = 0;
        if (snap_mgr_.load_latest(st)) {
            std::lock_guard<std::mutex> lock(state_mu_);
            kv_ = st.kv;
            vclock_ = VectorClock::deserialize(st.vclock, num_nodes_);
            base_lsn = st.wal_lsn;
            log("RECOVERY loaded snapshot_id=" + std::to_string(st.snap_id) +
                " keys=" + std::to_string(kv_.size()) +
                " base_lsn=" + std::to_string(base_lsn));
        } else {
            log("RECOVERY no snapshot found, replaying full WAL");
        }
        auto entries = wal_.replay(base_lsn);
        uint64_t max_lsn = base_lsn;
        size_t replayed = 0;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            for (const auto& e : entries) {
                if (e.op == "PUT") {
                    ValueRecord r{e.value, e.vclock, e.origin_node};
                    kv_[e.key] = r;
                    vclock_.merge(VectorClock::deserialize(e.vclock, num_nodes_));
                    ++replayed;
                }
                if (e.lsn > max_lsn) max_lsn = e.lsn;
            }
        }
        wal_.set_lsn(max_lsn);
        log("RECOVERY replayed_wal_entries=" + std::to_string(replayed) +
            " final_lsn=" + std::to_string(max_lsn));
    }

    void send_to_peer(int peer_id, const Message& m) {
        if (peer_id < 0 || peer_id >= num_nodes_ || peer_id == id_) return;
        int fd = connect_tcp("127.0.0.1", ports_[peer_id]);
        if (fd < 0) return;
        send_all(fd, m.serialize());
        ::close(fd);
    }

    void broadcast(const Message& m) {
        for (int p = 0; p < num_nodes_; ++p) {
            if (p != id_) send_to_peer(p, m);
        }
    }

    void apply_put_locked(const std::string& key,
                          const std::string& val,
                          const VectorClock& incoming_vc,
                          int origin_node,
                          std::string& out_status) {
        auto it = kv_.find(key);
        if (it == kv_.end()) {
            kv_[key] = ValueRecord{val, incoming_vc.serialize(), origin_node};
            out_status = "INSERTED";
            return;
        }
        VectorClock cur_vc = VectorClock::deserialize(it->second.vclock, num_nodes_);
        CausalOrder ord = VectorClock::compare(cur_vc, incoming_vc);
        if (ord == CausalOrder::BEFORE || ord == CausalOrder::EQUAL) {
            kv_[key] = ValueRecord{val, incoming_vc.serialize(), origin_node};
            out_status = "UPDATED_CAUSAL";
        } else if (ord == CausalOrder::AFTER) {
            out_status = "IGNORED_STALE";
        } else {
            // CONCURRENT conflict: deterministic tie-break by higher origin_node ID
            conflicts_.fetch_add(1);
            if (origin_node >= it->second.origin_node) {
                kv_[key] = ValueRecord{val, incoming_vc.serialize(), origin_node};
                out_status = "CONFLICT_RESOLVED_NEW_WINS(origin=" + std::to_string(origin_node) + ")";
            } else {
                out_status = "CONFLICT_RESOLVED_KEEP_EXISTING(origin=" + std::to_string(it->second.origin_node) + ")";
            }
            log("CONFLICT key=" + key + " existing_vc=" + cur_vc.serialize() +
                " incoming_vc=" + incoming_vc.serialize() + " -> " + out_status);
        }
    }

    void handle_connection(int fd) {
        std::string line;
        if (recv_line(fd, line)) {
            Message req;
            if (Message::deserialize(line, req)) {
                Message resp = process_message(req);
                send_all(fd, resp.serialize());
            }
        }
        ::close(fd);
    }

    Message process_message(const Message& m) {
        Message resp;
        resp.type = MsgType::RESP;
        resp.src_node = id_;

        // Record in-flight messages during active Chandy-Lamport snapshot
        if (m.type != MsgType::MARKER && m.type != MsgType::SNAP_REQ && m.src_node >= 0 && m.src_node != id_) {
            snap_mgr_.log_in_flight(m.src_node, msg_type_to_str(m.type) + ":" + m.key + "=" + m.value);
        }

        switch (m.type) {
            case MsgType::PING: {
                resp.value = "PONG";
                return resp;
            }
            case MsgType::STATUS: {
                std::lock_guard<std::mutex> lock(state_mu_);
                resp.value = "keys=" + std::to_string(kv_.size()) +
                             ",conflicts=" + std::to_string(conflicts_.load()) +
                             ",deadlocks=" + std::to_string(deadlocks_.load()) +
                             ",locks=" + lock_mgr_.dump_locks();
                resp.vclock = vclock_.serialize();
                return resp;
            }
            case MsgType::PUT: {
                std::string vc_str;
                std::string status;
                {
                    std::lock_guard<std::mutex> lock(state_mu_);
                    if (!m.vclock.empty()) {
                        vclock_.merge(VectorClock::deserialize(m.vclock, num_nodes_));
                    }
                    vclock_.increment(id_);
                    vc_str = vclock_.serialize();
                    apply_put_locked(m.key, m.value, vclock_, id_, status);
                    wal_.append("PUT", m.key, m.value, vc_str, id_);
                }
                log("PUT key=" + m.key + " val=" + m.value + " vc=" + vc_str + " status=" + status);
                if (m.extra != "NOREPL") {
                    Message repl;
                    repl.type = MsgType::REPL;
                    repl.src_node = id_;
                    repl.key = m.key;
                    repl.value = m.value;
                    repl.vclock = vc_str;
                    broadcast(repl);
                }
                resp.key = m.key;
                resp.value = status;
                resp.vclock = vc_str;
                return resp;
            }
            case MsgType::REPL: {
                std::string status;
                VectorClock inc = VectorClock::deserialize(m.vclock, num_nodes_);
                {
                    std::lock_guard<std::mutex> lock(state_mu_);
                    apply_put_locked(m.key, m.value, inc, m.src_node, status);
                    vclock_.merge(inc);
                    wal_.append("PUT", m.key, m.value, m.vclock, m.src_node);
                }
                log("REPL from=N" + std::to_string(m.src_node) + " key=" + m.key +
                    " val=" + m.value + " vc=" + m.vclock + " status=" + status);
                resp.value = status;
                return resp;
            }
            case MsgType::GET: {
                std::lock_guard<std::mutex> lock(state_mu_);
                auto it = kv_.find(m.key);
                if (it == kv_.end()) {
                    resp.value = "NOT_FOUND";
                } else {
                    resp.value = it->second.value;
                    resp.vclock = it->second.vclock;
                    resp.extra = "origin=N" + std::to_string(it->second.origin_node);
                }
                return resp;
            }
            case MsgType::SNAP_REQ: {
                uint64_t sid = m.key.empty() ? 1 : std::stoull(m.key);
                std::unordered_map<std::string, ValueRecord> kv_copy;
                std::string vc_str;
                uint64_t lsn = 0;
                {
                    std::lock_guard<std::mutex> lock(state_mu_);
                    kv_copy = kv_;
                    vc_str = vclock_.serialize();
                    lsn = wal_.current_lsn();
                }
                snap_mgr_.start_snapshot(sid, -1, lsn, vc_str, kv_copy);
                log("SNAPSHOT INITIATED sid=" + std::to_string(sid) + " lsn=" + std::to_string(lsn));
                Message mk;
                mk.type = MsgType::MARKER;
                mk.src_node = id_;
                mk.key = std::to_string(sid);
                broadcast(mk);
                resp.value = "SNAP_STARTED:" + std::to_string(sid);
                return resp;
            }
            case MsgType::MARKER: {
                uint64_t sid = m.key.empty() ? 1 : std::stoull(m.key);
                std::unordered_map<std::string, ValueRecord> kv_copy;
                std::string vc_str;
                uint64_t lsn = 0;
                {
                    std::lock_guard<std::mutex> lock(state_mu_);
                    kv_copy = kv_;
                    vc_str = vclock_.serialize();
                    lsn = wal_.current_lsn();
                }
                bool newly_started = snap_mgr_.start_snapshot(sid, m.src_node, lsn, vc_str, kv_copy);
                if (newly_started) {
                    log("SNAPSHOT MARKER first received sid=" + std::to_string(sid) +
                        " from=N" + std::to_string(m.src_node) + " broadcasting MARKER");
                    Message mk;
                    mk.type = MsgType::MARKER;
                    mk.src_node = id_;
                    mk.key = std::to_string(sid);
                    broadcast(mk);
                } else {
                    snap_mgr_.record_marker(sid, m.src_node);
                }
                resp.value = "MARKER_OK";
                return resp;
            }
            case MsgType::TX_LOCK_REQ: {
                // tx_id requests exclusive lock on key
                std::string holder = lock_mgr_.try_lock(m.key, m.tx_id);
                if (holder.empty()) {
                    log("LOCK ACQUIRED tx=" + m.tx_id + " key=" + m.key);
                    resp.value = "LOCKED";
                } else {
                    log("LOCK WAIT tx=" + m.tx_id + " waiting_for=" + holder + " key=" + m.key);
                    // Initiate Chandy-Misra-Haas edge-chasing probe: PROBE(initiator, sender, receiver)
                    Message probe;
                    probe.type = MsgType::CMH_PROBE;
                    probe.src_node = id_;
                    probe.tx_id = m.tx_id;        // initiator
                    probe.key = m.tx_id;          // sender
                    probe.value = holder;         // receiver
                    // Forward to all peers (simulating distributed wait-for edges)
                    broadcast(probe);
                    // Also check locally
                    handle_cmh_probe(m.tx_id, m.tx_id, holder);
                    resp.value = "WAITING:" + holder;
                }
                return resp;
            }
            case MsgType::CMH_PROBE: {
                // m.tx_id = initiator, m.key = sender, m.value = receiver
                bool deadlocked = handle_cmh_probe(m.tx_id, m.key, m.value);
                resp.value = deadlocked ? "DEADLOCK_ABORTED" : "PROBE_PROPAGATED";
                return resp;
            }
            case MsgType::TX_UNLOCK: {
                lock_mgr_.release_all(m.tx_id);
                log("LOCK RELEASED tx=" + m.tx_id);
                resp.value = "UNLOCKED";
                return resp;
            }
            case MsgType::CRASH: {
                log("CRASH signal received — exiting immediately");
                std::_Exit(137);
            }
            default:
                resp.value = "UNSUPPORTED";
                return resp;
        }
    }

    bool handle_cmh_probe(const std::string& initiator,
                          const std::string& sender,
                          const std::string& receiver) {
        std::string next_holder = lock_mgr_.waiting_for(receiver);
        if (next_holder.empty()) return false;

        if (next_holder == initiator) {
            deadlocks_.fetch_add(1);
            // Abort youngest transaction (lexicographically highest tx_id e.g. T2 > T1)
            auto parse_tx_num = [](const std::string& id) -> uint64_t {
                std::string digits;
                for (unsigned char c : id) {
                    if (std::isdigit(c)) digits.push_back(static_cast<char>(c));
                }
                if (digits.empty()) return 0;
                try { return std::stoull(digits); } catch (...) { return 0; }
            };
            uint64_t r_num = parse_tx_num(receiver);
            uint64_t i_num = parse_tx_num(initiator);
            std::string victim = (r_num > i_num) ? receiver :
                                 (i_num > r_num) ? initiator :
                                 ((receiver > initiator) ? receiver : initiator);
            log("DEADLOCK DETECTED (CMH cycle: " + initiator + " -> " + sender +
                " -> " + receiver + " -> " + next_holder + ") ABORTING victim=" + victim);
            lock_mgr_.release_all(victim);
            Message unlock;
            unlock.type = MsgType::TX_UNLOCK;
            unlock.src_node = id_;
            unlock.tx_id = victim;
            broadcast(unlock);
            return true;
        }

        // Propagate probe along wait-for edge
        Message fwd;
        fwd.type = MsgType::CMH_PROBE;
        fwd.src_node = id_;
        fwd.tx_id = initiator;
        fwd.key = receiver;
        fwd.value = next_holder;
        broadcast(fwd);
        return false;
    }

    int id_;
    std::vector<int> ports_;
    int num_nodes_;
    VectorClock vclock_;
    WriteAheadLog wal_;
    SnapshotManager snap_mgr_;
    LockManager lock_mgr_;
    std::string log_path_;
    std::ofstream log_file_;
    std::mutex state_mu_;
    std::mutex log_mu_;
    std::unordered_map<std::string, ValueRecord> kv_;
    std::atomic<bool> running_{false};
    std::atomic<uint64_t> conflicts_{0};
    std::atomic<uint64_t> deadlocks_{0};
    int listen_fd_ = -1;
};

} // namespace dtxkv

