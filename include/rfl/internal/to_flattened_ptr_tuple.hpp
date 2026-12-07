#ifndef RFL_INTERNAL_TO_FLATTENED_PTR_TUPLE_HPP_
#define RFL_INTERNAL_TO_FLATTENED_PTR_TUPLE_HPP_

#include "../Tuple.hpp"
#include "../tuple_cat.hpp"
#include "has_flatten_fields.hpp"
#include "is_flatten_field.hpp"
#include "to_ptr_tuple.hpp"

namespace rfl::internal {

template <class PtrTuple>
auto flatten_ptr_tuple(PtrTuple&& _t) {
  if constexpr (!has_flatten_fields<PtrTuple>()) {
    return std::forward<PtrTuple>(_t);
  } else {
    using CleanPtrTuple = std::remove_cvref_t<PtrTuple>;
    const auto get_one = [&]<int _i>(std::integral_constant<int, _i>) {
      using T = tuple_element_t<_i, CleanPtrTuple>;
      auto& elem = tuple::element_at<T>(
          tuple::StorageAccess<CleanPtrTuple>::data(_t),
          tuple::StorageAccess<CleanPtrTuple>::positions
              [static_cast<std::size_t>(_i)]);
      if constexpr (is_flatten_field_v<T>) {
        return flatten_ptr_tuple(to_ptr_tuple(elem->get()));
      } else {
        return rfl::make_tuple(elem);
      }
    };

    constexpr auto size = rfl::tuple_size_v<CleanPtrTuple>;

    return [&]<int... _is>(std::integer_sequence<int, _is...>) {
      return rfl::tuple_cat(get_one(std::integral_constant<int, _is>{})...);
    }(std::make_integer_sequence<int, size>());
  }
}

template <class T>
auto to_flattened_ptr_tuple(T&& _t) {
  return flatten_ptr_tuple(to_ptr_tuple(_t));
}

}  // namespace rfl::internal

#endif
