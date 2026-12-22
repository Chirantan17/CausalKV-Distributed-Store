# Architecture & Design Tradeoffs

## 1. Vector Clocks vs. Lamport Timestamps
- **Lamport Timestamps** give a total ordering consistent with causality, not the converse—they cannot detect whether two writes are truly concurrent.
- **Vector Clocks** provide a full causal isomorphism, distinguishing causal overwrites from concurrent conflicting writes without physical clock synchronization.
- **Tradeoff:** O(N) metadata per message (fine for 4–16 nodes; larger clusters use Dotted Version Vectors or Hybrid Logical Clocks).

## 2. Chandy-Lamport vs. Stop-the-World Checkpointing
- **Stop-the-World** freezes all client traffic until every node flushes state, spiking tail latency.
- **Chandy-Lamport** captures a causally consistent global cut asynchronously while reads/writes continue, using `MARKER` messages over FIFO TCP channels and logging in-flight messages on unmarked channels.
- **Recovery:** On restart (`--recover`), each node restores the latest persisted snapshot (`WAL_LSN = base_lsn`) and replays all WAL records with `lsn > base_lsn`.

## 3. Chandy-Misra-Haas (Edge-Chasing) vs. Centralized Wait-For Graph
- **Centralized WFG** creates a single bottleneck and single point of failure.
- **CMH Edge-Chasing** passes small `PROBE(initiator, sender, receiver)` messages along wait-for edges on demand. No node stores the global graph, and cycles are confirmed when a probe returns to `initiator`.
- **Victim Selection:** Aborts the youngest transaction (highest transaction ID) and broadcasts `TX_UNLOCK` to release its locks across all shards.

## 4. Fault Model (Why BFT is Excluded)
- Targets a **crash-stop / crash-recovery** fault model inside a trusted cluster (same assumption as Raft, Paxos, Spanner, CockroachDB).
- Byzantine Fault Tolerance (PBFT/HotStuff) requires 3f+1 nodes and O(N^2) cryptographic quorum rounds, which is unnecessary overhead for internal storage infrastructure.
