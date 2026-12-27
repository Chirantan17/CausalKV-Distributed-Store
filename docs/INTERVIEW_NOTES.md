# CausalKV-Distributed-Store — Interview Notes & Trade-Offs

## 1. Architecture Summary
- **Language & Stack:** C++20, POSIX TCP sockets, `pthreads`, CMake, zero external runtime dependencies.
- **Nodes:** 4-node replicated cluster (`N0`–`N3`, ports `9001`–`9004`), FIFO TCP channels.
- **Core Guarantees:**
  1. **Causal Ordering (Vector Clocks):** Detects `happens-before` vs. true concurrent conflicts without relying on wall-clock NTP sync. Tie-breaking is deterministic by origin node ID (`origin_id`).
  2. **Consistent Snapshots (Chandy-Lamport + WAL):** Non-blocking FIFO `MARKER` propagation captures global state while traffic runs; crash recovery loads the snapshot (`base_lsn`) and replays only post-snapshot WAL entries.
  3. **Distributed Deadlock Detection (2PL + Chandy-Misra-Haas):** Edge-chasing probes travel along wait-for edges across nodes; numeric `T<num>` comparison (fixing lexicographic `"T10" < "T2"`) aborts the younger transaction and releases its remote locks.

## 2. Why This Workload Is CPU / Loopback Bound (Not GPU)
- The Ryzen 7 5800H handles multi-threaded `bench_trace` replay, mutex contention, WAL appends, and loopback TCP syscalls.
- An RTX 3070 does not accelerate POSIX sockets, 2PL lock tables, or sequential WAL I/O—calling this out directly shows systems awareness.

## 3. Common Interview Follow-Ups
- **Why Vector Clocks instead of Last-Write-Wins (LWW)?** LWW depends on synchronized physical clocks (NTP drift can silently drop a causally newer write). Vector Clocks explicitly identify concurrency (`vc_a || vc_b`) and keep conflict resolution deterministic.
- **What breaks if TCP channels aren't FIFO?** Chandy-Lamport assumes FIFO channels so `MARKER` messages separate pre-snapshot and post-snapshot messages. Without FIFO, a post-snapshot write could overtake the marker and corrupt the cut.
- **How does WAL recovery avoid re-applying old writes?** Each snapshot records `WAL_LSN` (`base_lsn`); on `--recover`, only WAL entries with `lsn > base_lsn` are replayed.
- **Biggest limitation / v2.0 improvement?** Synchronous per-op TCP connections and single-node replication fan-out cap throughput. Connection pooling, batching, and Raft/Paxos quorum replication are the natural next step for production fault tolerance.

## 4. Resume Bullet Template (Fill From `results/bench_summary.csv`)
- Built a 4-node replicated KV store in C++20 (POSIX TCP, `pthreads`) with Vector Clocks for causal ordering, Chandy-Lamport + WAL checkpointing (`base_lsn` recovery), and 2PL + CMH deadlock detection (numeric `T<num>` victim selection).
- Benchmarked on a 250K-op **Twitter Twemcache (OSDI '20, Cluster 12)** production trace (`bench_trace`, 1–16 threads): `<norepl_qps>` ops/sec local vs. `<repl_qps>` ops/sec replicated (`<p99_us>` µs p99), with automated CMake/GHCR Docker CI.

## 5. Observed Benchmark Nuances (Twitter Twemcache, Cluster 12, 250K Slice)
- **Trace Provenance:** `data/twitter_250k.csv` (16 MB, 250,000 real ops, SHA-256 `db8ad8b3ef012e4c7f04406530f133537a27c02466d4af444e4c7cbcdcd14382`).
- **Measured `norepl` Scaling (50K ops/run, 0 errs at 4–8T):**
  - `4T`: `2,198.49 ops/sec` (`p50=1,890.42 µs`, `p95=3,050.67 µs`, `p99=3,990.67 µs`).
  - `8T`: `2,903.96 ops/sec` (`p50=2,551.39 µs`, `p95=5,484.66 µs`, `p99=7,633.47 µs`).
- **Single-Threaded Reconnect Anomaly (`1T`):** Experienced transient connection errors under rapid sequential TCP open/close cycles; increasing concurrency to 4–8 threads with distributed client hashing eliminated errors entirely. Root-cause fix for v1.1: persistent TCP connection pooling (`keep-alive`) + larger `listen()` backlog.
