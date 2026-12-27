#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include "protocol.hpp"
using namespace dtxkv;

static bool send_and_recv(const std::string& host, int port, const std::string& payload, std::string& resp) {
    int fd = connect_tcp(host, port);
    if (fd < 0) return false;
    bool ok = send_all(fd, payload) && recv_line(fd, resp);
    ::close(fd);
    return ok;
}

struct TraceOp {
    std::string type;   // "GET" or "PUT"
    std::string key;
    std::string value;
    uint32_t client_idx;
};

static std::vector<TraceOp> load_trace(const std::string& path, size_t max_ops, size_t num_nodes) {
    std::vector<TraceOp> ops;
    ops.reserve(max_ops);
    std::ifstream in(path);
    if (!in) return ops;

    std::string line;
    while (ops.size() < max_ops && std::getline(in, line)) {
        if (line.empty()) continue;
        // Twitter Twemcache format: ts,key,key_size,val_size,client_id,op,ttl
        std::vector<std::string> cols;
        std::stringstream ss(line);
        std::string tok;
        while (std::getline(ss, tok, ',')) cols.push_back(tok);
        if (cols.size() < 6) continue;

        std::string raw_op = cols[5];
        std::string type = (raw_op == "set" || raw_op == "add" || raw_op == "replace" || raw_op == "cas") ? "PUT" : "GET";
        uint32_t cid = 0;
        try { cid = static_cast<uint32_t>(std::stoull(cols[4]) % num_nodes); } catch (...) { cid = ops.size() % num_nodes; }
        std::string val = (type == "PUT") ? ("v" + std::to_string(ops.size())) : "";
        ops.push_back({type, cols[1], val, cid});
    }
    return ops;
}

static double percentile(std::vector<double>& v, double p) {
    if (v.empty()) return 0.0;
    size_t idx = static_cast<size_t>(std::ceil((p / 100.0) * v.size())) - 1;
    return v[std::min(idx, v.size() - 1)];
}

int main(int argc, char** argv) {
    std::string trace_path = "data/twitter_250k.csv";
    size_t max_ops = 50000;
    int threads = 8;
    std::string ports_csv = "9001,9002,9003,9004";
    std::string mode = "repl";
    std::string out_csv = "results/bench_summary.csv";

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--trace" && i + 1 < argc) trace_path = argv[++i];
        else if (a == "--ops" && i + 1 < argc) max_ops = std::stoull(argv[++i]);
        else if (a == "--threads" && i + 1 < argc) threads = std::stoi(argv[++i]);
        else if (a == "--ports" && i + 1 < argc) ports_csv = argv[++i];
        else if (a == "--mode" && i + 1 < argc) mode = argv[++i];
        else if (a == "--out" && i + 1 < argc) out_csv = argv[++i];
    }

    std::vector<int> ports;
    {
        std::stringstream ss(ports_csv);
        std::string p;
        while (std::getline(ss, p, ',')) ports.push_back(std::stoi(p));
    }

    auto ops = load_trace(trace_path, max_ops, ports.size());
    if (ops.empty()) {
        std::cerr << "ERROR: No trace ops loaded from " << trace_path << "\n";
        return 1;
    }

    std::vector<std::vector<double>> thread_lat(threads);
    std::atomic<size_t> ok_count{0}, err_count{0};

    auto t0 = std::chrono::steady_clock::now();
    std::vector<std::thread> pool;
    size_t chunk = (ops.size() + threads - 1) / threads;

    for (int t = 0; t < threads; ++t) {
        size_t begin = t * chunk;
        size_t end = std::min(begin + chunk, ops.size());
        thread_lat[t].reserve(end > begin ? end - begin : 0);
        pool.emplace_back([&, t, begin, end]() {
            for (size_t i = begin; i < end; ++i) {
                const auto& op = ops[i];
                int port = ports[op.client_idx % ports.size()];
                Message msg;
                msg.type = (op.type == "PUT") ? MsgType::PUT : MsgType::GET;
                msg.key = op.key;
                msg.value = op.value;
                if (op.type == "PUT" && mode == "norepl") msg.extra = "NOREPL";

                auto s = std::chrono::steady_clock::now();
                std::string resp;
                bool ok = send_and_recv("127.0.0.1", port, msg.serialize(), resp);
                auto e = std::chrono::steady_clock::now();

                if (ok) {
                    ok_count++;
                    double us = std::chrono::duration<double, std::micro>(e - s).count();
                    thread_lat[t].push_back(us);
                } else {
                    err_count++;
                }
            }
        });
    }
    for (auto& th : pool) th.join();
    auto t1 = std::chrono::steady_clock::now();

    double elapsed_s = std::chrono::duration<double>(t1 - t0).count();
    std::vector<double> all_lat;
    all_lat.reserve(ok_count.load());
    for (auto& v : thread_lat) all_lat.insert(all_lat.end(), v.begin(), v.end());
    std::sort(all_lat.begin(), all_lat.end());

    double qps = elapsed_s > 0 ? (ok_count.load() / elapsed_s) : 0.0;
    double p50 = percentile(all_lat, 50.0);
    double p95 = percentile(all_lat, 95.0);
    double p99 = percentile(all_lat, 99.0);

    std::cout << std::fixed << std::setprecision(2)
              << "mode=" << mode << " threads=" << threads << " ops=" << ok_count.load()
              << " errs=" << err_count.load() << " elapsed_s=" << elapsed_s
              << " qps=" << qps << " p50_us=" << p50 << " p95_us=" << p95 << " p99_us=" << p99 << "\n";

    bool exists = std::ifstream(out_csv).good();
    std::ofstream out(out_csv, std::ios::app);
    if (!exists) out << "mode,threads,ops,errs,elapsed_s,qps,p50_us,p95_us,p99_us\n";
    out << mode << "," << threads << "," << ok_count.load() << "," << err_count.load() << ","
        << elapsed_s << "," << qps << "," << p50 << "," << p95 << "," << p99 << "\n";
    return 0;
}


