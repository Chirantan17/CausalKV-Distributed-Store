#!/usr/bin/env bash
set -e
cd "$(dirname "$0")/.."

echo "=== DEMO 3: 2PL + Chandy-Misra-Haas Distributed Deadlock Detection ==="
killall -9 kv_node 2>/dev/null || true
rm -f logs/*.log logs/*.wal snapshots/*.log
sleep 0.3

for i in 0 1 2 3; do
  nohup ./kv_node --id "$i" --ports 9001,9002,9003,9004 > /dev/null 2>&1 &
done
sleep 1

echo "[Step 1] T1 locks key_X on N0; T2 locks key_Y on N1"
echo -n "N0 LOCK T1 key_X -> "; ./kv_client 9001 LOCK T1 key_X
echo -n "N1 LOCK T2 key_Y -> "; ./kv_client 9002 LOCK T2 key_Y

echo "[Step 2] Create cross-node wait-for cycle: T1 waits on key_Y (N1), T2 waits on key_X (N0)"
echo -n "N1 LOCK T1 key_Y -> "; ./kv_client 9002 LOCK T1 key_Y
echo -n "N0 LOCK T2 key_X -> "; ./kv_client 9001 LOCK T2 key_X
sleep 0.5

echo "[Step 3] Check STATUS and Deadlock Resolution Logs:"
echo -n "N0 STATUS -> "; ./kv_client 9001 STATUS
echo -n "N1 STATUS -> "; ./kv_client 9002 STATUS
echo "--- Deadlock / CMH logs ---"
grep -hE "LOCK|DEADLOCK" logs/node_0.log logs/node_1.log

killall -9 kv_node 2>/dev/null || true
