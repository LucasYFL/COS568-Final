# Milestone 2 Report: Hybrid DynamicPGM + LIPP

## Scope

This report covers the Milestone 2 requirement from the README: compare `DynamicPGM`, `LIPP`, and the naive `HYBRID` implementation on the Facebook dataset under the two mixed workloads:

- `10% insert / 90% lookup`
- `90% insert / 10% lookup`

The reported value for each bar is the average throughput across 3 runs within one session (`-r 3`), following the project instructions.

## Hybrid Design

The Milestone 2 hybrid is a naive synchronous design:

- bulk-load the initial data into `LIPP`
- send new inserts into a small `DynamicPGM` buffer
- on lookup, check `DynamicPGM` first, then `LIPP`
- when the `DynamicPGM` buffer reaches a threshold, flush its keys into `LIPP`

This implementation is intentionally simple and correctness-first. It does not attempt asynchronous migration yet.

## DynamicPGM Hyperparameter Check

I verified the Facebook mixed-workload CSVs directly to make sure the selected `DynamicPGM` configuration is actually the best one, rather than assuming the summary script got lucky.

- For `10% insert`, the best `DynamicPGM` row is `BinarySearch, 64`
- For `90% insert`, the best `DynamicPGM` row is also `BinarySearch, 64`

This matches the current `analysis_results/task2_summary.csv`.

## Best Results on Facebook

### Mixed Workload: 10% Insert / 90% Lookup

| Index | Avg throughput (Mops/s) | Index size (bytes) | Selected config |
| --- | ---: | ---: | --- |
| DynamicPGM | 1.0093 | 1,705,226,028 | `BinarySearch, 64` |
| LIPP | 13.8184 | 12,700,946,864 | default |
| HYBRID | 2.1424 | 12,700,939,900 | `BinarySearch, e64_flush_bps10` |

### Mixed Workload: 90% Insert / 10% Lookup

| Index | Avg throughput (Mops/s) | Index size (bytes) | Selected config |
| --- | ---: | ---: | --- |
| DynamicPGM | 3.2990 | 1,705,154,448 | `BinarySearch, 64` |
| LIPP | 1.8251 | 12,656,662,928 | default |
| HYBRID | 2.4739 | 12,604,035,736 | `BinarySearch, e64_flush_bps100` |

## Plots

The task 2 analysis script writes the Facebook-only summary to:

- [task2_summary.csv](/scratch/gpfs/MENGDIW/yl5928/COS568/final/COS568-LI-SP26/analysis_results/task2_summary.csv)

and the current plot files to:

- [task2_fb_10_insert_throughput.png](/scratch/gpfs/MENGDIW/yl5928/COS568/final/COS568-LI-SP26/analysis_results/task2_fb_10_insert_throughput.png)
- [task2_fb_10_insert_index_size.png](/scratch/gpfs/MENGDIW/yl5928/COS568/final/COS568-LI-SP26/analysis_results/task2_fb_10_insert_index_size.png)
- [task2_fb_90_insert_throughput.png](/scratch/gpfs/MENGDIW/yl5928/COS568/final/COS568-LI-SP26/analysis_results/task2_fb_90_insert_throughput.png)
- [task2_fb_90_insert_index_size.png](/scratch/gpfs/MENGDIW/yl5928/COS568/final/COS568-LI-SP26/analysis_results/task2_fb_90_insert_index_size.png)

### 10% Insert Throughput

![10% insert throughput](analysis_results/task2_fb_10_insert_throughput.png)

### 10% Insert Index Size

![10% insert index size](analysis_results/task2_fb_10_insert_index_size.png)

### 90% Insert Throughput

![90% insert throughput](analysis_results/task2_fb_90_insert_throughput.png)

### 90% Insert Index Size

![90% insert index size](analysis_results/task2_fb_90_insert_index_size.png)

## Discussion

For the lookup-heavy workload, `LIPP` is clearly the strongest baseline. Its precise-position lookup design performs much better than both `DynamicPGM` and the naive hybrid, which still pays for checking two structures and periodically flushing keys from `DynamicPGM` into `LIPP`.

For the insert-heavy workload, `DynamicPGM` becomes the best of the three. That is consistent with its stronger amortized insertion behavior. The naive hybrid improves over `LIPP`, but it still does not beat `DynamicPGM`, because the synchronous flush cost remains visible in the mixed-throughput number.

The hybrid is therefore functional but not yet competitive with the best baseline for each workload. That is acceptable for Milestone 2, since this stage only requires a correct naive implementation and comparison against the baselines.

## Reproducibility

Benchmark command used for Facebook only:

```bash
conda activate cos568
./scripts/build_benchmark.sh

for INDEX in DynamicPGM LIPP HYBRID; do
  build/benchmark ./data/fb_100M_public_uint64 \
    ./data/fb_100M_public_uint64_ops_2M_0.000000rq_0.500000nl_0.100000i_0m_mix \
    --through --csv --only "$INDEX" -r 3

  build/benchmark ./data/fb_100M_public_uint64 \
    ./data/fb_100M_public_uint64_ops_2M_0.000000rq_0.500000nl_0.900000i_0m_mix \
    --through --csv --only "$INDEX" -r 3
done

python3 scripts/analysis_task2.py
```
