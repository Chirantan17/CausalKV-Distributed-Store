#pragma once

#include <fstream>
#include <mutex>
#include <string>
#include <vector>
#include <functional>

namespace dtxkv {

struct WalEntry {
    uint64_t    lsn = 0;
    std::string op;      // PUT, COMMIT, ABORT
    std::string key;
    std::string value;
    std::string vclock;
    int         origin_node = -1;
};

class WriteAheadLog {
public:
    explicit WriteAheadLog(const std::string& path) : path_(path) {
        out_.open(path_, std::ios::app);
    }

    ~WriteAheadLog() {
        if (out_.is_open()) out_.close();
    }

    uint64_t append(const std::string& op,
                    const std::string& key,
                    const std::string& value,
                    const std::string& vclock,
                    int origin_node) {
        std::lock_guard<std::mutex> lock(mu_);
        ++next_lsn_;
        if (!out_.is_open()) {
            out_.open(path_, std::ios::app);
        }
        out_ << next_lsn_ << "|" << op << "|" << key << "|"
             << value << "|" << vclock << "|" << origin_node << "\n";
        out_.flush();
        return next_lsn_;
    }

    std::vector<WalEntry> replay(uint64_t after_lsn = 0) const {
        std::lock_guard<std::mutex> lock(mu_);
        std::vector<WalEntry> entries;
        std::ifstream in(path_);
        if (!in.is_open()) return entries;
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            std::vector<std::string> parts;
            std::string cur;
            for (char c : line) {
                if (c == '\r') continue;
                if (c == '|') {
                    parts.push_back(cur);
                    cur.clear();
                } else {
                    cur.push_back(c);
                }
            }
            parts.push_back(cur);
            if (parts.size() < 6) continue;
            WalEntry e;
            try {
                e.lsn = std::stoull(parts[0]);
                e.origin_node = std::stoi(parts[5]);
            } catch (...) {
                continue;
            }
            e.op = parts[1];
            e.key = parts[2];
            e.value = parts[3];
            e.vclock = parts[4];
            if (e.lsn > after_lsn) {
                entries.push_back(std::move(e));
            }
        }
        return entries;
    }

    uint64_t current_lsn() const {
        std::lock_guard<std::mutex> lock(mu_);
        return next_lsn_;
    }

    void set_lsn(uint64_t lsn) {
        std::lock_guard<std::mutex> lock(mu_);
        next_lsn_ = lsn;
    }

private:
    std::string path_;
    mutable std::mutex mu_;
    std::ofstream out_;
    uint64_t next_lsn_ = 0;
};

} // namespace dtxkv
