#ifndef RFL_MOVE_FROM_TUPLE_HPP_
#define RFL_MOVE_FROM_TUPLE_HPP_

#include <array>
#include <cstddef>
#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "../tuple_cat.hpp"
#include "Array.hpp"
#include "is_flatten_field.hpp"
#include "ptr_tuple_t.hpp"
#include "tup_to_ptr_tuple.hpp"
#include "tuple_t.hpp"

namespace rfl::internal {

/**
 * Calculates the flattened size of a tuple.
 * @tparam T The type to calculate the size for.
 * @return The flattened size.
 */
template <class T>
consteval size_t calc_flattened_size() {
  if constexpr (is_flatten_field_v<T>) {
    using Tuple = ptr_tuple_t<unwrap_flatten_t<T>>;
    return [&]<auto... _is>(std::integer_sequence<size_t, _is...>) {
      return (size_t{0} + ... +
              calc_flattened_size<
                  tuple_element_t<static_cast<int>(_is), Tuple>>());
    }(std::make_integer_sequence<size_t, rfl::tuple_size_v<Tuple>>());
  } else {
    return 1;
  }
}

/**
 * Calculates the indptr array for a tuple in O(1) template recursion depth.
 * The indptr array is used to map the flattened tuple back to the original
 * tuple structure.
 * @tparam Tuple The tuple type.
 * @tparam _begin The starting index for the indptr.
 * @return The indptr array.
 */
template <class Tuple, size_t _begin>
consteval auto calc_indptr() noexcept {
  constexpr size_t kSize = rfl::tuple_size_v<std::remove_cvref_t<Tuple>>;
  if constexpr (kSize == 0) {
    return std::array<size_t, 1>{_begin};
  } else {
    constexpr auto kFlattenedSizes =
        []<size_t... _is>(std::index_sequence<_is...>) consteval {
          return std::array<size_t, kSize>{
              calc_flattened_size<
                  tuple_element_t<static_cast<int>(_is), Tuple>>()...};
        }(std::make_index_sequence<kSize>{});
    std::array<size_t, kSize + 1> indptr{};
    indptr[0] = _begin;
    for (size_t i = 0; i < kSize; ++i) {
      indptr[i + 1] = indptr[i] + kFlattenedSizes[i];
    }
    return indptr;
  }
}

/**
 * Unflattens a tuple of pointers into a target tuple.
 * This is meant for when the user uses rfl::Flatten<...>.
 * @param _t Tuple of pointers to elements.
 * @return A tuple with unflattened elements.
 */
template <class TargetTupleType, class PtrTupleType, size_t _begin = 0>
auto unflatten_ptr_tuple(PtrTupleType& _t) {
  constexpr auto size = rfl::tuple_size_v<std::remove_cvref_t<TargetTupleType>>;

  constexpr auto indptr = calc_indptr<TargetTupleType, _begin>();

  const auto unflatten_one =
      [&]<size_t _i>(std::integral_constant<size_t, _i>) {
        using T = std::remove_cvref_t<std::remove_pointer_t<
            tuple_element_t<static_cast<int>(_i), TargetTupleType>>>;

        constexpr size_t j = std::get<_i>(indptr);

        if constexpr (is_flatten_field_v<T>) {
          using SubTargetTupleType = ptr_tuple_t<unwrap_flatten_t<T>>;

          return unflatten_ptr_tuple<SubTargetTupleType, PtrTupleType, j>(_t);

        } else {
          return std::get<static_cast<int>(j)>(_t);
        }
      };

  return [&]<size_t... _is>(std::integer_sequence<size_t, _is...>) {
    return rfl::make_tuple(
        unflatten_one(std::integral_constant<size_t, _is>{})...);
  }(std::make_integer_sequence<size_t, size>());
}

/**
 * Moves elements from a tuple of pointers to a target type (usually a struct).
 * @param _ptrs Tuple of pointers to elements.
 * @return A target struct with moved elements.
 */
template <class T, class Pointers>
auto move_from_pointers(Pointers&& _ptrs);

template <class WrapT, class Pointers>
auto construct_flattened_from_pointers(Pointers&& _ptrs) {
  using U = std::remove_cvref_t<WrapT>;
  if constexpr (is_flatten_field<U>::value) {
    static_assert(!std::is_pointer_v<typename U::Type>,
                  "Cannot construct owning rfl::Flatten<T*> from tuple.");
    return U(construct_flattened_from_pointers<typename U::Type>(
        std::forward<Pointers>(_ptrs)));
  } else {
    return move_from_pointers<U>(std::forward<Pointers>(_ptrs));
  }
}

template <class T, size_t _i, class SubPointers>
auto move_flattened_member(SubPointers&& _sub_ptrs) {
  using PtrTupleType = ptr_tuple_t<std::remove_cvref_t<T>>;
  using MemberT = std::remove_cvref_t<std::remove_pointer_t<
      tuple_element_t<static_cast<int>(_i), PtrTupleType>>>;
  return construct_flattened_from_pointers<MemberT>(
      std::forward<SubPointers>(_sub_ptrs));
}

template <class T, class Pointers>
auto move_from_pointers(Pointers&& _ptrs) {
  const auto move_one = [&]<size_t _i>(std::integral_constant<size_t, _i>) {
    using FieldType =
        tuple_element_t<static_cast<int>(_i), std::remove_cvref_t<Pointers>>;

    if constexpr (std::is_pointer_v<FieldType>) {
      return std::move(*std::get<static_cast<int>(_i)>(_ptrs));

    } else {
      return move_flattened_member<T, _i>(
          std::get<static_cast<int>(_i)>(_ptrs));
    }
  };
  return [&]<auto... _is>(std::integer_sequence<size_t, _is...>) {
    return std::remove_cvref_t<T>{
        move_one(std::integral_constant<size_t, _is>{})...};
  }(std::make_integer_sequence<size_t, rfl::tuple_size_v<Pointers>>());
}

template <class T>
struct is_std_array_elem : std::false_type {};

template <class T, std::size_t _n>
struct is_std_array_elem<std::array<T, _n>> : std::true_type {};

template <class T>
struct is_rfl_array_ptr : std::false_type {};

template <class T>
struct is_rfl_array_ptr<Array<T>*> : std::true_type {};

template <class TupleType>
struct has_c_array : std::false_type {};

template <class... Ts>
struct has_c_array<rfl::Tuple<Ts...>>
    : std::bool_constant<
          (is_rfl_array_ptr<std::remove_cvref_t<Ts>>::value || ...)> {};

template <class TupleType>
inline constexpr bool has_c_array_v =
    has_c_array<std::remove_cvref_t<TupleType>>::value;

/**
 * Flattens a single element into a tuple.
 * @param _v Source element.
 * @return A tuple containing the element.
 *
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
  if constexpr (!is_std_array_elem<std::remove_cvref_t<T>>::value) {
    return std::apply([](auto&... _v) { return rfl::make_tuple(&_v...); },
                      *_arr);
  } else {
    return std::apply(
        [](auto&... _v) { return rfl::tuple_cat(flatten_array(&_v)...); },
        *_arr);
  }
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
 * Flattens C-style arrays in a tuple.
 * @param _tup Source tuple.
 * @return A flattened tuple.
 */
auto flatten_c_arrays(auto&& _tup) {
  if constexpr (!has_c_array_v<decltype(_tup)>) {
    return std::forward<decltype(_tup)>(_tup);
  } else {
    return rfl::apply(
        [](auto... _v) {
          return rfl::tuple_cat(make_tuple_from_element(_v)...);
        },
        _tup);
  }
}

/**
 * Moves elements from a tuple to a target object.
 * @param _t Source tuple.
 * @return A target object with the elements moved from the tuple.
 */
template <class T, class TupleType>
auto move_from_tuple(TupleType&& _t) {
  using TargetTupleType = tuple_t<std::remove_cvref_t<T>>;
  auto ptr_tuple = tup_to_ptr_tuple(_t);
  auto unflattened = unflatten_ptr_tuple<TargetTupleType>(ptr_tuple);
  if constexpr (has_c_array_v<decltype(unflattened)>) {
    return move_from_pointers<T>(flatten_c_arrays(unflattened));
  } else {
    return move_from_pointers<T>(std::move(unflattened));
  }
}

}  // namespace rfl::internal

#endif
