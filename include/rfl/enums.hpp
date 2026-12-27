#ifndef RFL_ENUMS_HPP_
#define RFL_ENUMS_HPP_

#include <array>
#include <charconv>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "EnumNames.hpp"
#include "Processors.hpp"
#include "Result.hpp"
#include "TransformEnumNames.hpp"
#include "internal/CleanAsciiStringView.hpp"
#include "internal/enum_name_transform_v.hpp"
#include "internal/enums/EnumIndex.hpp"
#include "internal/enums/from_string.hpp"
#include "internal/enums/get_enum_names.hpp"
#include "internal/enums/get_enum_range.hpp"
#include "internal/enums/is_flag_enum.hpp"
#include "internal/enums/to_string.hpp"
#include "internal/exceptions.hpp"
#include "internal/strings/strings.hpp"

namespace rfl {

// Returns a named tuple mapping names of enumerators of the given enum type to
// their values.
template <class EnumType>
auto get_enumerators() {
  return internal::enums::names_to_enumerator_named_tuple(
      internal::enums::get_enum_names<EnumType>());
}

// Returns a named tuple mapping names of enumerators of the given enum type to
// their underlying values.
template <class EnumType>
auto get_underlying_enumerators() {
  return internal::enums::names_to_underlying_enumerator_named_tuple(
      internal::enums::get_enum_names<EnumType>());
}

// Returns an std::array containing pairs of enumerator names (as
// std::string_view) and values (uses EnumEntries<E> directly without
// instantiating Literal<StringLiteral...>).
template <class EnumType>
constexpr auto get_enumerator_array() {
  using Entries = internal::enums::EnumEntries<EnumType>;
  std::array<std::pair<std::string_view, EnumType>, Entries::kEntryCount> out{};
  for (std::size_t i = 0; i < Entries::kEntryCount; ++i) {
    out[i] = {Entries::name_at(i), Entries::value_at(i)};
  }
  return out;
}

// Returns an std::array containing pairs of enumerator names (as
// std::string_view) and underlying values.
template <class EnumType>
constexpr auto get_underlying_enumerator_array() {
  using Entries = internal::enums::EnumEntries<EnumType>;
  using Underlying = std::underlying_type_t<EnumType>;
  std::array<std::pair<std::string_view, Underlying>, Entries::kEntryCount>
      out{};
  for (std::size_t i = 0; i < Entries::kEntryCount; ++i) {
    out[i] = {Entries::name_at(i),
              static_cast<Underlying>(Entries::value_at(i))};
  }
  return out;
}

// Returns the range of the given enum type as a pair of the minimum and maximum
template <class EnumType>
constexpr auto get_enum_range() {
  return internal::enums::get_enum_range<EnumType>();
}

namespace internal {

enum class EnumWireNameLookupStatus : std::uint8_t {
  not_found = 0,
  found = 1,
  ambiguous = 2,
};

/// Non-template O(1) wire-name & underlying-key lookup core shared across all
/// `TransformedEnumCache<E, _transform>` instantiations (eliminates per-enum
/// open-addressed hash-table codegen while keeping O(1) lookup, precomputed
/// ambiguity, dense span <= 256 table, and `all_clean_ascii` speed intact).
struct EnumWireTable {
  static constexpr std::uint32_t kAmbiguousBit = std::uint32_t{1} << 31U;
  static constexpr std::uint32_t kIndexMask = kAmbiguousBit - 1U;
  static constexpr std::uint32_t kNotFound = ~std::uint32_t{0};
  static constexpr std::uint64_t kMaxDenseSpan = 256ULL;

  struct Entry {
    std::string_view wire;
    std::uint64_t key;
  };

  std::vector<Entry> entries;
  std::vector<std::uint32_t> name_buckets;
  std::vector<std::uint32_t> val_table;
  std::uint64_t dense_min = 0ULL;
  std::uint64_t dense_span = 0ULL;
  bool use_dense_values = false;
  bool all_clean_ascii = true;

  static std::uint64_t hash_u64(std::uint64_t _x) noexcept {
    _x ^= _x >> 30U;
    _x *= 0xbf58476d1ce4e5b9ULL;
    _x ^= _x >> 27U;
    _x *= 0x94d049bb133111ebULL;
    _x ^= _x >> 31U;
    return _x;
  }

  static std::size_t next_pow2(const std::size_t _min_cap) noexcept {
    std::size_t cap = 8U;
    while (cap < _min_cap) {
      cap <<= 1U;
    }
    return cap;
  }

  std::vector<std::uint32_t> build(std::vector<Entry>&& _entries) {
    entries = std::move(_entries);
    std::vector<std::uint32_t> unique_indices;
    if (entries.empty()) {
      return unique_indices;
    }

    for (const auto& e : entries) {
      if (!is_clean_ascii_json_sv(e.wire)) {
        all_clean_ascii = false;
        break;
      }
    }

    // Build O(1) name -> entry index with precomputed ambiguity AND
    // deduplicated `unique_indices` in a single O(E) pass.
    name_buckets.assign(next_pow2(entries.size() * 2U), 0U);
    unique_indices.reserve(entries.size());
    const std::size_t nmask = name_buckets.size() - 1U;
    for (std::size_t i = 0U; i < entries.size(); ++i) {
      const auto& e = entries[i];
      std::size_t bucket =
          static_cast<std::size_t>(name_index_detail::fnv1a_32_mixed(e.wire)) &
          nmask;
      while (name_buckets[bucket] != 0U) {
        const std::uint32_t existing_idx =
            (name_buckets[bucket] & kIndexMask) - 1U;
        if (name_index_detail::key_eq(entries[existing_idx].wire, e.wire)) {
          if (entries[existing_idx].key != e.key) {
            name_buckets[bucket] |= kAmbiguousBit;
          }
          break;
        }
        bucket = (bucket + 1U) & nmask;
      }
      if (name_buckets[bucket] == 0U) {
        name_buckets[bucket] = static_cast<std::uint32_t>(i + 1U);
        unique_indices.push_back(static_cast<std::uint32_t>(i));
      }
    }

    // Build O(1) ordered-key -> entry index (dense direct array when span <=
    // 256, else open-addressed hash table; first entry wins).
    std::uint64_t min_k = entries[0].key;
    std::uint64_t max_k = min_k;
    for (std::size_t i = 1U; i < entries.size(); ++i) {
      if (entries[i].key < min_k) min_k = entries[i].key;
      if (entries[i].key > max_k) max_k = entries[i].key;
    }
    const std::uint64_t span = max_k - min_k;
    if (span <= kMaxDenseSpan) {
      use_dense_values = true;
      dense_min = min_k;
      dense_span = span;
      val_table.assign(static_cast<std::size_t>(span) + 1U, 0U);
      for (std::size_t i = 0U; i < entries.size(); ++i) {
        const std::size_t ofs = static_cast<std::size_t>(entries[i].key - min_k);
        if (val_table[ofs] == 0U) {
          val_table[ofs] = static_cast<std::uint32_t>(i + 1U);
        }
      }
    } else {
      use_dense_values = false;
      val_table.assign(next_pow2(entries.size() * 2U), 0U);
      const std::size_t vmask = val_table.size() - 1U;
      for (std::size_t i = 0U; i < entries.size(); ++i) {
        const std::uint64_t k = entries[i].key;
        std::size_t bucket = static_cast<std::size_t>(hash_u64(k)) & vmask;
        while (val_table[bucket] != 0U) {
          if (entries[val_table[bucket] - 1U].key == k) {
            break;
          }
          bucket = (bucket + 1U) & vmask;
        }
        if (val_table[bucket] == 0U) {
          val_table[bucket] = static_cast<std::uint32_t>(i + 1U);
        }
      }
    }
    return unique_indices;
  }

  EnumWireNameLookupStatus find_index_by_name(
      const std::string_view _name, std::uint32_t& _idx_out) const noexcept {
    if (name_buckets.empty()) [[unlikely]] {
      return EnumWireNameLookupStatus::not_found;
    }
    const std::size_t nmask = name_buckets.size() - 1U;
    std::size_t bucket =
        static_cast<std::size_t>(name_index_detail::fnv1a_32_mixed(_name)) &
        nmask;
    while (name_buckets[bucket] != 0U) {
      const std::uint32_t raw = name_buckets[bucket];
      const std::uint32_t idx = (raw & kIndexMask) - 1U;
      if (name_index_detail::key_eq(entries[idx].wire, _name)) {
        if ((raw & kAmbiguousBit) != 0U) [[unlikely]] {
          return EnumWireNameLookupStatus::ambiguous;
        }
        _idx_out = idx;
        return EnumWireNameLookupStatus::found;
      }
      bucket = (bucket + 1U) & nmask;
    }
    return EnumWireNameLookupStatus::not_found;
  }

  std::uint32_t find_index_by_key(const std::uint64_t _key) const noexcept {
    if (val_table.empty()) [[unlikely]] {
      return kNotFound;
    }
    if (use_dense_values) {
      const std::uint64_t ofs = _key - dense_min;
      if (ofs <= dense_span) [[likely]] {
        const std::uint32_t idx1 = val_table[static_cast<std::size_t>(ofs)];
        if (idx1 != 0U) [[likely]] {
          return idx1 - 1U;
        }
      }
      return kNotFound;
    }
    const std::size_t vmask = val_table.size() - 1U;
    std::size_t bucket = static_cast<std::size_t>(hash_u64(_key)) & vmask;
    while (val_table[bucket] != 0U) {
      const std::uint32_t idx = val_table[bucket] - 1U;
      if (entries[idx].key == _key) {
        return idx;
      }
      bucket = (bucket + 1U) & vmask;
    }
    return kNotFound;
  }
};

/// Thin per-`(EnumType, EnumNameTransform)` owner delegating O(1) lookup and
/// ambiguity tracking to the non-template `EnumWireTable`.
template <class EnumType, EnumNameTransform _transform>
struct TransformedEnumCache {
  using E = std::remove_cvref_t<EnumType>;
  using RawU = std::underlying_type_t<E>;

  std::vector<std::pair<std::string, E>> all_entries;
  std::vector<std::pair<std::string, E>> unique_entries;
  EnumWireTable table;
  bool all_clean_ascii = true;

  TransformedEnumCache(const TransformedEnumCache&) = delete;
  TransformedEnumCache& operator=(const TransformedEnumCache&) = delete;
  TransformedEnumCache(TransformedEnumCache&&) = delete;
  TransformedEnumCache& operator=(TransformedEnumCache&&) = delete;

  static constexpr std::uint64_t to_key(const E _v) noexcept {
    if constexpr (std::is_signed_v<RawU>) {
      return static_cast<std::uint64_t>(
                 static_cast<std::int64_t>(static_cast<RawU>(_v))) ^
             (std::uint64_t{1} << 63U);
    } else {
      return static_cast<std::uint64_t>(static_cast<RawU>(_v));
    }
  }

  TransformedEnumCache() {
    using Entries = internal::enums::EnumEntries<E>;
    const auto overrides = get_enum_overrides<E>();
    all_entries.reserve(Entries::kEntryCount + overrides.size());
    if constexpr (HasEnumOverridesFn<E> || HasEnumOverridesVar<E>) {
      if (!overrides.empty()) {
        struct OverrideSlot {
          std::uint64_t key = 0U;
          std::string_view wire{};
          bool occupied = false;
          bool emitted = false;
        };
        std::size_t cap = 16U;
        const std::size_t need = overrides.size() * 2U + 4U;
        while (cap < need) cap <<= 1U;
        const std::size_t mask = cap - 1U;
        std::vector<OverrideSlot> override_map(cap);
        auto find_slot = [&](const std::uint64_t k) noexcept -> OverrideSlot& {
          std::uint64_t h = k + 0x9e3779b97f4a7c15ULL;
          h = (h ^ (h >> 30U)) * 0xbf58476d1ce4e5b9ULL;
          h = (h ^ (h >> 27U)) * 0x94d049bb133111ebULL;
          std::size_t pos = static_cast<std::size_t>(h ^ (h >> 31U)) & mask;
          while (override_map[pos].occupied && override_map[pos].key != k) {
            pos = (pos + 1U) & mask;
          }
          return override_map[pos];
        };
        for (const auto& [val, wire] : overrides) {
          const auto k = to_key(val);
          auto& slot = find_slot(k);
          if (!slot.occupied) {
            slot.occupied = true;
            slot.key = k;
            slot.wire = wire;
          }
        }
        const decltype(overrides) no_overrides{};
        for (std::size_t i = 0U; i < Entries::kEntryCount; ++i) {
          const auto val = Entries::value_at(i);
          auto& slot = find_slot(to_key(val));
          if (slot.occupied) {
            slot.emitted = true;
            all_entries.emplace_back(std::string(slot.wire), val);
          } else {
            all_entries.emplace_back(
                resolve_enum_wire_name_for_transform<E, _transform>(
                    val, Entries::name_at(i), no_overrides),
                val);
          }
        }
        for (const auto& [val, wire] : overrides) {
          auto& slot = find_slot(to_key(val));
          if (!slot.emitted) {
            slot.emitted = true;
            all_entries.emplace_back(std::string(wire), val);
          }
        }
      }
    }
    if (all_entries.empty()) {
      for (std::size_t i = 0U; i < Entries::kEntryCount; ++i) {
        const auto val = Entries::value_at(i);
        all_entries.emplace_back(
            resolve_enum_wire_name_for_transform<E, _transform>(
                val, Entries::name_at(i), overrides),
            val);
      }
    }
    std::vector<EnumWireTable::Entry> table_entries;
    table_entries.reserve(all_entries.size());
    for (const auto& [wire, val] : all_entries) {
      table_entries.push_back({std::string_view(wire), to_key(val)});
    }
    const auto unique_indices = table.build(std::move(table_entries));
    all_clean_ascii = table.all_clean_ascii;
    unique_entries.reserve(unique_indices.size());
    for (const std::uint32_t idx : unique_indices) {
      unique_entries.push_back(all_entries[idx]);
    }
  }

  EnumWireNameLookupStatus find_by_name(const std::string_view _name,
                                        E& _out) const noexcept {
    std::uint32_t idx = 0U;
    const auto status = table.find_index_by_name(_name, idx);
    if (status == EnumWireNameLookupStatus::found) [[likely]] {
      _out = all_entries[idx].second;
    }
    return status;
  }

  const std::string* find_by_value(const E _val) const noexcept {
    const std::uint32_t idx = table.find_index_by_key(to_key(_val));
    return idx != EnumWireTable::kNotFound ? &all_entries[idx].first : nullptr;
  }
};

template <class EnumType, EnumNameTransform _transform>
const TransformedEnumCache<std::remove_cvref_t<EnumType>, _transform>&
get_cached_enum_wire_cache() {
  using E = std::remove_cvref_t<EnumType>;
  static const TransformedEnumCache<E, _transform> kCache{};
  return kCache;
}

template <class EnumType, EnumNameTransform _transform>
const std::vector<std::pair<std::string, std::remove_cvref_t<EnumType>>>&
get_cached_enum_wire_names_with_transform() {
  using E = std::remove_cvref_t<EnumType>;
  return get_cached_enum_wire_cache<E, _transform>().all_entries;
}

template <class EnumType, EnumNameTransform _transform>
const std::vector<std::pair<std::string, std::remove_cvref_t<EnumType>>>&
get_cached_unique_enum_wire_names_with_transform() {
  using E = std::remove_cvref_t<EnumType>;
  return get_cached_enum_wire_cache<E, _transform>().unique_entries;
}

template <class EnumType, EnumNameTransform _transform>
bool try_enum_to_single_wire_view(const EnumType _enum,
                                  std::string_view& _out) {
  using E = std::remove_cvref_t<EnumType>;
  if constexpr (has_custom_enum_names_for_transform_v<E, _transform>) {
    if (const std::string* wire =
            get_cached_enum_wire_cache<E, _transform>().find_by_value(_enum)) {
      _out = std::string_view(*wire);
      return true;
    }
    return false;
  } else {
    _out = internal::enums::to_string_view(_enum);
    return !_out.empty();
  }
}

template <class EnumType, EnumNameTransform _transform>
std::string_view enum_to_single_wire_view(const EnumType _enum) {
  std::string_view sv;
  return try_enum_to_single_wire_view<EnumType, _transform>(_enum, sv)
             ? sv
             : std::string_view{};
}

template <class EnumType, EnumNameTransform _transform>
std::string enum_to_single_wire_name(const EnumType _enum) {
  using E = std::remove_cvref_t<EnumType>;
  if constexpr (has_custom_enum_names_for_transform_v<E, _transform>) {
    if (const std::string* wire =
            get_cached_enum_wire_cache<E, _transform>().find_by_value(_enum)) {
      return *wire;
    }
    return std::to_string(static_cast<std::underlying_type_t<E>>(_enum));
  } else {
    return internal::enums::to_string(_enum);
  }
}

template <class EnumType, EnumNameTransform _transform>
std::string enum_to_string_with_transform(const EnumType _enum) {
  using E = std::remove_cvref_t<EnumType>;
  if constexpr (internal::enums::is_flag_enum<E>) {
    // Iterates through the enum bit by bit using unsigned arithmetic so
    // negative signed bitflag values (MSB set) terminate cleanly without UB.
    using RawT = std::underlying_type_t<E>;
    using UnsignedT = std::make_unsigned_t<
        std::conditional_t<std::is_same_v<RawT, bool>, unsigned char, RawT>>;
    using WorkT = std::conditional_t<(sizeof(UnsignedT) < sizeof(unsigned int)),
                                     unsigned int, UnsignedT>;
    auto val = static_cast<UnsignedT>(static_cast<RawT>(_enum));
    if (val == 0) {
      return enum_to_single_wire_name<E, _transform>(static_cast<E>(0));
    }
    std::string out;
    bool first = true;
    while (val != 0) {
      const auto bit = static_cast<UnsignedT>(
          val & static_cast<UnsignedT>(static_cast<WorkT>(0) -
                                       static_cast<WorkT>(val)));
      if (!first) {
        out.push_back('|');
      }
      first = false;
      const auto bit_enum = static_cast<E>(static_cast<RawT>(bit));
      std::string_view sv;
      if (try_enum_to_single_wire_view<E, _transform>(bit_enum, sv)) [[likely]] {
        out.append(sv.data(), sv.size());
      } else {
        out.append(std::to_string(static_cast<RawT>(bit_enum)));
      }
      val = static_cast<UnsignedT>(
          val & static_cast<UnsignedT>(val - UnsignedT{1}));
    }
    return out;
  } else {
    return enum_to_single_wire_name<E, _transform>(_enum);
  }
}

template <class EnumType, bool enum_names_only, EnumNameTransform _transform>
Result<std::remove_cvref_t<EnumType>> string_to_enum_with_transform(
    const std::string_view _str) {
  using E = std::remove_cvref_t<EnumType>;
  const auto make_error_msg = [](const std::string_view name) {
    std::string msg = "Invalid enum value: '";
    msg += name;
    msg += "'. Must be one of [";
    const char* sep = "";
    if constexpr (has_custom_enum_names_for_transform_v<E, _transform>) {
      for (const auto& p :
           get_cached_unique_enum_wire_names_with_transform<E, _transform>()) {
        msg += sep;
        msg += p.first;
        sep = ", ";
      }
    } else {
      using Entries = internal::enums::EnumEntries<E>;
      for (std::size_t i = 0; i < Entries::kEntryCount; ++i) {
        msg += sep;
        msg += Entries::name_at(i);
        sep = ", ";
      }
    }
    msg += "].";
    return error(msg);
  };

  const auto cast_numbers_or_names =
      [&](const std::string_view name) -> Result<E> {
    if constexpr (has_custom_enum_names_for_transform_v<E, _transform>) {
      E matched_val{};
      const auto status =
          get_cached_enum_wire_cache<E, _transform>().find_by_name(
              name, matched_val);
      if (status == EnumWireNameLookupStatus::found) [[likely]] {
        return matched_val;
      }
      if (status == EnumWireNameLookupStatus::ambiguous) [[unlikely]] {
        return error("Ambiguous enum value: '" + std::string(name) +
                     "' maps to multiple distinct enumerators.");
      }
    } else {
      const auto r = internal::enums::from_string<E>(name);
      if (r) {
        return *r;
      }
    }
    if constexpr (enum_names_only) {
      return make_error_msg(name);
    } else {
      if (name.empty()) {
        return make_error_msg(name);
      }
      using Underlying = std::underlying_type_t<E>;
      using ParseType = std::conditional_t<
          (sizeof(Underlying) < sizeof(int)), int,
          std::conditional_t<
              std::is_signed_v<Underlying>,
              std::conditional_t<
                  (sizeof(Underlying) <= sizeof(int)), int,
                  std::conditional_t<(sizeof(Underlying) <= sizeof(long)), long,
                                     long long>>,
              std::conditional_t<
                  (sizeof(Underlying) <= sizeof(unsigned int)), unsigned int,
                  std::conditional_t<
                      (sizeof(Underlying) <= sizeof(unsigned long)),
                      unsigned long, unsigned long long>>>>;
      ParseType val{};
      const auto* begin = name.data();
      const auto* end = begin + name.size();
      const auto [ptr, ec] = std::from_chars(begin, end, val);
      if (ec == std::errc{} && ptr == end) {
        return static_cast<E>(val);
      }
      return make_error_msg(name);
    }
  };

  if constexpr (internal::enums::is_flag_enum<E>) {
    using RawT = std::underlying_type_t<E>;
    using UnsignedT = std::make_unsigned_t<
        std::conditional_t<std::is_same_v<RawT, bool>, unsigned char, RawT>>;
    UnsignedT res = 0;
    std::string_view remaining = _str;
    while (true) {
      const auto pos = remaining.find('|');
      const auto token = remaining.substr(0, pos);
      const auto r = cast_numbers_or_names(token);
      if (!r) {
        return r;
      }
      res = static_cast<UnsignedT>(
          res | static_cast<UnsignedT>(static_cast<RawT>(*r)));
      if (pos == std::string_view::npos) {
        break;
      }
      remaining.remove_prefix(pos + 1);
    }
    return static_cast<E>(static_cast<RawT>(res));
  } else {
    return cast_numbers_or_names(_str);
  }
}

template <class EnumType, bool enum_names_only, EnumNameTransform _transform>
Result<std::remove_cvref_t<EnumType>> string_to_enum_with_transform_noexcept(
    const std::string_view _str) noexcept {
#if RFL_HAS_EXCEPTIONS
  try {
#endif
    return string_to_enum_with_transform<EnumType, enum_names_only, _transform>(
        _str);
#if RFL_HAS_EXCEPTIONS
  } catch (const std::exception& e) {
    return error(e.what());
  } catch (...) {
    return error("Unknown exception thrown while parsing enum value.");
  }
#endif
}

}  // namespace internal

// Converts an enum value to its wire string representation, honoring
// `rfl::EnumNames<EnumType>` and any `rfl::TransformEnumNames<...>` processor
// passed in `Ps...`.
template <class EnumType, class... Ps>
std::string enum_to_string(const EnumType _enum) {
  return internal::enum_to_string_with_transform<
      std::remove_cvref_t<EnumType>,
      internal::enum_name_transform_v<Processors<Ps...>>>(_enum);
}

// Returns all declared enumerators (plus any explicit `rfl::EnumNames<E>`
// overrides for values outside the reflected range) paired with their resolved
// wire names.
template <class EnumType, class... Ps>
std::vector<std::pair<std::string, std::remove_cvref_t<EnumType>>>
get_enum_wire_names() {
  return internal::get_cached_enum_wire_names_with_transform<
      std::remove_cvref_t<EnumType>,
      internal::enum_name_transform_v<Processors<Ps...>>>();
}

// Converts a string to a value of the given enum type.
//
// By default, numeric values are accepted in addition to the declared
// enumerator names, even when they do not correspond to a declared
// enumerator (for instance, reading "4" into an enum with values 1, 2 and 3
// will produce the cast value 4). Pass enum_names_only = true (or use the
// EnumNamesOnly processor with a parser) to accept only the declared
// enumerator names instead.
template <class EnumType, bool enum_names_only = false, class... Ps>
Result<std::remove_cvref_t<EnumType>> string_to_enum(
    const std::string_view _str) noexcept {
  return internal::string_to_enum_with_transform_noexcept<
      std::remove_cvref_t<EnumType>, enum_names_only,
      internal::enum_name_transform_v<Processors<Ps...>>>(_str);
}

}  // namespace rfl

#endif  // RFL_ENUMS_HPP_
