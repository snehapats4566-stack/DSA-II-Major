"""Optional plotting helper: renders 6 PNG graphs from C++ benchmark_results.csv."""

from __future__ import annotations

from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import pandas as pd


def plot_all_graphs(project_root: Path) -> None:
    csv_path = project_root / "results" / "benchmark_results.csv"
    graphs_dir = project_root / "graphs"
    graphs_dir.mkdir(parents=True, exist_ok=True)

    df = pd.read_csv(csv_path)
    plt.rcParams.update(
        {
            "figure.dpi": 160,
            "savefig.dpi": 180,
            "axes.grid": True,
            "grid.linestyle": "--",
            "grid.alpha": 0.45,
            "axes.titlesize": 12,
            "axes.titleweight": "bold",
            "axes.labelsize": 10.5,
        }
    )

    scaling = df[df["experiment"] == "size_scaling"]
    ext_scaling = scaling[scaling["algorithm"] == "external_sort"]
    im_scaling = scaling[scaling["algorithm"] == "in_memory"].sort_values("total_records")
    mem_sweep = df[df["experiment"] == "memory_sweep"]
    fan_sweep = df[df["experiment"] == "fan_in_sweep"].sort_values("merge_fan_in")

    # 1. Input Size vs Execution Time
    fig, ax = plt.subplots(figsize=(8.8, 5.2))
    for budget, grp in ext_scaling.groupby("memory_budget"):
        g = grp.sort_values("total_records")
        ax.plot(g["total_records"], g["avg_execution_time_s"], marker="o", lw=2, label=f"External (M={int(budget):,}, K=4)")
    ax.plot(im_scaling["total_records"], im_scaling["avg_execution_time_s"], marker="s", lw=2.2, ls="--", label="In-Memory (std::sort)")
    ax.set_title("Input Size vs Execution Time (C++17, 3-Run Mean)")
    ax.set_xlabel("Dataset Size N (Records)")
    ax.set_ylabel("Average Execution Time (seconds)")
    ax.set_xscale("log")
    ax.legend()
    fig.tight_layout()
    fig.savefig(graphs_dir / "01_input_size_vs_execution_time.png")
    plt.close(fig)

    # 2. Memory Budget vs Number of Runs
    fig, ax = plt.subplots(figsize=(8.8, 5.2))
    for n_val, grp in mem_sweep.groupby("total_records"):
        g = grp.sort_values("memory_budget")
        ax.plot(g["memory_budget"], g["initial_runs"], marker="o", lw=2, label=f"N = {int(n_val):,} records")
    ax.set_title("Memory Budget vs Number of Initial Runs (R = ceil(N / M))")
    ax.set_xlabel("Memory Budget M (Records per Chunk)")
    ax.set_ylabel("Initial Sorted Runs (R)")
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.legend()
    fig.tight_layout()
    fig.savefig(graphs_dir / "02_memory_budget_vs_num_runs.png")
    plt.close(fig)

    # 3. Memory Budget vs Merge Passes
    fig, ax = plt.subplots(figsize=(8.8, 5.2))
    for n_val, grp in mem_sweep.groupby("total_records"):
        g = grp.sort_values("memory_budget")
        ax.plot(g["memory_budget"], g["merge_passes"], marker="D", lw=2, label=f"N = {int(n_val):,} (K=4)")
    ax.set_title("Memory Budget vs Merge Passes (P = ceil(log_K R), K = 4)")
    ax.set_xlabel("Memory Budget M (Records per Chunk)")
    ax.set_ylabel("Merge Passes (P)")
    ax.set_xscale("log")
    ax.set_yticks(range(0, int(mem_sweep["merge_passes"].max()) + 2))
    ax.legend()
    fig.tight_layout()
    fig.savefig(graphs_dir / "03_memory_budget_vs_merge_passes.png")
    plt.close(fig)

    # 4. In-Memory vs External Sorting
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(12, 4.8))
    ext_m1k = ext_scaling[ext_scaling["memory_budget"] == 1000].sort_values("total_records")
    ext_m5k = ext_scaling[ext_scaling["memory_budget"] == 5000].sort_values("total_records")

    ax1.plot(im_scaling["total_records"], im_scaling["avg_execution_time_s"], marker="s", lw=2, label="In-Memory (std::sort)")
    ax1.plot(ext_m5k["total_records"], ext_m5k["avg_execution_time_s"], marker="o", lw=2, label="External (M=5,000)")
    ax1.plot(ext_m1k["total_records"], ext_m1k["avg_execution_time_s"], marker="^", lw=2, label="External (M=1,000)")
    ax1.set_title("Runtime: In-Memory vs External Sort")
    ax1.set_xlabel("Dataset Size N (Records)")
    ax1.set_ylabel("Execution Time (seconds)")
    ax1.set_xscale("log")
    ax1.legend(fontsize=8.5)

    ax2.plot(im_scaling["total_records"], im_scaling["peak_memory_mib"], marker="s", lw=2, label="In-Memory Working Set")
    ax2.plot(ext_m5k["total_records"], ext_m5k["peak_memory_mib"], marker="o", lw=2, label="External Working Set (M=5,000)")
    ax2.plot(ext_m1k["total_records"], ext_m1k["peak_memory_mib"], marker="^", lw=2, label="External Working Set (M=1,000)")
    ax2.set_title("Working-Set Memory: O(N) vs O(M + K)")
    ax2.set_xlabel("Dataset Size N (Records)")
    ax2.set_ylabel("Peak Buffer Memory (MiB)")
    ax2.set_xscale("log")
    ax2.legend(fontsize=8.5)

    fig.suptitle("In-Memory vs External Sorting (C++17 Measured)", fontweight="bold")
    fig.tight_layout()
    fig.savefig(graphs_dir / "04_in_memory_vs_external_sorting.png")
    plt.close(fig)

    # 5. Input Size vs Estimated I/O Operations
    fig, ax = plt.subplots(figsize=(8.8, 5.2))
    ax.plot(im_scaling["total_records"], im_scaling["estimated_total_io"], marker="s", lw=2, ls="--", label="In-Memory Total Record I/O (2N)")
    ax.plot(ext_m5k["total_records"], ext_m5k["estimated_reads"], marker="o", lw=2, label="External Reads (M=5,000, K=4)")
    ax.plot(ext_m5k["total_records"], ext_m5k["estimated_writes"], marker="^", lw=2, label="External Writes (M=5,000, K=4)")
    ax.plot(ext_m1k["total_records"], ext_m1k["estimated_total_io"], marker="d", lw=2, label="External Total I/O (M=1,000, K=4)")
    ax.set_title("Input Size vs Estimated Record-Level I/O Operations")
    ax.set_xlabel("Dataset Size N (Records)")
    ax.set_ylabel("Estimated Record Read/Write Operations")
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.legend()
    fig.tight_layout()
    fig.savefig(graphs_dir / "05_input_size_vs_estimated_io.png")
    plt.close(fig)

    # 6. K-Way Merge Fan-In vs Merge Passes
    fig, ax1 = plt.subplots(figsize=(8.8, 5.2))
    x = list(range(len(fan_sweep)))
    bars = ax1.bar(x, fan_sweep["merge_passes"], width=0.5, alpha=0.82, label="Merge Passes (P)")
    for bar, val in zip(bars, fan_sweep["merge_passes"]):
        ax1.text(bar.get_x() + bar.get_width() / 2, bar.get_height() + 0.1, f"{int(val)}", ha="center", va="bottom", fontweight="bold")
    ax1.set_xticks(x)
    ax1.set_xticklabels([f"K={int(k)}" for k in fan_sweep["merge_fan_in"]])
    ax1.set_xlabel("K-Way Merge Fan-In (K)")
    ax1.set_ylabel("Number of Merge Passes (P)")
    ax1.set_ylim(0, int(fan_sweep["merge_passes"].max()) + 1.5)

    ax2 = ax1.twinx()
    ax2.plot(x, fan_sweep["avg_execution_time_s"], color="tab:red", marker="o", lw=2.2, label="Avg Execution Time (s)")
    ax2.set_ylabel("Average Execution Time (seconds)", color="tab:red")
    ax2.grid(False)

    ax1.set_title("K-Way Merge Fan-In vs Merge Passes & Runtime (N=50,000, M=500, R=100)")
    h1, l1 = ax1.get_legend_handles_labels()
    h2, l2 = ax2.get_legend_handles_labels()
    ax1.legend(h1 + h2, l1 + l2, loc="upper right")
    fig.tight_layout()
    fig.savefig(graphs_dir / "06_fan_in_vs_merge_passes.png")
    plt.close(fig)

    print(f"Generated 6 PNG graphs in {graphs_dir}")


if __name__ == "__main__":
    plot_all_graphs(Path(__file__).resolve().parent.parent)
