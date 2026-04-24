#ifndef TLI_HYBRID_PGM_LIPP_H
#define TLI_HYBRID_PGM_LIPP_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "../util.h"
#include "./lipp/src/core/lipp.h"
#include "base.h"
#include "pgm_index.hpp"
#include "pgm_index_dynamic.hpp"

template <class KeyType, class SearchClass, size_t pgm_error>
class HybridPGMLIPP : public Competitor<KeyType, SearchClass> {
 public:
  explicit HybridPGMLIPP(const std::vector<int>& params) {
    if (!params.empty() && params[0] > 0) {
      flush_bps_ = static_cast<size_t>(params[0]);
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
      update_flush_threshold();
    });
  }

  size_t EqualityLookup(const KeyType& lookup_key, uint32_t thread_id) const {
    auto pgm_it = pgm_.find(lookup_key);
    if (pgm_it != pgm_.end()) {
      return pgm_it->value();
    }

    uint64_t value;
    if (lipp_.find(lookup_key, value)) {
      return value;
    }
    return util::NOT_FOUND;
  }

  uint64_t RangeQuery(const KeyType& lower_key, const KeyType& upper_key, uint32_t thread_id) const {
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

    return result;
  }

  void Insert(const KeyValue<KeyType>& data, uint32_t thread_id) {
    pgm_.insert(data.key, data.value);
    ++pending_count_;
    ++total_count_;
    update_flush_threshold();

    if (pending_count_ >= flush_threshold_) {
      flush_to_lipp();
    }
  }

  std::string name() const { return "HYBRID"; }

  std::size_t size() const { return lipp_.index_size() + pgm_.size_in_bytes(); }

  bool applicable(bool unique, bool range_query, bool insert, bool multithread,
                  const std::string& ops_filename) const {
    const std::string search_name = SearchClass::name();
    return unique && !range_query && !multithread && search_name != "LinearAVX";
  }

  std::vector<std::string> variants() const {
    std::vector<std::string> vec;
    vec.push_back(SearchClass::name());
    vec.push_back("e" + std::to_string(pgm_error) + "_flush_bps" + std::to_string(flush_bps_));
    return vec;
  }

 private:
  using PGMType = PGMIndex<KeyType, SearchClass, pgm_error, 16>;
  using DynamicPGMType = DynamicPGMIndex<KeyType, uint64_t, SearchClass, PGMType>;

  void update_flush_threshold() {
    const size_t denominator = 10000;
    const size_t effective_total = std::max<size_t>(1, total_count_);
    flush_threshold_ = std::max<size_t>(
        1, (effective_total * flush_bps_ + denominator - 1) / denominator);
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
    }

    pgm_ = DynamicPGMType();
    pending_count_ = 0;
  }

  LIPP<KeyType, uint64_t> lipp_;
  DynamicPGMType pgm_;
  size_t flush_bps_ = 500;
  size_t flush_threshold_ = 1;
  size_t pending_count_ = 0;
  size_t total_count_ = 0;
};

#endif  // TLI_HYBRID_PGM_LIPP_H
