#ifndef RFL_ENUMS_HPP_
#define RFL_ENUMS_HPP_

#include <charconv>
#include <cstddef>
#include <exception>
#include <optional>
#include <span>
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
#include "internal/enums/get_enumerator_array.hpp"
#include "internal/enums/is_flag_enum.hpp"
#include "internal/enums/lookup.hpp"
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
  return internal::enums::get_enumerator_array<EnumType>();
}

// Returns an std::array containing pairs of enumerator names (as
// std::string_view) and underlying values.
template <class EnumType>
constexpr auto get_underlying_enumerator_array() {
  return internal::enums::get_underlying_enumerator_array<EnumType>();
}

// Returns the range of the given enum type as a pair of the minimum and maximum
template <class EnumType>
constexpr auto get_enum_range() {
  return internal::enums::get_enum_range<EnumType>();
}

namespace internal {

template <class E>
struct CustomEnumWireTable {
  std::vector<std::pair<std::string, E>> all;
  std::vector<std::pair<std::string, E>> unique;
  // Populated when all.size() > kLinearScanThreshold; string_views borrow
  // immutable strings stored inside `all` (in-place static holder).
  std::vector<std::pair<std::string_view, E>> by_name;
  std::vector<std::pair<E, std::string_view>> by_value;
};

template <class E, EnumNameTransform _transform>
std::string transform_enum_wire_name(const std::string_view _raw_name) {
  if constexpr (HasEnumTransformFn<E>) {
    return std::string(EnumNames<E>::transform(_raw_name));
  } else if constexpr (HasEnumTransformConst<E>) {
    return apply_enum_name_transform(_raw_name, EnumNames<E>::transform);
  } else if constexpr (_transform != EnumNameTransform::none) {
    return apply_enum_name_transform(_raw_name, _transform);
  } else {
    return std::string(_raw_name);
  }
}

template <class EnumType, EnumNameTransform _transform>
void init_custom_enum_wire_table(
    CustomEnumWireTable<std::remove_cvref_t<EnumType>>& _table) {
  using E = std::remove_cvref_t<EnumType>;
  using Underlying = std::underlying_type_t<E>;
  constexpr auto& enumerators = internal::enums::kEnumeratorArray<E>;

  std::span<const EnumOverride<E>> overrides;
  std::vector<std::size_t> ov_idx;
  if constexpr (HasEnumOverridesVar<E> || HasAnyEnumOverridesFn<E>) {
    overrides = get_enum_overrides<E>();
    if (!overrides.empty()) {
      ov_idx.resize(overrides.size());
      for (std::size_t k = 0; k < overrides.size(); ++k) {
        ov_idx[k] = k;
      }
      internal::enums::heapsort(
          ov_idx, [&](const std::size_t _a, const std::size_t _b) {
            const auto va = static_cast<Underlying>(overrides[_a].first);
            const auto vb = static_cast<Underlying>(overrides[_b].first);
            return va != vb ? va < vb : _a < _b;
          });
      // Keep earliest override index per distinct value (first-override-wins).
      std::size_t unique_ov = 0;
      for (std::size_t j = 0; j < ov_idx.size(); ++j) {
        if (unique_ov == 0 ||
            overrides[ov_idx[j]].first !=
                overrides[ov_idx[unique_ov - 1]].first) {
          ov_idx[unique_ov++] = ov_idx[j];
        }
      }
      ov_idx.resize(unique_ov);
    }
  }

  std::vector<unsigned char> ov_used(ov_idx.size(), 0);
  _table.all.reserve(enumerators.size() + ov_idx.size());
  for (const auto& [raw_name, val] : enumerators) {
    if (!ov_idx.empty()) {
      const auto target = static_cast<Underlying>(val);
      std::size_t lo = 0;
      std::size_t hi = ov_idx.size();
      while (lo < hi) {
        const std::size_t mid = lo + (hi - lo) / 2;
        if (static_cast<Underlying>(overrides[ov_idx[mid]].first) < target) {
          lo = mid + 1;
        } else {
          hi = mid;
        }
      }
      if (lo < ov_idx.size() &&
          static_cast<Underlying>(overrides[ov_idx[lo]].first) == target) {
        ov_used[lo] = 1;
        _table.all.emplace_back(std::string(overrides[ov_idx[lo]].second), val);
        continue;
      }
    }
    _table.all.emplace_back(transform_enum_wire_name<E, _transform>(raw_name),
                            val);
  }

  // Append out-of-range overrides in their original declaration order.
  if (!ov_idx.empty()) {
    std::size_t unused_count = 0;
    for (std::size_t p = 0; p < ov_idx.size(); ++p) {
      if (ov_used[p] == 0) {
        ov_idx[unused_count++] = ov_idx[p];
      }
    }
    ov_idx.resize(unused_count);
    internal::enums::heapsort(
        ov_idx,
        [](const std::size_t _a, const std::size_t _b) { return _a < _b; });
    for (const std::size_t k : ov_idx) {
      _table.all.emplace_back(std::string(overrides[k].second),
                              overrides[k].first);
    }
  }

  const std::size_t n = _table.all.size();
  const bool build_index = n > internal::enums::kLinearScanThreshold;
  std::vector<std::size_t> order(n);
  for (std::size_t i = 0; i < n; ++i) {
    order[i] = i;
  }
  internal::enums::heapsort(
      order, [&](const std::size_t _a, const std::size_t _b) {
        const std::string_view na = _table.all[_a].first;
        const std::string_view nb = _table.all[_b].first;
        return na != nb ? internal::enums::shortlex_less(na, nb) : _a < _b;
      });

  std::vector<unsigned char> keep(n, 0);
  if (build_index) {
    _table.by_name.reserve(n);
  }
  for (std::size_t k = 0; k < n; ++k) {
    const std::size_t idx = order[k];
    if (k == 0 || _table.all[idx].first != _table.all[order[k - 1]].first) {
      keep[idx] = 1;
      if (build_index) {
        _table.by_name.emplace_back(_table.all[idx].first,
                                    _table.all[idx].second);
      }
    }
  }
  _table.unique.reserve(n);
  for (std::size_t i = 0; i < n; ++i) {
    if (keep[i] != 0) {
      _table.unique.push_back(_table.all[i]);
    }
  }

  if (build_index) {
    internal::enums::heapsort(
        order, [&](const std::size_t _a, const std::size_t _b) {
          const auto va = static_cast<Underlying>(_table.all[_a].second);
          const auto vb = static_cast<Underlying>(_table.all[_b].second);
          return va != vb ? va < vb : _a < _b;
        });
    _table.by_value.reserve(n);
    for (std::size_t k = 0; k < n; ++k) {
      const std::size_t idx = order[k];
      if (k == 0 ||
          _table.all[idx].second != _table.all[order[k - 1]].second) {
        _table.by_value.emplace_back(_table.all[idx].second,
                                     _table.all[idx].first);
      }
    }
  }
}

template <class EnumType, EnumNameTransform _transform>
const CustomEnumWireTable<std::remove_cvref_t<EnumType>>&
get_cached_custom_enum_wire_table() {
  using E = std::remove_cvref_t<EnumType>;
  struct Holder {
    CustomEnumWireTable<E> table;
    Holder() { init_custom_enum_wire_table<E, _transform>(table); }
  };
  static const Holder kHolder;
  return kHolder.table;
}

template <class EnumType, EnumNameTransform _transform>
const std::vector<std::pair<std::string, std::remove_cvref_t<EnumType>>>&
get_cached_enum_wire_names_with_transform() {
  return get_cached_custom_enum_wire_table<EnumType, _transform>().all;
}

template <class EnumType, EnumNameTransform _transform>
const std::vector<std::pair<std::string, std::remove_cvref_t<EnumType>>>&
get_cached_unique_enum_wire_names_with_transform() {
  return get_cached_custom_enum_wire_table<EnumType, _transform>().unique;
}

template <class E>
inline constexpr bool kSmallCustomEnumWithoutOverrides =
    !HasEnumOverridesVar<E> && !HasAnyEnumOverridesFn<E> &&
    (internal::enums::kEnumeratorArray<E>.size() <=
     internal::enums::kLinearScanThreshold);

template <class EnumType, EnumNameTransform _transform>
std::optional<std::remove_cvref_t<EnumType>> find_custom_enum_by_name(
    const std::string_view _name) {
  using E = std::remove_cvref_t<EnumType>;
  const auto& table = get_cached_custom_enum_wire_table<E, _transform>();
  if constexpr (!kSmallCustomEnumWithoutOverrides<E>) {
    if (!table.by_name.empty()) {
      return internal::enums::binary_search_by_name<E>(table.by_name, _name);
    }
  }
  for (const auto& [wire, val] : table.all) {
    if (internal::enums::string_view_equals(wire, _name)) {
      return val;
    }
  }
  return std::nullopt;
}

template <class EnumType, EnumNameTransform _transform>
std::optional<std::string_view> find_custom_enum_wire_name_by_value(
    const EnumType _val) {
  using E = std::remove_cvref_t<EnumType>;
  const auto& table = get_cached_custom_enum_wire_table<E, _transform>();
  if constexpr (!kSmallCustomEnumWithoutOverrides<E>) {
    if (!table.by_value.empty()) {
      return internal::enums::binary_search_by_value(table.by_value, _val);
    }
  }
  for (const auto& [wire, val] : table.all) {
    if (val == _val) {
      return std::string_view(wire);
    }
  }
  return std::nullopt;
}

template <class E>
void append_enum_underlying_value(std::string& _out, const E _enum) {
  using RawT = std::underlying_type_t<E>;
  using PrintT = std::conditional_t<std::is_signed_v<RawT>, long long,
                                    unsigned long long>;
  char buf[32];
  const auto val = static_cast<PrintT>(static_cast<RawT>(_enum));
  const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), val);
  if (ec == std::errc{}) {
    _out.append(buf, static_cast<std::size_t>(ptr - buf));
  }
}

template <class EnumType, EnumNameTransform _transform>
std::optional<std::string_view> lookup_enum_single_wire_name(
    const EnumType _enum) {
  using E = std::remove_cvref_t<EnumType>;
  if constexpr (has_custom_enum_names_for_transform_v<E, _transform>) {
    return find_custom_enum_wire_name_by_value<E, _transform>(_enum);
  } else {
    const auto sv = internal::enums::to_string_view(_enum);
    if (!sv.empty()) {
      return sv;
    }
    return std::nullopt;
  }
}

template <class EnumType, EnumNameTransform _transform>
void append_enum_single_wire_name(std::string& _out, const EnumType _enum) {
  if (const auto sv = lookup_enum_single_wire_name<EnumType, _transform>(_enum);
      sv.has_value()) {
    _out.append(*sv);
  } else {
    append_enum_underlying_value(_out, _enum);
  }
}

template <class EnumType, EnumNameTransform _transform>
std::string enum_to_single_wire_name(const EnumType _enum) {
  if (const auto sv = lookup_enum_single_wire_name<EnumType, _transform>(_enum);
      sv.has_value()) {
    return std::string(*sv);
  }
  std::string out;
  append_enum_underlying_value(out, _enum);
  return out;
}

template <class EnumType, EnumNameTransform _transform>
std::string enum_to_string_with_transform(const EnumType _enum) {
  using E = std::remove_cvref_t<EnumType>;
  if constexpr (internal::enums::is_flag_enum<E>) {
    // Iterates through set bits using unsigned arithmetic so negative signed
    // bitflag values (MSB set) terminate cleanly without UB, appending directly
    // into a single string without temporary vector/join allocations.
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
      append_enum_single_wire_name<E, _transform>(
          out, static_cast<E>(static_cast<RawT>(bit)));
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
      for (const auto& p : internal::enums::kEnumeratorArray<E>) {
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
      if (const auto r = find_custom_enum_by_name<E, _transform>(name); r) {
        return *r;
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
