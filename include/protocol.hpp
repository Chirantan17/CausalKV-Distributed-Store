#pragma once

#include <cstdint>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <cstring>

namespace dtxkv {

enum class MsgType : uint8_t {
    PUT         = 1,
    GET         = 2,
    REPL        = 3,
    MARKER      = 4,
    SNAP_REQ    = 5,
    TX_BEGIN    = 6,
    TX_PUT      = 7,
    TX_GET      = 8,
    TX_COMMIT   = 9,
    TX_ABORT    = 10,
    TX_LOCK_REQ = 11,
    TX_LOCK_ACK = 12,
    TX_UNLOCK   = 13,
    CMH_PROBE   = 14,
    PING        = 15,
    STATUS      = 16,
    RESP        = 17,
    CRASH       = 18
};

inline std::string msg_type_to_str(MsgType t) {
    switch (t) {
        case MsgType::PUT:         return "PUT";
        case MsgType::GET:         return "GET";
        case MsgType::REPL:        return "REPL";
        case MsgType::MARKER:      return "MARKER";
        case MsgType::SNAP_REQ:    return "SNAP_REQ";
        case MsgType::TX_BEGIN:    return "TX_BEGIN";
        case MsgType::TX_PUT:      return "TX_PUT";
        case MsgType::TX_GET:      return "TX_GET";
        case MsgType::TX_COMMIT:   return "TX_COMMIT";
        case MsgType::TX_ABORT:    return "TX_ABORT";
        case MsgType::TX_LOCK_REQ: return "TX_LOCK_REQ";
        case MsgType::TX_LOCK_ACK: return "TX_LOCK_ACK";
        case MsgType::TX_UNLOCK:   return "TX_UNLOCK";
        case MsgType::CMH_PROBE:   return "CMH_PROBE";
        case MsgType::PING:        return "PING";
        case MsgType::STATUS:      return "STATUS";
        case MsgType::RESP:        return "RESP";
        case MsgType::CRASH:       return "CRASH";
        default:                   return "UNKNOWN";
    }
}

inline MsgType str_to_msg_type(const std::string& s) {
    if (s == "PUT")         return MsgType::PUT;
    if (s == "GET")         return MsgType::GET;
    if (s == "REPL")        return "REPL" == s ? MsgType::REPL : MsgType::RESP;
    if (s == "MARKER")      return MsgType::MARKER;
    if (s == "SNAP_REQ")    return MsgType::SNAP_REQ;
    if (s == "TX_BEGIN")    return MsgType::TX_BEGIN;
    if (s == "TX_PUT")      return MsgType::TX_PUT;
    if (s == "TX_GET")      return MsgType::TX_GET;
    if (s == "TX_COMMIT")   return MsgType::TX_COMMIT;
    if (s == "TX_ABORT")    return MsgType::TX_ABORT;
    if (s == "TX_LOCK_REQ") return MsgType::TX_LOCK_REQ;
    if (s == "TX_LOCK_ACK") return MsgType::TX_LOCK_ACK;
    if (s == "TX_UNLOCK")   return MsgType::TX_UNLOCK;
    if (s == "CMH_PROBE")   return MsgType::CMH_PROBE;
    if (s == "PING")        return MsgType::PING;
    if (s == "STATUS")      return MsgType::STATUS;
    if (s == "CRASH")       return MsgType::CRASH;
    return MsgType::RESP;
}

// Simple newline-safe pipe-delimited wire frame:
// TYPE|src_node|tx_id|key|value|vclock|extra
struct Message {
    MsgType     type     = MsgType::RESP;
    int         src_node = -1;
    std::string tx_id    = "";
    std::string key      = "";
    std::string value    = "";
    std::string vclock   = "";
    std::string extra    = "";

    static std::string sanitize(std::string s) {
        for (char& c : s) {
            if (c == '|' || c == '\n' || c == '\r') c = '_';
        }
        return s;
    }

    std::string serialize() const {
        return msg_type_to_str(type) + "|" +
               std::to_string(src_node) + "|" +
               sanitize(tx_id) + "|" +
               sanitize(key) + "|" +
               sanitize(value) + "|" +
               sanitize(vclock) + "|" +
               sanitize(extra) + "\n";
    }

    static bool deserialize(const std::string& line, Message& out) {
        std::vector<std::string> parts;
        std::string cur;
        for (char c : line) {
            if (c == '\r' || c == '\n') continue;
            if (c == '|') {
                parts.push_back(cur);
                cur.clear();
            } else {
                cur.push_back(c);
            }
        }
        parts.push_back(cur);
        if (parts.size() < 7) return false;

        out.type     = str_to_msg_type(parts[0]);
        try {
            out.src_node = std::stoi(parts[1]);
        } catch (...) {
            out.src_node = -1;
        }
        out.tx_id  = parts[2];
        out.key    = parts[3];
        out.value  = parts[4];
        out.vclock = parts[5];
        out.extra  = parts[6];
        return true;
    }
};

// Length-independent reliable line send over TCP
inline bool send_all(int fd, const std::string& data) {
    size_t total = 0;
    const size_t len = data.size();
    while (total < len) {
        ssize_t n = ::send(fd, data.data() + total, len - total, MSG_NOSIGNAL);
        if (n <= 0) return false;
        total += static_cast<size_t>(n);
    }
    return true;
}

inline bool recv_line(int fd, std::string& out) {
    out.clear();
    char ch = 0;
    while (true) {
        ssize_t n = ::recv(fd, &ch, 1, 0);
        if (n <= 0) return !out.empty();
        if (ch == '\n') return true;
        if (ch != '\r') out.push_back(ch);
    }
}

inline int connect_tcp(const std::string& host, int port) {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(static_cast<uint16_t>(port));
    if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) <= 0) {
        ::close(fd);
        return -1;
    }
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

} // namespace dtxkv
