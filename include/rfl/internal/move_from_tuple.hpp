#ifndef RFL_MOVE_FROM_TUPLE_HPP_
#define RFL_MOVE_FROM_TUPLE_HPP_

#include <array>
#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "../apply.hpp"
#include "../tuple_cat.hpp"
#include "Array.hpp"
#include "calc_flattened_size.hpp"
#include "has_arrays.hpp"
#include "has_flatten_fields.hpp"
#include "is_flatten_field.hpp"
#include "ptr_tuple_t.hpp"
#include "tup_to_ptr_tuple.hpp"

namespace rfl::internal {

template <std::size_t _begin, std::size_t... _sizes>
consteval auto calc_indptr_from_sizes() {
  std::array<std::size_t, sizeof...(_sizes) + 1> indptr{};
  indptr[0] = _begin;
  constexpr std::array<std::size_t, sizeof...(_sizes)> sizes{_sizes...};
  for (std::size_t i = 0; i < sizeof...(_sizes); ++i) {
    indptr[i + 1] = indptr[i] + sizes[i];
  }
  return indptr;
}

/**
 * Calculates the indptr array for a tuple.
 * The indptr array is used to map the flattened tuple back to the original
 * tuple structure.
 * @tparam Tuple The tuple type.
 * @tparam _begin The starting index for the indptr.
 * @return The indptr array.
 */
template <class Tuple, std::size_t _begin>
consteval auto calc_indptr() {
  constexpr std::size_t size = rfl::tuple_size_v<std::remove_cvref_t<Tuple>>;
  if constexpr (size == 0) {
    return std::array<std::size_t, 1>{_begin};
  } else {
    return []<std::size_t... _is>(std::index_sequence<_is...>) {
      return calc_indptr_from_sizes<
          _begin, calc_flattened_size<
                      tuple_element_t<static_cast<int>(_is), Tuple>>()...>();
    }(std::make_index_sequence<size>{});
  }
}

template <class TargetTupleType, class PtrTupleType, std::size_t _begin = 0>
auto unflatten_ptr_tuple(PtrTupleType& _t);

template <class TargetTupleType, std::size_t _i, std::size_t _j,
          class PtrTupleType>
auto unflatten_one(PtrTupleType& _t) {
  using T = std::remove_cvref_t<std::remove_pointer_t<
      tuple_element_t<static_cast<int>(_i), TargetTupleType>>>;

  if constexpr (is_flatten_field_v<T>) {
    using SubTargetTupleType = ptr_tuple_t<
        std::remove_cvref_t<std::remove_pointer_t<typename T::Type>>>;

    return unflatten_ptr_tuple<SubTargetTupleType, PtrTupleType, _j>(_t);

  } else {
    return rfl::get<static_cast<int>(_j)>(_t);
  }
}

template <class TargetTupleType, std::size_t _begin, class PtrTupleType>
auto unflatten_ptr_tuple_impl(PtrTupleType&, std::index_sequence<>) {
  return rfl::Tuple<>();
}

template <class TargetTupleType, std::size_t _begin, class PtrTupleType,
          std::size_t... _is>
auto unflatten_ptr_tuple_impl(PtrTupleType& _t, std::index_sequence<_is...>) {
  constexpr auto indptr = calc_indptr<TargetTupleType, _begin>();
  return rfl::make_tuple(
      unflatten_one<TargetTupleType, _is, indptr[_is]>(_t)...);
}

/**
 * Unflattens a tuple of pointers into a target tuple.
 * This is meant for when the user uses rfl::Flatten<...>.
 * @param _t Tuple of pointers to elements.
 * @return A tuple with unflattened elements.
 */
template <class TargetTupleType, class PtrTupleType, std::size_t _begin>
auto unflatten_ptr_tuple(PtrTupleType& _t) {
  constexpr auto size = rfl::tuple_size_v<std::remove_cvref_t<TargetTupleType>>;
  return unflatten_ptr_tuple_impl<TargetTupleType, _begin>(
      _t, std::make_index_sequence<size>{});
}

template <class T, class Pointers>
auto move_from_pointers(Pointers&& _ptrs);

template <class T, std::size_t _i, class Pointers>
auto move_one_from_pointers(Pointers& _ptrs) {
  using FieldType = tuple_element_t<static_cast<int>(_i), Pointers>;

  if constexpr (std::is_pointer_v<FieldType>) {
    return std::move(*rfl::get<static_cast<int>(_i)>(_ptrs));

  } else {
    using PtrTupleType = ptr_tuple_t<std::remove_cvref_t<T>>;

    using U = std::remove_cvref_t<typename std::remove_pointer_t<
        tuple_element_t<static_cast<int>(_i), PtrTupleType>>::Type>;

    return move_from_pointers<U>(rfl::get<static_cast<int>(_i)>(_ptrs));
  }
}

template <class T, class Pointers>
auto move_from_pointers_impl(Pointers&, std::index_sequence<>) {
  return std::remove_cvref_t<T>{};
}

template <class T, class Pointers, std::size_t... _is>
auto move_from_pointers_impl(Pointers& _ptrs, std::index_sequence<_is...>) {
  return std::remove_cvref_t<T>{move_one_from_pointers<T, _is>(_ptrs)...};
}

/**
 * Moves elements from a tuple of pointers to a target type (usually a struct).
 * @param _ptrs Tuple of pointers to elements.
 * @return A target struct with moved elements.
 */
template <class T, class Pointers>
auto move_from_pointers(Pointers&& _ptrs) {
  return move_from_pointers_impl<T>(
      _ptrs,
      std::make_index_sequence<
          rfl::tuple_size_v<std::remove_cvref_t<Pointers>>>{});
}

template <class TupleType>
auto flatten_c_arrays(TupleType&& _tup);

/**
 * Flattens a single element into a tuple.
 * @param _v Source element.
 * @return A tuple containing the element.
 */
template <class T>
auto flatten_array(T* _v) {
  return rfl::make_tuple(_v);
}

/**
 * Flattens a multi-dimensional array into a tuple.
 * @param _arr Source array.
 * @return A flattened tuple.
 */
template <class T, std::size_t _n>
auto flatten_array(std::array<T, _n>* _arr) {
  return std::apply(
      [](auto&... _v) { return rfl::tuple_cat(flatten_array(&_v)...); }, *_arr);
}

/**
 * Creates a tuple from a single element.
 * @param _v Source element.
 * @return A tuple containing the element.
 */
template <class T>
auto make_tuple_from_element(T _v) {
  return rfl::make_tuple(_v);
}

/**
 * Flattens an array into a tuple.
 * @param _arr Source array.
 * @return A flattened tuple.
 */
template <class T>
auto make_tuple_from_element(Array<T>* _arr) {
  return flatten_array(&(_arr->arr_));
}

/**
 * Recursively flattens C-style arrays inside a nested unflattened tuple.
 * @param _tup Nested pointer tuple from an rfl::Flatten field.
 * @return A single-element tuple wrapping the flattened nested tuple.
 */
template <class... Ts>
auto make_tuple_from_element(rfl::Tuple<Ts...> _tup) {
  return rfl::make_tuple(flatten_c_arrays(std::move(_tup)));
}

/**
 * Flattens C-style arrays in a tuple.
 * @param _tup Source tuple.
 * @return A flattened tuple.
 */
template <class TupleType>
auto flatten_c_arrays(TupleType&& _tup) {
  return rfl::apply(
      [](auto... _v) { return rfl::tuple_cat(make_tuple_from_element(_v)...); },
      _tup);
}

template <class T, class TupleType>
auto move_from_tuple_direct(TupleType&, std::index_sequence<>) {
  return T{};
}

template <class T, class TupleType, std::size_t... _is>
auto move_from_tuple_direct(TupleType& _t, std::index_sequence<_is...>) {
  return T{std::move(rfl::get<static_cast<int>(_is)>(_t))...};
}

/**
 * Moves elements from a tuple to a target object.
 * @param _t Source tuple.
 * @return A target object with the elements moved from the tuple.
 */
template <class T, class TupleType>
auto move_from_tuple(TupleType&& _t) {
  using TargetType = std::remove_cvref_t<T>;
  using TargetPtrTupleType = ptr_tuple_t<TargetType>;
  constexpr bool has_flatten = has_flatten_fields<TargetPtrTupleType>();
  constexpr bool has_c_arrays = has_arrays<std::remove_cvref_t<TupleType>>();
  if constexpr (!has_flatten && !has_c_arrays) {
    return move_from_tuple_direct<TargetType>(
        _t, std::make_index_sequence<
                rfl::tuple_size_v<std::remove_cvref_t<TupleType>>>{});
  } else {
    auto ptr_tuple = tup_to_ptr_tuple(_t);
    if constexpr (has_flatten && has_c_arrays) {
      return move_from_pointers<T>(
          flatten_c_arrays(unflatten_ptr_tuple<TargetPtrTupleType>(ptr_tuple)));
    } else if constexpr (has_flatten) {
      return move_from_pointers<T>(
          unflatten_ptr_tuple<TargetPtrTupleType>(ptr_tuple));
    } else {
      return move_from_pointers<T>(flatten_c_arrays(ptr_tuple));
    }
  }
}

}  // namespace rfl::internal

#endif
