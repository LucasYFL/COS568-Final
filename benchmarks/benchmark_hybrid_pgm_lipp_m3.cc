#include "benchmarks/benchmark_hybrid_pgm_lipp_m3.h"

#include "benchmark.h"
#include "common.h"
#include "competitors/hybrid_pgm_lipp_m3.h"

namespace {

template <typename Searcher, size_t pgm_error>
void run_m3_lookup_heavy_attempts(tli::Benchmark<uint64_t>& benchmark) {
  // Attempt 1: keep fresh inserts in DPGM and probe LIPP first.
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({1, 500, 64, 1});
  // Attempt 4: real Bloom filter over DPGM buffers to skip negative DPGM probes.
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({1, 500, 64, 1, 8});
  // Attempt 2: write-through into LIPP so lookup-heavy traces stay close to LIPP.
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({2, 500, 64, 1});
  // Attempt 3: incremental double-buffer flushing with lookup-first bias.
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({3, 100, 256, 1});
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({3, 500, 128, 1});
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({3, 500, 128, 1, 8});
  // Attempt 5: immediate LIPP migration for lookup-heavy traces. The DPGM
  // buffer is intentionally empty here; all inserted keys are preserved in LIPP.
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({4, 500, 64, 1});
  // Attempt 6: Attempt 5 plus a global Bloom filter over all live keys to skip
  // many negative LIPP probes in the 50% negative-lookup workload.
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({4, 500, 64, 1, 0, 2});
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({4, 500, 64, 1, 0, 4});
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({4, 500, 64, 1, 0, 8});
}

template <typename Searcher, size_t pgm_error>
void run_m3_insert_heavy_attempts(tli::Benchmark<uint64_t>& benchmark) {
  // Attempt 1: no flush is a strong insertion-heavy control.
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({1, 500, 64, 0});
  // Attempt 4: same no-flush idea, with LIPP-first lookup plus a Bloom filter
  // to avoid DPGM work on negative lookup misses.
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({1, 500, 64, 1, 8});
  // Attempt 3: double-buffered migration, swept across threshold and drain rate.
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({3, 500, 16, 0});
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({3, 1000, 16, 0});
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({3, 2000, 8, 0});
  benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, pgm_error>>({3, 500, 16, 1, 8});
}

template <typename Searcher, size_t pgm_error>
void run_hybrid_milestone3_sweep(tli::Benchmark<uint64_t>& benchmark,
                                 const std::string& filename) {
  const bool lookup_heavy = filename.find("0.100000i") != std::string::npos;
  const bool insert_heavy = filename.find("0.900000i") != std::string::npos;

  if (lookup_heavy) {
    run_m3_lookup_heavy_attempts<Searcher, pgm_error>(benchmark);
  } else if (insert_heavy) {
    run_m3_insert_heavy_attempts<Searcher, pgm_error>(benchmark);
  } else {
    run_m3_lookup_heavy_attempts<Searcher, pgm_error>(benchmark);
    run_m3_insert_heavy_attempts<Searcher, pgm_error>(benchmark);
  }
}

template <typename Searcher, size_t pgm_error>
void run_hybrid_pareto_sweep(tli::Benchmark<uint64_t>& benchmark) {
  run_m3_lookup_heavy_attempts<Searcher, pgm_error>(benchmark);
  run_m3_insert_heavy_attempts<Searcher, pgm_error>(benchmark);
}

}  // namespace

template <typename Searcher>
void benchmark_64_hybrid_pgm_lipp_m3(tli::Benchmark<uint64_t>& benchmark,
                                     bool pareto, const std::vector<int>& params) {
  if (!params.empty()) {
    benchmark.template Run<HybridPGMLIPPM3<uint64_t, Searcher, 64>>(params);
    return;
  }

  run_hybrid_pareto_sweep<Searcher, 64>(benchmark);
  if (pareto) {
    run_hybrid_pareto_sweep<Searcher, 128>(benchmark);
    run_hybrid_pareto_sweep<Searcher, 256>(benchmark);
  }
}

template <int record>
void benchmark_64_hybrid_pgm_lipp_m3(tli::Benchmark<uint64_t>& benchmark,
                                     const std::string& filename) {
  if (filename.find("fb_100M") != std::string::npos) {
    run_hybrid_milestone3_sweep<BranchingBinarySearch<record>, 64>(benchmark, filename);
    return;
  }

  if (filename.find("books_100M") != std::string::npos) {
    run_hybrid_milestone3_sweep<LinearSearch<record>, 64>(benchmark, filename);
    return;
  }

  if (filename.find("osmc_100M") != std::string::npos) {
    run_hybrid_milestone3_sweep<BranchingBinarySearch<record>, 64>(benchmark, filename);
    return;
  }

  run_hybrid_milestone3_sweep<BranchingBinarySearch<record>, 64>(benchmark, filename);
}

INSTANTIATE_TEMPLATES_MULTITHREAD(benchmark_64_hybrid_pgm_lipp_m3, uint64_t);
