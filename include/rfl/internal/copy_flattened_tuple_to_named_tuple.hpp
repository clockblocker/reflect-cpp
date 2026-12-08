#ifndef RFL_INTERNAL_COPY_FLATTENED_TUPLE_TO_NAMED_TUPLE_HPP_
#define RFL_INTERNAL_COPY_FLATTENED_TUPLE_TO_NAMED_TUPLE_HPP_

#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

#include "../Field.hpp"
#include "../Literal.hpp"
#include "../NamedTuple.hpp"
#include "../Tuple.hpp"
#include "../make_named_tuple.hpp"
#include "StringLiteral.hpp"

namespace rfl::internal {

template <class FieldNames, class TupleType>
struct CopyRflTupleToNamedTuple;

template <StringLiteral... _names, class... Types>
struct CopyRflTupleToNamedTuple<rfl::Literal<_names...>, rfl::Tuple<Types...>> {
  template <class TupleRef>
  static auto copy(TupleRef&& _flattened_tuple) {
    if constexpr ((std::is_same_v<Types, std::remove_cvref_t<Types>> && ...) &&
                  !(std::is_array_v<Types> || ...)) {
      return rfl::NamedTuple<rfl::Field<_names, Types>...>(
          internal::from_values_tuple_t{},
          std::forward<TupleRef>(_flattened_tuple));
    } else {
      return [&]<int... _i>(std::integer_sequence<int, _i...>) {
        auto* const data =
            tuple::StorageAccess<rfl::Tuple<Types...>>::data(_flattened_tuple);
        constexpr auto& pos =
            tuple::StorageAccess<rfl::Tuple<Types...>>::positions;
        if constexpr (std::is_rvalue_reference_v<TupleRef&&>) {
          return make_named_tuple(
              rfl::make_field<_names>(std::move(tuple::element_at<Types>(
                  data, pos[static_cast<std::size_t>(_i)])))...);
        } else {
          return make_named_tuple(
              rfl::make_field<_names>(tuple::element_at<Types>(
                  data, pos[static_cast<std::size_t>(_i)]))...);
        }
      }(std::make_integer_sequence<int, sizeof...(Types)>());
    }
  }
};

template <class FieldNames>
struct CopyStdTupleToNamedTuple;

template <StringLiteral... _names>
struct CopyStdTupleToNamedTuple<rfl::Literal<_names...>> {
  template <class TupleRef, int... _i>
  static auto copy(TupleRef&& _flattened_tuple,
                   std::integer_sequence<int, _i...>) {
    static_cast<void>(_flattened_tuple);
    return make_named_tuple(
        rfl::make_field<_names>(
            std::get<static_cast<std::size_t>(_i)>(_flattened_tuple))...);
  }
};

template <class FieldNames, class... Fields>
auto copy_flattened_tuple_to_named_tuple(auto&& _flattened_tuple) {
  using TupleType = std::remove_cvref_t<decltype(_flattened_tuple)>;
  using CleanFieldNames = std::remove_cvref_t<FieldNames>;
  if constexpr (tuple::is_rfl_tuple_v<TupleType>) {
    return CopyRflTupleToNamedTuple<CleanFieldNames, TupleType>::copy(
        std::forward<decltype(_flattened_tuple)>(_flattened_tuple));
  } else {
    constexpr auto size = rfl::tuple_size_v<TupleType>;
    return CopyStdTupleToNamedTuple<CleanFieldNames>::copy(
        std::forward<decltype(_flattened_tuple)>(_flattened_tuple),
        std::make_integer_sequence<int, size>());
  }
}

}  // namespace rfl::internal

#endif
