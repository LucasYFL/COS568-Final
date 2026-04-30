#!/usr/bin/env bash

set -euo pipefail

CONDA_SH=${CONDA_SH:-/home/yl5928/miniforge3/etc/profile.d/conda.sh}
if [ -f "$CONDA_SH" ]; then
    # The assignment environment expects this activation command.
    source "$CONDA_SH"
fi
conda activate cos568

BENCHMARK=${BENCHMARK:-build/benchmark}
REPEATS=${REPEATS:-3}

DATASETS=(
    fb_100M_public_uint64
    books_100M_public_uint64
    osmc_100M_public_uint64
)

INDEXES=(
    DynamicPGM
    LIPP
    HYBRID
    HYBRID_M3
)

WORKLOAD_RATIOS=(
    0.100000
    0.900000
)

if [ ! -f "$BENCHMARK" ]; then
    echo "benchmark binary does not exist; run scripts/build_benchmark.sh first"
    exit 1
fi

mkdir -p ./results

function result_file() {
    local dataset=$1
    local ratio=$2
    echo "./results/${dataset}_ops_2M_0.000000rq_0.500000nl_${ratio}i_0m_mix_results_table.csv"
}

if [ "${RESET_RESULTS:-0}" = "1" ]; then
    for dataset in "${DATASETS[@]}"; do
        for ratio in "${WORKLOAD_RATIOS[@]}"; do
            rm -f "$(result_file "$dataset" "$ratio")"
        done
    done
fi

function execute_milestone3_uint64_100m() {
    local dataset=$1
    local ratio=$2
    local index=$3

    echo "Executing milestone 3: dataset=${dataset}, insert_ratio=${ratio}, index=${index}"
    "$BENCHMARK" "./data/${dataset}" \
        "./data/${dataset}_ops_2M_0.000000rq_0.500000nl_${ratio}i_0m_mix" \
        --through --csv --only "$index" -r "$REPEATS"
}

for dataset in "${DATASETS[@]}"; do
    for ratio in "${WORKLOAD_RATIOS[@]}"; do
        for index in "${INDEXES[@]}"; do
            execute_milestone3_uint64_100m "$dataset" "$ratio" "$index"
        done
    done
done

HEADER="index_name,build_time_ns1,build_time_ns2,build_time_ns3,index_size_bytes,mixed_throughput_mops1,mixed_throughput_mops2,mixed_throughput_mops3,search_method,value"

for dataset in "${DATASETS[@]}"; do
    for ratio in "${WORKLOAD_RATIOS[@]}"; do
        file="$(result_file "$dataset" "$ratio")"
        if [ -f "$file" ]; then
            tmp="${file}.tmp"
            awk 'NR == 1 && /^index_name,/ { next } { print }' "$file" > "$tmp"
            printf "%s\n" "$HEADER" > "$file"
            cat "$tmp" >> "$file"
            rm -f "$tmp"
            echo "Header set for $file"
        fi
    done
done

echo "Milestone 3 benchmarking complete. Run scripts/analysis_milestone3.py to summarize and plot."
