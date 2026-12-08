#ifndef RFL_INTERNAL_TO_FLATTENED_PTR_TUPLE_HPP_
#define RFL_INTERNAL_TO_FLATTENED_PTR_TUPLE_HPP_

#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "flatten_tuple.hpp"
#include "has_flatten_fields.hpp"
#include "to_ptr_tuple.hpp"

namespace rfl::internal {

template <class PtrTuple>
auto flatten_ptr_tuple(PtrTuple&& _t);

struct FlattenPtrField {
  template <class Elem>
  auto operator()(Elem& _elem) const {
    return rfl::internal::flatten_ptr_tuple(
        rfl::internal::to_ptr_tuple(_elem->get()));
  }
};

template <class PtrTuple>
auto flatten_ptr_tuple(PtrTuple&& _t) {
  if constexpr (!rfl::internal::has_flatten_fields<PtrTuple>()) {
    return std::forward<PtrTuple>(_t);
  } else {
    return rfl::internal::splice_flattened_tuple<false>(_t, FlattenPtrField{});
  }
}

template <class T>
auto to_flattened_ptr_tuple(T&& _t) {
  return rfl::internal::flatten_ptr_tuple(rfl::internal::to_ptr_tuple(_t));
}

}  // namespace rfl::internal

#endif
