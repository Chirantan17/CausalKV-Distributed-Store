#!/usr/bin/env bash
set -e
cd "$(dirname "$0")/.."

echo "=== DEMO 1: Vector Clocks & Concurrent Conflict Resolution ==="
killall -9 kv_node 2>/dev/null || true
rm -f logs/*.log logs/*.wal snapshots/*.log
sleep 0.3

for i in 0 1 2 3; do
  nohup ./kv_node --id "$i" --ports 9001,9002,9003,9004 > /dev/null 2>&1 &
done
sleep 1

echo "[Step 1] Causal write on N0 (alpha=v1)"
./kv_client 9001 PUT alpha v1
sleep 0.3

echo "[Step 2] Causal follow-up write on N1 (alpha=v2)"
./kv_client 9002 PUT alpha v2
sleep 0.3

echo "[Step 3] Concurrent conflicting writes (NOREPL) on N0 and N2 for key 'conflict_k'"
./kv_client 9001 PUT conflict_k from_N0 "" NOREPL
./kv_client 9003 PUT conflict_k from_N2 "" NOREPL

echo "[Step 4] Cross-replicating concurrent write from N2 -> N0 via normal PUT on N2"
./kv_client 9003 PUT conflict_k winner_N2 "" ""
sleep 0.5

echo "[Step 5] Verify GET & STATUS across nodes"
for p in 9001 9002 9003 9004; do
  echo -n "Port $p GET alpha -> "; ./kv_client "$p" GET alpha
  echo -n "Port $p GET conflict_k -> "; ./kv_client "$p" GET conflict_k
  echo -n "Port $p STATUS -> "; ./kv_client "$p" STATUS
done

echo "[Step 6] Conflict log entries:"
grep -h "CONFLICT" logs/*.log || echo "(check logs for exact conflict resolution)"

killall -9 kv_node 2>/dev/null || true
