#ifndef RFL_INTERNAL_WRAP_IN_FIELDS_HPP_
#define RFL_INTERNAL_WRAP_IN_FIELDS_HPP_

#include <array>
#include <cstddef>
#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "../make_field.hpp"
#include "calc_flattened_size.hpp"
#include "is_flatten_field.hpp"
#include "lit_name.hpp"

namespace rfl::internal {

template <std::size_t... _sizes>
consteval auto calc_field_name_offsets() {
  std::array<int, sizeof...(_sizes)> offsets{};
  constexpr std::array<std::size_t, sizeof...(_sizes)> sizes{_sizes...};
  std::size_t offset = 0;
  for (std::size_t i = 0; i < sizeof...(_sizes); ++i) {
    offsets[i] = static_cast<int>(offset);
    offset += sizes[i];
  }
  return offsets;
}

template <class FieldNames, std::size_t _i, int _name_idx, class TupleType>
auto wrap_one_in_field(TupleType& _tuple) {
  using Elem = tuple_element_t<static_cast<int>(_i), TupleType>;
  using Type = std::remove_cvref_t<std::remove_pointer_t<Elem>>;
  if constexpr (is_flatten_field_v<Type>) {
    return std::move(rfl::get<static_cast<int>(_i)>(_tuple));
  } else {
    constexpr auto name_literal = FieldNames::template name_of<_name_idx>();
    return rfl::make_field<
        lit_name_v<std::remove_cvref_t<decltype(name_literal)>>>(
        std::move(rfl::get<static_cast<int>(_i)>(_tuple)));
  }
}

template <class FieldNames, class TupleType>
auto wrap_in_fields_impl(TupleType&, std::index_sequence<>) {
  return rfl::Tuple<>();
}

template <class FieldNames, class TupleType, std::size_t... _is>
auto wrap_in_fields_impl(TupleType& _tuple, std::index_sequence<_is...>) {
  constexpr auto offsets = calc_field_name_offsets<calc_flattened_size<
      tuple_element_t<static_cast<int>(_is), TupleType>>()...>();
  return rfl::make_tuple(
      wrap_one_in_field<FieldNames, _is, offsets[_is]>(_tuple)...);
}

template <class FieldNames, class TupleType>
auto wrap_in_fields(TupleType&& _tuple) {
  using RawTuple = std::remove_cvref_t<TupleType>;
  return wrap_in_fields_impl<FieldNames>(
      _tuple, std::make_index_sequence<rfl::tuple_size_v<RawTuple>>{});
}

}  // namespace rfl::internal

#endif
