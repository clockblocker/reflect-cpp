#ifndef RFL_ENUMS_HPP_
#define RFL_ENUMS_HPP_

#include <charconv>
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
#include "internal/enum_name_transform_v.hpp"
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

template <class EnumType, EnumNameTransform _transform>
std::vector<std::pair<std::string, std::remove_cvref_t<EnumType>>>
build_enum_wire_names_with_transform() {
  using E = std::remove_cvref_t<EnumType>;
  std::vector<std::pair<std::string, E>> out;
  constexpr auto enumerators = get_enumerator_array<E>();
  out.reserve(enumerators.size());
  for (const auto& [raw_name, val] : enumerators) {
    out.emplace_back(
        resolve_enum_wire_name_for_transform<E, _transform>(val, raw_name),
        val);
  }
  if constexpr (has_custom_enum_names_for_transform_v<E, _transform>) {
    for (const auto& [val, wire] : get_enum_overrides<E>()) {
      bool already_present = false;
      for (const auto& entry : out) {
        if (entry.second == val) {
          already_present = true;
          break;
        }
      }
      if (!already_present) {
        out.emplace_back(std::string(wire), val);
      }
    }
  }
  return out;
}

template <class EnumType, EnumNameTransform _transform>
const std::vector<std::pair<std::string, std::remove_cvref_t<EnumType>>>&
get_cached_enum_wire_names_with_transform() {
  using E = std::remove_cvref_t<EnumType>;
  static const auto kTable =
      build_enum_wire_names_with_transform<E, _transform>();
  return kTable;
}

template <class EnumType, EnumNameTransform _transform>
const std::vector<std::pair<std::string, std::remove_cvref_t<EnumType>>>&
get_cached_unique_enum_wire_names_with_transform() {
  using E = std::remove_cvref_t<EnumType>;
  static const auto kUnique = []() {
    std::vector<std::pair<std::string, E>> out;
    const auto& all = get_cached_enum_wire_names_with_transform<E, _transform>();
    out.reserve(all.size());
    for (const auto& entry : all) {
      bool dup = false;
      for (const auto& existing : out) {
        if (existing.first == entry.first) {
          dup = true;
          break;
        }
      }
      if (!dup) {
        out.push_back(entry);
      }
    }
    return out;
  }();
  return kUnique;
}

template <class EnumType, EnumNameTransform _transform>
std::string enum_to_single_wire_name(const EnumType _enum) {
  using E = std::remove_cvref_t<EnumType>;
  if constexpr (has_custom_enum_names_for_transform_v<E, _transform>) {
    for (const auto& [wire, val] :
         get_cached_enum_wire_names_with_transform<E, _transform>()) {
      if (val == _enum) {
        return wire;
      }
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
    std::vector<std::string> flags;
    while (val != 0) {
      const auto bit = static_cast<UnsignedT>(
          val & static_cast<UnsignedT>(static_cast<WorkT>(0) -
                                       static_cast<WorkT>(val)));
      auto str = enum_to_single_wire_name<E, _transform>(
          static_cast<E>(static_cast<RawT>(bit)));
      flags.emplace_back(std::move(str));
      val = static_cast<UnsignedT>(
          val & static_cast<UnsignedT>(val - UnsignedT{1}));
    }
    return internal::strings::join("|", flags);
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
      for (const auto& [wire, val] :
           get_cached_enum_wire_names_with_transform<E, _transform>()) {
        if (wire == name) {
          return val;
        }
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
