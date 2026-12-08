#ifndef RFL_INTERNAL_TO_PTR_NAMED_TUPLE_HPP_
#define RFL_INTERNAL_TO_PTR_NAMED_TUPLE_HPP_

#include <cstddef>
#include <type_traits>
#include <utility>

#include "../NamedTuple.hpp"
#include "../Tuple.hpp"
#include "../always_false.hpp"
#include "../field_names_t.hpp"
#include "copy_flattened_tuple_to_named_tuple.hpp"
#include "flatten_tuple.hpp"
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
auto flatten_ptr_field_tuple(PtrFieldTuple& _t);

struct FlattenPtrFieldTupleElem {
  template <class Elem>
  auto operator()(Elem& _elem) const {
    auto subtuple = rfl::internal::to_ptr_field_tuple(*_elem.get());
    return rfl::internal::flatten_ptr_field_tuple(subtuple);
  }
};

template <class PtrFieldTuple>
auto flatten_ptr_field_tuple(PtrFieldTuple& _t) {
  using CleanTuple = std::remove_cvref_t<PtrFieldTuple>;
  if constexpr (!rfl::internal::has_flatten_fields<CleanTuple>()) {
    return _t;
  } else {
    return rfl::internal::splice_flattened_tuple<false>(
        _t, FlattenPtrFieldTupleElem{});
  }
}

template <class... Fields, std::size_t... _is>
auto ptr_field_tuple_to_named_tuple_impl(const rfl::Tuple<Fields...>& _tup,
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

template <class PtrFieldTuple>
auto field_tuple_to_named_tuple(PtrFieldTuple& _ptr_field_tuple) {
  using CleanTuple = std::remove_cvref_t<PtrFieldTuple>;
  if constexpr (!rfl::internal::has_flatten_fields<CleanTuple>()) {
    return rfl::internal::ptr_field_tuple_to_named_tuple_impl(
        _ptr_field_tuple,
        std::make_index_sequence<rfl::tuple_size_v<CleanTuple>>{});
  } else {
    const auto flattened_tuple =
        rfl::internal::flatten_ptr_field_tuple(_ptr_field_tuple);
    using FlattenedTuple = std::remove_cvref_t<decltype(flattened_tuple)>;
    auto named_tuple = rfl::internal::ptr_field_tuple_to_named_tuple_impl(
        flattened_tuple,
        std::make_index_sequence<rfl::tuple_size_v<FlattenedTuple>>{});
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
  if constexpr (rfl::internal::has_fields<std::remove_cvref_t<T>>()) {
    if constexpr (std::is_pointer_v<std::remove_cvref_t<T>>) {
      return rfl::internal::to_ptr_named_tuple(*_t);

    } else if constexpr (is_named_tuple_v<std::remove_cvref_t<T>>) {
      return rfl::internal::nt_to_ptr_named_tuple(_t);

    } else {
      auto ptr_field_tuple = rfl::internal::to_ptr_field_tuple(_t);
      return rfl::internal::field_tuple_to_named_tuple(ptr_field_tuple);
    }

  } else if constexpr (rfl::internal::is_empty<T>()) {
    return rfl::NamedTuple<>();

  } else {
    auto ptr_tuple = rfl::internal::to_ptr_tuple(_t);

    using PtrTuple = std::remove_cvref_t<decltype(ptr_tuple)>;

    if constexpr (!rfl::internal::has_flatten_fields<PtrTuple>()) {
      return rfl::internal::copy_flattened_tuple_to_named_tuple<
          field_names_t<T>>(std::move(ptr_tuple));

    } else {
      using FieldNames = rfl::field_names_t<T>;
      auto flattened_ptr_tuple =
          rfl::internal::flatten_ptr_tuple(std::move(ptr_tuple));
      auto named_tuple =
          rfl::internal::copy_flattened_tuple_to_named_tuple<FieldNames>(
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
