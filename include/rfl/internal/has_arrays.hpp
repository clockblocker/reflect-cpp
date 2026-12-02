#ifndef RFL_INTERNAL_HASARRAYS_HPP_
#define RFL_INTERNAL_HASARRAYS_HPP_

#include <tuple>
#include <type_traits>

#include "../Tuple.hpp"
#include "is_array.hpp"

namespace rfl::internal {

template <class TupleType>
struct HasArrays;

template <class... Ts>
struct HasArrays<rfl::Tuple<Ts...>>
    : std::bool_constant<(false || ... ||
                          is_array_v<std::remove_cvref_t<Ts>>)> {};

template <class... Ts>
struct HasArrays<std::tuple<Ts...>>
    : std::bool_constant<(false || ... ||
                          is_array_v<std::remove_cvref_t<Ts>>)> {};

template <class TupleType>
constexpr bool has_arrays() {
  return HasArrays<std::remove_cvref_t<TupleType>>::value;
}

}  // namespace rfl::internal

#endif
