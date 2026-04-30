# Milestone 3 Report: Advanced Hybrid DynamicPGM + LIPP

This milestone adds a strategy sweep on top of the Milestone 2 synchronous flush baseline. The raw CSVs now keep the implementations separate: Milestone 2 rows use `HYBRID`, while Milestone 3 rows use `HYBRID_M3`. Each reported value is the average of three repeat runs (`-r 3`) from the direct local benchmark run requested for this milestone.

## Implemented Strategies

- `m2_sync_flush`: Milestone 2-compatible synchronous migration from DynamicPGM into LIPP.
- `m3_attempt1_deferred_no_flush`: keep inserted keys in DynamicPGM and avoid migration during the measured workload.
- `m3_attempt2_write_through_lippauth`: insert into both structures, then treat LIPP as authoritative for lookups. A LIPP miss proves absence because every inserted key is also in LIPP.
- `m3_attempt3_double_buffer`: freeze a full DynamicPGM buffer, reset a fresh active buffer for new inserts, and incrementally drain the frozen buffer into LIPP.
- `_bloom8` variants: add a real Bloom filter over the active and draining DynamicPGM buffers. After a LIPP miss, a Bloom-negative result skips the DynamicPGM lookup. The filter uses 8 bits per expected buffered key, and its memory is included in reported index size.
- `m3_attempt5_immediate_lipp_flush`: a lookup-heavy immediate-migration policy. Inserted keys go straight into LIPP, the DPGM buffer is intentionally empty for this mode, and no keys are discarded.
- `_globalbloom{2,4,8}` variants: add a global Bloom filter over all live keys. A Bloom-negative lookup returns `NOT_FOUND` before touching LIPP or DPGM. The best setting in this sweep was usually 4 bits/key; 8 bits/key added too much hash work.

## Best Results From the Milestone 3 Sweep

| Dataset | Workload | DynamicPGM | LIPP | HYBRID M2 | HYBRID_M3 | Best HYBRID_M3 config |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| FB | 10% insert / 90% lookup | 1.0132 | 10.7239 | 1.1415 | 3.4258 | `m3_attempt5_immediate_lipp_flush_e64_bps500_quota64_lippfirst_lippauth_globalbloom4` |
| FB | 90% insert / 10% lookup | 3.2460 | 1.7257 | 3.2481 | 4.3614 | `m3_attempt1_deferred_no_flush_e64_bps500_quota64_lippfirst_bloom8` |
| Books | 10% insert / 90% lookup | 1.0376 | 17.3664 | 1.1989 | 3.5940 | `m3_attempt5_immediate_lipp_flush_e64_bps500_quota64_lippfirst_lippauth` |
| Books | 90% insert / 10% lookup | 3.2182 | 2.0041 | 3.3980 | 4.2065 | `m3_attempt3_double_buffer_e64_bps500_quota16_lippfirst_bloom8` |
| OSMC | 10% insert / 90% lookup | 1.1323 | 11.4868 | 1.1485 | 2.7502 | `m3_attempt5_immediate_lipp_flush_e64_bps500_quota64_lippfirst_lippauth_globalbloom4` |
| OSMC | 90% insert / 10% lookup | 3.1307 | 1.2149 | 2.9922 | 3.4203 | `m3_attempt1_deferred_no_flush_e64_bps500_quota64_lippfirst` |

## Comparison With Milestone 2

For the Facebook-only Milestone 2 report, the best hybrid values were:

| Workload | M2 report best HYBRID | M3 best HYBRID_M3 | Change |
| --- | ---: | ---: | ---: |
| 10% insert / 90% lookup | 2.0569 | 3.4258 | +66.6% |
| 90% insert / 10% lookup | 4.0163 | 4.3614 | +8.6% |

Within the same Milestone 3 benchmark session, `HYBRID_M3` beats the M2-compatible synchronous flush baseline on every dataset and workload. On the insert-heavy workload, `HYBRID_M3` also beats both vanilla baselines on all three datasets. On the lookup-heavy workload, plain LIPP remains the best overall because the workload strongly rewards LIPP's direct lookup path; `HYBRID_M3` still improves substantially over DynamicPGM and over the M2 hybrid.

## Bloom Filter Result

The actual Bloom filter improved the DPGM-buffer lookup path by screening out negative lookups after a LIPP miss. On Facebook, that first Bloom round improved lookup-heavy throughput from `3.1855` Mops/s to `3.3242` Mops/s, and insert-heavy throughput from `3.8637` Mops/s to `4.3614` Mops/s.

The additional lookup-heavy retry added a global Bloom filter and an immediate-LIPP migration path. This further improved lookup-heavy throughput on Facebook and OSMC:

| Dataset | Previous lookup-heavy best | New lookup-heavy best | Change | Best extra attempt |
| --- | ---: | ---: | ---: | --- |
| FB | 3.3242 | 3.4258 | +3.1% | immediate LIPP flush + global Bloom 4 |
| Books | 3.5798 | 3.5940 | +0.4% | immediate LIPP flush |
| OSMC | 2.5687 | 2.7502 | +7.1% | immediate LIPP flush + global Bloom 4 |

The 4-bit global Bloom filter was the useful setting: it skips many negative LIPP probes without as much hash overhead as the 8-bit variant. For example, the Facebook lookup-heavy best hybrid size is now `12,768,055,728` bytes, about `67.1 MB` above plain LIPP in the same workload.

## Plots

The analysis script generated the 12 required plots under `analysis_results/`:

- `milestone3_fb_10_insert_throughput.png`, `milestone3_fb_10_insert_index_size.png`
- `milestone3_fb_90_insert_throughput.png`, `milestone3_fb_90_insert_index_size.png`
- `milestone3_books_10_insert_throughput.png`, `milestone3_books_10_insert_index_size.png`
- `milestone3_books_90_insert_throughput.png`, `milestone3_books_90_insert_index_size.png`
- `milestone3_osmc_10_insert_throughput.png`, `milestone3_osmc_10_insert_index_size.png`
- `milestone3_osmc_90_insert_throughput.png`, `milestone3_osmc_90_insert_index_size.png`
