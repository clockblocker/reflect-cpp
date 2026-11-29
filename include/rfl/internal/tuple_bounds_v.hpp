#ifndef RFL_INTERNAL_TUPLE_BOUNDS_V_HPP_
#define RFL_INTERNAL_TUPLE_BOUNDS_V_HPP_

#include <type_traits>

#include "../Processors.hpp"
#include "../TupleBounds.hpp"

namespace rfl::internal {

template <class T>
struct tuple_bounds : std::false_type {};

template <>
struct tuple_bounds<TupleBounds> : std::true_type {};

template <class... Ps>
struct tuple_bounds<Processors<Ps...>>
    : std::bool_constant<(tuple_bounds<Ps>::value || ...)> {};

template <class T>
inline constexpr bool tuple_bounds_v =
    tuple_bounds<std::remove_cvref_t<std::remove_pointer_t<T>>>::value;

}  // namespace rfl::internal

#endif
