#!/usr/bin/env python3

import os
from pathlib import Path

import pandas as pd

os.environ.setdefault("MPLCONFIGDIR", "/tmp/matplotlib-cos568")


SUMMARY = Path("analysis_results/milestone3_summary.csv")
OUT_DIR = Path("analysis_results")

BAR_ORDER = ["DynamicPGM", "LIPP", "HYBRID_M2", "HYBRID_M3"]
BAR_LABELS = ["DPGM", "LIPP", "M2", "M3"]
COLORS = {
    "DynamicPGM": "#4776b4",
    "LIPP": "#57a773",
    "HYBRID_M2": "#d85c5c",
    "HYBRID_M3": "#6f5fb4",
}
DATASETS = ["fb", "books", "osmc"]
WORKLOADS = ["10% insert", "90% insert"]


def load_summary() -> pd.DataFrame:
    if not SUMMARY.exists():
        raise SystemExit(f"Missing {SUMMARY}; run scripts/analysis_milestone3.py first.")
    frame = pd.read_csv(SUMMARY)
    frame["index_size_gib"] = frame["index_size_bytes"] / (1024**3)
    return frame


def values_for(frame: pd.DataFrame, dataset: str, workload: str, metric: str):
    subset = frame[(frame["dataset"] == dataset) & (frame["workload"] == workload)]
    values = []
    for bucket in BAR_ORDER:
        rows = subset[subset["bucket"] == bucket]
        values.append(0.0 if rows.empty else float(rows[metric].iloc[0]))
    return values


def plot_overview(frame: pd.DataFrame, metric: str, ylabel: str, output: Path) -> None:
    import matplotlib.pyplot as plt

    fig, axes = plt.subplots(2, 3, figsize=(13.2, 6.8), sharey=False)
    fig.suptitle("Milestone 3 Post-Fix Results", fontsize=15, fontweight="bold")

    for row, workload in enumerate(WORKLOADS):
        for col, dataset in enumerate(DATASETS):
            ax = axes[row][col]
            values = values_for(frame, dataset, workload, metric)
            bars = ax.bar(
                BAR_LABELS,
                values,
                color=[COLORS[bucket] for bucket in BAR_ORDER],
                edgecolor="#333333",
                linewidth=0.5,
            )
            ax.set_title(f"{dataset.upper()} / {workload}")
            ax.set_ylabel(ylabel if col == 0 else "")
            ax.grid(axis="y", alpha=0.25)
            ax.set_axisbelow(True)
            top = max(values) if values else 0
            ax.set_ylim(0, top * 1.22 if top > 0 else 1)
            for bar, value in zip(bars, values):
                ax.text(
                    bar.get_x() + bar.get_width() / 2,
                    bar.get_height(),
                    f"{value:.2f}",
                    ha="center",
                    va="bottom",
                    fontsize=8,
                )

    fig.tight_layout(rect=[0, 0, 1, 0.94])
    fig.savefig(output, dpi=300)
    plt.close(fig)
    print(f"Wrote {output}")


def plot_speedup(frame: pd.DataFrame, output: Path) -> None:
    import matplotlib.pyplot as plt

    labels = []
    speedups = []
    for dataset in DATASETS:
        for workload in WORKLOADS:
            subset = frame[(frame["dataset"] == dataset) & (frame["workload"] == workload)]
            m2 = subset[subset["bucket"] == "HYBRID_M2"]["avg_mixed_throughput_mops"].iloc[0]
            m3 = subset[subset["bucket"] == "HYBRID_M3"]["avg_mixed_throughput_mops"].iloc[0]
            labels.append(f"{dataset.upper()}\n{workload}")
            speedups.append(float(m3) / float(m2))

    fig, ax = plt.subplots(figsize=(9.2, 4.2))
    bars = ax.bar(labels, speedups, color="#6f5fb4", edgecolor="#333333", linewidth=0.5)
    ax.axhline(1.0, color="#333333", linewidth=1.0)
    ax.set_title("M3 Throughput Speedup Over M2 After Benchmark Result Consumption")
    ax.set_ylabel("M3 / M2 throughput")
    ax.grid(axis="y", alpha=0.25)
    ax.set_axisbelow(True)
    ax.set_ylim(0, max(speedups) * 1.18)
    for bar, value in zip(bars, speedups):
        ax.text(
            bar.get_x() + bar.get_width() / 2,
            bar.get_height(),
            f"{value:.2f}x",
            ha="center",
            va="bottom",
            fontsize=9,
        )
    fig.tight_layout()
    fig.savefig(output, dpi=300)
    plt.close(fig)
    print(f"Wrote {output}")


def main() -> None:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    frame = load_summary()
    plot_overview(
        frame,
        "avg_mixed_throughput_mops",
        "Throughput (Mops/s)",
        OUT_DIR / "milestone3_postfix_throughput_overview.png",
    )
    plot_overview(
        frame,
        "index_size_gib",
        "Index size (GiB)",
        OUT_DIR / "milestone3_postfix_index_size_overview.png",
    )
    plot_speedup(frame, OUT_DIR / "milestone3_postfix_m3_speedup_vs_m2.png")


if __name__ == "__main__":
    main()
