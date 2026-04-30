#!/usr/bin/env python3

import os
from pathlib import Path

import pandas as pd

os.environ.setdefault("MPLCONFIGDIR", "/tmp/matplotlib-cos568")


DATASETS = {
    "fb": "fb_100M_public_uint64",
    "books": "books_100M_public_uint64",
    "osmc": "osmc_100M_public_uint64",
}

WORKLOADS = {
    "10% insert": ("0.100000", "10_insert"),
    "90% insert": ("0.900000", "90_insert"),
}

THROUGHPUT_COLS = [
    "mixed_throughput_mops1",
    "mixed_throughput_mops2",
    "mixed_throughput_mops3",
]

BAR_ORDER = ["DynamicPGM", "LIPP", "HYBRID_M2", "HYBRID_M3"]
BAR_LABELS = ["DPGM", "LIPP", "M2 naive", "M3 best"]


def result_path(dataset: str, ratio: str) -> Path:
    return Path(
        f"results/{dataset}_ops_2M_0.000000rq_0.500000nl_"
        f"{ratio}i_0m_mix_results_table.csv"
    )


def normalize_frame(frame: pd.DataFrame) -> pd.DataFrame:
    frame = frame.copy()
    frame = frame[frame["index_name"] != "index_name"]
    for col in THROUGHPUT_COLS + ["index_size_bytes"]:
        frame[col] = pd.to_numeric(frame[col], errors="coerce")
    frame = frame.dropna(subset=THROUGHPUT_COLS + ["index_size_bytes"])
    frame["avg_mixed_throughput_mops"] = frame[THROUGHPUT_COLS].mean(axis=1)
    frame["value"] = frame["value"].fillna("")
    frame["search_method"] = frame["search_method"].fillna("")
    return frame


def hybrid_bucket(value: str) -> str:
    if value.startswith("e64_flush_bps") or "m2_sync_flush" in value:
        return "HYBRID_M2"
    return "HYBRID_M3"


def bucket_for_row(index_name: str, value: str) -> str:
    if index_name == "HYBRID":
        return hybrid_bucket(value)
    if index_name == "HYBRID_M3":
        return "HYBRID_M3"
    return index_name


def load_results() -> pd.DataFrame:
    records = []
    for dataset_label, dataset in DATASETS.items():
        for workload_label, (ratio, _) in WORKLOADS.items():
            path = result_path(dataset, ratio)
            if not path.exists():
                print(f"Skipping missing result file: {path}")
                continue

            frame = normalize_frame(pd.read_csv(path))
            for _, row in frame.iterrows():
                index_name = row["index_name"]
                bucket = bucket_for_row(index_name, row["value"])
                records.append(
                    {
                        "dataset": dataset_label,
                        "workload": workload_label,
                        "index_name": index_name,
                        "bucket": bucket,
                        "avg_mixed_throughput_mops": row["avg_mixed_throughput_mops"],
                        "index_size_bytes": row["index_size_bytes"],
                        "search_method": row["search_method"],
                        "value": row["value"],
                    }
                )
    return pd.DataFrame.from_records(records)


def best_by_bucket(results: pd.DataFrame) -> pd.DataFrame:
    records = []
    for dataset_label in DATASETS:
        for workload_label in WORKLOADS:
            subset = results[
                (results["dataset"] == dataset_label)
                & (results["workload"] == workload_label)
            ]
            for bucket in BAR_ORDER:
                rows = subset[subset["bucket"] == bucket]
                if rows.empty:
                    continue
                best = rows.loc[rows["avg_mixed_throughput_mops"].idxmax()]
                records.append(best.to_dict())
    return pd.DataFrame.from_records(records)


def plot_metric(summary: pd.DataFrame, dataset: str, workload: str, metric: str, ylabel: str, output: Path) -> None:
    import matplotlib.pyplot as plt

    subset = summary[(summary["dataset"] == dataset) & (summary["workload"] == workload)]
    values = []
    for bucket in BAR_ORDER:
        rows = subset[subset["bucket"] == bucket]
        values.append(0 if rows.empty else rows[metric].iloc[0])

    fig, ax = plt.subplots(figsize=(5.5, 3.8))
    ax.bar(BAR_LABELS, values, color=["#2f6fbb", "#4f9d69", "#d45d5d", "#6f6f6f"])
    ax.set_title(f"{dataset.upper()}, {workload}")
    ax.set_ylabel(ylabel)
    ax.tick_params(axis="x", rotation=18)
    fig.tight_layout()
    fig.savefig(output, dpi=300)
    plt.close(fig)
    print(f"Wrote {output}")


def main() -> None:
    os.makedirs("analysis_results", exist_ok=True)
    results = load_results()
    if results.empty:
        raise SystemExit("No milestone 3 mixed-workload results found.")

    all_results_path = Path("analysis_results/milestone3_all_results.csv")
    results.to_csv(all_results_path, index=False)
    print(f"Wrote {all_results_path}")

    summary = best_by_bucket(results)
    summary_path = Path("analysis_results/milestone3_summary.csv")
    summary.to_csv(summary_path, index=False)
    print(f"Wrote {summary_path}")

    hybrid_attempts_path = Path("analysis_results/milestone3_hybrid_attempts.csv")
    results[results["index_name"].isin(["HYBRID", "HYBRID_M3"])].to_csv(
        hybrid_attempts_path, index=False
    )
    print(f"Wrote {hybrid_attempts_path}")

    try:
        for dataset_label in DATASETS:
            for workload_label, (_, slug) in WORKLOADS.items():
                plot_metric(
                    summary,
                    dataset_label,
                    workload_label,
                    "avg_mixed_throughput_mops",
                    "Throughput (Mops/s)",
                    Path(f"analysis_results/milestone3_{dataset_label}_{slug}_throughput.png"),
                )
                plot_metric(
                    summary,
                    dataset_label,
                    workload_label,
                    "index_size_bytes",
                    "Index size (bytes)",
                    Path(f"analysis_results/milestone3_{dataset_label}_{slug}_index_size.png"),
                )
    except ModuleNotFoundError as exc:
        print(f"Skipping plot generation because a plotting dependency is missing: {exc}")


if __name__ == "__main__":
    main()
