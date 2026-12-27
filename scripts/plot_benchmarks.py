import csv
import os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

csv_path = "results/bench_summary.csv"
if not os.path.exists(csv_path):
    raise SystemExit(f"Missing {csv_path}")

rows = []
with open(csv_path, newline="") as f:
    for r in csv.DictReader(f):
        rows.append({
            "mode": r["mode"],
            "threads": int(r["threads"]),
            "qps": float(r["qps"]),
            "p50_us": float(r["p50_us"]),
            "p95_us": float(r["p95_us"]),
            "p99_us": float(r["p99_us"]),
        })

modes = sorted(set(r["mode"] for r in rows))
plt.style.use("dark_background")

# 1. Throughput (QPS vs Threads)
fig, ax = plt.subplots(figsize=(7, 4.2))
for m, color, label in [("norepl", "#22d3ee", "NOREPL (Local Only)"), ("repl", "#f59e0b", "Full 4-Node Replication")]:
    pts = sorted([r for r in rows if r["mode"] == m], key=lambda x: x["threads"])
    if pts:
        ax.plot([p["threads"] for p in pts], [p["qps"] for p in pts], marker="o", linewidth=2.2, color=color, label=label)
ax.set_title("CausalKV Throughput — Twitter Twemcache (Cluster 12)", fontsize=12, fontweight="bold")
ax.set_xlabel("Concurrent Client Threads")
ax.set_ylabel("Throughput (ops/sec)")
ax.grid(True, alpha=0.25)
ax.legend()
fig.tight_layout()
fig.savefig("results/throughput_vs_threads.png", dpi=180)
plt.close(fig)

# 2. Tail Latency (p50 / p95 / p99 vs Threads)
fig, axes = plt.subplots(1, len(modes), figsize=(11, 4.2), sharey=True)
if len(modes) == 1:
    axes = [axes]
for ax, m in zip(axes, modes):
    pts = sorted([r for r in rows if r["mode"] == m], key=lambda x: x["threads"])
    ts = [p["threads"] for p in pts]
    ax.plot(ts, [p["p50_us"] for p in pts], marker="o", color="#34d399", label="p50")
    ax.plot(ts, [p["p95_us"] for p in pts], marker="s", color="#fbbf24", label="p95")
    ax.plot(ts, [p["p99_us"] for p in pts], marker="^", color="#f87171", label="p99")
    ax.set_title(f"Mode: {m.upper()}", fontsize=11, fontweight="bold")
    ax.set_xlabel("Client Threads")
    ax.grid(True, alpha=0.25)
    ax.legend()
axes[0].set_ylabel("Latency (µs)")
fig.suptitle("CausalKV Tail Latency — Twitter Twemcache (Cluster 12)", fontsize=12, fontweight="bold")
fig.tight_layout()
fig.savefig("results/latency_percentiles.png", dpi=180)
plt.close(fig)

print("Saved results/throughput_vs_threads.png and results/latency_percentiles.png")
