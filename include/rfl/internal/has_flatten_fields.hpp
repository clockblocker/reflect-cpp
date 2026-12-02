#ifndef RFL_INTERNAL_HASFLATTENFIELDS_HPP_
#define RFL_INTERNAL_HASFLATTENFIELDS_HPP_

#include <tuple>
#include <type_traits>

#include "../Tuple.hpp"
#include "is_flatten_field.hpp"

namespace rfl::internal {

template <class TupleType>
struct HasFlattenFields;

template <class... Ts>
struct HasFlattenFields<rfl::Tuple<Ts...>>
    : std::bool_constant<(false || ... ||
                          is_flatten_field_v<std::remove_cvref_t<Ts>>)> {};

template <class... Ts>
struct HasFlattenFields<std::tuple<Ts...>>
    : std::bool_constant<(false || ... ||
                          is_flatten_field_v<std::remove_cvref_t<Ts>>)> {};

template <class TupleType>
constexpr bool has_flatten_fields() {
  return HasFlattenFields<std::remove_cvref_t<TupleType>>::value;
}

}  // namespace rfl::internal

#endif
