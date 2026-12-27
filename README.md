# CausalKV-Distributed-Store

[![CI](https://github.com/Chirantan17/CausalKV-Distributed-Store/actions/workflows/ci.yml/badge.svg)](https://github.com/Chirantan17/CausalKV-Distributed-Store/actions)
[![Docker GHCR](https://github.com/Chirantan17/CausalKV-Distributed-Store/actions/workflows/docker.yml/badge.svg)](https://github.com/Chirantan17/CausalKV-Distributed-Store/pkgs/container/causalkv-distributed-store)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![Release](https://img.shields.io/badge/release-v1.0.0-blue.svg)](RELEASE_NOTES_v1.0.0.md)

Zero-dependency **C++20 distributed transactional key-value store** over POSIX TCP sockets and `pthreads`, implementing:

- **Vector Clocks:** Exact causal ordering and deterministic concurrent write conflict resolution across 4 replicas without NTP/wall-clock sync.
- **Chandy-Lamport Snapshots + WAL Recovery:** Non-blocking FIFO `MARKER` checkpointing and incremental WAL replay from `base_lsn`.
- **2PL + Chandy-Misra-Haas (CMH):** Distributed edge-chasing deadlock detection with numeric `T<num>` victim comparison and automatic lock release.

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cp build/kv_node build/kv_client build/bench_trace .
```

## Functional Demos

```bash
./scripts/demo_vector_clocks.sh
./scripts/demo_snapshot.sh
./scripts/demo_deadlock.sh
```

## Real Production Trace Benchmarking (Twitter Twemcache, OSDI '20)

Replays real production key-value operations from [`twitter/cache-trace`](https://github.com/twitter/cache-trace) (**Cluster 12**, 250K-op slice, 16 MB, SHA-256 `db8ad8b3ef012e4c7f04406530f133537a27c02466d4af444e4c7cbcdcd14382`) across a 4-node cluster (`N0`–`N3`, 50,000 ops/run):

```bash
./scripts/fetch_traces.sh 250000
./scripts/run_bench.sh data/twitter_250k.csv 50000
python3 scripts/plot_benchmarks.py
```

| Mode | Threads | Completed Ops | Errors | Throughput (ops/sec) | p50 (µs) | p95 (µs) | p99 (µs) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `norepl` | 1 | 20,689 | 29,311 | 239.45 | 1,403.74 | 1,972.96 | 2,543.94 |
| `norepl` | 4 | 50,000 | 0 | 2,198.49 | 1,890.42 | 3,050.67 | 3,990.67 |
| `norepl` | 8 | 50,000 | 0 | 2,903.96 | 2,551.39 | 5,484.66 | 7,633.47 |
| `norepl` | 16 | 50,000 | 0 | 3,038.18 | 4,315.85 | 12,693.60 | 17,841.00 |
| `repl` (4-node) | 1 | 50,000 | 0 | 460.13 | 2,437.88 | 3,187.46 | 3,847.89 |
| `repl` (4-node) | 4 | 50,000 | 0 | 864.22 | 4,931.95 | 7,947.14 | 10,369.00 |
| `repl` (4-node) | 8 | 50,000 | 0 | 858.57 | 9,733.50 | 18,188.90 | 24,622.90 |
| `repl` (4-node) | 16 | 50,000 | 0 | 868.99 | 16,609.60 | 44,737.40 | 59,174.40 |

**Key observation:** Synchronous 4-node replication saturates cleanly around **~860–869 ops/sec** from 4–16 threads (0 errors) compared to **3,038.18 ops/sec** local (`norepl`, 16T) — a **~3.5x peak throughput ceiling** driven by cross-node replication fan-out, WAL appends, and per-op TCP reconnect overhead. Figures are saved in `results/throughput_vs_threads.png` and `results/latency_percentiles.png`.

![Throughput vs Threads](results/throughput_vs_threads.png)
![Latency Percentiles](results/latency_percentiles.png)

## Docker & Citation

```bash
docker pull ghcr.io/chirantan17/causalkv-distributed-store:latest
```

Citation metadata is provided in [`CITATION.cff`](CITATION.cff).
