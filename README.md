# CausalKV-Distributed-Store

A zero-dependency **C++20 distributed transactional key-value store** that handles concurrent writes without wall-clock sync, takes non-blocking crash-recoverable snapshots, and resolves cross-node deadlocks in ~1 ms. Built from scratch over POSIX TCP sockets and `std::thread`/`pthreads`.

## Core Concepts Explained Simply

| Concept | What it does | Why it's here | Interview tradeoff |
| :--- | :--- | :--- | :--- |
| **Vector Clocks** | Tags every write with a logical counter per node (`std::vector<uint64_t>`). | Detects true concurrent conflicts ($A \parallel B$) without relying on NTP/wall-clock drift, resolving deterministically via node-ID tie-break. | $O(N)$ metadata per message (ideal for small clusters; larger ones use DVV/HLC). |
| **Chandy-Lamport + WAL** | Propagates `MARKER` messages over FIFO TCP channels while logging in-flight traffic. | Captures a causally consistent global checkpoint without pausing client reads/writes; crash recovery replays only WAL entries after `base_lsn`. | Slightly more channel bookkeeping vs. stop-the-world tail-latency spikes. |
| **2PL + CMH Deadlock Detection** | Acquires exclusive per-key locks and forwards `PROBE(init, sender, recv)` along wait-for edges. | Detects distributed cycles without a central coordinator; aborts the youngest transaction (numeric ID comparison so `T10 > T2`) and releases its locks. | Extra probe messages on contention vs. single-point-of-failure central WFG. |

## Architecture

```text
+-------------+       TCP Mesh (127.0.0.1:9001-9004)       +-------------+
|   Node 0    | <----------------------------------------> |   Node 1    |
|  port 9001  |      PUT / GET / REPL / MARKER / PROBE     |  port 9002  |
+-------------+                                            +-------------+
       ^  \                                                    /  ^
       |   \----------------\                /----------------/   |
       |                     \              /                     |
       v                      v            v                      v
+-------------+                                            +-------------+
|   Node 2    | <----------------------------------------> |   Node 3    |
|  port 9003  |                                            |  port 9004  |
+-------------+                                            +-------------+
```

## Wire Protocol

Newline-delimited pipe-framed messages:
```text
TYPE|src_node|tx_id|key|value|vclock|extra
```
Supported types: `PUT`, `GET`, `REPL`, `MARKER`, `SNAP_REQ`, `TX_LOCK_REQ`, `TX_UNLOCK`, `CMH_PROBE`, `PING`, `STATUS`, `CRASH`, `RESP`.

## Quick Start (WSL2 / Linux)

```bash
git clone [https://github.com/Chirantan17/CausalKV-Distributed-Store.git](https://github.com/Chirantan17/CausalKV-Distributed-Store.git)
cd CausalKV-Distributed-Store

# Option A: CMake
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
cp build/kv_node build/kv_client .

# Option B: Direct g++
g++ -std=c++20 -O2 -Wall -Wextra -pthread -Iinclude src/main.cpp -o kv_node
g++ -std=c++20 -O2 -Wall -Wextra -pthread -Iinclude src/client.cpp -o kv_client

# Run all 3 verification demos
./scripts/demo_vector_clocks.sh
./scripts/demo_snapshot.sh
./scripts/demo_deadlock.sh
```

## Captured Verification Output

### 1. Vector Clocks & Concurrent Conflict Resolution
> *Note:* In Step 3, `NOREPL` keeps the conflicting write local to N0 to simulate a temporary network partition before N2 replicates its write. As a result, **only N0 logs `conflicts=1`** when resolving `2,1,0,0` vs. `1,1,2,0`, while all 4 nodes converge on `winner_N2`.

```text
[Step 3] Concurrent conflicting writes (NOREPL) on N0 and N2 for key 'conflict_k'
RESP|0||conflict_k|INSERTED|2,1,0,0|
RESP|2||conflict_k|INSERTED|1,1,1,0|
[Step 4] Cross-replicating concurrent write from N2 -> N0 via normal PUT on N2
RESP|2||conflict_k|UPDATED_CAUSAL|1,1,2,0|
[Step 6] Conflict log entries:
[1797928812311][N0] CONFLICT key=conflict_k existing_vc=2,1,0,0 incoming_vc=1,1,2,0 -> CONFLICT_RESOLVED_NEW_WINS(origin=2)
```

### 2. Chandy-Lamport Async Snapshot + Crash Recovery
```text
SNAP_ID|1
NODE_ID|1
WAL_LSN|2
VCLOCK|1,1,0,0
KV|acct_b|2000|1,1,0,0|1
KV|acct_a|1000|1,0,0,0|0
[1797929339742][N1] RECOVERY loaded snapshot_id=1 keys=2 base_lsn=2
[1797929339744][N1] RECOVERY replayed_wal_entries=3 final_lsn=5
GET acct_a -> RESP|1|||1000|1,0,0,0|origin=N0
GET acct_b -> RESP|1|||2000|1,1,0,0|origin=N1
GET acct_after_snap -> RESP|1|||9999|1,2,1,1|origin=N1
```

### 3. 2PL + Chandy-Misra-Haas Distributed Deadlock Detection
```text
N1 LOCK T1 key_Y -> RESP|1|||WAITING:T2||
N0 LOCK T2 key_X -> RESP|0|||WAITING:T1||
N0 STATUS -> RESP|0|||keys=0,conflicts=0,deadlocks=0,locks=key_X:T1;|0,0,0,0|
N1 STATUS -> RESP|1|||keys=0,conflicts=0,deadlocks=1,locks=key_Y:T1;|0,0,0,0|
[1797929341577][N1] DEADLOCK DETECTED (CMH cycle: T2 -> T2 -> T1 -> T2) ABORTING victim=T2
```

## License
MIT License — Copyright (c) 2026 Chirantan Ghosh.
