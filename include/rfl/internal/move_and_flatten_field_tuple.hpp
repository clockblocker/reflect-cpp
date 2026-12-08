#ifndef RFL_INTERNAL_MOVE_AND_FLATTEN_FIELD_TUPLE_HPP_
#define RFL_INTERNAL_MOVE_AND_FLATTEN_FIELD_TUPLE_HPP_

#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "flatten_tuple.hpp"
#include "has_flatten_fields.hpp"
#include "move_to_field_tuple.hpp"

namespace rfl::internal {

template <class FieldTuple>
auto move_and_flatten_field_tuple(FieldTuple&& _t);

struct MoveFlattenFieldElem {
  template <class Elem>
  auto operator()(Elem& _elem) const {
    return rfl::internal::move_and_flatten_field_tuple(
        rfl::internal::move_to_field_tuple(std::move(_elem.value_)));
  }
};

template <class FieldTuple>
auto move_and_flatten_field_tuple(FieldTuple&& _t) {
  using CleanTuple = std::remove_cvref_t<FieldTuple>;
  if constexpr (!rfl::internal::has_flatten_fields<CleanTuple>()) {
    if constexpr (std::is_const_v<std::remove_reference_t<FieldTuple>>) {
      return _t;
    } else {
      return std::move(_t);
    }
  } else {
    return rfl::internal::splice_flattened_tuple<true>(_t,
                                                       MoveFlattenFieldElem{});
  }
}

}  // namespace rfl::internal

#endif
