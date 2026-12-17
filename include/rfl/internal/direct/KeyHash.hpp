#ifndef RFL_INTERNAL_DIRECT_KEYHASH_HPP_
#define RFL_INTERNAL_DIRECT_KEYHASH_HPP_

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <type_traits>

#include "../../TaggedUnion.hpp"
#include "../../named_tuple_t.hpp"
#include "../DirectFieldNames.hpp"
#include "../StringLiteral.hpp"
#include "../always_inline.hpp"
#include "../bind_to_tuple.hpp"
#include "../tag_t.hpp"
#include "StructMeta.hpp"
#include "TypeTraits.hpp"

namespace rfl::internal::direct {

template <std::size_t _n>
constexpr bool direct_names_contain(
    const std::array<std::string_view, _n>& _names,
    const std::string_view _target) noexcept {
  for (std::size_t i = 0; i < _n; ++i) {
    if (_names[i] == _target) return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// Compile-time & runtime key hashing, fast key equality & tag lookup
// ---------------------------------------------------------------------------

RFL_ALWAYS_INLINE constexpr std::uint32_t fnv1a_32(
    const std::string_view _s) noexcept {
  std::uint32_t h = 2166136261U;
  for (const char c : _s) {
    h ^= static_cast<std::uint8_t>(c);
    h *= 16777619U;
  }
  return h;
}

/// O(1) 4-instruction word key hash (first 4B + last 4B + mid byte + length).
/// Verified collision-free per struct at consteval time; falls back to
/// `fnv1a_32` if any two keys in the same struct collide.
RFL_ALWAYS_INLINE constexpr std::uint32_t word_key_hash(
    const std::string_view _s) noexcept {
  const std::size_t n = _s.size();
  std::uint32_t h = static_cast<std::uint32_t>(n) * 0x9E3779B1U;
  if (n >= 4) {
    std::uint32_t w0 = 0;
    std::uint32_t w1 = 0;
    if (std::is_constant_evaluated() ||
        std::endian::native != std::endian::little) {
      w0 =
          static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[0])) |
          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[1])) << 8) |
          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[2])) << 16) |
          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[3])) << 24);
      w1 = static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[n - 4])) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[n - 3]))
            << 8) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[n - 2]))
            << 16) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[n - 1]))
            << 24);
    } else {
      std::memcpy(&w0, _s.data(), 4);
      std::memcpy(&w1, _s.data() + n - 4, 4);
    }
    h ^= w0 * 0x85EBCA77U;
    h ^= w1 * 0xC2B2AE3DU;
    h ^= static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[n >> 1])) *
         0x27D4EB2FU;
  } else if (n > 0) {
    h ^= static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[0])) *
         0x85EBCA77U;
    h ^= static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[n - 1])) *
         0xC2B2AE3DU;
  }
  return h ^ (h >> 16);
}

template <std::size_t _n>
constexpr std::array<std::uint32_t, _n> compute_field_hashes(
    const std::array<std::string_view, _n>& _names) noexcept {
  std::array<std::uint32_t, _n> out{};
  for (std::size_t i = 0; i < _n; ++i) out[i] = fnv1a_32(_names[i]);
  return out;
}

template <std::size_t _n>
constexpr std::array<std::uint32_t, _n> compute_word_field_hashes(
    const std::array<std::string_view, _n>& _names) noexcept {
  std::array<std::uint32_t, _n> out{};
  for (std::size_t i = 0; i < _n; ++i) out[i] = word_key_hash(_names[i]);
  return out;
}

template <std::size_t _n>
constexpr bool field_hashes_unique(const std::array<std::uint32_t, _n>& _hashes,
                                   const int _pos_extra) noexcept {
  for (std::size_t i = 0; i < _n; ++i) {
    if (static_cast<int>(i) == _pos_extra) continue;
    for (std::size_t j = i + 1; j < _n; ++j) {
      if (static_cast<int>(j) == _pos_extra) continue;
      if (_hashes[i] == _hashes[j]) return false;
    }
  }
  return true;
}

template <std::size_t _kMaxLen = 65535U>
RFL_ALWAYS_INLINE bool fast_key_eq(const char* const _a, const char* const _b,
                                   const std::size_t _len) noexcept {
  if (_len <= 16U) [[likely]] {
    if constexpr (_kMaxLen >= 8U) {
      if (_len >= 8U) {
        std::uint64_t a0, b0, a1, b1;
        std::memcpy(&a0, _a, 8);
        std::memcpy(&b0, _b, 8);
        std::memcpy(&a1, _a + _len - 8U, 8);
        std::memcpy(&b1, _b + _len - 8U, 8);
        return ((a0 ^ b0) | (a1 ^ b1)) == 0ULL;
      }
    }
    if constexpr (_kMaxLen >= 4U) {
      if (_len >= 4U) {
        std::uint32_t a0, b0, a1, b1;
        std::memcpy(&a0, _a, 4);
        std::memcpy(&b0, _b, 4);
        std::memcpy(&a1, _a + _len - 4U, 4);
        std::memcpy(&b1, _b + _len - 4U, 4);
        return ((a0 ^ b0) | (a1 ^ b1)) == 0U;
      }
    }
  }
  if (_len == 0U) return true;
  return std::memcmp(_a, _b, _len) == 0;
}

template <class CleanAlt, rfl::internal::StringLiteral _disc,
          bool _kUseDirectNames>
inline constexpr bool tagged_union_owns_disc_v = []() consteval {
  if constexpr (_kUseDirectNames) {
    using RawNames =
        rfl::internal::DirectFieldNames<CleanAlt,
                                        rfl::internal::DirectCasePipeline<>>;
    return direct_names_contain(RawNames::names_, _disc.string_view());
  } else {
    return rfl::named_tuple_t<CleanAlt>::Names::template contains<_disc>();
  }
}();

/// Format-agnostic consteval open-addressed `.rodata` key hash table keyed
/// solely by `(CleanS, CasePipeline)` so identical structs share one matcher
/// across all formats and all non-casing processor packs.
template <class CleanS, class CasePipeline>
struct StructKeyTable {
  using FlatList = flattened_field_type_list_t<CleanS>;
  using ExtraInfo = extra_fields_info<FlatList>;
  using Names = rfl::internal::DirectFieldNames<CleanS, CasePipeline>;
  static constexpr std::size_t kN =
      rfl::internal::direct_flattened_field_count_v<CleanS>;
  static constexpr int kPosExtra = ExtraInfo::pos_;
  using MaskT = FieldMask<kN>;

  static constexpr MaskT kSkipDeserMask = []() consteval {
    MaskT m = skip_deser_mask_v<FlatList>;
    for (std::size_t i = 0; i < kN; ++i) {
      if (Names::meta_skip_read_[i]) m.set(i);
    }
    return m;
  }();

  static constexpr std::size_t kMaxKeyLen = []() consteval {
    std::size_t mx = 0;
    for (std::size_t i = 0; i < kN; ++i) {
      if (static_cast<int>(i) == kPosExtra) continue;
      if (Names::names_[i].size() > mx) mx = Names::names_[i].size();
    }
    return mx;
  }();

  // Power-of-2 open-addressed `.rodata` hash table (<= 25% load for <=64
  // fields, <= 50% for 65..128 fields; <= 512 B total per struct). Storing a
  // 1-byte high-hash tag skips the Names::names_[] load + memcmp on collisions.
  struct HashSlot {
    std::uint8_t idx = 0xFFU;
    std::uint8_t tag = 0U;
  };
  static constexpr std::uint8_t kEmptySlot = 0xFFU;
  static constexpr bool kUseHashTable = (kN >= 5U);
  static constexpr auto kWordHashes = compute_word_field_hashes(Names::names_);
  static constexpr bool kUseWordHash =
      kUseHashTable && (std::endian::native == std::endian::little) &&
      field_hashes_unique(kWordHashes, kPosExtra);
  static constexpr auto kHashes =
      kUseWordHash ? kWordHashes : compute_field_hashes(Names::names_);
  static constexpr std::size_t kTableCap =
      !kUseHashTable
          ? std::size_t{1}
          : (kN <= 64U ? std::bit_ceil(kN * 4U) : std::bit_ceil(kN * 2U));
  static constexpr std::size_t kTableMask = kTableCap - 1U;

  static constexpr std::array<HashSlot, kTableCap> kHashTable = []() consteval {
    std::array<HashSlot, kTableCap> tbl{};
    if constexpr (kUseHashTable) {
      for (std::size_t i = 0; i < kN; ++i) {
        if (static_cast<int>(i) == kPosExtra) continue;
        const std::uint32_t h = kHashes[i];
        std::size_t slot = static_cast<std::size_t>(h) & kTableMask;
        while (tbl[slot].idx != kEmptySlot) {
          slot = (slot + 1U) & kTableMask;
        }
        tbl[slot] = HashSlot{static_cast<std::uint8_t>(i),
                             static_cast<std::uint8_t>(h >> 24)};
      }
    }
    return tbl;
  }();

  RFL_ALWAYS_INLINE static int match_key(const std::string_view _ksv) noexcept {
    if constexpr (kUseHashTable) {
      const std::uint32_t h =
          kUseWordHash ? word_key_hash(_ksv) : fnv1a_32(_ksv);
      const std::uint8_t tag = static_cast<std::uint8_t>(h >> 24);
      std::size_t slot = static_cast<std::size_t>(h) & kTableMask;
      for (;;) {
        const HashSlot entry = kHashTable[slot];
        if (entry.idx == kEmptySlot) return -1;
        if (entry.tag == tag) [[likely]] {
          const std::string_view kn = Names::names_[entry.idx];
          if (_ksv.size() == kn.size() &&
              fast_key_eq<kMaxKeyLen>(_ksv.data(), kn.data(), kn.size())) {
            return static_cast<int>(entry.idx);
          }
        }
        slot = (slot + 1U) & kTableMask;
      }
    } else {
      for (std::size_t i = 0; i < kN; ++i) {
        if (static_cast<int>(i) == kPosExtra) continue;
        const std::string_view kn = Names::names_[i];
        if (_ksv.size() == kn.size() &&
            fast_key_eq<kMaxKeyLen>(_ksv.data(), kn.data(), kn.size())) {
          return static_cast<int>(i);
        }
      }
      return -1;
    }
  }

  /// Out-of-line function-pointer entry for cold key lookup so taking its
  /// address never inhibits inlining `match_key()` on the hot path.
  static int match_key_fn(const std::string_view _ksv) noexcept {
    return match_key(_ksv);
  }
};

template <class... TagLiterals>
struct TaggedUnionTagLookup {
  struct TagGroup {
    const std::string_view* data;
    std::size_t size;
  };
  struct Entry {
    std::string_view name;
    int alt;
  };

  static constexpr std::size_t total_tags_ =
      (std::size_t{0} + ... + DirectLiteralStrings<TagLiterals>::count_);
  static constexpr std::array<TagGroup, sizeof...(TagLiterals)> groups_ = {
      TagGroup{DirectLiteralStrings<TagLiterals>::data_,
               DirectLiteralStrings<TagLiterals>::count_}...};

  static constexpr std::array<Entry, total_tags_> make_sorted_table() noexcept {
    std::array<Entry, total_tags_> tbl{};
    std::size_t pos = 0;
    for (std::size_t alt = 0; alt < groups_.size(); ++alt) {
      for (std::size_t j = 0; j < groups_[alt].size; ++j) {
        tbl[pos++] = Entry{groups_[alt].data[j], static_cast<int>(alt)};
      }
    }
    for (std::size_t i = 1; i < total_tags_; ++i) {
      const Entry key = tbl[i];
      std::size_t j = i;
      while (j > 0 && tbl[j - 1].name > key.name) {
        tbl[j] = tbl[j - 1];
        --j;
      }
      tbl[j] = key;
    }
    return tbl;
  }

  static constexpr auto sorted_table_ = make_sorted_table();

  static constexpr bool has_duplicates() noexcept {
    for (std::size_t i = 1; i < total_tags_; ++i) {
      if (sorted_table_[i].name == sorted_table_[i - 1].name) return true;
    }
    return false;
  }

  static constexpr int find(const std::string_view _sv) noexcept {
    if constexpr (total_tags_ == 0) {
      return -1;
    } else if constexpr (total_tags_ <= 12) {
      for (std::size_t i = 0; i < total_tags_; ++i) {
        if (sorted_table_[i].name == _sv) return sorted_table_[i].alt;
      }
      return -1;
    } else {
      std::size_t lo = 0;
      std::size_t hi = total_tags_;
      while (lo < hi) {
        const std::size_t mid = lo + (hi - lo) / 2;
        const int cmp = sorted_table_[mid].name.compare(_sv);
        if (cmp == 0) return sorted_table_[mid].alt;
        if (cmp < 0) {
          lo = mid + 1;
        } else {
          hi = mid;
        }
      }
      return -1;
    }
  }
};

template <class T>
struct TaggedUnionInfo;

template <rfl::internal::StringLiteral _disc, class... Alts>
struct TaggedUnionInfo<TaggedUnion<_disc, Alts...>> {
  static constexpr auto kDisc = _disc;
  using AltsList = rfl::internal::MemberTypeList<Alts...>;
  using Lookup = TaggedUnionTagLookup<
      std::remove_cvref_t<rfl::internal::tag_t<_disc, Alts>>...>;
  static constexpr std::size_t kNumAlts = sizeof...(Alts);
};

}  // namespace rfl::internal::direct

#endif
