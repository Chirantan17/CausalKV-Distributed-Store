#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

echo "=== Cleaning stale processes & runtime state ==="
pkill -f "./kv_node" 2>/dev/null || true
rm -f logs/*.log logs/*.wal logs/*.out snapshots/*.log

echo "=== Building Release binaries via CMake ==="
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cp build/kv_node build/kv_client build/bench_trace .

echo "=== Running Functional Demos ==="
chmod +x scripts/demo_*.sh
./scripts/demo_vector_clocks.sh
./scripts/demo_snapshot.sh
./scripts/demo_deadlock.sh

pkill -f "./kv_node" 2>/dev/null || true
echo "=== All smoke checks passed ==="
