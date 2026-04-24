#!/usr/bin/env python3

import os

import pandas as pd


DATASETS = {
    "fb": "fb_100M_public_uint64",
}
WORKLOADS = {
    "10% insert": "0.100000i",
    "90% insert": "0.900000i",
}
INDEXES = ["DynamicPGM", "LIPP", "HYBRID"]


def best_row(frame: pd.DataFrame, index_name: str):
    rows = frame[frame["index_name"] == index_name].copy()
    if rows.empty:
        return None
    throughput_cols = [
        "mixed_throughput_mops1",
        "mixed_throughput_mops2",
        "mixed_throughput_mops3",
    ]
    rows["avg_mixed_throughput_mops"] = rows[throughput_cols].mean(axis=1)
    return rows.loc[rows["avg_mixed_throughput_mops"].idxmax()]


def load_results() -> pd.DataFrame:
    records = []
    for dataset_label, dataset in DATASETS.items():
        for workload_label, ratio_token in WORKLOADS.items():
            filename = (
                f"results/{dataset}_ops_2M_0.000000rq_0.500000nl_"
                f"{ratio_token}_0m_mix_results_table.csv"
            )
            if not os.path.exists(filename):
                print(f"Skipping missing result file: {filename}")
                continue

            frame = pd.read_csv(filename)
            throughput_cols = [
                "mixed_throughput_mops1",
                "mixed_throughput_mops2",
                "mixed_throughput_mops3",
            ]
            frame = frame.copy()
            frame["avg_mixed_throughput_mops"] = frame[throughput_cols].mean(axis=1)
            for index_name in INDEXES:
                rows = frame[frame["index_name"] == index_name]
                if rows.empty:
                    continue
                for _, row in rows.iterrows():
                    records.append(
                        {
                            "dataset": dataset_label,
                            "workload": workload_label,
                            "index_name": index_name,
                            "avg_mixed_throughput_mops": row["avg_mixed_throughput_mops"],
                            "index_size_bytes": row["index_size_bytes"],
                            "search_method": row.get("search_method", ""),
                            "value": row.get("value", ""),
                        }
                    )

    return pd.DataFrame.from_records(records)


def load_summary(results: pd.DataFrame) -> pd.DataFrame:
    records = []
    for dataset_label in DATASETS:
        for workload_label in WORKLOADS:
            for index_name in INDEXES:
                rows = results[
                    (results["dataset"] == dataset_label)
                    & (results["workload"] == workload_label)
                    & (results["index_name"] == index_name)
                ]
                if rows.empty:
                    continue
                row = rows.loc[rows["avg_mixed_throughput_mops"].idxmax()]
                records.append(row.to_dict())
    return pd.DataFrame.from_records(records)


def plot_metric_for_workload(
    summary: pd.DataFrame, workload: str, metric: str, ylabel: str, output: str
) -> None:
    import matplotlib.pyplot as plt

    fig, ax = plt.subplots(figsize=(5, 4))
    colors = ["#3178b7", "#59a14f", "#e15759"]
    subset = summary[(summary["workload"] == workload) & (summary["dataset"] == "fb")]
    values = [
        subset[subset["index_name"] == index][metric].iloc[0]
        if not subset[subset["index_name"] == index].empty
        else 0
        for index in INDEXES
    ]
    ax.bar(INDEXES, values, color=colors)
    ax.set_title(f"Facebook, {workload}")
    ax.set_ylabel(ylabel)
    ax.tick_params(axis="x", rotation=20)
    fig.tight_layout()
    fig.savefig(output, dpi=300)
    plt.close(fig)
    print(f"Wrote {output}")


def main() -> None:
    os.makedirs("analysis_results", exist_ok=True)
    results = load_results()
    if results.empty:
        raise SystemExit("No task 2 results found.")

    summary = load_summary(results)
    if summary.empty:
        raise SystemExit("No task 2 results found.")

    results_path = "analysis_results/task2_all_results.csv"
    results.to_csv(results_path, index=False)
    print(f"Wrote {results_path}")

    summary_path = "analysis_results/task2_summary.csv"
    summary.to_csv(summary_path, index=False)
    print(f"Wrote {summary_path}")

    hybrid_path = "analysis_results/task2_hybrid_thresholds.csv"
    results[results["index_name"] == "HYBRID"].to_csv(hybrid_path, index=False)
    print(f"Wrote {hybrid_path}")

    workload_slug = {
        "10% insert": "10_insert",
        "90% insert": "90_insert",
    }
    for workload, slug in workload_slug.items():
        try:
            plot_metric_for_workload(
                summary,
                workload,
                "avg_mixed_throughput_mops",
                "Throughput (Mops/s)",
                f"analysis_results/task2_fb_{slug}_throughput.png",
            )
            plot_metric_for_workload(
                summary,
                workload,
                "index_size_bytes",
                "Index size (bytes)",
                f"analysis_results/task2_fb_{slug}_index_size.png",
            )
        except ModuleNotFoundError as exc:
            print(f"Skipping plot generation because a plotting dependency is missing: {exc}")
            break


if __name__ == "__main__":
    main()
