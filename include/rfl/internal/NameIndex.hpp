#ifndef RFL_INTERNAL_NAMEINDEX_HPP_
#define RFL_INTERNAL_NAMEINDEX_HPP_

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string_view>
#include <type_traits>

#include "always_inline.hpp"

namespace rfl::internal {

/// A single entry in a compile-time static name table.
/// Supports 1-to-1 mappings (record fields, literals, enums) and many-to-1
/// alias mappings (multi-tag tagged unions, aliased enumerators).
struct NameEntry {
  std::string_view name{};
  std::uint32_t value = 0;
};

/// Selected compile-time lookup strategy for a static name index.
enum class NameIndexStrategy : std::uint8_t {
  empty = 0,
  linear = 1,
  hash_fnv = 3,
  sorted_binary = 4,
};

/// Runtime probe statistics for complexity/width verification on the actual
/// lookup path (`lookup_static_index<true>`).
struct NameLookupStats {
  NameIndexStrategy strategy = NameIndexStrategy::empty;
  std::size_t probes = 0;
  std::size_t key_comparisons = 0;
};

/// Pure-`.rodata` view of ANY compile-time static name index (record fields,
/// enums, literals, tagged unions, field variants, ExtraFields checks).
struct StaticIndexView {
  static constexpr std::uint32_t kNotFound =
      (std::numeric_limits<std::uint32_t>::max)();

  const void* buckets = nullptr;
  std::uint32_t count = 0;
  std::uint32_t table_mask = 0;
  std::uint32_t fnv_seed = 0;
  NameIndexStrategy strategy = NameIndexStrategy::empty;
  bool narrow_buckets = true;
};

namespace name_index_detail {

// Algorithm: MurmurHash3 32-bit finalizer (Austin Appleby, public domain,
// https://github.com/aappleby/smhasher) to break low-bit clustering in
// power-of-2 open-addressed tables.
RFL_ALWAYS_INLINE constexpr std::uint32_t fmix32(std::uint32_t h) noexcept {
  h ^= h >> 16;
  h *= 0x85EBCA6BU;
  h ^= h >> 13;
  h *= 0xC2B2AE35U;
  h ^= h >> 16;
  return h;
}

RFL_ALWAYS_INLINE constexpr std::uint32_t read_le32(const char* p) noexcept {
  if (!std::is_constant_evaluated()) {
    if constexpr (std::endian::native == std::endian::little) {
      std::uint32_t v = 0;
      std::memcpy(&v, p, 4U);
      return v;
    }
  }
  return static_cast<std::uint32_t>(static_cast<unsigned char>(p[0])) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(p[1])) << 8U) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(p[2])) << 16U) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(p[3])) << 24U);
}

RFL_ALWAYS_INLINE constexpr std::uint64_t read_le64(const char* p) noexcept {
  if (!std::is_constant_evaluated()) {
    if constexpr (std::endian::native == std::endian::little) {
      std::uint64_t v = 0;
      std::memcpy(&v, p, 8U);
      return v;
    }
  }
  return static_cast<std::uint64_t>(read_le32(p)) |
         (static_cast<std::uint64_t>(read_le32(p + 4U)) << 32U);
}

// Fast constexpr + runtime 32-bit key hash (word-at-a-time 64-bit multiply-xor
// mixing + Murmur3 fmix32 avalanche in `fnv1a_32_mixed`). Strictly in-bounds on
// unpadded views, safe on empty and embedded-NUL keys, and identical across
// compile-time build and runtime lookup.
RFL_ALWAYS_INLINE constexpr std::uint32_t fnv1a_32_raw(
    const std::string_view s) noexcept {
  const std::size_t n = s.size();
  const char* const p = s.data();
  constexpr std::uint64_t kMul = 0x9E3779B185EBCA87ULL;
  std::uint64_t h =
      0x517CC1B727220A95ULL ^ (static_cast<std::uint64_t>(n) * kMul);
  if (n == 0U) {
    return static_cast<std::uint32_t>(h ^ (h >> 32U));
  }
  if (n < 4U) {
    const std::uint32_t v =
        static_cast<std::uint32_t>(static_cast<unsigned char>(p[0])) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(p[n >> 1U]))
         << 8U) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(p[n - 1U]))
         << 16U);
    h = (h ^ v) * kMul;
    return static_cast<std::uint32_t>(h ^ (h >> 32U));
  }
  if (n <= 8U) {
    const std::uint64_t v =
        static_cast<std::uint64_t>(read_le32(p)) |
        (static_cast<std::uint64_t>(read_le32(p + n - 4U)) << 32U);
    h = (h ^ v) * kMul;
    return static_cast<std::uint32_t>(h ^ (h >> 32U));
  }
  std::size_t i = 0U;
  for (; i + 8U <= n; i += 8U) {
    h = (h ^ read_le64(p + i)) * kMul;
    h ^= h >> 27U;
  }
  if (i < n) {
    h = (h ^ read_le64(p + n - 8U)) * kMul;
  }
  return static_cast<std::uint32_t>(h ^ (h >> 32U));
}

RFL_ALWAYS_INLINE constexpr std::uint32_t fnv1a_32_mixed(
    const std::string_view s, const std::uint32_t seed = 0U) noexcept {
  return fmix32(fnv1a_32_raw(s) ^ seed);
}

// Exact decoded byte equality with inline word comparisons for keys <= 16 B
// (eliminates PLT `bcmp` calls on hot record/enum/literal key checks). Safe on
// unpadded views, empty strings, embedded NUL bytes, and arbitrary lengths.
RFL_ALWAYS_INLINE constexpr bool key_eq(const std::string_view a,
                                        const std::string_view b) noexcept {
  const std::size_t n = a.size();
  if (n != b.size()) return false;
  if (n == 0U) return true;
  if (std::is_constant_evaluated()) {
    return a == b;
  }
  const char* const pa = a.data();
  const char* const pb = b.data();
  if (n <= 16U) {
    if (n >= 8U) {
      std::uint64_t a0 = 0, b0 = 0, a1 = 0, b1 = 0;
      std::memcpy(&a0, pa, 8U);
      std::memcpy(&b0, pb, 8U);
      std::memcpy(&a1, pa + n - 8U, 8U);
      std::memcpy(&b1, pb + n - 8U, 8U);
      return ((a0 ^ b0) | (a1 ^ b1)) == 0U;
    }
    if (n >= 4U) {
      std::uint32_t a0 = 0, b0 = 0, a1 = 0, b1 = 0;
      std::memcpy(&a0, pa, 4U);
      std::memcpy(&b0, pb, 4U);
      std::memcpy(&a1, pa + n - 4U, 4U);
      std::memcpy(&b1, pb + n - 4U, 4U);
      return ((a0 ^ b0) | (a1 ^ b1)) == 0U;
    }
    return pa[0] == pb[0] && pa[n >> 1U] == pb[n >> 1U] &&
           pa[n - 1U] == pb[n - 1U];
  }
  if (pa[0] != pb[0] || pa[n - 1U] != pb[n - 1U]) return false;
  return std::memcmp(pa, pb, n) == 0;
}

// Length-then-lexicographical order for O(K log K) sorted fallback and
// O(log K) binary search.
constexpr int compare_keys(const std::string_view a,
                           const std::string_view b) noexcept {
  if (a.size() != b.size()) {
    return a.size() < b.size() ? -1 : 1;
  }
  if (a.empty()) return 0;
  if (std::is_constant_evaluated()) {
    const int c = a.compare(b);
    return c < 0 ? -1 : (c > 0 ? 1 : 0);
  }
  const int c = std::memcmp(a.data(), b.data(), a.size());
  return c < 0 ? -1 : (c > 0 ? 1 : 0);
}

// O(K log K) bottom-up Floyd heapsort of active indices by `compare_keys`.
// Invoked ONLY when the rare `sorted_binary` fallback is triggered.
template <std::size_t N>
constexpr std::array<std::uint32_t, N> sort_subset_indices(
    const std::array<std::string_view, N>& names,
    const std::array<std::uint32_t, N>& indices,
    const std::size_t active) noexcept {
  std::array<std::uint32_t, N> order = indices;
  if (active <= 1) return order;

  const auto less_idx = [&](const std::uint32_t lhs,
                            const std::uint32_t rhs) noexcept {
    const int c = compare_keys(names[lhs], names[rhs]);
    return c != 0 ? (c < 0) : (lhs < rhs);
  };
  const auto sift_down = [&](std::size_t root, const std::size_t end) noexcept {
    const std::uint32_t val = order[root];
    for (;;) {
      const std::size_t left = 2 * root + 1;
      if (left >= end) break;
      std::size_t largest = left;
      const std::size_t right = left + 1;
      if (right < end && less_idx(order[largest], order[right])) {
        largest = right;
      }
      if (!less_idx(val, order[largest])) break;
      order[root] = order[largest];
      root = largest;
    }
    order[root] = val;
  };
  for (std::size_t i = active / 2; i > 0; --i) {
    sift_down(i - 1, active);
  }
  for (std::size_t end = active - 1; end > 0; --end) {
    const std::uint32_t tmp = order[0];
    order[0] = order[end];
    order[end] = tmp;
    sift_down(0, end);
  }
  return order;
}

// O(K log K) integer-hash deduplication keeping the first occurrence of each
// distinct name AND returning the precomputed raw FNV-1a hash of each entry so
// the hash-table builder never re-hashes key bytes.
template <std::size_t N>
struct UniqueKeys {
  std::array<std::uint32_t, (N > 0 ? N : 1U)> indices{};
  std::array<std::uint32_t, (N > 0 ? N : 1U)> raw_fnv{};
  std::size_t count = 0;
};

template <std::size_t N>
constexpr UniqueKeys<N> deduplicate_keys(
    const std::array<std::string_view, N>& names) noexcept {
  UniqueKeys<N> res{};
  if constexpr (N == 0) {
    return res;
  } else if constexpr (N == 1) {
    res.indices[0] = 0;
    res.raw_fnv[0] = fnv1a_32_raw(names[0]);
    res.count = 1;
    return res;
  } else {
    std::array<std::uint64_t, N> keyed{};
    for (std::size_t i = 0; i < N; ++i) {
      const std::uint32_t h = fnv1a_32_raw(names[i]);
      res.raw_fnv[i] = h;
      keyed[i] = (static_cast<std::uint64_t>(h) << 32) |
                 static_cast<std::uint64_t>(i);
    }
    const auto sift_down = [&](std::size_t root, const std::size_t end) noexcept {
      const std::uint64_t val = keyed[root];
      for (;;) {
        const std::size_t left = 2 * root + 1;
        if (left >= end) break;
        std::size_t largest = left;
        const std::size_t right = left + 1;
        if (right < end && keyed[largest] < keyed[right]) {
          largest = right;
        }
        if (!(val < keyed[largest])) break;
        keyed[root] = keyed[largest];
        root = largest;
      }
      keyed[root] = val;
    };
    for (std::size_t i = N / 2; i > 0; --i) {
      sift_down(i - 1, N);
    }
    for (std::size_t end = N - 1; end > 0; --end) {
      const std::uint64_t tmp = keyed[0];
      keyed[0] = keyed[end];
      keyed[end] = tmp;
      sift_down(0, end);
    }

    std::array<bool, N> keep{};
    for (std::size_t i = 0; i < N; ++i) keep[i] = true;
    for (std::size_t i = 0; i < N; ++i) {
      const std::uint32_t hi = static_cast<std::uint32_t>(keyed[i] >> 32);
      const std::size_t idx_i =
          static_cast<std::size_t>(keyed[i] & 0xFFFFFFFFULL);
      if (!keep[idx_i]) continue;
      for (std::size_t j = i + 1;
           j < N && static_cast<std::uint32_t>(keyed[j] >> 32) == hi; ++j) {
        const std::size_t idx_j =
            static_cast<std::size_t>(keyed[j] & 0xFFFFFFFFULL);
        if (names[idx_i] == names[idx_j]) {
          keep[idx_j] = false;
        }
      }
    }
    for (std::size_t i = 0; i < N; ++i) {
      if (keep[i]) {
        res.indices[res.count++] = static_cast<std::uint32_t>(i);
      }
    }
    return res;
  }
}

template <std::size_t Cap, class BucketT>
struct BoundedHashBuild {
  std::array<BucketT, Cap> table{};
  std::size_t total_probes = 0;
  std::size_t max_cluster = 0;
  bool succeeded = false;
};

template <std::size_t Cap, class BucketT, std::size_t N>
constexpr BoundedHashBuild<Cap, BucketT> try_build_open_table(
    const std::array<std::uint32_t, N>& active_indices,
    const std::size_t active, const std::array<std::uint32_t, N>& hashes,
    const std::uint32_t empty_idx, const unsigned tag_shift,
    const std::size_t max_cluster_cap) noexcept {
  BoundedHashBuild<Cap, BucketT> res{};
  const BucketT empty_entry = static_cast<BucketT>(empty_idx);
  for (auto& e : res.table) e = empty_entry;
  constexpr std::size_t mask = Cap - 1U;
  for (std::size_t u = 0; u < active; ++u) {
    const std::uint32_t entry_idx = active_indices[u];
    const std::uint32_t h = hashes[u];
    std::size_t bucket = static_cast<std::size_t>(h) & mask;
    std::size_t probes = 1;
    while ((static_cast<std::uint32_t>(res.table[bucket]) & empty_idx) !=
           empty_idx) {
      if (probes >= max_cluster_cap) {
        res.total_probes += probes;
        res.max_cluster = probes;
        res.succeeded = false;
        return res;
      }
      bucket = (bucket + 1U) & mask;
      ++probes;
    }
    res.table[bucket] = static_cast<BucketT>(
        entry_idx | (static_cast<std::uint32_t>(h >> 24) << tag_shift));
    res.total_probes += probes;
    if (probes > res.max_cluster) res.max_cluster = probes;
  }
  res.succeeded = true;
  return res;
}

}  // namespace name_index_detail

/// Pure-`.rodata` table storage shared by BOTH `RecordReader` and `NameIndex`.
template <std::size_t N, std::size_t Active, std::size_t TableCap,
          NameIndexStrategy Strategy>
struct StaticIndexStorage {
  using BucketT = std::conditional_t<(N < 255U), std::uint16_t, std::uint32_t>;
  static constexpr std::size_t kLinearSize = Active > 0 ? Active : 1U;
  using ArrayT = std::conditional_t<
      Strategy == NameIndexStrategy::hash_fnv, std::array<BucketT, TableCap>,
      std::conditional_t<
          (Strategy == NameIndexStrategy::sorted_binary ||
           Strategy == NameIndexStrategy::linear),
          std::array<std::uint32_t, kLinearSize>,
          std::array<std::uint32_t, 1>>>;

  ArrayT buckets{};
  std::uint32_t fnv_seed = 0;

  constexpr StaticIndexView view() const noexcept {
    return StaticIndexView{
        static_cast<const void*>(buckets.data()),
        static_cast<std::uint32_t>(Active),
        static_cast<std::uint32_t>(TableCap > 0 ? TableCap - 1U : 0U),
        fnv_seed,
        Strategy,
        (N < 255U),
    };
  }
};

/// ONE unified compile-time plan builder shared by `RecordReader`, `NameIndex`,
/// `Literal`, `EnumIndex`, `TaggedUnion`, `FieldVariant`, and `ExtraFields`.
template <std::size_t N, std::size_t LinearThreshold = 5U,
          std::size_t MaxClusterCap = 12U>
struct StaticIndexPlan {
  static constexpr std::size_t kTableCap =
      (N >= LinearThreshold && N < 0x00FFFFFFU)
          ? (N <= 1024U ? std::bit_ceil(N * 4U) : std::bit_ceil(N * 2U))
          : std::size_t{1};
  using BucketT = std::conditional_t<(N < 255U), std::uint16_t, std::uint32_t>;
  static constexpr std::uint32_t kEmptyIdx =
      (N < 255U) ? 0xFFU : 0x00FFFFFFU;
  static constexpr unsigned kTagShift = (N < 255U) ? 8U : 24U;
  static constexpr std::size_t kArrN = N > 0 ? N : 1U;

  NameIndexStrategy strategy = NameIndexStrategy::empty;
  std::size_t active = 0;
  std::array<BucketT, kTableCap> hash_table{};
  std::array<std::uint32_t, kArrN> order{};
  std::uint32_t fnv_seed = 0;
  std::size_t build_probes = 0;
  std::size_t max_cluster = 0;

  static constexpr StaticIndexPlan build(
      const std::array<std::string_view, N>& names,
      const std::array<std::uint32_t, kArrN>& active_indices,
      const std::size_t active_count,
      const std::array<std::uint32_t, kArrN>* precomputed_fnv =
          nullptr) noexcept {
    StaticIndexPlan plan{};
    plan.active = active_count;
    if constexpr (N == 0) {
      return plan;
    } else {
      if (active_count == 0) {
        plan.strategy = NameIndexStrategy::empty;
        return plan;
      }
      if constexpr (N < LinearThreshold || N >= 0x00FFFFFFU) {
        plan.strategy = NameIndexStrategy::linear;
        for (std::size_t i = 0; i < active_count; ++i) {
          plan.order[i] = active_indices[i];
        }
        return plan;
      } else {
        if (active_count < LinearThreshold) {
          plan.strategy = NameIndexStrategy::linear;
          for (std::size_t i = 0; i < active_count; ++i) {
            plan.order[i] = active_indices[i];
          }
          return plan;
        }

        std::array<std::uint32_t, N> base_fnv{};
        if (precomputed_fnv != nullptr) {
          for (std::size_t u = 0; u < active_count; ++u) {
            base_fnv[u] = (*precomputed_fnv)[active_indices[u]];
          }
        } else {
          for (std::size_t u = 0; u < active_count; ++u) {
            base_fnv[u] =
                name_index_detail::fnv1a_32_raw(names[active_indices[u]]);
          }
        }

        // Evaluate up to 4 seeds (2 for wide N > 256 to keep constexpr step
        // counts low) and pick the lowest max_cluster / total_probes table.
        constexpr std::array<std::uint32_t, 4> kSeeds{
            0U, 0x9E3779B9U, 0x85EBCA77U, 0xC2B2AE3DU};
        constexpr std::size_t kSeedLimit = (N <= 256U) ? 4U : 2U;
        bool have_best = false;
        for (std::size_t s = 0; s < kSeedLimit; ++s) {
          const std::uint32_t seed = kSeeds[s];
          std::array<std::uint32_t, N> fnv_hashes{};
          for (std::size_t u = 0; u < active_count; ++u) {
            fnv_hashes[u] = name_index_detail::fmix32(base_fnv[u] ^ seed);
          }
          const auto built =
              name_index_detail::try_build_open_table<kTableCap, BucketT>(
                  active_indices, active_count, fnv_hashes, kEmptyIdx,
                  kTagShift, MaxClusterCap);
          if (built.succeeded &&
              (!have_best || built.max_cluster < plan.max_cluster ||
               (built.max_cluster == plan.max_cluster &&
                built.total_probes < plan.build_probes))) {
            have_best = true;
            plan.strategy = NameIndexStrategy::hash_fnv;
            plan.hash_table = built.table;
            plan.fnv_seed = seed;
            plan.build_probes = built.total_probes;
            plan.max_cluster = built.max_cluster;
            if (plan.max_cluster <= 2U) break;
          }
        }
        if (have_best) return plan;

        const auto sorted = name_index_detail::sort_subset_indices(
            names, active_indices, active_count);
        for (std::size_t i = 0; i < active_count; ++i) {
          plan.order[i] = sorted[i];
        }
        plan.strategy = NameIndexStrategy::sorted_binary;
        return plan;
      }
    }
  }

  /// Convenience builder for unique record field arrays with an optional
  /// skipped `extra_index`.
  static constexpr StaticIndexPlan build_record(
      const std::array<std::string_view, N>& names,
      const std::size_t extra_index) noexcept {
    std::array<std::uint32_t, kArrN> active_indices{};
    std::size_t count = 0;
    for (std::size_t i = 0; i < N; ++i) {
      if (i != extra_index) {
        active_indices[count++] = static_cast<std::uint32_t>(i);
      }
    }
    return build(names, active_indices, count, nullptr);
  }
};

template <std::size_t N, std::size_t Active, std::size_t Cap,
          NameIndexStrategy Strategy, class PlanT>
consteval auto materialize_static_index(const PlanT& plan) noexcept {
  StaticIndexStorage<N, Active, Cap, Strategy> storage{};
  storage.fnv_seed = plan.fnv_seed;
  if constexpr (Strategy == NameIndexStrategy::hash_fnv) {
    storage.buckets = plan.hash_table;
  } else if constexpr (Strategy == NameIndexStrategy::sorted_binary ||
                       Strategy == NameIndexStrategy::linear) {
    for (std::size_t i = 0; i < Active; ++i) {
      storage.buckets[i] = plan.order[i];
    }
  }
  return storage;
}

/// ONE unified lookup implementation over any pure-`.rodata` `StaticIndexView`.
/// `WithStats == false` compiles with zero instrumentation overhead;
/// `WithStats == true` instruments the exact same probe/compare loop.
template <bool WithStats = false, class GetName>
RFL_ALWAYS_INLINE std::uint32_t lookup_static_index(
    const StaticIndexView& view, const std::string_view key,
    GetName&& get_name, NameLookupStats* stats = nullptr) noexcept {
  if constexpr (WithStats) {
    stats->strategy = view.strategy;
  }
  if (view.strategy == NameIndexStrategy::hash_fnv) [[likely]] {
    const std::uint32_t h =
        name_index_detail::fnv1a_32_mixed(key, view.fnv_seed);
    const std::uint8_t tag = static_cast<std::uint8_t>(h >> 24);
    std::size_t bucket = static_cast<std::size_t>(h & view.table_mask);
    if (view.narrow_buckets) [[likely]] {
      const auto* tbl = static_cast<const std::uint16_t*>(view.buckets);
      for (;;) {
        if constexpr (WithStats) ++stats->probes;
        const std::uint32_t packed = tbl[bucket];
        const std::uint32_t idx = packed & 0xFFU;
        if (idx == 0xFFU) return StaticIndexView::kNotFound;
        if (static_cast<std::uint8_t>(packed >> 8U) == tag) [[likely]] {
          if constexpr (WithStats) ++stats->key_comparisons;
          if (name_index_detail::key_eq(key, get_name(idx))) {
            return idx;
          }
        }
        bucket = (bucket + 1U) & view.table_mask;
      }
    } else {
      const auto* tbl = static_cast<const std::uint32_t*>(view.buckets);
      for (;;) {
        if constexpr (WithStats) ++stats->probes;
        const std::uint32_t packed = tbl[bucket];
        const std::uint32_t idx = packed & 0x00FFFFFFU;
        if (idx == 0x00FFFFFFU) return StaticIndexView::kNotFound;
        if (static_cast<std::uint8_t>(packed >> 24U) == tag) [[likely]] {
          if constexpr (WithStats) ++stats->key_comparisons;
          if (name_index_detail::key_eq(key, get_name(idx))) {
            return idx;
          }
        }
        bucket = (bucket + 1U) & view.table_mask;
      }
    }
  }
  switch (view.strategy) {
    case NameIndexStrategy::empty:
      return StaticIndexView::kNotFound;
    case NameIndexStrategy::linear: {
      const auto* order = static_cast<const std::uint32_t*>(view.buckets);
      for (std::uint32_t u = 0; u < view.count; ++u) {
        if constexpr (WithStats) {
          ++stats->probes;
          ++stats->key_comparisons;
        }
        const std::uint32_t idx = order[u];
        if (name_index_detail::key_eq(key, get_name(idx))) {
          return idx;
        }
      }
      return StaticIndexView::kNotFound;
    }
    case NameIndexStrategy::sorted_binary: {
      const auto* order = static_cast<const std::uint32_t*>(view.buckets);
      std::size_t lo = 0;
      std::size_t hi = view.count;
      while (lo < hi) {
        if constexpr (WithStats) {
          ++stats->probes;
          ++stats->key_comparisons;
        }
        const std::size_t mid = lo + ((hi - lo) >> 1);
        const std::uint32_t idx = order[mid];
        const int cmp = name_index_detail::compare_keys(key, get_name(idx));
        if (cmp == 0) return idx;
        if (cmp < 0)
          hi = mid;
        else
          lo = mid + 1;
      }
      return StaticIndexView::kNotFound;
    }
    case NameIndexStrategy::hash_fnv:
      break;
  }
  return StaticIndexView::kNotFound;
}

/// Shared non-templated lookup over any `StaticIndexView` backed by a
/// `NameEntry` array — zero per-DTO `.text` across all `NameIndex` callers.
template <bool WithStats = false>
inline std::uint32_t lookup_entry_index(const StaticIndexView& view,
                                        const NameEntry* entries,
                                        const std::string_view key,
                                        NameLookupStats* stats = nullptr) noexcept {
  const std::uint32_t idx = lookup_static_index<WithStats>(
      view, key,
      [entries](const std::uint32_t i) noexcept -> std::string_view {
        return entries[i].name;
      },
      stats);
  return idx == StaticIndexView::kNotFound ? StaticIndexView::kNotFound
                                           : entries[idx].value;
}

/// Format-neutral compile-time static name-to-index table backed by the ONE
/// unified `StaticIndexPlan` / `StaticIndexStorage` / `lookup_entry_index`.
template <class Provider, std::size_t LinearThreshold = 5U,
          std::size_t MaxClusterCap = 12U>
struct NameIndex {
  static constexpr std::size_t kN = Provider::kEntryCount;
  static constexpr std::uint32_t kNotFound = StaticIndexView::kNotFound;

 private:
  using PlanT = StaticIndexPlan<kN, LinearThreshold, MaxClusterCap>;

  static constexpr PlanT kPlan = []() constexpr {
    std::array<std::string_view, kN> names{};
    for (std::size_t i = 0; i < kN; ++i) {
      names[i] = Provider::kEntries[i].name;
    }
    const auto unique = name_index_detail::deduplicate_keys<kN>(names);
    return PlanT::build(names, unique.indices, unique.count, &unique.raw_fnv);
  }();

  static constexpr auto kStorage =
      materialize_static_index<kN, kPlan.active, PlanT::kTableCap,
                               kPlan.strategy>(kPlan);

 public:
  static constexpr NameIndexStrategy kStrategy = kPlan.strategy;
  static constexpr std::size_t kKeyCount = kPlan.active;
  static constexpr std::size_t kHashTableCap = PlanT::kTableCap;
  static constexpr std::size_t kBuildProbes = kPlan.build_probes;
  static constexpr std::size_t kMaxCluster = kPlan.max_cluster;
  static constexpr StaticIndexView kView = kStorage.view();

  static std::uint32_t find(const std::string_view key) noexcept {
    return lookup_entry_index<false>(kView, Provider::kEntries.data(), key);
  }

  static std::uint32_t find_with_stats(const std::string_view key,
                                       NameLookupStats& stats) noexcept {
    return lookup_entry_index<true>(kView, Provider::kEntries.data(), key,
                                    &stats);
  }

  static bool contains(const std::string_view key) noexcept {
    return find(key) != kNotFound;
  }
};

}  // namespace rfl::internal

#endif  // RFL_INTERNAL_NAMEINDEX_HPP_
