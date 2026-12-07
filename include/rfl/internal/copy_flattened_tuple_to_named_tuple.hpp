#ifndef RFL_INTERNAL_COPY_FLATTENED_TUPLE_TO_NAMED_TUPLE_HPP_
#define RFL_INTERNAL_COPY_FLATTENED_TUPLE_TO_NAMED_TUPLE_HPP_

#include <cstddef>
#include <type_traits>
#include <utility>

#include "../Field.hpp"
#include "../NamedTuple.hpp"
#include "../Tuple.hpp"
#include "../make_named_tuple.hpp"
#include "lit_name.hpp"

namespace rfl::internal {

template <class FieldNames, class TupleRef, class... Types, int... _i>
auto copy_rfl_tuple_to_named_tuple(TupleRef&& _flattened_tuple,
                                   rfl::Tuple<Types...>*,
                                   std::integer_sequence<int, _i...>) {
  if constexpr ((std::is_same_v<Types, std::remove_cvref_t<Types>> && ...) &&
                !(std::is_array_v<Types> || ...)) {
    return rfl::NamedTuple<rfl::Field<
        lit_name_v<std::remove_cvref_t<
            decltype(FieldNames::template name_of<_i>())>>,
        Types>...>(internal::from_values_tuple_t{},
                   std::forward<TupleRef>(_flattened_tuple));
  } else {
    auto* const data =
        tuple::StorageAccess<rfl::Tuple<Types...>>::data(_flattened_tuple);
    constexpr auto& pos = tuple::StorageAccess<rfl::Tuple<Types...>>::positions;
    if constexpr (std::is_rvalue_reference_v<TupleRef&&>) {
      return make_named_tuple(
          rfl::make_field<lit_name_v<std::remove_cvref_t<
              decltype(FieldNames::template name_of<_i>())>>>(
              std::move(tuple::element_at<Types>(
                  data, pos[static_cast<std::size_t>(_i)])))...);
    } else {
      return make_named_tuple(
          rfl::make_field<lit_name_v<std::remove_cvref_t<
              decltype(FieldNames::template name_of<_i>())>>>(
              tuple::element_at<Types>(
                  data, pos[static_cast<std::size_t>(_i)]))...);
    }
  }
}

template <class FieldNames, class... Fields>
auto copy_flattened_tuple_to_named_tuple(auto&& _flattened_tuple) {
  using TupleType = std::remove_cvref_t<decltype(_flattened_tuple)>;
  constexpr auto size = rfl::tuple_size_v<TupleType>;
  if constexpr (tuple::is_rfl_tuple_v<TupleType>) {
    return copy_rfl_tuple_to_named_tuple<FieldNames>(
        std::forward<decltype(_flattened_tuple)>(_flattened_tuple),
        static_cast<TupleType*>(nullptr),
        std::make_integer_sequence<int, size>());
  } else {
    return [&]<int... _i>(std::integer_sequence<int, _i...>) {
      return make_named_tuple(
          rfl::make_field<lit_name_v<std::remove_cvref_t<
              decltype(FieldNames::template name_of<_i>())>>>(
              std::get<_i>(_flattened_tuple))...);
    }(std::make_integer_sequence<int, size>());
  }
}

}  // namespace rfl::internal

#endif
