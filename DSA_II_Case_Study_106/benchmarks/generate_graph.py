#!/usr/bin/env python3
"""
Generates performance_graph.png from DSA_II_Case_Study_106/benchmarks/results.csv.
"""
import csv
import os
import tempfile

# Ensure matplotlib has a writable config/cache directory
os.environ.setdefault("MPLCONFIGDIR", tempfile.mkdtemp(prefix="mpl_"))

# pyrefly: ignore[missing-import]
import matplotlib.pyplot as plt

CSV_PATH = "DSA_II_Case_Study_106/benchmarks/results.csv"
OUT_PATH = "DSA_II_Case_Study_106/benchmarks/performance_graph.png"

def main():
    data = {}
    with open(CSV_PATH, newline="", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        for row in reader:
            approach = row["approach"]
            data.setdefault(approach, []).append({
                "n": int(row["input_size"]),
                "mean_ms": float(row["mean_time_ms"]),
                "std_ms": float(row["stddev_time_ms"]),
                "throughput_meps": float(row["mean_throughput_eps"]) / 1e6,
                "memory_kb": float(row["memory_kb"]),
                "peak": int(row["peak_structure_size"]),
            })

    for approach in data:
        data[approach].sort(key=lambda r: r["n"])

    styles = {
        "HashSet": {"label": "Approach A: Hash Set", "color": "#1f77b4", "marker": "o", "lw": 2.3},
        "SortAndScan": {"label": "Approach B: Sort-and-Scan", "color": "#d62728", "marker": "s", "lw": 2.3},
        "BoundedWindow": {"label": "Approach C: Bounded Window (W=60s)", "color": "#2ca02c", "marker": "^", "lw": 2.3},
        "BruteForce_Baseline": {"label": "Baseline: Brute-Force O(n^2)", "color": "#7f7f7f", "marker": "x", "lw": 1.6, "ls": "--"},
    }

    plt.rcParams.update({
        "font.size": 10,
        "axes.titlesize": 11.5,
        "axes.titleweight": "bold",
        "axes.grid": True,
        "grid.alpha": 0.3,
    })

    fig, axes = plt.subplots(1, 3, figsize=(16.5, 5.2), dpi=200)
    fig.suptitle(
        "Event Log Deduplication at Scale — Performance & Memory Comparison (5 Trials Mean)",
        fontsize=13.5,
        fontweight="bold",
        y=0.98,
    )

    # Panel 1: Execution Time (Main 3 Approaches)
    ax = axes[0]
    for key in ["HashSet", "SortAndScan", "BoundedWindow"]:
        rows = data[key]
        ns = [r["n"] for r in rows]
        means = [r["mean_ms"] for r in rows]
        stds = [r["std_ms"] for r in rows]
        st = styles[key]
        ax.errorbar(
            ns, means, yerr=stds, capsize=3,
            label=st["label"], color=st["color"], marker=st["marker"], linewidth=st["lw"]
        )
    ax.set_title("Execution Time vs. Input Size")
    ax.set_xlabel("Input Size (events)")
    ax.set_ylabel("Mean Execution Time (ms)")
    ax.set_xticks([1000, 10000, 50000, 100000])
    ax.set_xticklabels(["1k", "10k", "50k", "100k"])
    ax.legend(loc="upper left", fontsize=8.5)

    # Panel 2: Auxiliary Memory Usage (KB)
    ax = axes[1]
    for key in ["HashSet", "SortAndScan", "BoundedWindow"]:
        rows = data[key]
        ns = [r["n"] for r in rows]
        mems = [r["memory_kb"] for r in rows]
        st = styles[key]
        ax.plot(ns, mems, label=st["label"], color=st["color"], marker=st["marker"], linewidth=st["lw"])
    ax.set_title("Auxiliary Memory Usage vs. Input Size")
    ax.set_xlabel("Input Size (events)")
    ax.set_ylabel("Peak Auxiliary Memory (KB)")
    ax.set_xticks([1000, 10000, 50000, 100000])
    ax.set_xticklabels(["1k", "10k", "50k", "100k"])
    ax.annotate(
        "Bounded Window stays\nflat (~128–138 KB)",
        xy=(100000, data["BoundedWindow"][-1]["memory_kb"]),
        xytext=(50000, 1800),
        arrowprops=dict(arrowstyle="->", color="#2ca02c", lw=1.3),
        fontsize=8.5,
        color="#1b6e1b",
        fontweight="bold",
    )
    ax.legend(loc="upper left", fontsize=8.5)

    # Panel 3: Throughput (Million events/sec)
    ax = axes[2]
    for key in ["HashSet", "SortAndScan", "BoundedWindow", "BruteForce_Baseline"]:
        rows = data[key]
        ns = [r["n"] for r in rows]
        tps = [r["throughput_meps"] for r in rows]
        st = styles[key]
        ax.plot(
            ns, tps, label=st["label"], color=st["color"], marker=st["marker"],
            linewidth=st["lw"], linestyle=st.get("ls", "-")
        )
    ax.set_title("Throughput vs. Input Size")
    ax.set_xlabel("Input Size (events)")
    ax.set_ylabel("Throughput (Million events/sec)")
    ax.set_ylim(0, 14.5)
    ax.set_xticks([1000, 10000, 50000, 100000])
    ax.set_xticklabels(["1k", "10k", "50k", "100k"])
    ax.legend(loc="upper right", fontsize=8)

    plt.tight_layout(rect=[0, 0, 1, 0.93])
    plt.savefig(OUT_PATH, dpi=200)
    print(f"Saved graph to {OUT_PATH}")

if __name__ == "__main__":
    main()
