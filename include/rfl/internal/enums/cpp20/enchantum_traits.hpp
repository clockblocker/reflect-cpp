#ifndef RFL_INTERNAL_ENUMS_CPP20_ENCHANTUM_TRAITS_HPP_
#define RFL_INTERNAL_ENUMS_CPP20_ENCHANTUM_TRAITS_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

#include <concepts>
#include <cstddef>
#include <type_traits>

#include "enchantum.hpp"
#include "range_defined.hpp"

// Shared enchantum trait bridge (bitflags + rfl::config::enum_range) so
// EnumIndex.hpp and get_enum_names.hpp see identical specializations without
// any ODR hazard when included independently.
template <enchantum::Enum E>
  requires(!std::is_same_v<std::remove_cv_t<E>, std::byte>) &&
          requires(E e) {
            { e | e } -> std::same_as<E>;
          }
constexpr inline bool enchantum::is_bitflag<E> = true;

template <>
constexpr inline bool enchantum::is_bitflag<std::byte> = false;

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
