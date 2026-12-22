#pragma once

#include <cstdint>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace dtxkv {

struct ValueRecord {
    std::string value;
    std::string vclock;
    int         origin_node = -1;
};

struct SnapshotState {
    uint64_t    snap_id = 0;
    uint64_t    wal_lsn = 0;
    std::string vclock;
    std::unordered_map<std::string, ValueRecord> kv;
    std::unordered_map<int, std::vector<std::string>> in_flight;
    std::set<int> markers_received;
    bool          completed = false;
};

class SnapshotManager {
public:
    SnapshotManager(int node_id, int num_nodes, const std::string& snap_dir)
        : node_id_(node_id), num_nodes_(num_nodes), snap_dir_(snap_dir) {}

    bool is_recording(uint64_t snap_id) const {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = active_.find(snap_id);
        return it != active_.end() && !it->second.completed;
    }

    // Start recording a snapshot; returns true if newly started
    bool start_snapshot(uint64_t snap_id,
                        int from_channel,
                        uint64_t wal_lsn,
                        const std::string& vclock,
                        const std::unordered_map<std::string, ValueRecord>& kv_copy) {
        std::lock_guard<std::mutex> lock(mu_);
        if (active_.count(snap_id)) {
            if (from_channel >= 0) {
                active_[snap_id].markers_received.insert(from_channel);
                check_complete_locked(snap_id);
            }
            return false;
        }
        SnapshotState st;
        st.snap_id = snap_id;
        st.wal_lsn = wal_lsn;
        st.vclock  = vclock;
        st.kv      = kv_copy;
        if (from_channel >= 0) {
            st.markers_received.insert(from_channel);
        }
        active_[snap_id] = std::move(st);
        check_complete_locked(snap_id);
        return true;
    }

    void record_marker(uint64_t snap_id, int from_channel) {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = active_.find(snap_id);
        if (it == active_.end() || it->second.completed) return;
        if (from_channel >= 0) {
            it->second.markers_received.insert(from_channel);
        }
        check_complete_locked(snap_id);
    }

    void log_in_flight(int from_channel, const std::string& serialized_msg) {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& [sid, st] : active_) {
            if (st.completed) continue;
            if (from_channel >= 0 && st.markers_received.count(from_channel) == 0) {
                st.in_flight[from_channel].push_back(serialized_msg);
            }
        }
    }

    // Load latest snapshot from disk for crash recovery
    bool load_latest(SnapshotState& out) const {
        uint64_t best_id = 0;
        std::string best_path;
        for (uint64_t sid = 1; sid <= 1000; ++sid) {
            std::string p = snap_path(sid);
            std::ifstream test(p);
            if (test.is_open()) {
                best_id = sid;
                best_path = p;
            }
        }
        if (best_id == 0) return false;
        std::ifstream in(best_path);
        if (!in.is_open()) return false;

        out = SnapshotState{};
        out.snap_id = best_id;
        out.completed = true;
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            if (line.rfind("WAL_LSN|", 0) == 0) {
                out.wal_lsn = std::stoull(line.substr(8));
            } else if (line.rfind("VCLOCK|", 0) == 0) {
                out.vclock = line.substr(7);
            } else if (line.rfind("KV|", 0) == 0) {
                std::stringstream ss(line.substr(3));
                std::string k, v, vc, orig;
                if (std::getline(ss, k, '|') &&
                    std::getline(ss, v, '|') &&
                    std::getline(ss, vc, '|') &&
                    std::getline(ss, orig, '|')) {
                    ValueRecord r;
                    r.value = v;
                    r.vclock = vc;
                    r.origin_node = std::stoi(orig);
                    out.kv[k] = r;
                }
            } else if (line.rfind("INFLIGHT|", 0) == 0) {
                out.in_flight[0].push_back(line.substr(9));
            }
        }
        return true;
    }

    std::string snap_path(uint64_t snap_id) const {
        return snap_dir_ + "/node_" + std::to_string(node_id_) +
               "_snap_" + std::to_string(snap_id) + ".log";
    }

private:
    void check_complete_locked(uint64_t snap_id) {
        auto it = active_.find(snap_id);
        if (it == active_.end() || it->second.completed) return;
        int expected = num_nodes_ - 1;
        if (static_cast<int>(it->second.markers_received.size()) >= expected) {
            it->second.completed = true;
            persist_locked(it->second);
        }
    }

    void persist_locked(const SnapshotState& st) const {
        std::string p = snap_path(st.snap_id);
        std::ofstream out(p, std::ios::trunc);
        if (!out.is_open()) return;
        out << "SNAP_ID|" << st.snap_id << "\n";
        out << "NODE_ID|" << node_id_ << "\n";
        out << "WAL_LSN|" << st.wal_lsn << "\n";
        out << "VCLOCK|" << st.vclock << "\n";
        for (const auto& [k, r] : st.kv) {
            out << "KV|" << k << "|" << r.value << "|" << r.vclock
                << "|" << r.origin_node << "\n";
        }
        for (const auto& [ch, msgs] : st.in_flight) {
            for (const auto& m : msgs) {
                out << "INFLIGHT|ch=" << ch << "|" << m << "\n";
            }
        }
        out.flush();
    }

    int node_id_;
    int num_nodes_;
    std::string snap_dir_;
    mutable std::mutex mu_;
    std::unordered_map<uint64_t, SnapshotState> active_;
};

} // namespace dtxkv
