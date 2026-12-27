#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

SLICE_OPS="${1:-250000}"
OUT_CSV="data/twitter_250k.csv"
CACHE_DIR="/tmp/cache-trace"

mkdir -p data

if ! command -v zstd >/dev/null 2>&1; then
    echo "Installing zstd..."
    sudo apt-get update -qq && sudo apt-get install -y -qq zstd
fi

if [ ! -d "$CACHE_DIR/samples" ]; then
    echo "=== Cloning Twitter Twemcache samples via GitHub CDN (sparse) ==="
    rm -rf "$CACHE_DIR"
    git clone --depth 1 --filter=blob:none --sparse https://github.com/twitter/cache-trace.git "$CACHE_DIR"
    (cd "$CACHE_DIR" && git sparse-checkout set samples)
fi

SAMPLE=$(ls "$CACHE_DIR"/samples/*cluster12* "$CACHE_DIR"/samples/*cluster15* "$CACHE_DIR"/samples/*cluster31* "$CACHE_DIR"/samples/*.zst 2>/dev/null | head -n 1 || true)
if [ -z "$SAMPLE" ]; then
    echo "ERROR: No .zst trace sample found in $CACHE_DIR/samples"
    exit 1
fi

echo "=== Extracting ${SLICE_OPS} real ops from $(basename "$SAMPLE") ==="
zstd -d -c "$SAMPLE" | head -n "$SLICE_OPS" > "$OUT_CSV"

echo "=== Trace Ready ==="
echo "File:   $OUT_CSV"
echo "Lines:  $(wc -l < "$OUT_CSV")"
echo "Size:   $(du -h "$OUT_CSV" | cut -f1)"
echo "SHA256: $(sha256sum "$OUT_CSV" | cut -d' ' -f1)"
head -n 5 "$OUT_CSV"
