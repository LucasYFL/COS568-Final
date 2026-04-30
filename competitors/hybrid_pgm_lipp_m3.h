#ifndef TLI_HYBRID_PGM_LIPP_M3_H
#define TLI_HYBRID_PGM_LIPP_M3_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../util.h"
#include "./lipp/src/core/lipp.h"
#include "base.h"
#include "pgm_index.hpp"
#include "pgm_index_dynamic.hpp"

template <class KeyType, class SearchClass, size_t pgm_error>
class HybridPGMLIPPM3 : public Competitor<KeyType, SearchClass> {
 public:
  explicit HybridPGMLIPPM3(const std::vector<int>& params) {
    // Milestone 3 strategy parameters:
    // [strategy, flush_bps, drain_quota, lipp_first, delta_bloom_bits,
    //  global_bloom_bits].
    if (!params.empty()) {
      strategy_ = parse_strategy(params[0]);
    }
    if (params.size() > 1 && params[1] > 0) {
      flush_bps_ = static_cast<size_t>(params[1]);
    }
    if (params.size() > 2 && params[2] > 0) {
      drain_quota_ = static_cast<size_t>(params[2]);
    }
    if (params.size() > 3) {
      lipp_first_lookup_ = params[3] != 0;
    }
    if (params.size() > 4 && params[4] > 0) {
      bloom_bits_per_key_ = static_cast<size_t>(params[4]);
    }
    if (params.size() > 5 && params[5] > 0) {
      global_bloom_bits_per_key_ = static_cast<size_t>(params[5]);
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
      active_pgm_ = DynamicPGMType();
      draining_pgm_ = DynamicPGMType();
      active_pending_count_ = 0;
      draining_active_ = false;
      draining_count_ = 0;
      draining_it_.reset();
      total_count_ = data.size();
      update_flush_threshold();
      reset_active_bloom();
      draining_bloom_.clear();
      reset_global_bloom(data);
    });
  }

  size_t EqualityLookup(const KeyType& lookup_key, uint32_t thread_id) const {
    if (!global_bloom_.possibly_contains(lookup_key)) {
      return util::NOT_FOUND;
    }

    if (strategy_ == Strategy::kM3ImmediateLIPPFlush) {
      return lookup_lipp(lookup_key);
    }

    if (lipp_first_lookup_) {
      const size_t lipp_value = lookup_lipp(lookup_key);
      if (lipp_value != util::NOT_FOUND) {
        return lipp_value;
      }

      if (strategy_ == Strategy::kM3WriteThrough) {
        // Write-through makes LIPP authoritative, so a LIPP miss proves the key
        // is absent and we can skip the DPGM negative lookup entirely.
        return util::NOT_FOUND;
      }

      const size_t active_value = lookup_pgm_with_bloom(active_pgm_, active_bloom_, lookup_key);
      if (active_value != util::NOT_FOUND) {
        return active_value;
      }

      return draining_active_
                 ? lookup_pgm_with_bloom(draining_pgm_, draining_bloom_, lookup_key)
                 : util::NOT_FOUND;
    }

    const size_t active_value = lookup_pgm_with_bloom(active_pgm_, active_bloom_, lookup_key);
    if (active_value != util::NOT_FOUND) {
      return active_value;
    }

    if (draining_active_) {
      const size_t draining_value =
          lookup_pgm_with_bloom(draining_pgm_, draining_bloom_, lookup_key);
      if (draining_value != util::NOT_FOUND) {
        return draining_value;
      }
    }

    return lookup_lipp(lookup_key);
  }

  uint64_t RangeQuery(const KeyType& lower_key, const KeyType& upper_key, uint32_t thread_id) const {
    uint64_t result = 0;

    if (strategy_ == Strategy::kM3ImmediateLIPPFlush) {
      auto lipp_it = lipp_.lower_bound(lower_key);
      while (lipp_it != lipp_.end() && lipp_it->comp.data.key <= upper_key) {
        result += lipp_it->comp.data.value;
        ++lipp_it;
      }
      return result;
    }

    auto pgm_it = active_pgm_.lower_bound(lower_key);
    while (pgm_it != active_pgm_.end() && pgm_it->key() <= upper_key) {
      result += pgm_it->value();
      ++pgm_it;
    }

    if (draining_active_) {
      auto draining_it = draining_pgm_.lower_bound(lower_key);
      while (draining_it != draining_pgm_.end() && draining_it->key() <= upper_key) {
        result += draining_it->value();
        ++draining_it;
      }
    }

    auto lipp_it = lipp_.lower_bound(lower_key);
    while (lipp_it != lipp_.end() && lipp_it->comp.data.key <= upper_key) {
      result += lipp_it->comp.data.value;
      ++lipp_it;
    }

    return result;
  }

  void Insert(const KeyValue<KeyType>& data, uint32_t thread_id) {
    ++total_count_;
    update_flush_threshold();
    global_bloom_.add(data.key);

    if (strategy_ == Strategy::kM3ImmediateLIPPFlush) {
      // Attempt 5: immediate migration for lookup-heavy traces. Every inserted
      // key goes straight into LIPP, so no key is left behind and lookups can
      // use one authoritative structure instead of paying DPGM shadow writes.
      lipp_.insert(data.key, data.value);
      return;
    }

    active_pgm_.insert(data.key, data.value);
    active_bloom_.add(data.key);
    ++active_pending_count_;

    switch (strategy_) {
      case Strategy::kM3DeferredNoFlush:
        // Attempt 1: never flush during the benchmark. This preserves DPGM's
        // insertion advantage and keeps all new keys in the active DPGM.
        break;
      case Strategy::kM3WriteThrough:
        // Attempt 2: pay LIPP's insertion cost immediately so lookup-heavy
        // workloads can probe LIPP first and avoid an always-on DPGM miss tax.
        lipp_.insert(data.key, data.value);
        break;
      case Strategy::kM3DoubleBuffer:
        // Attempt 3: freeze a full DPGM as the draining buffer, reset the active
        // DPGM for new inserts, and migrate a bounded number of keys per insert.
        maybe_start_incremental_drain();
        drain_some_to_lipp(drain_quota_);
        break;
      case Strategy::kM3ImmediateLIPPFlush:
        break;
    }
  }

  std::string name() const { return "HYBRID_M3"; }

  std::size_t size() const {
    std::size_t bytes = lipp_.index_size() + global_bloom_.size_in_bytes();
    if (strategy_ == Strategy::kM3ImmediateLIPPFlush) {
      return bytes;
    }

    bytes += active_pgm_.size_in_bytes() + active_bloom_.size_in_bytes();
    if (draining_active_) {
      bytes += draining_pgm_.size_in_bytes() + draining_bloom_.size_in_bytes();
    }
    return bytes;
  }

  bool applicable(bool unique, bool range_query, bool insert, bool multithread,
                  const std::string& ops_filename) const {
    const std::string search_name = SearchClass::name();
    return unique && !range_query && !multithread && search_name != "LinearAVX";
  }

  std::vector<std::string> variants() const {
    std::vector<std::string> vec;
    vec.push_back(SearchClass::name());
    const bool lipp_authoritative =
        (strategy_ == Strategy::kM3WriteThrough ||
         strategy_ == Strategy::kM3ImmediateLIPPFlush) &&
        lipp_first_lookup_;
    vec.push_back(strategy_name() + "_e" + std::to_string(pgm_error) +
                  "_bps" + std::to_string(flush_bps_) +
                  "_quota" + std::to_string(drain_quota_) +
                  (lipp_first_lookup_ ? "_lippfirst" : "_pgmfirst") +
                  (lipp_authoritative ? "_lippauth" : "") +
                  (bloom_bits_per_key_ > 0
                       ? "_bloom" + std::to_string(bloom_bits_per_key_)
                       : "") +
                  (global_bloom_bits_per_key_ > 0
                       ? "_globalbloom" + std::to_string(global_bloom_bits_per_key_)
                       : ""));
    return vec;
  }

 private:
  using PGMType = PGMIndex<KeyType, SearchClass, pgm_error, 16>;
  using DynamicPGMType = DynamicPGMIndex<KeyType, uint64_t, SearchClass, PGMType>;
  using DynamicPGMIterator = typename DynamicPGMType::iterator;

  class DPGMBloomFilter {
   public:
    void reset(size_t expected_items, size_t bits_per_key) {
      bits_per_key_ = bits_per_key;
      if (bits_per_key_ == 0) {
        clear();
        return;
      }

      const size_t min_items = 64;
      const size_t min_bits = 1024;
      size_t target_bits = std::max(min_bits, std::max(expected_items, min_items) * bits_per_key_);
      bit_count_ = 1;
      while (bit_count_ < target_bits) {
        bit_count_ <<= 1;
      }
      bit_mask_ = bit_count_ - 1;
      bits_.assign((bit_count_ + 63) / 64, 0);
      hash_count_ = std::max<size_t>(2, std::min<size_t>(4, (bits_per_key_ + 1) / 2));
    }

    void clear() {
      bits_.clear();
      bit_count_ = 0;
      bit_mask_ = 0;
      hash_count_ = 0;
      bits_per_key_ = 0;
    }

    bool enabled() const { return !bits_.empty(); }

    void add(const KeyType& key) {
      if (!enabled()) {
        return;
      }
      uint64_t h1 = mix(static_cast<uint64_t>(key));
      uint64_t h2 = mix(h1 + 0x9e3779b97f4a7c15ULL);
      h2 |= 1ULL;
      for (size_t i = 0; i < hash_count_; ++i) {
        const size_t bit = static_cast<size_t>(h1 + i * h2) & bit_mask_;
        bits_[bit >> 6] |= 1ULL << (bit & 63);
      }
    }

    bool possibly_contains(const KeyType& key) const {
      if (!enabled()) {
        return true;
      }
      uint64_t h1 = mix(static_cast<uint64_t>(key));
      uint64_t h2 = mix(h1 + 0x9e3779b97f4a7c15ULL);
      h2 |= 1ULL;
      for (size_t i = 0; i < hash_count_; ++i) {
        const size_t bit = static_cast<size_t>(h1 + i * h2) & bit_mask_;
        if ((bits_[bit >> 6] & (1ULL << (bit & 63))) == 0) {
          return false;
        }
      }
      return true;
    }

    size_t size_in_bytes() const { return bits_.size() * sizeof(uint64_t); }

   private:
    static uint64_t mix(uint64_t x) {
      x += 0x9e3779b97f4a7c15ULL;
      x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
      x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
      return x ^ (x >> 31);
    }

    std::vector<uint64_t> bits_;
    size_t bit_count_ = 0;
    size_t bit_mask_ = 0;
    size_t hash_count_ = 0;
    size_t bits_per_key_ = 0;
  };

  enum class Strategy {
    kM3DeferredNoFlush = 1,
    kM3WriteThrough = 2,
    kM3DoubleBuffer = 3,
    kM3ImmediateLIPPFlush = 4,
  };

  static Strategy parse_strategy(int raw_strategy) {
    switch (raw_strategy) {
      case 1:
        return Strategy::kM3DeferredNoFlush;
      case 2:
        return Strategy::kM3WriteThrough;
      case 3:
        return Strategy::kM3DoubleBuffer;
      case 4:
        return Strategy::kM3ImmediateLIPPFlush;
      default:
        return Strategy::kM3DoubleBuffer;
    }
  }

  std::string strategy_name() const {
    switch (strategy_) {
      case Strategy::kM3DeferredNoFlush:
        return "m3_attempt1_deferred_no_flush";
      case Strategy::kM3WriteThrough:
        return "m3_attempt2_write_through";
      case Strategy::kM3DoubleBuffer:
        return "m3_attempt3_double_buffer";
      case Strategy::kM3ImmediateLIPPFlush:
        return "m3_attempt5_immediate_lipp_flush";
    }
    return "unknown";
  }

  static size_t lookup_pgm(const DynamicPGMType& pgm, const KeyType& lookup_key) {
    auto pgm_it = pgm.find(lookup_key);
    if (pgm_it != pgm.end()) {
      return pgm_it->value();
    }
    return util::NOT_FOUND;
  }

  static size_t lookup_pgm_with_bloom(const DynamicPGMType& pgm,
                                      const DPGMBloomFilter& bloom,
                                      const KeyType& lookup_key) {
    if (!bloom.possibly_contains(lookup_key)) {
      return util::NOT_FOUND;
    }
    return lookup_pgm(pgm, lookup_key);
  }

  size_t lookup_lipp(const KeyType& lookup_key) const {
    uint64_t value;
    if (lipp_.find(lookup_key, value)) {
      return value;
    }
    return util::NOT_FOUND;
  }

  void update_flush_threshold() {
    const size_t denominator = 10000;
    const size_t min_flush_batch = 64;
    const size_t effective_total = std::max<size_t>(1, total_count_);
    flush_threshold_ = std::max<size_t>(
        min_flush_batch, (effective_total * flush_bps_ + denominator - 1) / denominator);
  }

  void maybe_start_incremental_drain() {
    if (draining_active_ || active_pending_count_ < flush_threshold_) {
      return;
    }

    draining_pgm_ = std::move(active_pgm_);
    draining_bloom_ = std::move(active_bloom_);
    active_pgm_ = DynamicPGMType();
    reset_active_bloom();
    draining_active_ = true;
    draining_count_ = active_pending_count_;
    active_pending_count_ = 0;
    draining_it_ = draining_pgm_.lower_bound(std::numeric_limits<KeyType>::lowest());
  }

  void drain_some_to_lipp(size_t quota) {
    while (draining_active_ && draining_it_.has_value() &&
           quota > 0 && *draining_it_ != draining_pgm_.end()) {
      uint64_t existing_value;
      if (!lipp_.find((*draining_it_)->key(), existing_value)) {
        lipp_.insert((*draining_it_)->key(), (*draining_it_)->value());
      }
      ++(*draining_it_);
      --quota;
    }

    if (draining_active_ && (!draining_it_.has_value() || *draining_it_ == draining_pgm_.end())) {
      draining_pgm_ = DynamicPGMType();
      draining_bloom_.clear();
      draining_active_ = false;
      draining_count_ = 0;
      draining_it_.reset();
      maybe_start_incremental_drain();
    }
  }

  void reset_active_bloom() {
    if (strategy_ == Strategy::kM3ImmediateLIPPFlush) {
      active_bloom_.clear();
      return;
    }
    active_bloom_.reset(flush_threshold_, bloom_bits_per_key_);
  }

  void reset_global_bloom(const std::vector<KeyValue<KeyType>>& data) {
    global_bloom_.reset(data.size() + flush_threshold_, global_bloom_bits_per_key_);
    if (!global_bloom_.enabled()) {
      return;
    }
    for (const auto& item : data) {
      global_bloom_.add(item.key);
    }
  }

  LIPP<KeyType, uint64_t> lipp_;
  DynamicPGMType active_pgm_;
  DynamicPGMType draining_pgm_;
  DPGMBloomFilter active_bloom_;
  DPGMBloomFilter draining_bloom_;
  DPGMBloomFilter global_bloom_;
  std::optional<DynamicPGMIterator> draining_it_;
  Strategy strategy_ = Strategy::kM3DoubleBuffer;
  size_t flush_bps_ = 500;
  size_t flush_threshold_ = 1;
  size_t drain_quota_ = 64;
  size_t bloom_bits_per_key_ = 0;
  size_t global_bloom_bits_per_key_ = 0;
  size_t active_pending_count_ = 0;
  size_t draining_count_ = 0;
  size_t total_count_ = 0;
  bool draining_active_ = false;
  bool lipp_first_lookup_ = false;
};

#endif  // TLI_HYBRID_PGM_LIPP_M3_H
