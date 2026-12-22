#pragma once

#include <cstdint>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>

namespace dtxkv {

enum class CausalOrder {
    BEFORE,      // a -> b (a strictly happened before b)
    AFTER,       // b -> a (a strictly happened after b)
    CONCURRENT,  // a || b (conflict / concurrent writes)
    EQUAL        // a == b
};

inline std::string causal_to_str(CausalOrder c) {
    switch (c) {
        case CausalOrder::BEFORE:     return "HAPPENS_BEFORE";
        case CausalOrder::AFTER:      return "HAPPENS_AFTER";
        case CausalOrder::CONCURRENT: return "CONCURRENT_CONFLICT";
        case CausalOrder::EQUAL:      return "EQUAL";
    }
    return "UNKNOWN";
}

class VectorClock {
public:
    explicit VectorClock(size_t n = 4) : clk_(n, 0) {}

    void increment(int node_id) {
        if (node_id >= 0 && static_cast<size_t>(node_id) < clk_.size()) {
            clk_[node_id]++;
        }
    }

    void merge(const VectorClock& other) {
        if (other.clk_.size() > clk_.size()) {
            clk_.resize(other.clk_.size(), 0);
        }
        for (size_t i = 0; i < other.clk_.size(); ++i) {
            clk_[i] = std::max(clk_[i], other.clk_[i]);
        }
    }

    static CausalOrder compare(const VectorClock& a, const VectorClock& b) {
        size_t n = std::max(a.clk_.size(), b.clk_.size());
        bool a_less = false;
        bool b_less = false;
        for (size_t i = 0; i < n; ++i) {
            uint64_t av = i < a.clk_.size() ? a.clk_[i] : 0;
            uint64_t bv = i < b.clk_.size() ? b.clk_[i] : 0;
            if (av < bv) a_less = true;
            if (av > bv) b_less = true;
        }
        if (a_less && !b_less) return CausalOrder::BEFORE;
        if (!a_less && b_less) return CausalOrder::AFTER;
        if (!a_less && !b_less) return CausalOrder::EQUAL;
        return CausalOrder::CONCURRENT;
    }

    std::string serialize() const {
        std::ostringstream oss;
        for (size_t i = 0; i < clk_.size(); ++i) {
            if (i > 0) oss << ",";
            oss << clk_[i];
        }
        return oss.str();
    }

    static VectorClock deserialize(const std::string& s, size_t n = 4) {
        VectorClock vc(n);
        if (s.empty()) return vc;
        std::stringstream ss(s);
        std::string tok;
        size_t idx = 0;
        while (std::getline(ss, tok, ',')) {
            if (idx >= vc.clk_.size()) vc.clk_.push_back(0);
            try {
                vc.clk_[idx] = std::stoull(tok);
            } catch (...) {
                vc.clk_[idx] = 0;
            }
            ++idx;
        }
        return vc;
    }

    size_t size() const { return clk_.size(); }
    uint64_t at(size_t i) const { return i < clk_.size() ? clk_[i] : 0; }

private:
    std::vector<uint64_t> clk_;
};

} // namespace dtxkv
