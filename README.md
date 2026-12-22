# distributed-tx-kv

A zero-dependency **Distributed Transactional Key-Value Store** in **C++20** (POSIX TCP sockets + `std::thread`/`pthreads`), built from scratch for systems engineering and distributed-systems portfolio demonstrations.

## Core Primitives

1. **Vector Clocks (Causal Ordering & Conflict Detection):** Every node maintains a logical `VectorClock` (`std::vector<uint64_t>` of size `N`) attached to `PUT`, `GET`, and `REPL` messages. Distinguishes strict *happens-before* ($A \rightarrow B$) from concurrent conflicts ($A \parallel B$) without relying on wall-clock/NTP sync, resolving conflicts deterministically via node-ID tie-break.
2. **Chandy-Lamport Asynchronous Checkpointing + WAL:** Non-blocking global snapshots over FIFO TCP channels. Initiators record local KV state, WAL LSN, and vector clock, broadcast `MARKER` messages, and log in-flight channel messages until all markers arrive. Crash recovery loads the latest snapshot and replays subsequent Write-Ahead Log entries.
3. **2-Phase Locking (2PL) + Chandy-Misra-Haas Deadlock Detection:** Distributed exclusive locks across nodes with edge-chasing `CMH_PROBE(initiator, sender, receiver)` messages along the Wait-For Graph. Cycles returning to the initiator are aborted by selecting the youngest transaction (highest ID) as victim and broadcasting lock releases.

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

## Build & Run (WSL2 / Linux)

```bash
g++ -std=c++20 -O2 -Wall -Wextra -pthread -Iinclude src/main.cpp -o kv_node
g++ -std=c++20 -O2 -Wall -Wextra -pthread -Iinclude src/client.cpp -o kv_client

./scripts/demo_vector_clocks.sh
./scripts/demo_snapshot.sh
./scripts/demo_deadlock.sh
```

## Captured Verification Output

### 1. Vector Clocks & Concurrent Conflict Resolution
```text
[Step 3] Concurrent conflicting writes (NOREPL) on N0 and N2 for key 'conflict_k'
RESP|0||conflict_k|INSERTED|2,1,0,0|
RESP|2||conflict_k|INSERTED|1,1,1,0|
[Step 4] Cross-replicating concurrent write from N2 -> N0 via normal PUT on N2
RESP|2||conflict_k|UPDATED_CAUSAL|1,1,2,0|
[Step 6] Conflict log entries:
[1797928812311][N0] CONFLICT key=conflict_k existing_vc=2,1,0,0 incoming_vc=1,1,2,0 -> CONFLICT_RESOLVED_NEW_WINS(origin=2)
```
All 4 nodes converged on `winner_N2` (`origin=N2`, `vc=1,1,2,0`).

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
