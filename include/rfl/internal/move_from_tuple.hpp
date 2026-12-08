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
#include "always_inline.hpp"
#include "calc_flattened_size.hpp"
#include "has_arrays.hpp"
#include "has_flatten_fields.hpp"
#include "is_flatten_field.hpp"
#include "ptr_tuple_t.hpp"
#include "tup_to_ptr_tuple.hpp"
#include "tuple/concat.hpp"
#include "wrap_in_rfl_array_t.hpp"

namespace rfl::internal {

template <class TargetType, class SubPtrs>
struct UnflattenedSubTuple {
  using Type = TargetType;
  SubPtrs ptrs_;
};

template <class T>
struct is_unflattened_sub_tuple : std::false_type {};

template <class TargetType, class SubPtrs>
struct is_unflattened_sub_tuple<UnflattenedSubTuple<TargetType, SubPtrs>>
    : std::true_type {};

template <class T>
inline constexpr bool is_unflattened_sub_tuple_v =
    is_unflattened_sub_tuple<std::remove_cvref_t<T>>::value;

template <class TargetTupleType, class PtrTupleType, std::size_t _begin = 0>
auto unflatten_ptr_tuple(PtrTupleType& _t);

template <class TargetElem, std::size_t _j, class PtrTupleType>
auto unflatten_one(PtrTupleType& _t) {
  using T = std::remove_cvref_t<std::remove_pointer_t<TargetElem>>;
  if constexpr (is_flatten_field_v<T>) {
    using Inner = std::remove_cvref_t<std::remove_pointer_t<typename T::Type>>;
    using SubTargetTupleType = ptr_tuple_t<Inner>;
    auto sub =
        rfl::internal::unflatten_ptr_tuple<SubTargetTupleType, PtrTupleType,
                                           _j>(_t);
    return UnflattenedSubTuple<Inner, decltype(sub)>{std::move(sub)};
  } else if constexpr (rfl::internal::tuple::is_rfl_tuple_v<
                           std::remove_cvref_t<PtrTupleType>>) {
    using CleanPtrTuple = std::remove_cvref_t<PtrTupleType>;
    using PtrElem = tuple_element_t<static_cast<int>(_j), CleanPtrTuple>;
    return rfl::internal::tuple::element_at<PtrElem>(
        rfl::internal::tuple::StorageAccess<CleanPtrTuple>::data(_t),
        rfl::internal::tuple::StorageAccess<CleanPtrTuple>::positions[_j]);
  } else {
    return std::get<_j>(_t);
  }
}

template <std::size_t _begin, class PtrTupleType>
auto unflatten_ptr_tuple_impl(PtrTupleType&, rfl::Tuple<>*,
                              std::index_sequence<>) {
  return rfl::Tuple<>();
}

template <std::size_t _begin, class PtrTupleType, class... TargetElems,
          std::size_t... _is>
auto unflatten_ptr_tuple_impl(PtrTupleType& _t, rfl::Tuple<TargetElems...>*,
                              std::index_sequence<_is...>) {
  constexpr auto indptr = rfl::internal::calc_indptr_from_sizes<
      _begin, rfl::internal::calc_flattened_size<TargetElems>()...>();
  return rfl::make_tuple(
      rfl::internal::unflatten_one<TargetElems, indptr[_is]>(_t)...);
}

template <std::size_t _begin, class PtrTupleType, class... TargetElems,
          std::size_t... _is>
auto unflatten_ptr_tuple_impl(PtrTupleType& _t, std::tuple<TargetElems...>*,
                              std::index_sequence<_is...>) {
  if constexpr (sizeof...(TargetElems) == 0) {
    return rfl::Tuple<>();
  } else {
    constexpr auto indptr = rfl::internal::calc_indptr_from_sizes<
        _begin, rfl::internal::calc_flattened_size<TargetElems>()...>();
    return rfl::make_tuple(
        rfl::internal::unflatten_one<TargetElems, indptr[_is]>(_t)...);
  }
}

/**
 * Unflattens a tuple of pointers into a target tuple.
 * This is meant for when the user uses rfl::Flatten<...>.
 * @param _t Tuple of pointers to elements.
 * @return A tuple with unflattened elements.
 */
template <class TargetTupleType, class PtrTupleType, std::size_t _begin>
auto unflatten_ptr_tuple(PtrTupleType& _t) {
  using CleanTarget = std::remove_cvref_t<TargetTupleType>;
  return rfl::internal::unflatten_ptr_tuple_impl<_begin>(
      _t, static_cast<CleanTarget*>(nullptr),
      std::make_index_sequence<rfl::tuple_size_v<CleanTarget>>{});
}

template <class T, class Pointers>
auto move_from_pointers(Pointers&& _ptrs);

template <class FieldType>
RFL_ALWAYS_INLINE decltype(auto) move_one_pointer_elem(FieldType& _elem) {
  if constexpr (std::is_pointer_v<FieldType>) {
    if constexpr (std::is_const_v<std::remove_pointer_t<FieldType>>) {
      return *_elem;
    } else {
      return std::move(*_elem);
    }
  } else if constexpr (is_unflattened_sub_tuple_v<FieldType>) {
    return rfl::internal::move_from_pointers<typename FieldType::Type>(
        _elem.ptrs_);
  } else if constexpr (std::is_const_v<FieldType>) {
    return _elem;
  } else {
    return std::move(_elem);
  }
}

template <class T>
auto move_from_rfl_pointers_impl(rfl::Tuple<>&, std::index_sequence<>) {
  return std::remove_cvref_t<T>{};
}

template <class T>
auto move_from_rfl_pointers_impl(const rfl::Tuple<>&, std::index_sequence<>) {
  return std::remove_cvref_t<T>{};
}

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-braces"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-braces"
#endif

template <class T, class... FieldTypes, std::size_t... _is>
auto move_from_rfl_pointers_impl(rfl::Tuple<FieldTypes...>& _ptrs,
                                 std::index_sequence<_is...>) {
  auto* const data =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<FieldTypes...>>::data(
          _ptrs);
  constexpr auto& pos =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<FieldTypes...>>::positions;
  return std::remove_cvref_t<T>{
      rfl::internal::move_one_pointer_elem<FieldTypes>(
          rfl::internal::tuple::element_at<FieldTypes>(data, pos[_is]))...};
}

template <class T, class... FieldTypes, std::size_t... _is>
auto move_from_rfl_pointers_impl(const rfl::Tuple<FieldTypes...>& _ptrs,
                                 std::index_sequence<_is...>) {
  const auto* const data =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<FieldTypes...>>::data(
          _ptrs);
  constexpr auto& pos =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<FieldTypes...>>::positions;
  return std::remove_cvref_t<T>{
      rfl::internal::move_one_pointer_elem<const FieldTypes>(
          rfl::internal::tuple::element_at<FieldTypes>(data, pos[_is]))...};
}

template <class T, class Pointers, std::size_t... _is>
auto move_from_std_pointers_impl(Pointers& _ptrs, std::index_sequence<_is...>) {
  if constexpr (sizeof...(_is) == 0) {
    return std::remove_cvref_t<T>{};
  } else {
    return std::remove_cvref_t<T>{
        rfl::internal::move_one_pointer_elem(std::get<_is>(_ptrs))...};
  }
}

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

/**
 * Moves elements from a tuple of pointers to a target type (usually a struct).
 * @param _ptrs Tuple of pointers to elements.
 * @return A target struct with moved elements.
 */
template <class T, class Pointers>
auto move_from_pointers(Pointers&& _ptrs) {
  using CleanPointers = std::remove_cvref_t<Pointers>;
  if constexpr (rfl::internal::tuple::is_rfl_tuple_v<CleanPointers>) {
    return rfl::internal::move_from_rfl_pointers_impl<T>(
        _ptrs, std::make_index_sequence<rfl::tuple_size_v<CleanPointers>>{});
  } else {
    return rfl::internal::move_from_std_pointers_impl<T>(
        _ptrs, std::make_index_sequence<rfl::tuple_size_v<CleanPointers>>{});
  }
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
      [](auto&... _v) {
        return rfl::tuple_cat(rfl::internal::flatten_array(&_v)...);
      },
      *_arr);
}

template <class T, std::size_t _n>
auto flatten_array(const std::array<T, _n>* _arr) {
  return std::apply(
      [](const auto&... _v) {
        return rfl::tuple_cat(rfl::internal::flatten_array(&_v)...);
      },
      *_arr);
}

/**
 * Creates a tuple from a single element.
 * @param _v Source element.
 * @return A tuple containing the element.
 */
template <class T>
auto make_tuple_from_element(T _v) {
  return rfl::make_tuple(std::move(_v));
}

/**
 * Flattens an array into a tuple.
 * @param _arr Source array.
 * @return A flattened tuple.
 */
template <class T>
auto make_tuple_from_element(Array<T>* _arr) {
  return rfl::internal::flatten_array(&(_arr->arr_));
}

template <class T>
auto make_tuple_from_element(const Array<T>* _arr) {
  return rfl::internal::flatten_array(&(_arr->arr_));
}

/**
 * Recursively flattens C-style arrays inside a nested unflattened tuple.
 * @param _sub Nested pointer tuple from an rfl::Flatten field.
 * @return A single-element tuple wrapping the flattened nested tuple.
 */
template <class TargetType, class SubPtrs>
auto make_tuple_from_element(UnflattenedSubTuple<TargetType, SubPtrs> _sub) {
  auto flat = rfl::internal::flatten_c_arrays(std::move(_sub.ptrs_));
  return rfl::make_tuple(
      UnflattenedSubTuple<TargetType, decltype(flat)>{std::move(flat)});
}

/**
 * Flattens C-style arrays in a tuple.
 * @param _tup Source tuple.
 * @return A flattened tuple.
 */
template <class TupleType>
auto flatten_c_arrays(TupleType&& _tup) {
  return rfl::apply(
      [](auto... _v) {
        return rfl::tuple_cat(
            rfl::internal::make_tuple_from_element(std::move(_v))...);
      },
      _tup);
}

template <class PtrTuple>
struct ExpectedFlattenedValuesTuple;

template <class PtrT>
struct ExpectedFlattenedValueSlot {
  using Elem = std::remove_cvref_t<std::remove_pointer_t<PtrT>>;
  using Type = rfl::Tuple<wrap_in_rfl_array_t<Elem>>;
};

template <class PtrT>
  requires(is_flatten_field_v<PtrT>)
struct ExpectedFlattenedValueSlot<PtrT> {
  using Flat = std::remove_cvref_t<std::remove_pointer_t<PtrT>>;
  using Inner =
      std::remove_cvref_t<std::remove_pointer_t<typename Flat::Type>>;
  using Type =
      typename ExpectedFlattenedValuesTuple<ptr_tuple_t<Inner>>::Type;
};

template <class... PtrTs>
struct ExpectedFlattenedValuesTuple<rfl::Tuple<PtrTs...>> {
  using Type = rfl::internal::tuple::concat_tuple_types_t<
      typename ExpectedFlattenedValueSlot<PtrTs>::Type...>;
};

template <class T, class BytePtr>
auto move_from_rfl_values_unflatten(BytePtr _data, const std::size_t* _pos);

template <class PtrT, class BytePtr>
RFL_ALWAYS_INLINE decltype(auto) move_rfl_unflat_member(
    BytePtr _data, const std::size_t* _pos) {
  using Elem = std::remove_cvref_t<std::remove_pointer_t<PtrT>>;
  if constexpr (is_flatten_field_v<Elem>) {
    using Inner =
        std::remove_cvref_t<std::remove_pointer_t<typename Elem::Type>>;
    return rfl::internal::move_from_rfl_values_unflatten<Inner>(_data, _pos);
  } else if constexpr (std::is_const_v<std::remove_pointer_t<BytePtr>>) {
    return rfl::internal::tuple::element_at<Elem>(_data, *_pos);
  } else {
    return std::move(rfl::internal::tuple::element_at<Elem>(_data, *_pos));
  }
}

template <class T, class BytePtr>
auto move_from_rfl_values_unflatten_impl(BytePtr, const std::size_t*,
                                         rfl::Tuple<>*, std::index_sequence<>) {
  return T{};
}

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-braces"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-braces"
#endif

template <class T, class BytePtr, class... PtrTs, std::size_t... _is>
auto move_from_rfl_values_unflatten_impl(BytePtr _data, const std::size_t* _pos,
                                         rfl::Tuple<PtrTs...>*,
                                         std::index_sequence<_is...>) {
  constexpr auto kIndptr = rfl::internal::calc_indptr_from_sizes<
      0, rfl::internal::calc_flattened_size<PtrTs>()...>();
  return T{rfl::internal::move_rfl_unflat_member<PtrTs>(
      _data, _pos + kIndptr[_is])...};
}

template <class T, class BytePtr>
auto move_from_rfl_values_unflatten(BytePtr _data, const std::size_t* _pos) {
  using TargetPtrTuple = ptr_tuple_t<T>;
  return rfl::internal::move_from_rfl_values_unflatten_impl<T>(
      _data, _pos, static_cast<TargetPtrTuple*>(nullptr),
      std::make_index_sequence<rfl::tuple_size_v<TargetPtrTuple>>{});
}

template <class T>
auto move_from_rfl_tuple_direct(rfl::Tuple<>&, std::index_sequence<>) {
  return T{};
}

template <class T>
auto move_from_rfl_tuple_direct(const rfl::Tuple<>&, std::index_sequence<>) {
  return T{};
}

template <class T, class... Ts, std::size_t... _is>
auto move_from_rfl_tuple_direct(rfl::Tuple<Ts...>& _t,
                                std::index_sequence<_is...>) {
  auto* const data =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<Ts...>>::data(_t);
  constexpr auto& pos =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<Ts...>>::positions;
  return T{std::move(rfl::internal::tuple::element_at<Ts>(data, pos[_is]))...};
}

template <class T, class... Ts, std::size_t... _is>
auto move_from_rfl_tuple_direct(const rfl::Tuple<Ts...>& _t,
                                std::index_sequence<_is...>) {
  const auto* const data =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<Ts...>>::data(_t);
  constexpr auto& pos =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<Ts...>>::positions;
  return T{rfl::internal::tuple::element_at<Ts>(data, pos[_is])...};
}

template <class T, class TupleType>
auto move_from_std_tuple_direct(TupleType&, std::index_sequence<>) {
  return T{};
}

template <class T, class TupleType, std::size_t... _is>
auto move_from_std_tuple_direct(TupleType& _t, std::index_sequence<_is...>) {
  if constexpr (std::is_const_v<TupleType>) {
    return T{std::get<_is>(_t)...};
  } else {
    return T{std::move(std::get<_is>(_t))...};
  }
}

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

template <class TupleType>
auto make_ptr_tuple_for_move(TupleType& _t) {
  if constexpr (rfl::internal::tuple::is_rfl_tuple_v<
                    std::remove_cvref_t<TupleType>>) {
    return rfl::internal::tup_to_ptr_tuple(_t);
  } else {
    return std::apply(
        [](auto&... _fields) { return rfl::make_tuple(&_fields...); }, _t);
  }
}

/**
 * Moves elements from a tuple to a target object.
 * @param _t Source tuple.
 * @return A target object with the elements moved from the tuple.
 */
template <class T, class TupleType>
auto move_from_tuple(TupleType&& _t) {
  using TargetType = std::remove_cvref_t<T>;
  using CleanTuple = std::remove_cvref_t<TupleType>;
  using TargetPtrTupleType = ptr_tuple_t<TargetType>;
  constexpr bool kHasFlatten =
      rfl::internal::has_flatten_fields<TargetPtrTupleType>();
  constexpr bool kHasCArrays = rfl::internal::has_arrays<CleanTuple>();
  if constexpr (!kHasFlatten && !kHasCArrays) {
    if constexpr (rfl::internal::tuple::is_rfl_tuple_v<CleanTuple>) {
      return rfl::internal::move_from_rfl_tuple_direct<TargetType>(
          _t, std::make_index_sequence<rfl::tuple_size_v<CleanTuple>>{});
    } else {
      return rfl::internal::move_from_std_tuple_direct<TargetType>(
          _t, std::make_index_sequence<rfl::tuple_size_v<CleanTuple>>{});
    }
  } else if constexpr (kHasFlatten && !kHasCArrays &&
                       rfl::internal::tuple::is_rfl_tuple_v<CleanTuple> &&
                       rfl::internal::tuple::is_rfl_tuple_v<
                           TargetPtrTupleType>) {
    using ExpectedValues =
        typename ExpectedFlattenedValuesTuple<TargetPtrTupleType>::Type;
    if constexpr (std::is_same_v<CleanTuple, ExpectedValues>) {
      auto* const data =
          rfl::internal::tuple::StorageAccess<CleanTuple>::data(_t);
      constexpr auto& pos =
          rfl::internal::tuple::StorageAccess<CleanTuple>::positions;
      return rfl::internal::move_from_rfl_values_unflatten<TargetType>(
          data, pos.data());
    } else {
      auto ptr_tuple = rfl::internal::make_ptr_tuple_for_move(_t);
      return rfl::internal::move_from_pointers<T>(
          rfl::internal::unflatten_ptr_tuple<TargetPtrTupleType>(ptr_tuple));
    }
  } else {
    auto ptr_tuple = rfl::internal::make_ptr_tuple_for_move(_t);
    if constexpr (kHasFlatten && kHasCArrays) {
      return rfl::internal::move_from_pointers<T>(
          rfl::internal::flatten_c_arrays(
              rfl::internal::unflatten_ptr_tuple<TargetPtrTupleType>(
                  ptr_tuple)));
    } else if constexpr (kHasFlatten) {
      return rfl::internal::move_from_pointers<T>(
          rfl::internal::unflatten_ptr_tuple<TargetPtrTupleType>(ptr_tuple));
    } else {
      return rfl::internal::move_from_pointers<T>(
          rfl::internal::flatten_c_arrays(ptr_tuple));
    }
  }
}

}  // namespace rfl::internal

#endif
