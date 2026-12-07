#ifndef RFL_INTERNAL_MOVE_AND_FLATTEN_FIELD_TUPLE_HPP_
#define RFL_INTERNAL_MOVE_AND_FLATTEN_FIELD_TUPLE_HPP_

#include "../Tuple.hpp"
#include "../tuple_cat.hpp"
#include "is_flatten_field.hpp"
#include "move_to_field_tuple.hpp"

namespace rfl {
namespace internal {

template <class FieldTuple>
auto move_and_flatten_field_tuple(FieldTuple&& _t) {
  using CleanTuple = std::remove_cvref_t<FieldTuple>;
  auto* const data = tuple::StorageAccess<CleanTuple>::data(_t);
  constexpr auto& pos = tuple::StorageAccess<CleanTuple>::positions;
  const auto get_one = [&]<int _i>(std::integral_constant<int, _i>) {
    using T = tuple_element_t<_i, CleanTuple>;
    auto& elem =
        tuple::element_at<T>(data, pos[static_cast<std::size_t>(_i)]);
    if constexpr (is_flatten_field_v<T>) {
      return move_and_flatten_field_tuple(
          move_to_field_tuple(std::move(elem.value_)));
    } else {
      return rfl::make_tuple(std::move(elem));
    }
  };

  constexpr auto size = rfl::tuple_size_v<CleanTuple>;

  return [&]<int... _is>(std::integer_sequence<int, _is...>) {
    return rfl::tuple_cat(get_one(std::integral_constant<int, _is>{})...);
  }
  (std::make_integer_sequence<int, size>());
}

}  // namespace internal
}  // namespace rfl

#endif
