#ifndef RFL_INTERNAL_MOVE_FIELD_TUPLE_TO_NAMED_TUPLE_HPP_
#define RFL_INTERNAL_MOVE_FIELD_TUPLE_TO_NAMED_TUPLE_HPP_

#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

#include "../Field.hpp"
#include "../NamedTuple.hpp"
#include "../Tuple.hpp"
#include "../make_named_tuple.hpp"
#include "has_flatten_fields.hpp"
#include "move_and_flatten_field_tuple.hpp"

namespace rfl::internal {

template <class... Fields, std::size_t... _is>
auto move_rfl_field_tuple_to_named_tuple(rfl::Tuple<Fields...>& _tup,
                                         std::index_sequence<_is...>) {
  if constexpr (sizeof...(Fields) == 0) {
    return rfl::NamedTuple<>();
  } else {
    auto* const data =
        rfl::internal::tuple::StorageAccess<rfl::Tuple<Fields...>>::data(_tup);
    constexpr auto& pos =
        rfl::internal::tuple::StorageAccess<rfl::Tuple<Fields...>>::positions;
    return rfl::NamedTuple<std::remove_cvref_t<Fields>...>(
        from_values_tuple_t{},
        rfl::Tuple<typename std::remove_cvref_t<Fields>::Type...>(
            std::move(rfl::internal::tuple::element_at<Fields>(data, pos[_is])
                          .value_)...));
  }
}

template <class... Fields, std::size_t... _is>
auto move_rfl_field_tuple_to_named_tuple(const rfl::Tuple<Fields...>& _tup,
                                         std::index_sequence<_is...>) {
  if constexpr (sizeof...(Fields) == 0) {
    return rfl::NamedTuple<>();
  } else {
    const auto* const data =
        rfl::internal::tuple::StorageAccess<rfl::Tuple<Fields...>>::data(_tup);
    constexpr auto& pos =
        rfl::internal::tuple::StorageAccess<rfl::Tuple<Fields...>>::positions;
    return rfl::NamedTuple<std::remove_cvref_t<Fields>...>(
        from_values_tuple_t{},
        rfl::Tuple<typename std::remove_cvref_t<Fields>::Type...>(
            rfl::internal::tuple::element_at<Fields>(data, pos[_is])
                .value_...));
  }
}

template <class FieldTuple>
auto field_tuple_to_named_tuple_direct(FieldTuple& _field_tuple) {
  using CleanTuple = std::remove_cvref_t<FieldTuple>;
  if constexpr (rfl::internal::tuple::is_rfl_tuple_v<CleanTuple>) {
    return rfl::internal::move_rfl_field_tuple_to_named_tuple(
        _field_tuple,
        std::make_index_sequence<rfl::tuple_size_v<CleanTuple>>{});
  } else {
    return std::apply(
        [](auto&... _fields) {
          if constexpr (std::is_const_v<FieldTuple>) {
            return rfl::make_named_tuple(_fields...);
          } else {
            return rfl::make_named_tuple(std::move(_fields)...);
          }
        },
        _field_tuple);
  }
}

template <class FieldTuple>
auto move_field_tuple_to_named_tuple(FieldTuple&& _field_tuple) {
  using CleanTuple = std::remove_cvref_t<FieldTuple>;
  if constexpr (!rfl::internal::has_flatten_fields<CleanTuple>()) {
    return rfl::internal::field_tuple_to_named_tuple_direct(_field_tuple);
  } else {
    auto flattened_tuple = rfl::internal::move_and_flatten_field_tuple(
        std::forward<FieldTuple>(_field_tuple));
    return rfl::internal::field_tuple_to_named_tuple_direct(flattened_tuple);
  }
}

}  // namespace rfl::internal

#endif
