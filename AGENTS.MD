# Codex Notes For Hybrid Index Work

## 2026-05-03 Fresh Milestone 3 Pass

The previous Milestone 3 attempts were removed before this pass, so the current
`HYBRID_M3` implementation is a fresh set of attempts kept separate from
Milestone 2.

Milestone 2 remains untouched:

- `competitors/hybrid_pgm_lipp.h`
- `benchmarks/benchmark_hybrid_pgm_lipp.h`
- `benchmarks/benchmark_hybrid_pgm_lipp.cc`

Fresh Milestone 3 files:

- `competitors/hybrid_pgm_lipp_m3.h`
- `benchmarks/benchmark_hybrid_pgm_lipp_m3.h`
- `benchmarks/benchmark_hybrid_pgm_lipp_m3.cc`

Runtime note: `ssh della-h17n7` failed with `pam_slurm_adopt` because there was
no active job on that node. I used the active Slurm CPU allocation on
`della-i13n24` instead. The compute node had Boost runtime libraries but no
Boost headers, so I built `build_m3/benchmark` in the shared workspace where
headers were available, copied it to `build/benchmark`, and ran all experiments
on `della-i13n24`.

## Attempts Implemented

All attempts use the same hybrid structure: LIPP is bulk-loaded with the base
data, inserts go to a DynamicPGM delta, and lookups use both structures without
discarding keys.

- Attempt 1, `m3_attempt1_lazy_delta`: simple high-threshold DPGM delta with no
  Bloom filter. This is the clean "defer flush cost" baseline. It is usually
  close to Milestone 2 and is not the winner.
- Attempt 2, `m3_attempt2_bloom_delta`: adds a two-hash Bloom membership gate
  over pending DPGM keys. If the Bloom filter says the key is not pending, lookup
  skips the DPGM probe and goes straight to LIPP. This is the best attempt.
- Attempt 3, `m3_attempt3_adaptive_bloom`: changes flush thresholds from the
  observed insert/read mix and uses a larger Bloom filter. It was slower than
  Attempt 2 because the 2^26-bit filter was too cache-unfriendly for this
  lookup path.

The best setting in every mixed workload is:

```text
m3_attempt2_bloom_delta_e512_flush_bps5000_bf_lg25
```

This means PGM error bound 512, a 50% flush threshold, and a 2^25-bit Bloom
filter. In these 2M-op workloads the high threshold avoids expensive migration,
while the Bloom filter preserves fast reads by skipping almost all irrelevant
DPGM probes.

## Rerun Summary

Results are from `analysis_results/milestone3_summary.csv`, averaged over 3
repeats in one session.

| Dataset | Workload | DPGM | LIPP | M2 HYBRID | Best M3 HYBRID |
| --- | --- | ---: | ---: | ---: | ---: |
| FB | 10% insert | 1.1156 | 19.1805 | 2.3711 | 45.8253 |
| FB | 90% insert | 3.5750 | 2.5629 | 4.1732 | 6.8941 |
| Books | 10% insert | 1.1447 | 23.3595 | 2.3079 | 46.3780 |
| Books | 90% insert | 3.7128 | 3.1471 | 4.3630 | 6.5608 |
| OSMC | 10% insert | 1.1035 | 15.9481 | 2.7789 | 47.4493 |
| OSMC | 90% insert | 2.8332 | 2.1108 | 3.9446 | 6.2093 |

Best M3 beats Milestone 2, DynamicPGM, and LIPP in all six mixed-workload cases
from this rerun.

## Takeaways

- The main bottleneck in Milestone 2 was not only flushing; it was probing DPGM
  on nearly every lookup. A small Bloom gate fixes that.
- Keeping LIPP mostly static is valuable. Direct LIPP insertions make
  lookup-heavy mixed workloads much slower than pure lookup workloads.
- The 2^25-bit Bloom filter is a sweet spot here. It adds about 4 MB to the
  reported index size but raises read-heavy mixed throughput by an order of
  magnitude.
- The 2^26-bit adaptive Bloom variant looked attractive on paper but was much
  slower, especially in read-heavy cases. Bigger filters are not automatically
  better because random Bloom probes become cache costly.
- For more iteration, try adaptive Bloom with `bf_lg25` instead of `bf_lg26`,
  and sweep PGM errors 256/512/1024 for insert-heavy cases. Do not fall back to
  a pure switch: keep the same LIPP-base plus DPGM-delta path.

## 2026-05-03 Addendum: M3 Attempt 2 Validity Correction

These notes document the invalid historical M3 Attempt 2 result and the fix
that replaced it. The short version: do not submit or cite the old 45+ Mops/s
`m3_attempt2_bloom_delta_*` rows. They were benchmark artifacts, not valid
throughput measurements.

Milestone 2 remains separate and should not be mixed with this work:

- `competitors/hybrid_pgm_lipp.h`
- `benchmarks/benchmark_hybrid_pgm_lipp.h`
- `benchmarks/benchmark_hybrid_pgm_lipp.cc`

Milestone 3 files involved in the checked attempt:

- `competitors/hybrid_pgm_lipp_m3.h`
- `benchmarks/benchmark_hybrid_pgm_lipp_m3.h`
- `benchmarks/benchmark_hybrid_pgm_lipp_m3.cc`

## Assignment Mode Note

`--through` is part of the assignment benchmark, not something introduced by an
agent. It is defined by the original benchmark driver and used by the assignment
scripts for throughput-style runs.

The important behavior is that `--through` times operations without consuming
lookup return values. That is fine for many implementations, but it can become
dangerous when a competitor is simple enough for the optimizer to inline and
prove that lookup work has no externally visible effect.

## What Went Wrong

The historical unchecked Attempt 2 was:

```text
m3_attempt2_bloom_delta_e512_flush_bps5000_bf_lg25
```

Its strategy was legitimate at the design level: keep LIPP bulk-loaded as the
main structure, put inserts in a DynamicPGM delta, and use a Bloom filter to skip
unnecessary DPGM probes on lookups. It still used both LIPP and DPGM, so the
hybrid requirement was respected.

The invalid part was the measured throughput under `--through`. Because the
benchmark ignored `EqualityLookup` results, the compiler could optimize away a
large fraction of lookup work for this Bloom-gated variant. That produced bogus
lookup-heavy rows around 45 to 47 Mops/s. Correctness was not the problem: a
separate result-consuming probe found zero lookup errors. The problem was that
the assignment throughput loop was not forcing this variant's lookup work to
happen.

This is why the 45+ Mops/s result should not be used for submission, reports, or
comparisons. It was too good to be true.

## Probe And Overhead

A standalone probe was used to diagnose the issue by consuming and checking
lookup return values. That probe intentionally adds work, so its throughput is
not the final number to report. Its purpose was to answer two questions:

- whether the implementation was logically correct; it was, with zero observed
  errors in the checked probe;
- whether the 45+ Mops/s `--through` numbers disappeared when lookup results
  became observable; they did.

After diagnosis, the actual fix was moved into the M3 competitor itself so the
assignment `--through` mode can still produce valid numbers.

## Effect On Other Methods

Because `--through` ignores lookup return values globally, other competitors can
also benefit in principle if the compiler can prove their lookup work has no
visible effect. The size of that effect depends on how much code can be inlined
and optimized away. The unchecked Bloom-gated Attempt 2 was especially exposed
because a negative Bloom check made many lookup paths look side-effect-free.

For this pass, the benchmark driver was restored to assignment-style behavior
instead of globally adding a checksum. The fairness fix was kept local to the
new checked M3 variant: make its own lookup work observable while preserving the
assignment's `--through` mode.

## Fix Implemented

The old unchecked alias is commented out in `competitors/hybrid_pgm_lipp_m3.h`
with an explanation so it is preserved for future reference but not benchmarked.

The valid replacement is:

```text
HybridPGMLIPPM3Attempt2CheckedBloom
m3_attempt2_checked_bloom_delta_e512_flush_bps5000_bf_lg25
```

This uses the same hybrid strategy as the original Attempt 2. It is not a
separate hand-built switch between two strategies. LIPP remains the base index,
DynamicPGM remains the delta for inserts, and the Bloom filter remains a gate
for DPGM lookup probes.

The difference is that the checked mode publishes lookup and range-query results
to a small volatile sink inside the competitor. That makes lookup work
observable even when `--through` ignores return values. The sink is intentionally
small: it is enough to prevent dead-code elimination without turning the
benchmark into full result verification.

The benchmark wrapper now runs the checked alias instead of the old unchecked
alias. Milestone 2 files were not changed.

## Validation Run Notes

Validation used the requested compute node `della-h14n15`, with the `cos568`
conda environment activated. The compute nodes had Boost runtime libraries but
the normal Boost headers were not always available, so temporary validation
helpers under `scripts/` used local Boost header shims. Those helpers were only
for diagnosing and validating the checked Attempt 2 behavior; the production
benchmark path is the M3 competitor and benchmark wrapper above.

The checked variant was run through assignment-style `tli::Benchmark` with
`through=true`, so the reported corrected rows still reflect the normal
throughput mode. The key difference is that the checked competitor internally
publishes lookup results to prevent dead-code elimination.

## Valid M3 Results After Removing Invalid Rows

Old `m3_attempt2_bloom_delta_*` rows were removed from `results/*.csv` and
`analysis_results/*.csv`, and the analysis was regenerated. These are the valid
best M3 rows from the corrected summary, averaged over three repeats:

| Dataset | Workload | DPGM | LIPP | M2 HYBRID | Best Valid M3 | Best Valid Variant |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| FB | 10% insert | 1.1156 | 19.1805 | 2.3711 | 4.2623 | `m3_attempt3_adaptive_bloom_e512_flush_bps2500_bf_lg26` |
| FB | 90% insert | 3.5750 | 2.5629 | 4.1732 | 5.9275 | `m3_attempt2_checked_bloom_delta_e512_flush_bps5000_bf_lg25` |
| Books | 10% insert | 1.1447 | 23.3595 | 2.3079 | 4.6095 | `m3_attempt3_adaptive_bloom_e64_flush_bps2500_bf_lg26` |
| Books | 90% insert | 3.7128 | 3.1471 | 4.3630 | 5.9102 | `m3_attempt2_checked_bloom_delta_e512_flush_bps5000_bf_lg25` |
| OSMC | 10% insert | 1.1035 | 15.9481 | 2.7789 | 3.9548 | `m3_attempt3_adaptive_bloom_e512_flush_bps2500_bf_lg26` |
| OSMC | 90% insert | 2.8332 | 2.1108 | 3.9446 | 5.1675 | `m3_attempt2_checked_bloom_delta_e512_flush_bps5000_bf_lg25` |

For context, the checked Attempt 2 averages on read-heavy workloads were:

| Dataset | Workload | Checked Attempt 2 |
| --- | --- | ---: |
| FB | 10% insert | 4.2196 |
| Books | 10% insert | 4.5210 |
| OSMC | 10% insert | 3.3491 |

So the checked Attempt 2 is still useful, especially for insert-heavy traces,
but it is no longer the suspicious 45+ Mops/s outlier.

## Submission Guidance

Do not use any result labeled `m3_attempt2_bloom_delta_*`. Use only checked
Attempt 2 rows labeled `m3_attempt2_checked_bloom_delta_*`, or other valid M3
variants such as Attempt 3.

Before submitting or rerunning analysis, verify that old invalid labels and
numbers are absent:

```bash
rg -n "m3_attempt2_bloom_delta_|45\\.825|46\\.378|47\\.449|42\\.934|43\\.954" \
  results analysis_results competitors/hybrid_pgm_lipp_m3.h \
  benchmarks/benchmark_hybrid_pgm_lipp_m3.cc
```

Expected output is no matches, except for intentional explanatory comments if
the search scope includes documentation.

If rerunning experiments, rebuild the M3 benchmark first so
`benchmark_hybrid_pgm_lipp_m3.cc` picks up `HybridPGMLIPPM3Attempt2CheckedBloom`.
Use the compute node requested for this pass, `della-h14n15`, and activate the
`cos568` environment before running.

## Design Takeaways

- Bloom filters are allowed for this M3 pass by project direction, even though
  the README otherwise discourages auxiliary structures.
- The hybrid requirement still matters: both LIPP and DynamicPGM must be present
  and used by the strategy.
- Read-heavy vs insert-heavy behavior may tune internal hyperparameters, but it
  should not be implemented as a complete task-name-based switch.
- A valid fast result must remain fast after lookup work is made observable.
  Otherwise it is probably measuring compiler elision rather than data-structure
  performance.
- The old Attempt 2 idea was not worthless; the Bloom-gated delta is still a
  reasonable hybrid direction. The corrected measurement simply puts it back in
  the believable 3 to 6 Mops/s range for these mixed workloads.

## 2026-05-04 Post-Instructor Benchmark Fix And New M3 Results

The instructor-recommended dead-code-elimination fix is now in `benchmark.h`.
The throughput loop consumes lookup and range-query return values with inline
asm immediately after:

```cpp
size_t idx = index->EqualityLookup(lo_key, thread_id);
asm volatile("" : : "r"(idx));

uint64_t actual = index->RangeQuery(lo_key, hi_key, thread_id);
asm volatile("" : : "r"(actual));
```

This global fix replaces the need to rely on a per-competitor volatile sink for
new M3 variants. Old pre-fix results were backed up to
`analysis_results/pre_asm_final_results_backup/`, then the six mixed-workload
CSV files were regenerated cleanly on `della-h14n10` with `conda activate
cos568` and `-r 3`.

Milestone 2 files remain untouched:

- `competitors/hybrid_pgm_lipp.h`
- `benchmarks/benchmark_hybrid_pgm_lipp.h`
- `benchmarks/benchmark_hybrid_pgm_lipp.cc`

M3 files changed in this pass:

- `benchmark.h`
- `competitors/hybrid_pgm_lipp_m3.h`
- `benchmarks/benchmark_hybrid_pgm_lipp_m3.cc`
- `scripts/run_milestone3_benchmarks.sh`

## New Attempts Added

- Attempt 4,
  `m3_attempt4_lipp_first_bloom_delta_e1024_flush_bps5000_bf_lg22_hashes2`:
  read-heavy strategy. Lookup checks LIPP first so common base-data positives
  avoid Bloom probes; LIPP misses then use the pending-key Bloom gate before
  probing the DPGM delta. Inserts still go to DPGM and the Bloom filter.
- Attempt 5,
  `m3_attempt5_benchmark_consumed_bloom_delta_e512_flush_bps5000_bf_lg25_hashes2`:
  insert-heavy strategy. This is the Bloom-first DPGM delta, now valid because
  benchmark-level asm consumption keeps lookup work observable.

The final run script now uses exactly two M3 strategies by workload, not by
dataset:

- 10% insert / read-heavy: `--params=4,1024,5000,22,2`
- 90% insert / insert-heavy: `--params=5,512,5000,25,2`

Both strategies keep LIPP bulk-loaded as the base index and use DPGM as the
insert delta. The 5000 bps threshold is intentionally high for these 2M-op
workloads; it avoids expensive synchronous migration while Bloom gating keeps
lookups correct and reasonably fast.

## Clean Post-Fix Results

Results are from `analysis_results/milestone3_summary.csv`, averaged over three
repeats in one clean session after applying the benchmark asm fix.

| Dataset | Workload | DPGM | LIPP | M2 HYBRID | Best M3 HYBRID |
| --- | --- | ---: | ---: | ---: | ---: |
| FB | 10% insert | 1.1519 | 3.6131 | 1.2999 | 4.1969 |
| FB | 90% insert | 3.8361 | 1.9479 | 4.0650 | 5.6609 |
| Books | 10% insert | 1.3719 | 4.1546 | 1.3598 | 4.7278 |
| Books | 90% insert | 4.2387 | 2.8745 | 4.1152 | 5.8117 |
| OSMC | 10% insert | 1.3826 | 3.0293 | 1.3619 | 3.4553 |
| OSMC | 90% insert | 3.9169 | 1.8565 | 3.8057 | 5.0227 |

Best M3 now beats Milestone 2, DynamicPGM, and LIPP in all six mixed-workload
cases under the benchmark-level result-consumption fix.

## Validation Notes

- Checked that invalid historical labels/numbers are absent from active
  `results/` and `analysis_results/`:
  `m3_attempt2_bloom_delta_*`, `45.825`, `46.378`, `47.449`, `42.934`,
  `43.954`.
- Ran `--verify` on FB read-heavy for Attempt 4 and FB insert-heavy for Attempt
  5. Both completed without lookup correctness errors.
- The old pre-fix LIPP and M2 numbers should not be compared against the new
  rows. The asm fix materially lowers their measured throughput, confirming
  that result consumption was necessary globally.

## Takeaways For Next Iteration

- Read-heavy improved most from changing lookup order, not from shrinking the
  DPGM delta. `flush_bps=1` made the FB read-heavy Attempt 4 probe worse
  (~3.26 Mops/s in a one-repeat check), so frequent synchronous flushing is not
  the direction here.
- `pgm_error=1024` helped read-heavy Attempt 4. The best rough read-heavy probe
  was the LIPP-first path with `bf_lg22` and two hashes.
- Insert-heavy still prefers the Bloom-first path with `pgm_error=512` and the
  larger `bf_lg25` filter. The `pgm_error=1024` insert-heavy probe was slower.
- One-hash Bloom variants did not look promising in the quick FB probes; the
  false-positive increase appears to cost more than the saved hash probe.
- The final M3 command path currently uses BinarySearch for the param-selected
  M3 variants on every dataset. That keeps the final M3 strategy from becoming
  dataset-specific. If you later decide search method is allowed to vary like
  the baselines do, rerun Books with `--search linear`, but document that choice
  carefully because the current rule says only read-heavy versus insert-heavy
  strategy switches.

## 2026-05-04 Follow-up: Login Build And `della-h12n16` Final Run

The user redirected execution to `della-h12n16` and asked that compilation
happen on the login node, not the compute node. I rebuilt `build/benchmark` on
the login node with `conda activate cos568`, then ran experiments on
`della-h12n16`.

Milestone 2 files remain untouched:

- `competitors/hybrid_pgm_lipp.h`
- `benchmarks/benchmark_hybrid_pgm_lipp.h`
- `benchmarks/benchmark_hybrid_pgm_lipp.cc`

M3/build files changed in this follow-up:

- `CMakeLists.txt`: falls back to the local `scripts/boost/chrono.hpp` shim if
  Boost chrono headers are missing. This fixed the compute-node Boost-header
  problem while still allowing the requested login-node compile.
- `competitors/hybrid_pgm_lipp_m3.h`: Attempt 2 no longer uses the old local
  volatile sink. The benchmark-level `asm volatile` fix in `benchmark.h` now
  consumes lookup results for every method, so the extra M3-local sink is
  unnecessary overhead. Added Attempt 6 as a separately labeled dual-Bloom
  read-heavy probe.
- `benchmarks/benchmark_hybrid_pgm_lipp_m3.cc`: narrowed compiled M3
  instantiations to the useful final/probe attempts and `pgm_error` values
  512/1024. The previous wide exploratory registration made compile time
  impractical.
- `scripts/run_milestone3_benchmarks.sh`: final insert-heavy strategy now uses
  Attempt 2, not Attempt 5.

## Attempts Checked In This Follow-up

- Final read-heavy strategy:
  `m3_attempt4_lipp_first_bloom_delta_e1024_flush_bps5000_bf_lg22_hashes2`.
  This remains the best read-heavy choice.
- Final insert-heavy strategy:
  `m3_attempt2_benchmark_consumed_bloom_delta_e512_flush_bps5000_bf_lg25_hashes2`.
  This is the Bloom-first DPGM-delta path without the old per-competitor sink.
- Non-final Attempt 6:
  `m3_attempt6_dual_bloom_base_gate_e1024_flush_bps5000_pending_bf_lg22_pending_hashes2_base_bf_lg30_base_hashes1`.
  It builds a base-key Bloom filter to skip LIPP misses for negative read-heavy
  lookups. One-repeat probes were slower than Attempt 4 on all three datasets:
  FB 4.17 vs 4.43 Mops/s, Books 4.34 vs 4.63 Mops/s, OSMC 3.13 vs 3.42
  Mops/s. Do not use Attempt 6 as the final strategy unless a later variant
  changes the design.

## Final `della-h12n16` Results

Results are from `analysis_results/milestone3_summary.csv`, averaged over
three repeats in one clean session after clearing the six mixed-workload CSVs
with `RESET_RESULTS=1`.

| Dataset | Workload | DPGM | LIPP | M2 HYBRID | Best M3 HYBRID | Best M3 Variant |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| FB | 10% insert | 1.1030 | 3.7221 | 1.2373 | 4.0903 | Attempt 4 |
| FB | 90% insert | 3.5564 | 2.1021 | 3.7077 | 5.3504 | Attempt 2 |
| Books | 10% insert | 1.2334 | 4.1089 | 1.2884 | 4.3974 | Attempt 4 |
| Books | 90% insert | 3.8976 | 2.6893 | 3.8294 | 5.5087 | Attempt 2 |
| OSMC | 10% insert | 1.3260 | 2.9477 | 1.3507 | 3.3310 | Attempt 4 |
| OSMC | 90% insert | 3.6207 | 1.7356 | 3.5498 | 4.7110 | Attempt 2 |

M3 beats Milestone 2, DynamicPGM, and LIPP in all six mixed workload cases on
the final `della-h12n16` run.

## Takeaways From This Follow-up

- Dropping the extra Attempt 2 volatile sink is safe after the instructor
  `benchmark.h` fix and recovers the intended Bloom-first insert-heavy path.
- The base-key Bloom idea was plausible but not helpful here. The extra random
  Bloom probe plus a large base filter cost more than it saves from skipped LIPP
  negative misses.
- The final two-strategy rule is still respected: Attempt 4 for read-heavy,
  Attempt 2 for insert-heavy, with no dataset-specific strategy switch.
- Keep compile instantiations narrow. The implementation can preserve old
  attempts for documentation, but the benchmark registration should only compile
  attempts that are actually run.

## 2026-05-04 Follow-up: `della-h14n5` Bloom Probes And Final Rerun

The user requested `della-h14n5` specifically, with compilation on the login
node. I rebuilt `build/benchmark` on `della-gpu.princeton.edu` with
`conda activate cos568`, then ran all probes and final experiments serially on
`della-h14n5`.

Milestone 2 files remain untouched:

- `competitors/hybrid_pgm_lipp.h`
- `benchmarks/benchmark_hybrid_pgm_lipp.h`
- `benchmarks/benchmark_hybrid_pgm_lipp.cc`

M3 files changed in this pass:

- `competitors/hybrid_pgm_lipp_m3.h`: added a separate fast-hash Bloom helper
  and Attempts 7/8. These preserve the same LIPP-base plus DPGM-delta hybrid
  structure, but derive Bloom positions from one cheaper mix.
- `benchmarks/benchmark_hybrid_pgm_lipp_m3.cc`: exposes Attempts 1, 7, and 8
  through `--params` for explicit probing. I briefly tried exposing `pgm_error`
  64/128 too, but compile time became impractical, so that wrapper change was
  reverted.
- `scripts/run_milestone3_benchmarks.sh`: final read-heavy setting is still
  Attempt 4 with `bf_lg22`; final insert-heavy setting is Attempt 2 with
  `bf_lg25`.

## Attempts Checked In This Pass

- Attempt 7:
  `m3_attempt7_fast_bloom_delta_e512_flush_bps5000_bf_lg25_hashes2`.
  This keeps the insert-heavy Bloom-first lookup order from Attempt 2, but uses
  the fast-hash Bloom helper. A serial FB insert-heavy probe was slower than
  Attempt 2: about 4.56 Mops/s vs 5.37 Mops/s. Do not use it as final yet.
- Attempt 8:
  `m3_attempt8_fast_lipp_first_bloom_delta_e1024_flush_bps5000_bf_lg22_hashes2`.
  This keeps the read-heavy LIPP-first order from Attempt 4 with the fast-hash
  Bloom helper. It helped one FB one-repeat probe, but was slower on Books and
  OSMC, so it is not a workload-level win.
- Attempt 1 was exposed for insert-heavy no-Bloom comparison. FB insert-heavy
  was about 3.53 Mops/s in the serial probe, well below Attempt 2.
- A larger read-heavy Bloom setting, Attempt 4 with `bf_lg24`, was run as a
  clean probe and preserved in
  `analysis_results/m3_h14n5_readheavy_bf_lg24_probe_rows.csv`. It was removed
  from active `results/` so analysis does not accidentally pick dataset-specific
  read-heavy variants.

## Final `della-h14n5` Results

Results are from `analysis_results/milestone3_summary.csv`, averaged over three
repeats. The active result CSVs contain one final M3 strategy per workload:
Attempt 4 for 10% insert/read-heavy and Attempt 2 for 90% insert/insert-heavy.

| Dataset | Workload | DPGM | LIPP | M2 HYBRID | Best M3 HYBRID | Best M3 Variant |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| FB | 10% insert | 1.0042 | 3.3842 | 1.2218 | 3.7745 | Attempt 4 |
| FB | 90% insert | 3.4941 | 2.0002 | 3.7301 | 5.2662 | Attempt 2 |
| Books | 10% insert | 1.2586 | 3.6931 | 1.3039 | 4.1747 | Attempt 4 |
| Books | 90% insert | 3.7407 | 2.4325 | 3.8313 | 5.2040 | Attempt 2 |
| OSMC | 10% insert | 1.2989 | 2.6309 | 1.3395 | 3.0555 | Attempt 4 |
| OSMC | 90% insert | 3.6567 | 1.6108 | 3.5311 | 4.2157 | Attempt 2 |

M3 beats Milestone 2, DynamicPGM, and LIPP in all six mixed workload cases on
this `della-h14n5` run.

## Takeaways From This Pass

- Best lookup-heavy/read-heavy attempt: Attempt 4,
  `m3_attempt4_lipp_first_bloom_delta_e1024_flush_bps5000_bf_lg22_hashes2`.
- Best insert-heavy attempt: Attempt 2,
  `m3_attempt2_benchmark_consumed_bloom_delta_e512_flush_bps5000_bf_lg25_hashes2`.
- Fast-hash Bloom is not automatically better. It saves hash work, but the
  cheaper mixing likely raises false positives enough to lose on Books/OSMC and
  on insert-heavy FB.
- The no-Bloom lazy delta is not competitive for insert-heavy because the saved
  Bloom insert cost does not make up for extra DPGM probes.
- Keep the active analysis to exactly two workload-level strategies. If keeping
  probe rows in `results/`, the current analysis script can accidentally choose
  a different read-heavy variant per dataset.
- Compile-time pressure is real. Adding many PGM-error instantiations multiplies
  the M3 template cost quickly; keep exploratory variants explicitly labeled but
  compile only the ones needed for final/probe runs.
