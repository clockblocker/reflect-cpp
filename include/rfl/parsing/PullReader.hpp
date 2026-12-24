#ifndef RFL_PARSING_PULLREADER_HPP_
#define RFL_PARSING_PULLREADER_HPP_

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

#include "../Result.hpp"
#include "../internal/base64.hpp"
#include "ReadOwnership.hpp"

namespace rfl::parsing {

struct Integer {
  std::uint64_t magnitude;
  bool negative;
  static Integer from_signed(std::int64_t n) {
    const auto bits = static_cast<std::uint64_t>(n);
    return {n < 0 ? 0 - bits : bits, n < 0};
  }
};

// Input is structurally checked before entering a conversion. A cursor can
// only expose one item. A key need only survive until the next cursor step.
template <class Source>
struct PullReader {
  using PullSource = Source;
  using IndependentMapValues = void;
  ReadOwnership* ownership = nullptr;
  using InputVarType = typename Source::Value;
  using InputArrayType = typename Source::Array;
  using InputObjectType = typename Source::Object;
  template <class T>
  static constexpr bool has_custom_constructor = false;
  template <class T>
  Result<T> use_custom_constructor(InputVarType) const {
    static_assert(sizeof(T) == 0, "Use a one-value Reflector instead.");
  }

  bool is_empty(InputVarType value) const { return value.is_null(); }
  Result<InputArrayType> to_array(InputVarType value) const {
    if (!value.is_array()) return error("Could not cast to array!");
    return InputArrayType(value);
  }
  Result<InputObjectType> to_object(InputVarType value) const {
    if (!value.is_object()) return error("Could not cast to object!");
    return InputObjectType(value);
  }

  template <class A>
  std::optional<Error> read_array(const A& items, InputArrayType cursor) const {
    if constexpr (requires { items.reserve(cursor.size()); }) {
      if (auto err = items.reserve(cursor.size())) return err;
    }
    InputVarType item;
    while (cursor.next(item))
      if (auto err = items.read(item)) return err;
    return {};
  }

  template <class O>
  std::optional<Error> read_object(const O& fields,
                                   InputObjectType cursor) const {
    InputVarType item;
    std::string_view key;
    while (cursor.next(key, item)) {
      fields.read(key, item);
      if constexpr (requires { fields.stopped(); })
        if (fields.stopped()) break;
    }
    return {};
  }

  Result<InputVarType> get_field_from_array(size_t index,
                                            InputArrayType cursor) const {
    InputVarType item;
    for (size_t i = 0; cursor.next(item); ++i)
      if (i == index) return item;
    return error("Index " + std::to_string(index) + " out of bounds.");
  }
  Result<InputVarType> get_field_from_object(const std::string& name,
                                             InputObjectType cursor) const {
    InputVarType item;
    std::string_view key;
    while (cursor.next(key, item))
      if (key == name) return item;
    return error("Object contains no field named '" + name + "'.");
  }

  template <class T>
  Result<T> to_basic_type(InputVarType value) const {
    if constexpr (std::is_same_v<T, std::string>) {
      return value.string();
    } else if constexpr (std::is_same_v<T, Bytestring>) {
      return value.string().and_then(
          [](const std::string& s) { return internal::decode_base64(s); });
    } else if constexpr (std::is_same_v<T, bool>) {
      return value.boolean();
    } else if constexpr (std::is_floating_point_v<T>) {
      // Preserve exact integer values when the source still has integer
      // identity. Fractional tokens already have binary64 semantics.
      if (value.is_integer()) {
        auto n = value.integer();
        if (!n) return error(std::move(n).error());
        const auto m = n->magnitude;
        if (m && std::bit_width(m) - std::countr_zero(m) >
                     std::numeric_limits<T>::digits)
          return error("Integer loses precision in the target type.");
        return n->negative ? -static_cast<T>(m) : static_cast<T>(m);
      }
      auto n = value.real();
      if (!n) return error(std::move(n).error());
      if (std::abs(*n) > (std::numeric_limits<T>::max)())
        return error("Number is out of range for the target type.");
      return static_cast<T>(*n);
    } else {
      static_assert(std::is_integral_v<T>);
      auto n = value.integer();
      if (!n) return error(std::move(n).error());
      constexpr auto max =
          static_cast<std::uint64_t>((std::numeric_limits<T>::max)());
      if (!n->negative && n->magnitude <= max)
        return static_cast<T>(n->magnitude);
      if constexpr (std::is_signed_v<T>) {
        if (n->negative) {
          if (n->magnitude == max + 1) return (std::numeric_limits<T>::min)();
          if (n->magnitude <= max)
            return static_cast<T>(-static_cast<std::int64_t>(n->magnitude));
        }
      }
      return error("Integer is out of range for the target type.");
    }
  }
};
}  // namespace rfl::parsing
#endif
