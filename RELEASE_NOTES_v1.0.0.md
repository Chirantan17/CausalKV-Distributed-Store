# CausalKV-Distributed-Store v1.0.0

First release-grade milestone of **CausalKV-Distributed-Store** — a zero-dependency C++20 distributed transactional key-value store engineered over POSIX TCP sockets and `pthreads`.

## Highlights
- **Vector Clocks:** Exact causal ordering and deterministic concurrent write conflict resolution without NTP/wall-clock sync.
- **Chandy-Lamport + WAL:** Non-blocking global snapshots with `MARKER` propagation and incremental WAL replay recovery.
- **2PL + Chandy-Misra-Haas (CMH):** Distributed edge-chasing deadlock detection with numeric `T<num>` victim comparison (`T10 > T2`) and automatic lock release.
- **Production Trace Benchmarking:** Multi-threaded C++20 `bench_trace` driver evaluating real **Twitter Twemcache (OSDI '20, Cluster 12)** production traces (`norepl` vs. 4-node `repl`, `1–16` threads).
- **Packaging & Reproducibility:** `CMakeLists.txt`, multi-stage `Dockerfile` (GHCR), GitHub Actions CI, and `CITATION.cff`.

## Artifacts
- `kv_node`, `kv_client`, `bench_trace` (Linux x86_64 binaries)
- `results/bench_summary.csv`
- `results/throughput_vs_threads.png`
- `results/latency_percentiles.png`
