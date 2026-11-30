#ifndef RFL_ENUMS_HPP_
#define RFL_ENUMS_HPP_

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "EnumNames.hpp"
#include "Processors.hpp"
#include "Result.hpp"
#include "TransformEnumNames.hpp"
#include "internal/enum_name_transform_v.hpp"
#include "internal/enums/from_string.hpp"
#include "internal/enums/get_enum_names.hpp"
#include "internal/enums/get_enum_range.hpp"
#include "internal/enums/is_flag_enum.hpp"
#include "internal/enums/to_string.hpp"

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
// std::string_view) and values.
template <class EnumType>
constexpr auto get_enumerator_array() {
  return internal::enums::names_to_enumerator_array(
      internal::enums::get_enum_names<EnumType>());
}

// Returns an std::array containing pairs of enumerator names (as
// std::string_view) and underlying values.
template <class EnumType>
constexpr auto get_underlying_enumerator_array() {
  return internal::enums::names_to_underlying_enumerator_array(
      internal::enums::get_enum_names<EnumType>());
}

// Returns the range of the given enum type as a pair of the minimum and maximum
template <class EnumType>
constexpr auto get_enum_range() {
  return internal::enums::get_enum_range<EnumType>();
}

namespace internal {

template <class EnumType>
using unsigned_underlying_t = std::make_unsigned_t<std::conditional_t<
    std::is_same_v<std::underlying_type_t<EnumType>, bool>, unsigned char,
    std::underlying_type_t<EnumType>>>;

template <class Underlying>
inline void append_underlying_decimal(std::string& _out,
                                      const Underlying _val) {
  if constexpr (std::is_same_v<Underlying, bool>) {
    _out.push_back(_val ? '1' : '0');
  } else if constexpr (std::is_signed_v<Underlying>) {
    using IntT = std::conditional_t<(sizeof(Underlying) <= sizeof(int)), int,
                                    long long>;
    char buf[32];
    const auto [ptr, ec] =
        std::to_chars(buf, buf + sizeof(buf), static_cast<IntT>(_val));
    if (ec == std::errc{}) {
      _out.append(buf, static_cast<std::size_t>(ptr - buf));
    }
  } else {
    using UIntT =
        std::conditional_t<(sizeof(Underlying) <= sizeof(unsigned int)),
                           unsigned int, unsigned long long>;
    char buf[32];
    const auto [ptr, ec] =
        std::to_chars(buf, buf + sizeof(buf), static_cast<UIntT>(_val));
    if (ec == std::errc{}) {
      _out.append(buf, static_cast<std::size_t>(ptr - buf));
    }
  }
}

template <class EnumType, EnumNameTransform _transform>
std::vector<std::pair<std::string, std::remove_cvref_t<EnumType>>>
build_enum_wire_names_with_transform() {
  using E = std::remove_cvref_t<EnumType>;
  using Underlying = std::underlying_type_t<E>;
  std::vector<std::pair<std::string, E>> out;
  constexpr auto enumerators = get_enumerator_array<E>();
  if constexpr (has_enum_overrides_v<E>) {
    const auto& sorted_overrides = get_sorted_enum_overrides<E>();
    out.reserve(enumerators.size() + sorted_overrides.size());
    std::vector<std::uint8_t> matched(sorted_overrides.size(), 0);
    for (const auto& [raw_name, val] : enumerators) {
      const auto target = static_cast<Underlying>(val);
      const auto it = std::lower_bound(
          sorted_overrides.begin(), sorted_overrides.end(), target,
          [](const IndexedEnumOverride<E>& _entry, const Underlying _key) {
            return _entry.value < _key;
          });
      if (it != sorted_overrides.end() && it->value == target) {
        matched[static_cast<std::size_t>(it - sorted_overrides.begin())] = 1;
        out.emplace_back(std::string(it->wire), val);
      } else {
        out.emplace_back(
            transform_enum_raw_name_for_transform<E, _transform>(raw_name),
            val);
      }
    }
    std::vector<std::size_t> extra_indices;
    for (std::size_t i = 0; i < sorted_overrides.size(); ++i) {
      if (!matched[i]) {
        extra_indices.push_back(i);
      }
    }
    std::sort(extra_indices.begin(), extra_indices.end(),
              [&sorted_overrides](const std::size_t _a, const std::size_t _b) {
                return sorted_overrides[_a].first_index <
                       sorted_overrides[_b].first_index;
              });
    for (const std::size_t idx : extra_indices) {
      const auto& entry = sorted_overrides[idx];
      out.emplace_back(std::string(entry.wire), static_cast<E>(entry.value));
    }
  } else {
    out.reserve(enumerators.size());
    for (const auto& [raw_name, val] : enumerators) {
      out.emplace_back(
          transform_enum_raw_name_for_transform<E, _transform>(raw_name), val);
    }
  }
  return out;
}

template <class EnumType, EnumNameTransform _transform>
class EnumWireNameTable {
 public:
  using E = std::remove_cvref_t<EnumType>;
  using Underlying = std::underlying_type_t<E>;
  using UnsignedT = unsigned_underlying_t<E>;

  EnumWireNameTable()
      : all_entries_(build_enum_wire_names_with_transform<E, _transform>()) {
    build_name_index();
    build_value_index();
  }

  EnumWireNameTable(const EnumWireNameTable&) = delete;
  EnumWireNameTable& operator=(const EnumWireNameTable&) = delete;
  EnumWireNameTable(EnumWireNameTable&&) = delete;
  EnumWireNameTable& operator=(EnumWireNameTable&&) = delete;

  const std::vector<std::pair<std::string, E>>& all_entries() const noexcept {
    return all_entries_;
  }

  const std::vector<std::pair<std::string, E>>& unique_entries()
      const noexcept {
    return has_duplicate_names_ ? unique_entries_ : all_entries_;
  }

  std::optional<E> find_value(const std::string_view _wire) const noexcept {
    const auto it = std::lower_bound(
        by_name_.begin(), by_name_.end(), _wire,
        [](const NameEntry& _entry, const std::string_view _target) {
          return _entry.wire < _target;
        });
    if (it != by_name_.end() && it->wire == _wire) {
      return it->value;
    }
    return std::nullopt;
  }

  std::optional<std::string_view> find_wire_name(
      const E _enum) const noexcept {
    return value_index_.find(_enum);
  }

  std::optional<std::string_view> find_flag_zero_name() const noexcept
    requires(internal::enums::is_flag_enum<E>)
  {
    return value_index_.zero_name;
  }

  std::optional<std::string_view> find_flag_bit_name(
      const std::size_t _bit_pos) const noexcept
    requires(internal::enums::is_flag_enum<E>)
  {
    return value_index_.bit_names[_bit_pos];
  }

 private:
  struct NameEntry {
    std::string_view wire;
    E value;
  };

  struct ValueEntry {
    Underlying value;
    std::string_view wire;
  };

  struct FlagValueIndex {
    static constexpr std::size_t kBitWidth =
        static_cast<std::size_t>(std::numeric_limits<UnsignedT>::digits);

    std::optional<std::string_view> zero_name;
    std::array<std::optional<std::string_view>, kBitWidth> bit_names{};

    void build(const std::vector<std::pair<std::string, E>>& _entries) {
      for (const auto& [wire, val] : _entries) {
        const auto u = static_cast<UnsignedT>(static_cast<Underlying>(val));
        if (u == 0) {
          if (!zero_name.has_value()) {
            zero_name = std::string_view(wire);
          }
        } else if (std::has_single_bit(u)) {
          const auto bit_pos = static_cast<std::size_t>(std::countr_zero(u));
          if (!bit_names[bit_pos].has_value()) {
            bit_names[bit_pos] = std::string_view(wire);
          }
        }
      }
    }

    std::optional<std::string_view> find(const E _enum) const noexcept {
      const auto u = static_cast<UnsignedT>(static_cast<Underlying>(_enum));
      if (u == 0) {
        return zero_name;
      }
      if (std::has_single_bit(u)) {
        return bit_names[static_cast<std::size_t>(std::countr_zero(u))];
      }
      return std::nullopt;
    }
  };

  struct ScalarValueIndex {
    UnsignedT dense_min{0};
    UnsignedT dense_max_offset{0};
    std::vector<std::optional<std::string_view>> dense_to_name;
    std::vector<ValueEntry> by_value;

    void build(const std::vector<std::pair<std::string, E>>& _entries) {
      if (_entries.empty()) {
        return;
      }
      struct IndexedValue {
        Underlying value;
        std::size_t first_index;
      };
      std::vector<IndexedValue> indexed;
      indexed.reserve(_entries.size());
      for (std::size_t i = 0; i < _entries.size(); ++i) {
        indexed.push_back(
            IndexedValue{static_cast<Underlying>(_entries[i].second), i});
      }
      std::sort(indexed.begin(), indexed.end(),
                [](const IndexedValue& _a, const IndexedValue& _b) {
                  if (_a.value != _b.value) {
                    return _a.value < _b.value;
                  }
                  return _a.first_index < _b.first_index;
                });
      indexed.erase(
          std::unique(indexed.begin(), indexed.end(),
                      [](const IndexedValue& _a, const IndexedValue& _b) {
                        return _a.value == _b.value;
                      }),
          indexed.end());

      const auto u_min = static_cast<UnsignedT>(indexed.front().value);
      const auto u_max = static_cast<UnsignedT>(indexed.back().value);
      const auto range_minus_one = static_cast<UnsignedT>(u_max - u_min);

      constexpr std::uint64_t kMaxDenseSpan = 1024;
      const bool use_dense =
          static_cast<std::uint64_t>(range_minus_one) < kMaxDenseSpan &&
          (static_cast<std::size_t>(range_minus_one) + 1) <=
              (indexed.size() * 2 + 16);

      if (use_dense) {
        const auto table_size =
            static_cast<std::size_t>(range_minus_one) + 1;
        dense_min = u_min;
        dense_max_offset = range_minus_one;
        dense_to_name.assign(table_size, std::nullopt);
        for (const auto& entry : indexed) {
          const auto offset = static_cast<std::size_t>(static_cast<UnsignedT>(
              static_cast<UnsignedT>(entry.value) - u_min));
          dense_to_name[offset] =
              std::string_view(_entries[entry.first_index].first);
        }
      } else {
        by_value.reserve(indexed.size());
        for (const auto& entry : indexed) {
          by_value.push_back(ValueEntry{
              entry.value,
              std::string_view(_entries[entry.first_index].first)});
        }
      }
    }

    std::optional<std::string_view> find(const E _enum) const noexcept {
      const auto val = static_cast<Underlying>(_enum);
      if (!dense_to_name.empty()) {
        const auto offset = static_cast<UnsignedT>(
            static_cast<UnsignedT>(val) - dense_min);
        if (offset <= dense_max_offset) {
          return dense_to_name[static_cast<std::size_t>(offset)];
        }
        return std::nullopt;
      }
      const auto it = std::lower_bound(
          by_value.begin(), by_value.end(), val,
          [](const ValueEntry& _entry, const Underlying _target) {
            return _entry.value < _target;
          });
      if (it != by_value.end() && it->value == val) {
        return it->wire;
      }
      return std::nullopt;
    }
  };

  void build_name_index() {
    if (all_entries_.empty()) {
      return;
    }
    struct IndexedName {
      std::string_view wire;
      std::size_t first_index;
    };
    std::vector<IndexedName> indexed;
    indexed.reserve(all_entries_.size());
    for (std::size_t i = 0; i < all_entries_.size(); ++i) {
      indexed.push_back(
          IndexedName{std::string_view(all_entries_[i].first), i});
    }
    std::sort(indexed.begin(), indexed.end(),
              [](const IndexedName& _a, const IndexedName& _b) {
                const int cmp = _a.wire.compare(_b.wire);
                if (cmp != 0) {
                  return cmp < 0;
                }
                return _a.first_index < _b.first_index;
              });
    indexed.erase(
        std::unique(indexed.begin(), indexed.end(),
                    [](const IndexedName& _a, const IndexedName& _b) {
                      return _a.wire == _b.wire;
                    }),
        indexed.end());

    by_name_.reserve(indexed.size());
    for (const auto& entry : indexed) {
      by_name_.push_back(
          NameEntry{entry.wire, all_entries_[entry.first_index].second});
    }

    if (indexed.size() < all_entries_.size()) {
      has_duplicate_names_ = true;
      std::vector<std::uint8_t> keep(all_entries_.size(), 0);
      for (const auto& entry : indexed) {
        keep[entry.first_index] = 1;
      }
      unique_entries_.reserve(indexed.size());
      for (std::size_t i = 0; i < all_entries_.size(); ++i) {
        if (keep[i]) {
          unique_entries_.push_back(all_entries_[i]);
        }
      }
    }
  }

  void build_value_index() { value_index_.build(all_entries_); }

  std::vector<std::pair<std::string, E>> all_entries_;
  std::vector<std::pair<std::string, E>> unique_entries_;
  bool has_duplicate_names_ = false;
  std::vector<NameEntry> by_name_;
  std::conditional_t<internal::enums::is_flag_enum<E>, FlagValueIndex,
                     ScalarValueIndex>
      value_index_;
};

template <class EnumType, EnumNameTransform _transform>
const EnumWireNameTable<std::remove_cvref_t<EnumType>, _transform>&
get_cached_enum_wire_name_table() {
  using E = std::remove_cvref_t<EnumType>;
  static const EnumWireNameTable<E, _transform> kTable;
  return kTable;
}

template <class EnumType, EnumNameTransform _transform>
const std::vector<std::pair<std::string, std::remove_cvref_t<EnumType>>>&
get_cached_enum_wire_names_with_transform() {
  using E = std::remove_cvref_t<EnumType>;
  return get_cached_enum_wire_name_table<E, _transform>().all_entries();
}

template <class EnumType, EnumNameTransform _transform>
const std::vector<std::pair<std::string, std::remove_cvref_t<EnumType>>>&
get_cached_unique_enum_wire_names_with_transform() {
  using E = std::remove_cvref_t<EnumType>;
  return get_cached_enum_wire_name_table<E, _transform>().unique_entries();
}

template <class EnumType, EnumNameTransform _transform>
std::string enum_to_single_wire_name(const EnumType _enum) {
  using E = std::remove_cvref_t<EnumType>;
  if constexpr (has_custom_enum_names_for_transform_v<E, _transform>) {
    if (const auto wire =
            get_cached_enum_wire_name_table<E, _transform>().find_wire_name(
                _enum)) {
      return std::string(*wire);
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
    using T = std::underlying_type_t<E>;
    using UnsignedT = unsigned_underlying_t<E>;
    using ShiftT =
        std::conditional_t<(sizeof(UnsignedT) < sizeof(unsigned int)),
                           unsigned int, UnsignedT>;
    auto uval = static_cast<UnsignedT>(static_cast<T>(_enum));
    if (uval == 0) {
      if constexpr (has_custom_enum_names_for_transform_v<E, _transform>) {
        if (const auto name =
                get_cached_enum_wire_name_table<E, _transform>()
                    .find_flag_zero_name()) {
          return std::string(*name);
        }
        return std::to_string(static_cast<T>(0));
      } else {
        return internal::enums::to_string(static_cast<E>(0));
      }
    }

    std::string out;
    bool first = true;
    if constexpr (has_custom_enum_names_for_transform_v<E, _transform>) {
      const auto& table = get_cached_enum_wire_name_table<E, _transform>();
      while (uval != 0) {
        if (!first) {
          out.push_back('|');
        }
        first = false;
        const int bit_pos = std::countr_zero(uval);
        if (const auto name =
                table.find_flag_bit_name(static_cast<std::size_t>(bit_pos))) {
          out.append(*name);
        } else {
          const auto flag_uval =
              static_cast<UnsignedT>(static_cast<ShiftT>(1) << bit_pos);
          append_underlying_decimal(out, static_cast<T>(flag_uval));
        }
        uval = static_cast<UnsignedT>(
            uval & static_cast<UnsignedT>(uval - UnsignedT{1}));
      }
    } else {
      while (uval != 0) {
        if (!first) {
          out.push_back('|');
        }
        first = false;
        const int bit_pos = std::countr_zero(uval);
        const auto flag_uval =
            static_cast<UnsignedT>(static_cast<ShiftT>(1) << bit_pos);
        out.append(internal::enums::to_string(
            static_cast<E>(static_cast<T>(flag_uval))));
        uval = static_cast<UnsignedT>(
            uval & static_cast<UnsignedT>(uval - UnsignedT{1}));
      }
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
      for (const auto& p : get_enumerator_array<E>()) {
        msg += sep;
        msg += p.first;
        sep = ", ";
      }
    }
    msg += "].";
    return error(msg);
  };

  const auto cast_numbers_or_names =
      [&](const std::string_view name) -> Result<E> {
    if constexpr (has_custom_enum_names_for_transform_v<E, _transform>) {
      if (const auto val =
              get_cached_enum_wire_name_table<E, _transform>().find_value(
                  name)) {
        return *val;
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
    using T = std::underlying_type_t<E>;
    using UnsignedT = unsigned_underlying_t<E>;
    auto res = static_cast<UnsignedT>(0);
    std::string_view remaining = _str;
    while (true) {
      const auto pos = remaining.find('|');
      const auto token = remaining.substr(0, pos);
      const auto r = cast_numbers_or_names(token);
      if (!r) {
        return r;
      }
      res = static_cast<UnsignedT>(
          res | static_cast<UnsignedT>(static_cast<T>(*r)));
      if (pos == std::string_view::npos) {
        break;
      }
      remaining.remove_prefix(pos + 1);
    }
    return static_cast<E>(static_cast<T>(res));
  } else {
    return cast_numbers_or_names(_str);
  }
}

template <class EnumType, bool enum_names_only, EnumNameTransform _transform>
Result<std::remove_cvref_t<EnumType>> string_to_enum_with_transform_noexcept(
    const std::string_view _str) noexcept {
  try {
    return string_to_enum_with_transform<EnumType, enum_names_only, _transform>(
        _str);
  } catch (const std::exception& e) {
    return error(e.what());
  } catch (...) {
    return error("Unknown exception thrown while parsing enum value.");
  }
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
