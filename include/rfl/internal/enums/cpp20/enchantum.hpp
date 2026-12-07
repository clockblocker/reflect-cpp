#ifndef RFL_INTERNAL_ENUMS_CPP20_ENCHANTUM_HPP_
#define RFL_INTERNAL_ENUMS_CPP20_ENCHANTUM_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

// Enum values must be greater than or equal to RFL_ENUM_RANGE_MIN.
// By default, RFL_ENUM_RANGE_MIN is set to -256.
// To change the default minimum range for all enum types, redefine the macro
// RFL_ENUM_RANGE_MIN.
#if !defined(RFL_ENUM_RANGE_MIN)
#define RFL_ENUM_RANGE_MIN -256
#endif

// Enum values must be less than or equal to RFL_ENUM_RANGE_MAX.
// By default, RFL_ENUM_RANGE_MAX is set to 256.
// To change the default maximum range for all enum types, redefine the macro
// RFL_ENUM_RANGE_MAX.
#if !defined(RFL_ENUM_RANGE_MAX)
#define RFL_ENUM_RANGE_MAX 256
#endif

#ifdef ENCHANTUM_MIN_RANGE
#undef ENCHANTUM_MIN_RANGE
#endif
#define ENCHANTUM_MIN_RANGE RFL_ENUM_RANGE_MIN

#ifdef ENCHANTUM_MAX_RANGE
#undef ENCHANTUM_MAX_RANGE
#endif
#define ENCHANTUM_MAX_RANGE RFL_ENUM_RANGE_MAX

#if __has_include(<enchantum/enchantum.hpp>)
#include <enchantum/enchantum.hpp>
#else
#include "../../../thirdparty/enchantum/enchantum.hpp"
#endif

#include <concepts>
#include <cstddef>
#include <type_traits>

#include "range_defined.hpp"

// https://en.cppreference.com/w/cpp/language/static_cast:
// 8) A value of integer or enumeration type can be converted to any complete
// enumeration type.
// If the underlying type is fixed (or the enum is scoped), static_cast from
// any integer value is well-defined.

template <enchantum::Enum E>
  requires(!std::is_same_v<std::remove_cv_t<E>, std::byte>) &&
          requires(E e) {
            { e | e } -> std::same_as<E>;
          }
constexpr inline bool enchantum::is_bitflag<E> = true;

template <>
constexpr inline bool enchantum::is_bitflag<std::byte> = false;

// Specialize enchantum::enum_traits so rfl::config::enum_range works everywhere
// enchantum is used (from_string, to_string, get_enumerator_array, etc.).
namespace enchantum {

template <SignedEnum E>
  requires rfl::internal::enums::cpp20::range_defined<E>
struct enum_traits<E> {
  static constexpr std::size_t prefix_length = 0;

  static constexpr auto min = rfl::config::enum_range<E>::min;
  static constexpr auto max = rfl::config::enum_range<E>::max;
};

template <UnsignedEnum E>
  requires rfl::internal::enums::cpp20::range_defined<E>
struct enum_traits<E> {
  static constexpr std::size_t prefix_length = 0;

  static constexpr auto min = rfl::config::enum_range<E>::min;
  static constexpr auto max = rfl::config::enum_range<E>::max;
};

template <UnscopedEnum E>
  requires SignedEnum<E> && (!EnumFixedUnderlying<E>) &&
           rfl::internal::enums::cpp20::range_defined<E>
struct enum_traits<E> {
  static constexpr auto min = rfl::config::enum_range<E>::min;
  static constexpr auto max = rfl::config::enum_range<E>::max;
};

template <UnscopedEnum E>
  requires UnsignedEnum<E> && (!EnumFixedUnderlying<E>) &&
           rfl::internal::enums::cpp20::range_defined<E>
struct enum_traits<E> {
  static constexpr auto min = rfl::config::enum_range<E>::min;
  static constexpr auto max = rfl::config::enum_range<E>::max;
};

}  // namespace enchantum

#endif
#endif
