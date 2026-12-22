#pragma once

#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <set>

namespace dtxkv {

struct LockEntry {
    std::string holder_tx;
    std::vector<std::string> waiters;
};

class LockManager {
public:
    // Attempts to acquire exclusive lock on key for tx_id.
    // Returns empty string if acquired; otherwise returns current holder_tx.
    std::string try_lock(const std::string& key, const std::string& tx_id) {
        std::lock_guard<std::mutex> lock(mu_);
        auto& entry = table_[key];
        if (entry.holder_tx.empty() || entry.holder_tx == tx_id) {
            entry.holder_tx = tx_id;
            return "";
        }
        // Record waiter if not already present
        bool found = false;
        for (const auto& w : entry.waiters) {
            if (w == tx_id) { found = true; break; }
        }
        if (!found) entry.waiters.push_back(tx_id);
        return entry.holder_tx;
    }

    // Releases all locks held by tx_id and removes it from waiter queues.
    void release_all(const std::string& tx_id) {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& [key, entry] : table_) {
            if (entry.holder_tx == tx_id) {
                entry.holder_tx.clear();
                if (!entry.waiters.empty()) {
                    entry.holder_tx = entry.waiters.front();
                    entry.waiters.erase(entry.waiters.begin());
                }
            } else {
                std::vector<std::string> remaining;
                for (const auto& w : entry.waiters) {
                    if (w != tx_id) remaining.push_back(w);
                }
                entry.waiters = std::move(remaining);
            }
        }
    }

    // Returns the tx currently holding a lock that tx_id is waiting for (if any).
    std::string waiting_for(const std::string& tx_id) const {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& [key, entry] : table_) {
            for (const auto& w : entry.waiters) {
                if (w == tx_id && !entry.holder_tx.empty()) {
                    return entry.holder_tx;
                }
            }
        }
        return "";
    }

    std::string dump_locks() const {
        std::lock_guard<std::mutex> lock(mu_);
        std::string out;
        for (const auto& [key, entry] : table_) {
            if (!entry.holder_tx.empty()) {
                out += key + ":" + entry.holder_tx + ";";
            }
        }
        return out.empty() ? "none" : out;
    }

private:
    mutable std::mutex mu_;
    std::unordered_map<std::string, LockEntry> table_;
};

} // namespace dtxkv
