#!/usr/bin/env bash

set -euo pipefail

BENCHMARK=build/benchmark
REPEATS=${REPEATS:-3}

if [ ! -f "$BENCHMARK" ]; then
    echo "benchmark binary does not exist; run scripts/build_benchmark.sh first"
    exit 1
fi

mkdir -p ./results

function execute_task2_uint64_100M() {
    local dataset=$1
    local index=$2

    echo "Executing task 2 mixed workloads for ${dataset} and index ${index}"
    "$BENCHMARK" "./data/${dataset}" "./data/${dataset}_ops_2M_0.000000rq_0.500000nl_0.100000i_0m_mix" --through --csv --only "$index" -r "$REPEATS"
    "$BENCHMARK" "./data/${dataset}" "./data/${dataset}_ops_2M_0.000000rq_0.500000nl_0.900000i_0m_mix" --through --csv --only "$index" -r "$REPEATS"
}

for DATA in fb_100M_public_uint64
do
    for INDEX in DynamicPGM LIPP HYBRID
    do
        execute_task2_uint64_100M "$DATA" "$INDEX"
    done
done

for FILE in \
    ./results/fb_100M_public_uint64_ops_2M_0.000000rq_0.500000nl_0.100000i_0m_mix_results_table.csv \
    ./results/fb_100M_public_uint64_ops_2M_0.000000rq_0.500000nl_0.900000i_0m_mix_results_table.csv
do
    if head -n 1 "$FILE" | grep -q "index_name"; then
        sed -i '1d' "$FILE"
    fi
    sed -i '1s/^/index_name,build_time_ns1,build_time_ns2,build_time_ns3,index_size_bytes,mixed_throughput_mops1,mixed_throughput_mops2,mixed_throughput_mops3,search_method,value\n/' "$FILE"
    echo "Header set for $FILE"
done

echo "Task 2 benchmarking complete. Run scripts/analysis_task2.py to plot results."
