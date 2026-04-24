#include "benchmarks/benchmark_hybrid_pgm_lipp.h"

#include "benchmark.h"
#include "common.h"
#include "competitors/hybrid_pgm_lipp.h"

template <typename Searcher, size_t pgm_error>
static void run_hybrid_threshold_sweep(tli::Benchmark<uint64_t>& benchmark) {
  benchmark.template Run<HybridPGMLIPP<uint64_t, Searcher, pgm_error>>({100});
  benchmark.template Run<HybridPGMLIPP<uint64_t, Searcher, pgm_error>>({500});
  benchmark.template Run<HybridPGMLIPP<uint64_t, Searcher, pgm_error>>({1000});
}

template <typename Searcher>
void benchmark_64_hybrid_pgm_lipp(tli::Benchmark<uint64_t>& benchmark,
                                  bool pareto, const std::vector<int>& params) {
  if (!params.empty()) {
    benchmark.template Run<HybridPGMLIPP<uint64_t, Searcher, 64>>(params);
    return;
  }

  run_hybrid_threshold_sweep<Searcher, 64>(benchmark);
  if (pareto) {
    run_hybrid_threshold_sweep<Searcher, 128>(benchmark);
    run_hybrid_threshold_sweep<Searcher, 256>(benchmark);
  }
}

template <int record>
void benchmark_64_hybrid_pgm_lipp(tli::Benchmark<uint64_t>& benchmark,
                                  const std::string& filename) {
  if (filename.find("fb_100M") != std::string::npos) {
    run_hybrid_threshold_sweep<BranchingBinarySearch<record>, 64>(benchmark);
    return;
  }

  if (filename.find("books_100M") != std::string::npos) {
    run_hybrid_threshold_sweep<LinearSearch<record>, 64>(benchmark);
    return;
  }

  if (filename.find("osmc_100M") != std::string::npos) {
    run_hybrid_threshold_sweep<BranchingBinarySearch<record>, 64>(benchmark);
    return;
  }

  run_hybrid_threshold_sweep<BranchingBinarySearch<record>, 64>(benchmark);
}

INSTANTIATE_TEMPLATES_MULTITHREAD(benchmark_64_hybrid_pgm_lipp, uint64_t);
