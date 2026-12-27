#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

TRACE="${1:-data/twitter_250k.csv}"
OPS="${2:-50000}"
OUT="results/bench_summary.csv"
PORTS="9001,9002,9003,9004"

rm -f "$OUT"
mkdir -p logs snapshots results

cleanup() {
    pkill -f "./kv_node" 2>/dev/null || true
    sleep 0.5
}
trap cleanup EXIT

start_cluster() {
    cleanup
    rm -f logs/*.log logs/*.wal snapshots/*.log
    for i in 0 1 2 3; do
        ./kv_node --id "$i" --ports "$PORTS" --snap-dir snapshots --log-dir logs > "logs/bench_n${i}.out" 2>&1 &
    done
    sleep 1.2
}

echo "=== Starting 4-Node Twitter Twemcache Sweep (${OPS} ops) ==="
for MODE in norepl repl; do
    for T in 1 4 8 16; do
        echo "--- mode=${MODE} threads=${T} ---"
        start_cluster
        ./bench_trace --trace "$TRACE" --ops "$OPS" --threads "$T" --ports "$PORTS" --mode "$MODE" --out "$OUT"
    done
done

echo "=== Sweep Complete: $OUT ==="
cat "$OUT"
