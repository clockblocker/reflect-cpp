#ifndef RFL_INTERNAL_TO_PTR_NAMED_TUPLE_HPP_
#define RFL_INTERNAL_TO_PTR_NAMED_TUPLE_HPP_

#include "../Tuple.hpp"
#include "../always_false.hpp"
#include "../field_names_t.hpp"
#include "../make_named_tuple.hpp"
#include "copy_flattened_tuple_to_named_tuple.hpp"
#include "has_fields.hpp"
#include "has_flatten_fields.hpp"
#include "is_empty.hpp"
#include "is_field.hpp"
#include "is_named_tuple.hpp"
#include "no_duplicate_field_names.hpp"
#include "to_flattened_ptr_tuple.hpp"
#include "to_ptr_field_tuple.hpp"
#include "to_ptr_tuple.hpp"

namespace rfl::internal {

template <class PtrFieldTuple>
auto flatten_ptr_field_tuple(PtrFieldTuple& _t) {
  using CleanTuple = std::remove_cvref_t<PtrFieldTuple>;
  auto* const data = tuple::StorageAccess<CleanTuple>::data(_t);
  constexpr auto& pos = tuple::StorageAccess<CleanTuple>::positions;
  const auto get_one = [&]<int _i>(std::integral_constant<int, _i>) {
    using T = tuple_element_t<_i, CleanTuple>;
    auto& elem =
        tuple::element_at<T>(data, pos[static_cast<std::size_t>(_i)]);
    if constexpr (internal::is_flatten_field<T>::value) {
      auto subtuple = to_ptr_field_tuple(*elem.get());
      return flatten_ptr_field_tuple(subtuple);
    } else {
      return rfl::make_tuple(elem);
    }
  };

  constexpr auto size = rfl::tuple_size_v<CleanTuple>;

  return [&]<int... _is>(std::integer_sequence<int, _is...>) {
    return rfl::tuple_cat(get_one(std::integral_constant<int, _is>{})...);
  }(std::make_integer_sequence<int, size>());
}

template <class PtrFieldTuple>
auto field_tuple_to_named_tuple(PtrFieldTuple& _ptr_field_tuple) {
  const auto ft_to_nt = []<class... Fields>(Fields&&... _fields) {
    return make_named_tuple(_fields...);
  };

  if constexpr (!has_flatten_fields<std::remove_cvref_t<PtrFieldTuple>>()) {
    return rfl::apply(ft_to_nt, std::move(_ptr_field_tuple));
  } else {
    const auto flattened_tuple = flatten_ptr_field_tuple(_ptr_field_tuple);
    auto named_tuple = rfl::apply(ft_to_nt, flattened_tuple);
    static_assert(
        no_duplicate_field_names<
            typename std::remove_cvref_t<decltype(named_tuple)>::Fields>(),
        "Flattening created duplicate field names.");
    return named_tuple;
  }
}

/// Generates a named tuple that contains pointers to the original values in
/// the struct.
template <class T>
auto to_ptr_named_tuple(T&& _t) {
  if constexpr (has_fields<std::remove_cvref_t<T>>()) {
    if constexpr (std::is_pointer_v<std::remove_cvref_t<T>>) {
      return to_ptr_named_tuple(*_t);

    } else if constexpr (is_named_tuple_v<std::remove_cvref_t<T>>) {
      return nt_to_ptr_named_tuple(_t);

    } else {
      auto ptr_field_tuple = to_ptr_field_tuple(_t);
      return field_tuple_to_named_tuple(ptr_field_tuple);
    }

  } else if constexpr (is_empty<T>()) {
    return rfl::NamedTuple<>();

  } else {
    auto ptr_tuple = to_ptr_tuple(_t);

    using PtrTuple = std::remove_cvref_t<decltype(ptr_tuple)>;

    if constexpr (!has_flatten_fields<PtrTuple>()) {
      return copy_flattened_tuple_to_named_tuple<field_names_t<T>>(
          std::move(ptr_tuple));

    } else {
      using FieldNames = rfl::field_names_t<T>;
      auto flattened_ptr_tuple = to_flattened_ptr_tuple(_t);
      auto named_tuple = copy_flattened_tuple_to_named_tuple<FieldNames>(
          std::move(flattened_ptr_tuple));
      static_assert(
          no_duplicate_field_names<
              typename std::remove_cvref_t<decltype(named_tuple)>::Fields>(),
          "Flattening created duplicate field names.");
      return named_tuple;
    }
  }
}

}  // namespace rfl::internal

#endif
