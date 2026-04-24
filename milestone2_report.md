# Milestone 2 Report: Hybrid DynamicPGM + LIPP

This report compares `DynamicPGM`, `LIPP`, and the naive `HYBRID` implementation on the Facebook dataset under the two mixed workloads:

- `10% insert / 90% lookup`
- `90% insert / 10% lookup`

The reported value for each bar is the average throughput across 3 runs within one session (`-r 3`).

Inside the `HYBRID` implementation, the `DynamicPGM` buffer uses `BranchingBinarySearch` with error bound `64`.
## Best Results on Facebook

### Mixed Workload: 10% Insert / 90% Lookup

| Index | Avg throughput (Mops/s) | Index size (bytes) | Selected config |
| --- | ---: | ---: | --- |
| DynamicPGM | 0.9013 | 1,705,226,028 | `BinarySearch, 64` |
| LIPP | 11.9811 | 12,700,946,864 | default |
| HYBRID | 2.0569 | 12,687,700,704 | `BinarySearch, e64_flush_bps100` (1%, best) |
| HYBRID | 2.0242 | 12,687,700,704 | `BinarySearch, e64_flush_bps500` (5%) |
| HYBRID | 1.9634 | 12,687,700,704 | `BinarySearch, e64_flush_bps1000` (10%) |

### Mixed Workload: 90% Insert / 10% Lookup

| Index | Avg throughput (Mops/s) | Index size (bytes) | Selected config |
| --- | ---: | ---: | --- |
| DynamicPGM | 3.0571 | 1,702,518,268 | `BinarySearch, 128` |
| LIPP | 2.0118 | 12,656,662,928 | default |
| HYBRID | 2.4436 | 12,604,035,736 | `BinarySearch, e64_flush_bps100` (1%) |
| HYBRID | 4.0163 | 12,538,258,780 | `BinarySearch, e64_flush_bps500` (5%, best) |
| HYBRID | 4.0154 | 12,538,258,780 | `BinarySearch, e64_flush_bps1000` (10%) |

## Plots


### 10% Insert Throughput

![10% insert throughput](analysis_results/task2_fb_10_insert_throughput.png)

### 10% Insert Index Size

![10% insert index size](analysis_results/task2_fb_10_insert_index_size.png)

### 90% Insert Throughput

![90% insert throughput](analysis_results/task2_fb_90_insert_throughput.png)

### 90% Insert Index Size

![90% insert index size](analysis_results/task2_fb_90_insert_index_size.png)

## Discussion

For the lookup-heavy workload, `LIPP` is clearly the strongest baseline. Its precise-position lookup design performs much better than both `DynamicPGM` and the naive hybrid. Among the three hybrid settings, the best threshold is `1%`, but it still trails `LIPP` by a large margin. This suggests that for Facebook's lookup-dominant mixed workload, the extra work of maintaining two structures and synchronously migrating keys dominates any benefit from routing fresh inserts through `DynamicPGM`.

For the insert-heavy workload, the best hybrid threshold is `5%`, with average throughput `4.0163` Mops/s, which is higher than both `DynamicPGM` (`3.0571`) and `LIPP` (`2.0118`). The `10%` threshold is nearly identical, while `1%` is clearly too aggressive. That pattern is intuitive: in an insertion-heavy setting, flushing too often hurts throughput, while giving the `DynamicPGM` buffer a bit more room preserves its insertion advantage before paying the migration cost.

The index-size results show a very different tradeoff. `DynamicPGM` is much more compact than the other approaches, at about `1.7 GB`, while `LIPP` is around `12.6-12.7 GB` on Facebook for these workloads. The hybrid stays much closer to `LIPP` than to `DynamicPGM`, because most of the data still lives in the `LIPP` base index and only a relatively small recent buffer is held in `DynamicPGM`. In the lookup-heavy workload, all three hybrid thresholds have essentially the same size, which means the buffer remains small compared with the full index. In the insert-heavy workload, the `5%` and `10%` thresholds give a slightly smaller total size than plain `LIPP`, since more keys remain temporarily in the cheaper `DynamicPGM` buffer before being migrated.

So the naive hybrid is still not the best choice for the lookup-heavy workload, but on this Facebook insert-heavy workload it does outperform the baselines. 
