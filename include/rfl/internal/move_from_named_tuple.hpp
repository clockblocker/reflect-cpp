#ifndef RFL_MOVE_FROM_NAMED_TUPLE_HPP_
#define RFL_MOVE_FROM_NAMED_TUPLE_HPP_

#include <cstddef>
#include <type_traits>
#include <utility>

#include "../Field.hpp"
#include "../NamedTuple.hpp"
#include "../Tuple.hpp"
#include "../named_tuple_t.hpp"
#include "always_inline.hpp"
#include "calc_flattened_size.hpp"
#include "has_flatten_fields.hpp"
#include "is_flatten_field.hpp"
#include "is_named_tuple.hpp"
#include "ptr_field_tuple_t.hpp"
#include "wrap_in_rfl_array_t.hpp"

namespace rfl::internal {

template <class T>
auto move_from_named_tuple_direct(NamedTuple<>&, std::index_sequence<>) {
  return T{};
}

template <class T>
auto move_from_named_tuple_direct(const NamedTuple<>&, std::index_sequence<>) {
  return T{};
}

template <class T, class... FieldTypes, std::size_t... _is>
auto move_from_named_tuple_direct(NamedTuple<FieldTypes...>& _n,
                                  std::index_sequence<_is...>) {
  using Values = typename NamedTuple<FieldTypes...>::Values;
  auto* const data =
      rfl::internal::tuple::StorageAccess<Values>::data(_n.values());
  constexpr auto& pos = rfl::internal::tuple::StorageAccess<Values>::positions;
  return T{FieldTypes(
      std::move(rfl::internal::tuple::element_at<typename FieldTypes::Type>(
          data, pos[_is])))...};
}

template <class T, class... FieldTypes, std::size_t... _is>
auto move_from_named_tuple_direct(const NamedTuple<FieldTypes...>& _n,
                                  std::index_sequence<_is...>) {
  using Values = typename NamedTuple<FieldTypes...>::Values;
  const auto* const data =
      rfl::internal::tuple::StorageAccess<Values>::data(_n.values());
  constexpr auto& pos = rfl::internal::tuple::StorageAccess<Values>::positions;
  return T{FieldTypes(
      rfl::internal::tuple::element_at<typename FieldTypes::Type>(
          data, pos[_is]))...};
}

template <class T, class BytePtr>
T move_from_named_tuple_unflatten(BytePtr _data, const std::size_t* _pos);

template <class BytePtr>
inline auto move_sub_named_tuple(BytePtr, const std::size_t*, NamedTuple<>*,
                                 std::index_sequence<>) {
  return NamedTuple<>();
}

template <class BytePtr, class... SubFields, std::size_t... _is>
auto move_sub_named_tuple(BytePtr _data, const std::size_t* _pos,
                          NamedTuple<SubFields...>*,
                          std::index_sequence<_is...>) {
  if constexpr (std::is_const_v<std::remove_pointer_t<BytePtr>>) {
    return NamedTuple<SubFields...>(
        from_values_tuple_t{},
        rfl::Tuple<typename SubFields::Type...>(
            rfl::internal::tuple::element_at<wrap_in_rfl_array_t<
                std::remove_cvref_t<typename SubFields::Type>>>(
                _data, _pos[_is])...));
  } else {
    return NamedTuple<SubFields...>(
        from_values_tuple_t{},
        rfl::Tuple<typename SubFields::Type...>(std::move(
            rfl::internal::tuple::element_at<wrap_in_rfl_array_t<
                std::remove_cvref_t<typename SubFields::Type>>>(
                _data, _pos[_is]))...));
  }
}

template <class PtrField, class BytePtr>
RFL_ALWAYS_INLINE auto move_named_tuple_unflat_elem(BytePtr _data,
                                                    const std::size_t* _pos) {
  using CleanField = std::remove_cvref_t<PtrField>;
  if constexpr (is_flatten_field_v<CleanField>) {
    using Inner =
        std::remove_cvref_t<std::remove_pointer_t<typename CleanField::Type>>;
    if constexpr (is_named_tuple_v<Inner>) {
      return rfl::internal::move_sub_named_tuple(
          _data, _pos, static_cast<Inner*>(nullptr),
          std::make_index_sequence<
              rfl::tuple_size_v<typename Inner::Fields>>{});
    } else {
      return rfl::internal::move_from_named_tuple_unflatten<Inner>(_data, _pos);
    }
  } else {
    using ValType = wrap_in_rfl_array_t<
        std::remove_cvref_t<std::remove_pointer_t<typename CleanField::Type>>>;
    if constexpr (std::is_const_v<std::remove_pointer_t<BytePtr>>) {
      return rfl::Field<CleanField::name_, ValType>(
          rfl::internal::tuple::element_at<ValType>(_data, *_pos));
    } else {
      return rfl::Field<CleanField::name_, ValType>(
          std::move(rfl::internal::tuple::element_at<ValType>(_data, *_pos)));
    }
  }
}

template <class T, class BytePtr>
T move_from_named_tuple_unflatten_impl(BytePtr, const std::size_t*,
                                       rfl::Tuple<>*, std::index_sequence<>) {
  return T{};
}

template <class T, class BytePtr, class... PtrFields, std::size_t... _is>
T move_from_named_tuple_unflatten_impl(BytePtr _data, const std::size_t* _pos,
                                       rfl::Tuple<PtrFields...>*,
                                       std::index_sequence<_is...>) {
  constexpr auto kIndptr = rfl::internal::calc_indptr_from_sizes<
      0, rfl::internal::calc_flattened_size<PtrFields>()...>();
  return T{rfl::internal::move_named_tuple_unflat_elem<PtrFields>(
      _data, _pos + kIndptr[_is])...};
}

template <class T, class BytePtr>
T move_from_named_tuple_unflatten(BytePtr _data, const std::size_t* _pos) {
  using PtrFieldTupleType = std::remove_cvref_t<ptr_field_tuple_t<T>>;
  return rfl::internal::move_from_named_tuple_unflatten_impl<T>(
      _data, _pos, static_cast<PtrFieldTupleType*>(nullptr),
      std::make_index_sequence<rfl::tuple_size_v<PtrFieldTupleType>>{});
}

/// Creates a struct of type T from a named tuple by moving the underlying
/// fields.
template <class T, class NamedTupleType>
T move_from_named_tuple(NamedTupleType&& _n) {
  using RequiredType = std::remove_cvref_t<named_tuple_t<T>>;

  if constexpr (is_named_tuple_v<std::remove_cvref_t<T>>) {
    if constexpr (std::is_const_v<std::remove_reference_t<NamedTupleType>>) {
      return _n;
    } else {
      return std::move(_n);
    }

  } else if constexpr (std::is_same_v<std::remove_cvref_t<NamedTupleType>,
                                      RequiredType>) {
    using PtrFieldTupleType = std::remove_cvref_t<ptr_field_tuple_t<T>>;
    if constexpr (!rfl::internal::has_flatten_fields<PtrFieldTupleType>()) {
      return rfl::internal::move_from_named_tuple_direct<T>(
          _n, std::make_index_sequence<
                  rfl::tuple_size_v<typename RequiredType::Fields>>{});
    } else {
      using Values = typename RequiredType::Values;
      auto* const data =
          rfl::internal::tuple::StorageAccess<Values>::data(_n.values());
      constexpr auto& pos =
          rfl::internal::tuple::StorageAccess<Values>::positions;
      return rfl::internal::move_from_named_tuple_unflatten<T>(data,
                                                               pos.data());
    }

  } else if constexpr (std::is_const_v<
                           std::remove_reference_t<NamedTupleType>>) {
    return rfl::internal::move_from_named_tuple<T, RequiredType>(
        RequiredType(_n));
  } else {
    return rfl::internal::move_from_named_tuple<T, RequiredType>(
        RequiredType(std::move(_n)));
  }
}

}  // namespace rfl::internal

#endif
