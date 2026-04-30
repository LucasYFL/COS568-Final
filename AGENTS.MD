# Codex Notes For The Hybrid Index Work

This repo now keeps the Milestone 2 and Milestone 3 hybrid implementations separate.

## File Ownership

- Milestone 2 naive hybrid is `HYBRID`.
- Milestone 2 source files:
  - `competitors/hybrid_pgm_lipp.h`
  - `benchmarks/benchmark_hybrid_pgm_lipp.h`
  - `benchmarks/benchmark_hybrid_pgm_lipp.cc`
- Milestone 3 advanced hybrid is `HYBRID_M3`.
- Milestone 3 source files:
  - `competitors/hybrid_pgm_lipp_m3.h`
  - `benchmarks/benchmark_hybrid_pgm_lipp_m3.h`
  - `benchmarks/benchmark_hybrid_pgm_lipp_m3.cc`
- `benchmark.cc` dispatches both names. Use `--only HYBRID` for Milestone 2 and `--only HYBRID_M3` for Milestone 3.
- Raw result CSVs use `index_name=HYBRID` for Milestone 2 rows and `index_name=HYBRID_M3` for Milestone 3 rows.

## Milestone 2: HYBRID

Milestone 2 implements the naive synchronous-flush strategy:

1. Bulk-load the initial data into LIPP.
2. Insert new keys into a DynamicPGM delta buffer.
3. Probe DynamicPGM first for lookups, then LIPP on a miss.
4. When the DynamicPGM buffer reaches the threshold, synchronously iterate the whole buffer and insert its keys into LIPP.

The benchmark sweeps thresholds `100`, `500`, and `1000` basis points, corresponding to 1%, 5%, and 10% of the current total key count.

The Facebook Milestone 2 report found:

| Workload | Best HYBRID throughput | Best HYBRID setting |
| --- | ---: | --- |
| 10% insert / 90% lookup | 2.0569 Mops/s | 1% flush threshold |
| 90% insert / 10% lookup | 4.0163 Mops/s | 5% flush threshold |

## Milestone 3: HYBRID_M3

Milestone 3 contains the advanced strategies tried after Milestone 2:

- Attempt 1, `m3_attempt1_deferred_no_flush`: keep inserted keys in DynamicPGM for the whole run and avoid migration cost.
- Attempt 2, `m3_attempt2_write_through`: insert into LIPP immediately. With `lippauth`, LIPP is authoritative, so a LIPP miss proves absence.
- Attempt 3, `m3_attempt3_double_buffer`: freeze a full DynamicPGM buffer, reset a new active buffer, and incrementally drain the frozen buffer into LIPP.
- Attempt 4, `_bloom8`: add a real Bloom filter over active and draining DynamicPGM buffers to skip negative DynamicPGM probes.
- Attempt 5, `m3_attempt5_immediate_lipp_flush`: lookup-heavy immediate migration. Inserted keys go directly to LIPP and the DynamicPGM buffer is intentionally empty.
- Attempt 6, `_globalbloom{2,4,8}`: add a global Bloom filter over all live keys to skip many negative LIPP probes.

Milestone 3 parameter format is:

```text
[strategy, flush_bps, drain_quota, lipp_first, delta_bloom_bits, global_bloom_bits]
```

For example, `4,500,64,1,0,4` means immediate LIPP migration with a 4-bit/key global Bloom filter.

## Run Results

All reported Milestone 3 points are averages of three repeat runs from direct local benchmarks using `conda activate cos568`.

Final best results after the lookup-heavy retry:

| Dataset | Workload | DPGM | LIPP | HYBRID M2 | HYBRID_M3 | Best HYBRID_M3 config |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| FB | 10% insert / 90% lookup | 1.0132 | 10.7239 | 1.1415 | 3.4258 | `m3_attempt5_immediate_lipp_flush_e64_bps500_quota64_lippfirst_lippauth_globalbloom4` |
| FB | 90% insert / 10% lookup | 3.2460 | 1.7257 | 3.2481 | 4.3614 | `m3_attempt1_deferred_no_flush_e64_bps500_quota64_lippfirst_bloom8` |
| Books | 10% insert / 90% lookup | 1.0376 | 17.3664 | 1.1989 | 3.5940 | `m3_attempt5_immediate_lipp_flush_e64_bps500_quota64_lippfirst_lippauth` |
| Books | 90% insert / 10% lookup | 3.2182 | 2.0041 | 3.3980 | 4.2065 | `m3_attempt3_double_buffer_e64_bps500_quota16_lippfirst_bloom8` |
| OSMC | 10% insert / 90% lookup | 1.1323 | 11.4868 | 1.1485 | 2.7502 | `m3_attempt5_immediate_lipp_flush_e64_bps500_quota64_lippfirst_lippauth_globalbloom4` |
| OSMC | 90% insert / 10% lookup | 3.1307 | 1.2149 | 2.9922 | 3.4203 | `m3_attempt1_deferred_no_flush_e64_bps500_quota64_lippfirst` |

Intermediate Milestone 3 runs:

| Run | What changed | Key outcome |
| --- | --- | --- |
| Initial M3 sweep | Deferred no-flush, write-through, and double-buffer strategies | Beat the M2-compatible synchronous flush baseline on every dataset/workload, but lookup-heavy still trailed LIPP heavily. |
| DPGM-buffer Bloom retry | Added `_bloom8` over active/draining DynamicPGM buffers | Facebook lookup-heavy improved from 3.1855 to 3.3242 Mops/s; Facebook insert-heavy improved from 3.8637 to 4.3614 Mops/s. |
| Lookup-heavy retry | Added immediate LIPP migration and global Bloom 2/4/8 bits/key | New lookup-heavy bests: FB 3.4258, Books 3.5940, OSMC 2.7502 Mops/s. The 4-bit global Bloom filter was best on FB and OSMC; Books preferred immediate LIPP migration without global Bloom. |

## Scripts

- `scripts/run_task2_benchmarks.sh` runs the Milestone 2 Facebook comparison with `HYBRID`.
- `scripts/run_milestone3_benchmarks.sh` runs DynamicPGM, LIPP, `HYBRID`, and `HYBRID_M3` on the three datasets and two mixed workloads.
- `scripts/analysis_task2.py` analyzes the Milestone 2 report data.
- `scripts/analysis_milestone3.py` analyzes separated `HYBRID` and `HYBRID_M3` rows, writes `analysis_results/milestone3_summary.csv`, and regenerates the 12 Milestone 3 plots.
