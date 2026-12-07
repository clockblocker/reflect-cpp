#ifndef RFL_INTERNAL_NT_TO_PTR_NAMED_TUPLE_HPP_
#define RFL_INTERNAL_NT_TO_PTR_NAMED_TUPLE_HPP_

#include <cstddef>
#include <type_traits>
#include <utility>

#include "../Field.hpp"
#include "../NamedTuple.hpp"
#include "../Tuple.hpp"

namespace rfl {
namespace internal {

template <class... FieldTypes, int... _is>
auto nt_to_ptr_named_tuple_impl(NamedTuple<FieldTypes...>& _nt,
                                std::integer_sequence<int, _is...>) {
  using Values = typename NamedTuple<FieldTypes...>::Values;
  auto* const data = tuple::StorageAccess<Values>::data(_nt.values());
  constexpr auto& pos = tuple::StorageAccess<Values>::positions;
  static_cast<void>(data);
  static_cast<void>(pos);
  return NamedTuple<
      Field<FieldTypes::name_,
            std::remove_cvref_t<typename FieldTypes::Type>*>...>(
      from_values_tuple_t{},
      rfl::Tuple<std::remove_cvref_t<typename FieldTypes::Type>*...>(
          &tuple::element_at<typename FieldTypes::Type>(
              data, pos[static_cast<std::size_t>(_is)])...));
}

template <class... FieldTypes, int... _is>
auto nt_to_ptr_named_tuple_impl(const NamedTuple<FieldTypes...>& _nt,
                                std::integer_sequence<int, _is...>) {
  using Values = typename NamedTuple<FieldTypes...>::Values;
  const auto* const data = tuple::StorageAccess<Values>::data(_nt.values());
  constexpr auto& pos = tuple::StorageAccess<Values>::positions;
  static_cast<void>(data);
  static_cast<void>(pos);
  return NamedTuple<
      Field<FieldTypes::name_,
            const std::remove_cvref_t<typename FieldTypes::Type>*>...>(
      from_values_tuple_t{},
      rfl::Tuple<const std::remove_cvref_t<typename FieldTypes::Type>*...>(
          &tuple::element_at<typename FieldTypes::Type>(
              data, pos[static_cast<std::size_t>(_is)])...));
}

/// Generates a named tuple that contains pointers to the original values in
/// the struct from a named tuple.
template <class NamedTupleType>
auto nt_to_ptr_named_tuple(NamedTupleType& _nt) {
  constexpr auto num_fields = rfl::tuple_size_v<typename NamedTupleType::Fields>;
  return nt_to_ptr_named_tuple_impl(
      _nt, std::make_integer_sequence<int, num_fields>());
}

/// Generates a named tuple that contains pointers to the original values in
/// the struct from a named tuple.
template <class NamedTupleType>
auto nt_to_ptr_named_tuple(const NamedTupleType& _nt) {
  constexpr auto num_fields = rfl::tuple_size_v<typename NamedTupleType::Fields>;
  return nt_to_ptr_named_tuple_impl(
      _nt, std::make_integer_sequence<int, num_fields>());
}

}  // namespace internal
}  // namespace rfl

#endif
