#ifndef RFL_INTERNAL_INTEGER_BOUNDS_V_HPP_
#define RFL_INTERNAL_INTEGER_BOUNDS_V_HPP_

#include <type_traits>

#include "../IntegerBounds.hpp"
#include "../Processors.hpp"

namespace rfl::internal {

template <class T>
struct integer_bounds : std::false_type {};

template <>
struct integer_bounds<IntegerBounds> : std::true_type {};

template <class... Ps>
struct integer_bounds<Processors<Ps...>>
    : std::bool_constant<
          (integer_bounds<std::remove_cvref_t<Ps>>::value || ...)> {};

template <class T>
inline constexpr bool integer_bounds_v =
    integer_bounds<std::remove_cvref_t<std::remove_pointer_t<T>>>::value;

}  // namespace rfl::internal

#endif  // RFL_INTERNAL_INTEGER_BOUNDS_V_HPP_
