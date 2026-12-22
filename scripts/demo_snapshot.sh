#!/usr/bin/env bash
set -e
cd "$(dirname "$0")/.."

echo "=== DEMO 2: Chandy-Lamport Async Snapshot + Crash Recovery ==="
killall -9 kv_node 2>/dev/null || true
rm -f logs/*.log logs/*.wal snapshots/*.log
sleep 0.3

for i in 0 1 2 3; do
  nohup ./kv_node --id "$i" --ports 9001,9002,9003,9004 > /dev/null 2>&1 &
done
sleep 1

echo "[Step 1] Seed initial state before snapshot"
./kv_client 9001 PUT acct_a 1000
./kv_client 9002 PUT acct_b 2000
sleep 0.4

echo "[Step 2] Trigger Chandy-Lamport Snapshot (sid=1) on N0 while sending traffic"
./kv_client 9001 SNAP 1
./kv_client 9003 PUT acct_c 3000
./kv_client 9004 PUT acct_d 4000
sleep 0.8

echo "[Step 3] Check persisted snapshot files:"
ls -lh snapshots/
echo "--- snapshots/node_1_snap_1.log ---"
cat snapshots/node_1_snap_1.log 2>/dev/null || echo "(not yet flushed)"

echo "[Step 4] Write post-snapshot committed data on N1 (goes to WAL)"
./kv_client 9002 PUT acct_after_snap 9999
sleep 0.4

echo "[Step 5] Crash N1 mid-flight!"
./kv_client 9002 CRASH || true
sleep 0.5

echo "[Step 6] Restart N1 with --recover (restores snapshot + replays WAL)"
nohup ./kv_node --id 1 --ports 9001,9002,9003,9004 --recover > /dev/null 2>&1 &
sleep 1

echo "[Step 7] Verify recovered state on N1:"
echo -n "GET acct_a -> "; ./kv_client 9002 GET acct_a
echo -n "GET acct_b -> "; ./kv_client 9002 GET acct_b
echo -n "GET acct_after_snap -> "; ./kv_client 9002 GET acct_after_snap
echo "--- N1 recovery log lines ---"
grep "RECOVERY" logs/node_1.log || true

killall -9 kv_node 2>/dev/null || true
