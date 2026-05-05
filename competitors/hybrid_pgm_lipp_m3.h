#ifndef TLI_HYBRID_PGM_LIPP_M3_H
#define TLI_HYBRID_PGM_LIPP_M3_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

#include "../util.h"
#include "./lipp/src/core/lipp.h"
#include "base.h"
#include "pgm_index.hpp"
#include "pgm_index_dynamic.hpp"

namespace hybrid_m3 {

enum class AttemptMode {
  kLazyFlush,
  kBloomGate,
  kBloomGateChecked,
  kAdaptiveBloomGate,
  kLippFirstBloomGate,
  kBenchmarkConsumedBloomGate,
  kDualBloomBaseGate,
};

inline size_t positive_param(const std::vector<int>& params, size_t idx,
                             size_t fallback) {
  if (idx < params.size() && params[idx] > 0) {
    return static_cast<size_t>(params[idx]);
  }
  return fallback;
}

inline uint64_t mix64(uint64_t x) {
  x += 0x9e3779b97f4a7c15ULL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}

inline void consume_result(size_t value) {
  static volatile size_t result_sink = 0;
  result_sink += value;
}

inline uint64_t fast_mix64(uint64_t x) {
  x ^= x >> 32;
  x *= 0xd6e8feb86659fd93ULL;
  x ^= x >> 32;
  return x;
}

// Attempt 2/3 helper: this is only a membership hint for the DPGM delta.
// The source of truth remains DPGM + LIPP; false positives are checked in DPGM,
// and false negatives are avoided by inserting every pending key into the filter.
template <class KeyType>
class PendingBloomFilter {
 public:
  void reset(size_t log2_bits, size_t hash_count = 2) {
    log2_bits_ = std::max<size_t>(12, std::min<size_t>(log2_bits, 31));
    hash_count_ = std::max<size_t>(1, std::min<size_t>(hash_count, 4));
    const size_t bit_count = size_t{1} << log2_bits_;
    bit_mask_ = bit_count - 1;
    bits_.assign((bit_count + 63) >> 6, 0);
  }

  void add(const KeyType& key) {
    const uint64_t h1 = mix64(static_cast<uint64_t>(key));
    const uint64_t h2 = mix64(h1) | 1ULL;
    uint64_t h = h1;
    for (size_t i = 0; i < hash_count_; ++i) {
      set_bit(h & bit_mask_);
      h += h2;
    }
  }

  bool possibly_contains(const KeyType& key) const {
    if (bits_.empty()) {
      return true;
    }
    const uint64_t h1 = mix64(static_cast<uint64_t>(key));
    const uint64_t h2 = mix64(h1) | 1ULL;
    uint64_t h = h1;
    for (size_t i = 0; i < hash_count_; ++i) {
      if (!test_bit(h & bit_mask_)) {
        return false;
      }
      h += h2;
    }
    return true;
  }

  size_t size_in_bytes() const { return bits_.size() * sizeof(uint64_t); }

  size_t log2_bits() const { return log2_bits_; }

  size_t hash_count() const { return hash_count_; }

 private:
  void set_bit(size_t pos) {
    bits_[pos >> 6] |= uint64_t{1} << (pos & 63);
  }

  bool test_bit(size_t pos) const {
    return (bits_[pos >> 6] & (uint64_t{1} << (pos & 63))) != 0;
  }

  std::vector<uint64_t> bits_;
  size_t bit_mask_ = 0;
  size_t log2_bits_ = 0;
  size_t hash_count_ = 2;
};

// Attempt 7/8 helper: same Bloom-gate semantics as PendingBloomFilter, but it
// derives all bit positions from one cheaper mix. This is intentionally kept as
// a separate attempt so the original Bloom measurements remain comparable.
template <class KeyType>
class FastPendingBloomFilter {
 public:
  void reset(size_t log2_bits, size_t hash_count = 2) {
    log2_bits_ = std::max<size_t>(12, std::min<size_t>(log2_bits, 31));
    hash_count_ = std::max<size_t>(1, std::min<size_t>(hash_count, 4));
    const size_t bit_count = size_t{1} << log2_bits_;
    bit_mask_ = bit_count - 1;
    bits_.assign((bit_count + 63) >> 6, 0);
  }

  void add(const KeyType& key) {
    const uint64_t h1 = fast_mix64(static_cast<uint64_t>(key));
    const uint64_t h2 = (((h1 >> 29) | (h1 << 35)) ^
                         0x9e3779b97f4a7c15ULL) |
                        1ULL;
    uint64_t h = h1;
    for (size_t i = 0; i < hash_count_; ++i) {
      set_bit(h & bit_mask_);
      h += h2;
    }
  }

  bool possibly_contains(const KeyType& key) const {
    if (bits_.empty()) {
      return true;
    }
    const uint64_t h1 = fast_mix64(static_cast<uint64_t>(key));
    const uint64_t h2 = (((h1 >> 29) | (h1 << 35)) ^
                         0x9e3779b97f4a7c15ULL) |
                        1ULL;
    uint64_t h = h1;
    for (size_t i = 0; i < hash_count_; ++i) {
      if (!test_bit(h & bit_mask_)) {
        return false;
      }
      h += h2;
    }
    return true;
  }

  size_t size_in_bytes() const { return bits_.size() * sizeof(uint64_t); }

  size_t log2_bits() const { return log2_bits_; }

  size_t hash_count() const { return hash_count_; }

 private:
  void set_bit(size_t pos) {
    bits_[pos >> 6] |= uint64_t{1} << (pos & 63);
  }

  bool test_bit(size_t pos) const {
    return (bits_[pos >> 6] & (uint64_t{1} << (pos & 63))) != 0;
  }

  std::vector<uint64_t> bits_;
  size_t bit_mask_ = 0;
  size_t log2_bits_ = 0;
  size_t hash_count_ = 2;
};

}  // namespace hybrid_m3

template <class KeyType, class SearchClass, size_t pgm_error,
          hybrid_m3::AttemptMode mode, bool fast_bloom = false>
class HybridPGMLIPPM3Core : public Competitor<KeyType, SearchClass> {
 public:
  explicit HybridPGMLIPPM3Core(const std::vector<int>& params) {
    if constexpr (mode == hybrid_m3::AttemptMode::kAdaptiveBloomGate) {
      read_heavy_flush_bps_ = hybrid_m3::positive_param(params, 0, 5000);
      balanced_flush_bps_ = hybrid_m3::positive_param(params, 1, 10000);
      insert_heavy_flush_bps_ = hybrid_m3::positive_param(params, 2, 30000);
      bloom_log_bits_ = hybrid_m3::positive_param(params, 3, 25);
      bloom_hashes_ = hybrid_m3::positive_param(params, 4, 2);
    } else {
      flush_bps_ = hybrid_m3::positive_param(params, 0, 5000);
      bloom_log_bits_ = hybrid_m3::positive_param(params, 1, 25);
      bloom_hashes_ = hybrid_m3::positive_param(params, 2, 2);
      base_bloom_log_bits_ = hybrid_m3::positive_param(params, 3, 30);
      base_bloom_hashes_ = hybrid_m3::positive_param(params, 4, 1);
    }
  }

  uint64_t Build(const std::vector<KeyValue<KeyType>>& data, size_t num_threads) {
    std::vector<std::pair<KeyType, uint64_t>> loading_data;
    loading_data.reserve(data.size());
    for (const auto& item : data) {
      loading_data.emplace_back(item.key, item.value);
    }

    return util::timing([&] {
      lipp_.bulk_load(loading_data.data(), static_cast<int>(loading_data.size()));
      pgm_ = DynamicPGMType();
      pending_count_ = 0;
      total_count_ = data.size();
      insert_count_ = 0;
      lookup_count_ = 0;
      if constexpr (uses_bloom()) {
        pending_filter_.reset(bloom_log_bits_, bloom_hashes_);
      }
      if constexpr (uses_base_bloom()) {
        base_filter_.reset(base_bloom_log_bits_, base_bloom_hashes_);
        for (const auto& item : data) {
          base_filter_.add(item.key);
        }
      }
    });
  }

  size_t EqualityLookup(const KeyType& lookup_key, uint32_t thread_id) const {
    (void)thread_id;
    ++lookup_count_;

    if constexpr (mode == hybrid_m3::AttemptMode::kDualBloomBaseGate) {
      if (should_probe_pgm(lookup_key)) {
        auto pgm_it = pgm_.find(lookup_key);
        if (pgm_it != pgm_.end()) {
          return publish_result(pgm_it->value());
        }
      }

      if (base_filter_.possibly_contains(lookup_key)) {
        uint64_t value;
        if (lipp_.find(lookup_key, value)) {
          return publish_result(value);
        }
      }
    } else if constexpr (mode == hybrid_m3::AttemptMode::kLippFirstBloomGate) {
      uint64_t value;
      if (lipp_.find(lookup_key, value)) {
        return publish_result(value);
      }

      if (should_probe_pgm(lookup_key)) {
        auto pgm_it = pgm_.find(lookup_key);
        if (pgm_it != pgm_.end()) {
          return publish_result(pgm_it->value());
        }
      }
    } else {
      if (should_probe_pgm(lookup_key)) {
        auto pgm_it = pgm_.find(lookup_key);
        if (pgm_it != pgm_.end()) {
          return publish_result(pgm_it->value());
        }
      }

      uint64_t value;
      if (lipp_.find(lookup_key, value)) {
        return publish_result(value);
      }
    }
    return publish_result(util::NOT_FOUND);
  }

  uint64_t RangeQuery(const KeyType& lower_key, const KeyType& upper_key,
                      uint32_t thread_id) const {
    (void)thread_id;
    ++lookup_count_;

    uint64_t result = 0;
    auto pgm_it = pgm_.lower_bound(lower_key);
    while (pgm_it != pgm_.end() && pgm_it->key() <= upper_key) {
      result += pgm_it->value();
      ++pgm_it;
    }

    auto lipp_it = lipp_.lower_bound(lower_key);
    while (lipp_it != lipp_.end() && lipp_it->comp.data.key <= upper_key) {
      result += lipp_it->comp.data.value;
      ++lipp_it;
    }
    return publish_result(result);
  }

  void Insert(const KeyValue<KeyType>& data, uint32_t thread_id) {
    (void)thread_id;
    ++insert_count_;
    pgm_.insert(data.key, data.value);
    if constexpr (uses_bloom()) {
      pending_filter_.add(data.key);
    }
    ++pending_count_;
    ++total_count_;

    if (pending_count_ >= current_flush_threshold()) {
      flush_to_lipp();
    }
  }

  std::string name() const { return "HYBRID_M3"; }

  std::size_t size() const {
    size_t bytes = lipp_.index_size() + pgm_.size_in_bytes();
    if constexpr (uses_bloom()) {
      bytes += pending_filter_.size_in_bytes();
    }
    if constexpr (uses_base_bloom()) {
      bytes += base_filter_.size_in_bytes();
    }
    return bytes;
  }

  bool applicable(bool unique, bool range_query, bool insert, bool multithread,
                  const std::string& ops_filename) const {
    (void)insert;
    (void)ops_filename;
    const std::string search_name = SearchClass::name();
    return unique && !range_query && !multithread && search_name != "LinearAVX";
  }

  std::vector<std::string> variants() const {
    std::vector<std::string> vec;
    vec.push_back(SearchClass::name());
    vec.push_back(variant_value());
    return vec;
  }

 private:
  using PGMType = PGMIndex<KeyType, SearchClass, pgm_error, 16>;
  using DynamicPGMType = DynamicPGMIndex<KeyType, uint64_t, SearchClass, PGMType>;
  using BloomFilterType = typename std::conditional<
      fast_bloom, hybrid_m3::FastPendingBloomFilter<KeyType>,
      hybrid_m3::PendingBloomFilter<KeyType>>::type;

  static constexpr bool uses_bloom() {
    return mode != hybrid_m3::AttemptMode::kLazyFlush;
  }

  static constexpr bool uses_base_bloom() {
    return mode == hybrid_m3::AttemptMode::kDualBloomBaseGate;
  }

  static size_t publish_result(size_t value) {
    // The course-recommended asm volatile sink in benchmark.h now consumes
    // lookup results for every competitor, so M3 no longer needs a local
    // per-lookup volatile sink here.
    return value;
  }

  bool should_probe_pgm(const KeyType& key) const {
    if (pending_count_ == 0) {
      return false;
    }
    if constexpr (uses_bloom()) {
      return pending_filter_.possibly_contains(key);
    }
    return true;
  }

  size_t active_flush_bps() const {
    if constexpr (mode != hybrid_m3::AttemptMode::kAdaptiveBloomGate) {
      return flush_bps_;
    } else {
      const size_t observed = insert_count_ + lookup_count_;
      if (observed < 4096) {
        return balanced_flush_bps_;
      }

      const double insert_ratio =
          static_cast<double>(insert_count_) / static_cast<double>(observed);
      if (insert_ratio < 0.25) {
        return read_heavy_flush_bps_;
      }
      if (insert_ratio > 0.70) {
        return insert_heavy_flush_bps_;
      }
      return balanced_flush_bps_;
    }
  }

  size_t current_flush_threshold() const {
    const size_t denominator = 10000;
    const size_t effective_total = std::max<size_t>(1, total_count_);
    const size_t bps = active_flush_bps();
    return std::max<size_t>(1, (effective_total * bps + denominator - 1) /
                                   denominator);
  }

  void flush_to_lipp() {
    if (pending_count_ == 0) {
      return;
    }

    const KeyType min_key = std::numeric_limits<KeyType>::lowest();
    for (auto it = pgm_.lower_bound(min_key); it != pgm_.end(); ++it) {
      uint64_t existing_value;
      if (!lipp_.find(it->key(), existing_value)) {
        lipp_.insert(it->key(), it->value());
      }
      if constexpr (uses_base_bloom()) {
        base_filter_.add(it->key());
      }
    }

    pgm_ = DynamicPGMType();
    pending_count_ = 0;
    if constexpr (uses_bloom()) {
      pending_filter_.reset(bloom_log_bits_, bloom_hashes_);
    }
  }

  std::string variant_value() const {
    if constexpr (mode == hybrid_m3::AttemptMode::kLazyFlush) {
      return "m3_attempt1_lazy_delta_e" + std::to_string(pgm_error) +
             "_flush_bps" + std::to_string(flush_bps_);
    } else if constexpr (mode == hybrid_m3::AttemptMode::kBloomGate) {
      return "m3_attempt2_unchecked_bloom_delta_do_not_use_e" +
             std::to_string(pgm_error) + "_flush_bps" +
             std::to_string(flush_bps_) + "_bf_lg" +
             std::to_string(bloom_log_bits_);
    } else if constexpr (mode == hybrid_m3::AttemptMode::kBloomGateChecked) {
      const std::string prefix =
          fast_bloom ? "m3_attempt7_fast_bloom_delta_e"
                     : "m3_attempt2_benchmark_consumed_bloom_delta_e";
      return prefix +
             std::to_string(pgm_error) + "_flush_bps" +
             std::to_string(flush_bps_) + "_bf_lg" +
             std::to_string(bloom_log_bits_) + "_hashes" +
             std::to_string(bloom_hashes_);
    } else if constexpr (mode == hybrid_m3::AttemptMode::kAdaptiveBloomGate) {
      return "m3_attempt3_adaptive_bloom_e" + std::to_string(pgm_error) +
             "_read_bps" + std::to_string(read_heavy_flush_bps_) +
             "_bal_bps" + std::to_string(balanced_flush_bps_) +
             "_ins_bps" + std::to_string(insert_heavy_flush_bps_) +
             "_bf_lg" + std::to_string(bloom_log_bits_) + "_hashes" +
             std::to_string(bloom_hashes_);
    } else if constexpr (mode == hybrid_m3::AttemptMode::kLippFirstBloomGate) {
      const std::string prefix =
          fast_bloom ? "m3_attempt8_fast_lipp_first_bloom_delta_e"
                     : "m3_attempt4_lipp_first_bloom_delta_e";
      return prefix +
             std::to_string(pgm_error) + "_flush_bps" +
             std::to_string(flush_bps_) + "_bf_lg" +
             std::to_string(bloom_log_bits_) + "_hashes" +
             std::to_string(bloom_hashes_);
    } else if constexpr (mode ==
                         hybrid_m3::AttemptMode::kBenchmarkConsumedBloomGate) {
      return "m3_attempt5_benchmark_consumed_bloom_delta_e" +
             std::to_string(pgm_error) + "_flush_bps" +
             std::to_string(flush_bps_) + "_bf_lg" +
             std::to_string(bloom_log_bits_) + "_hashes" +
             std::to_string(bloom_hashes_);
    } else {
      return "m3_attempt6_dual_bloom_base_gate_e" +
             std::to_string(pgm_error) + "_flush_bps" +
             std::to_string(flush_bps_) + "_pending_bf_lg" +
             std::to_string(bloom_log_bits_) + "_pending_hashes" +
             std::to_string(bloom_hashes_) + "_base_bf_lg" +
             std::to_string(base_bloom_log_bits_) + "_base_hashes" +
             std::to_string(base_bloom_hashes_);
    }
  }

  LIPP<KeyType, uint64_t> lipp_;
  DynamicPGMType pgm_;
  BloomFilterType pending_filter_;
  BloomFilterType base_filter_;

  size_t flush_bps_ = 5000;
  size_t read_heavy_flush_bps_ = 5000;
  size_t balanced_flush_bps_ = 10000;
  size_t insert_heavy_flush_bps_ = 30000;
  size_t bloom_log_bits_ = 25;
  size_t bloom_hashes_ = 2;
  size_t base_bloom_log_bits_ = 30;
  size_t base_bloom_hashes_ = 1;
  size_t pending_count_ = 0;
  size_t total_count_ = 0;
  mutable size_t insert_count_ = 0;
  mutable size_t lookup_count_ = 0;
};

// Attempt 1: simple lazy flushing. This intentionally mirrors the milestone 2
// shape but keeps a much larger delta before migration, so it is a clean
// baseline for measuring how much synchronous flushing was hurting.
template <class KeyType, class SearchClass, size_t pgm_error>
using HybridPGMLIPPM3Attempt1Lazy =
    HybridPGMLIPPM3Core<KeyType, SearchClass, pgm_error,
                        hybrid_m3::AttemptMode::kLazyFlush>;

// Historical Attempt 2 (disabled): Bloom-gated DPGM lookup without an internal
// observable use of lookup results.
//
// Do not benchmark or report this variant. Under the assignment's --through
// mode, the benchmark loop ignores EqualityLookup's return value. For this
// Bloom-gated variant, the optimizer can inline enough code to remove much of
// the actual lookup work, producing bogus 40+ Mops/s rows on lookup-heavy
// traces. Correctness was fine when verified separately; the reported
// throughput was the invalid part.
//
// template <class KeyType, class SearchClass, size_t pgm_error>
// using HybridPGMLIPPM3Attempt2Bloom =
//     HybridPGMLIPPM3Core<KeyType, SearchClass, pgm_error,
//                         hybrid_m3::AttemptMode::kBloomGate>;

// Valid Attempt 2 after the benchmark.h fix: same Bloom-gated hybrid strategy
// as the originally promising Attempt 2, but without the old per-competitor
// volatile sink. benchmark.h now consumes lookup results globally with inline
// asm, so this can keep the fast path lean while remaining fair.
template <class KeyType, class SearchClass, size_t pgm_error>
using HybridPGMLIPPM3Attempt2CheckedBloom =
    HybridPGMLIPPM3Core<KeyType, SearchClass, pgm_error,
                        hybrid_m3::AttemptMode::kBloomGateChecked>;

// Attempt 3: adaptive Bloom-gated delta. The same code path is used for every
// workload; only thresholds change from observed insert/read mix.
template <class KeyType, class SearchClass, size_t pgm_error>
using HybridPGMLIPPM3Attempt3Adaptive =
    HybridPGMLIPPM3Core<KeyType, SearchClass, pgm_error,
                        hybrid_m3::AttemptMode::kAdaptiveBloomGate>;

// Attempt 4: LIPP-first Bloom-gated delta. This is the read-heavy candidate:
// base-data positive lookups return from LIPP immediately, while negative
// lookups and rare inserted-key positives consult the Bloom gate before probing
// the DPGM delta. This saves Bloom probes on the common positive-base path.
template <class KeyType, class SearchClass, size_t pgm_error>
using HybridPGMLIPPM3Attempt4LippFirstBloom =
    HybridPGMLIPPM3Core<KeyType, SearchClass, pgm_error,
                        hybrid_m3::AttemptMode::kLippFirstBloomGate>;

// Attempt 5: benchmark-consumed Bloom-gated delta. This is the original
// promising Bloom-first shape, but labeled separately from the invalid
// historical rows. It relies on benchmark.h consuming EqualityLookup and
// RangeQuery return values via inline asm, so it does not need the extra
// per-lookup volatile sink used by checked Attempt 2.
template <class KeyType, class SearchClass, size_t pgm_error>
using HybridPGMLIPPM3Attempt5BenchmarkConsumedBloom =
    HybridPGMLIPPM3Core<KeyType, SearchClass, pgm_error,
                        hybrid_m3::AttemptMode::kBenchmarkConsumedBloomGate>;

// Attempt 6: dual-Bloom read-heavy candidate. Inserts still go to the DPGM
// delta and are recorded in the pending Bloom filter. Bulk-loaded LIPP keys are
// also recorded in a larger base Bloom filter. Lookup probes DPGM only when the
// pending filter says it might be needed, then probes LIPP only when the base
// filter says the key might be in the bulk-loaded base. The goal is to skip
// expensive LIPP misses for negative read-heavy lookups without ever using the
// Bloom filters as the source of truth.
template <class KeyType, class SearchClass, size_t pgm_error>
using HybridPGMLIPPM3Attempt6DualBloomBaseGate =
    HybridPGMLIPPM3Core<KeyType, SearchClass, pgm_error,
                        hybrid_m3::AttemptMode::kDualBloomBaseGate>;

// Attempt 7: fast-hash Bloom-first delta. This keeps the insert-heavy Attempt 2
// lookup order, but makes Bloom updates cheaper by using a single lightweight
// mix to derive all bit positions. It is a probe for whether Bloom CPU cost, not
// false positives, is limiting the insert-heavy strategy.
template <class KeyType, class SearchClass, size_t pgm_error>
using HybridPGMLIPPM3Attempt7FastBloom =
    HybridPGMLIPPM3Core<KeyType, SearchClass, pgm_error,
                        hybrid_m3::AttemptMode::kBloomGateChecked, true>;

// Attempt 8: fast-hash LIPP-first Bloom gate. This is the read-heavy counterpart
// to Attempt 7 and preserves the successful Attempt 4 lookup order.
template <class KeyType, class SearchClass, size_t pgm_error>
using HybridPGMLIPPM3Attempt8FastLippFirstBloom =
    HybridPGMLIPPM3Core<KeyType, SearchClass, pgm_error,
                        hybrid_m3::AttemptMode::kLippFirstBloomGate, true>;

#endif  // TLI_HYBRID_PGM_LIPP_M3_H
