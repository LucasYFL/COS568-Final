#include "benchmarks/benchmark_hybrid_pgm_lipp_m3.h"

#include "benchmark.h"
#include "benchmarks/common.h"
#include "competitors/hybrid_pgm_lipp_m3.h"

static std::vector<int> tail_params(const std::vector<int>& params,
                                    size_t first) {
  if (params.size() <= first) {
    return {};
  }
  return std::vector<int>(params.begin() + first, params.end());
}

template <typename Searcher, size_t pgm_error>
static void run_m3_attempts_for_error(tli::Benchmark<uint64_t>& benchmark) {
  benchmark.template Run<
      HybridPGMLIPPM3Attempt1Lazy<uint64_t, Searcher, pgm_error>>({5000});
  benchmark.template Run<
      HybridPGMLIPPM3Attempt2CheckedBloom<uint64_t, Searcher, pgm_error>>(
      {5000, 25, 2});
  benchmark.template Run<
      HybridPGMLIPPM3Attempt4LippFirstBloom<uint64_t, Searcher, pgm_error>>(
      {5000, 22, 2});
  benchmark.template Run<
      HybridPGMLIPPM3Attempt6DualBloomBaseGate<uint64_t, Searcher, pgm_error>>(
      {5000, 22, 2, 30, 1});
  benchmark.template Run<
      HybridPGMLIPPM3Attempt7FastBloom<uint64_t, Searcher, pgm_error>>(
      {5000, 25, 2});
  benchmark.template Run<
      HybridPGMLIPPM3Attempt8FastLippFirstBloom<uint64_t, Searcher, pgm_error>>(
      {5000, 22, 2});
}

template <typename Searcher, size_t pgm_error>
static void run_m3_attempt_param_for_error(tli::Benchmark<uint64_t>& benchmark,
                                           int attempt,
                                           const std::vector<int>& params) {
  if (attempt == 1) {
    benchmark.template Run<
        HybridPGMLIPPM3Attempt1Lazy<uint64_t, Searcher, pgm_error>>(params);
  } else if (attempt == 2) {
    benchmark.template Run<
        HybridPGMLIPPM3Attempt2CheckedBloom<uint64_t, Searcher, pgm_error>>(
        params);
  } else if (attempt == 4) {
    benchmark.template Run<
        HybridPGMLIPPM3Attempt4LippFirstBloom<uint64_t, Searcher, pgm_error>>(
        params);
  } else if (attempt == 6) {
    benchmark.template Run<HybridPGMLIPPM3Attempt6DualBloomBaseGate<
        uint64_t, Searcher, pgm_error>>(params);
  } else if (attempt == 7) {
    benchmark.template Run<
        HybridPGMLIPPM3Attempt7FastBloom<uint64_t, Searcher, pgm_error>>(
        params);
  } else if (attempt == 8) {
    benchmark.template Run<HybridPGMLIPPM3Attempt8FastLippFirstBloom<
        uint64_t, Searcher, pgm_error>>(params);
  }
}

template <typename Searcher>
static void run_m3_attempt_param(tli::Benchmark<uint64_t>& benchmark,
                                 const std::vector<int>& params) {
  if (params.empty()) {
    return;
  }

  const int attempt = params[0];
  const int error = params.size() > 1 ? params[1] : 512;
  const std::vector<int> attempt_params = tail_params(params, 2);

  if (error == 1024) {
    run_m3_attempt_param_for_error<Searcher, 1024>(benchmark, attempt,
                                                   attempt_params);
  } else {
    run_m3_attempt_param_for_error<Searcher, 512>(benchmark, attempt,
                                                  attempt_params);
  }
}

template <typename Searcher>
void benchmark_64_hybrid_pgm_lipp_m3(tli::Benchmark<uint64_t>& benchmark,
                                     bool pareto,
                                     const std::vector<int>& params) {
  if (!params.empty()) {
    run_m3_attempt_param<Searcher>(benchmark, params);
    return;
  }

  run_m3_attempts_for_error<Searcher, 512>(benchmark);
  run_m3_attempts_for_error<Searcher, 1024>(benchmark);

  if (pareto) {
    run_m3_attempts_for_error<Searcher, 512>(benchmark);
  }
}

template <int record>
void benchmark_64_hybrid_pgm_lipp_m3(tli::Benchmark<uint64_t>& benchmark,
                                     const std::string& filename) {
  if (filename.find("books_100M") != std::string::npos) {
    run_m3_attempts_for_error<LinearSearch<record>, 512>(benchmark);
    run_m3_attempts_for_error<LinearSearch<record>, 1024>(benchmark);
    return;
  }

  if (filename.find("fb_100M") != std::string::npos) {
    run_m3_attempts_for_error<BranchingBinarySearch<record>, 512>(benchmark);
    run_m3_attempts_for_error<BranchingBinarySearch<record>, 1024>(benchmark);
    return;
  }

  if (filename.find("osmc_100M") != std::string::npos) {
    run_m3_attempts_for_error<BranchingBinarySearch<record>, 512>(benchmark);
    run_m3_attempts_for_error<BranchingBinarySearch<record>, 1024>(benchmark);
    return;
  }

  run_m3_attempts_for_error<BranchingBinarySearch<record>, 512>(benchmark);
  run_m3_attempts_for_error<BranchingBinarySearch<record>, 1024>(benchmark);
}

INSTANTIATE_TEMPLATES_MULTITHREAD(benchmark_64_hybrid_pgm_lipp_m3, uint64_t);
