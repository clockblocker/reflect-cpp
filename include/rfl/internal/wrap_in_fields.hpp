#ifndef RFL_INTERNAL_WRAP_IN_FIELDS_HPP_
#define RFL_INTERNAL_WRAP_IN_FIELDS_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "../Field.hpp"
#include "../Literal.hpp"
#include "../Tuple.hpp"
#include "../make_field.hpp"
#include "StringLiteral.hpp"
#include "always_inline.hpp"
#include "calc_flattened_size.hpp"
#include "has_flatten_fields.hpp"
#include "is_flatten_field.hpp"
#include "lit_name.hpp"

namespace rfl::internal {

template <class FieldNames>
struct LiteralNameViews;

template <StringLiteral... _names>
struct LiteralNameViews<rfl::Literal<_names...>> {
  static constexpr std::array<std::string_view, sizeof...(_names)> value{
      _names.string_view()...};
};

template <class FieldNames, std::size_t _idx, class T>
struct WrappedTupleElem {
  static constexpr std::string_view kView =
      LiteralNameViews<FieldNames>::value[_idx];
  static constexpr StringLiteral<kView.size() + 1> kName{kView};
  using Type = rfl::Field<kName, std::remove_cvref_t<T>>;
};

template <class FieldNames, std::size_t _idx, class T>
  requires(is_flatten_field_v<std::remove_cvref_t<std::remove_pointer_t<T>>>)
struct WrappedTupleElem<FieldNames, _idx, T> {
  using Type = std::remove_cvref_t<T>;
};

template <class TargetElem, class T>
RFL_ALWAYS_INLINE decltype(auto) wrap_one_rfl_elem(T& _elem) {
  using U = std::remove_cvref_t<std::remove_pointer_t<T>>;
  if constexpr (is_flatten_field_v<U>) {
    if constexpr (std::is_const_v<T>) {
      return TargetElem(_elem);
    } else {
      return std::move(_elem);
    }
  } else if constexpr (std::is_const_v<T>) {
    return TargetElem(_elem);
  } else {
    return TargetElem(std::move(_elem));
  }
}

template <StringLiteral... _names>
auto wrap_rfl_tuple_direct(rfl::Literal<_names...>*, rfl::Tuple<>&,
                           std::index_sequence<>) {
  return rfl::Tuple<>();
}

template <StringLiteral... _names>
auto wrap_rfl_tuple_direct(rfl::Literal<_names...>*, const rfl::Tuple<>&,
                           std::index_sequence<>) {
  return rfl::Tuple<>();
}

template <StringLiteral... _names, class... Ts, std::size_t... _is>
auto wrap_rfl_tuple_direct(rfl::Literal<_names...>*, rfl::Tuple<Ts...>& _tuple,
                           std::index_sequence<_is...>) {
  auto* const data =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<Ts...>>::data(_tuple);
  constexpr auto& pos =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<Ts...>>::positions;
  return rfl::Tuple<rfl::Field<_names, std::remove_cvref_t<Ts>>...>(
      rfl::internal::wrap_one_rfl_elem<
          rfl::Field<_names, std::remove_cvref_t<Ts>>>(
          rfl::internal::tuple::element_at<Ts>(data, pos[_is]))...);
}

template <StringLiteral... _names, class... Ts, std::size_t... _is>
auto wrap_rfl_tuple_direct(rfl::Literal<_names...>*,
                           const rfl::Tuple<Ts...>& _tuple,
                           std::index_sequence<_is...>) {
  const auto* const data =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<Ts...>>::data(_tuple);
  constexpr auto& pos =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<Ts...>>::positions;
  return rfl::Tuple<rfl::Field<_names, std::remove_cvref_t<Ts>>...>(
      rfl::internal::wrap_one_rfl_elem<
          rfl::Field<_names, std::remove_cvref_t<Ts>>>(
          rfl::internal::tuple::element_at<Ts>(data, pos[_is]))...);
}

template <class FieldNames, class... Ts, std::size_t... _is>
auto wrap_rfl_tuple_flatten(rfl::Tuple<Ts...>& _tuple,
                            std::index_sequence<_is...>) {
  constexpr auto kOffsets = rfl::internal::calc_indptr_from_sizes<
      0, rfl::internal::calc_flattened_size<Ts>()...>();
  auto* const data =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<Ts...>>::data(_tuple);
  constexpr auto& pos =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<Ts...>>::positions;
  return rfl::Tuple<
      typename WrappedTupleElem<FieldNames, kOffsets[_is], Ts>::Type...>(
      rfl::internal::wrap_one_rfl_elem<
          typename WrappedTupleElem<FieldNames, kOffsets[_is], Ts>::Type>(
          rfl::internal::tuple::element_at<Ts>(data, pos[_is]))...);
}

template <class FieldNames, class... Ts, std::size_t... _is>
auto wrap_rfl_tuple_flatten(const rfl::Tuple<Ts...>& _tuple,
                            std::index_sequence<_is...>) {
  constexpr auto kOffsets = rfl::internal::calc_indptr_from_sizes<
      0, rfl::internal::calc_flattened_size<Ts>()...>();
  const auto* const data =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<Ts...>>::data(_tuple);
  constexpr auto& pos =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<Ts...>>::positions;
  return rfl::Tuple<
      typename WrappedTupleElem<FieldNames, kOffsets[_is], Ts>::Type...>(
      rfl::internal::wrap_one_rfl_elem<
          typename WrappedTupleElem<FieldNames, kOffsets[_is], Ts>::Type>(
          rfl::internal::tuple::element_at<Ts>(data, pos[_is]))...);
}

template <class FieldNames, std::size_t _i, std::size_t _name_idx,
          class TupleType>
auto wrap_one_std_elem(TupleType& _tuple) {
  using Elem = tuple_element_t<static_cast<int>(_i), TupleType>;
  using Type = std::remove_cvref_t<std::remove_pointer_t<Elem>>;
  if constexpr (is_flatten_field_v<Type>) {
    if constexpr (std::is_const_v<TupleType> || std::is_const_v<Elem>) {
      return std::remove_cvref_t<Elem>(std::get<_i>(_tuple));
    } else {
      return std::move(std::get<_i>(_tuple));
    }
  } else {
    constexpr auto name_literal =
        FieldNames::template name_of<static_cast<int>(_name_idx)>();
    if constexpr (std::is_const_v<TupleType> || std::is_const_v<Elem>) {
      return rfl::make_field<
          lit_name_v<std::remove_cvref_t<decltype(name_literal)>>>(
          std::get<_i>(_tuple));
    } else {
      return rfl::make_field<
          lit_name_v<std::remove_cvref_t<decltype(name_literal)>>>(
          std::move(std::get<_i>(_tuple)));
    }
  }
}

template <class FieldNames, class TupleType>
auto wrap_std_tuple_impl(TupleType&, std::index_sequence<>) {
  return rfl::Tuple<>();
}

template <class FieldNames, class TupleType, std::size_t... _is>
auto wrap_std_tuple_impl(TupleType& _tuple, std::index_sequence<_is...>) {
  constexpr auto kOffsets = rfl::internal::calc_indptr<TupleType, 0>();
  return rfl::make_tuple(
      rfl::internal::wrap_one_std_elem<FieldNames, _is, kOffsets[_is]>(
          _tuple)...);
}

template <class FieldNames, class TupleType>
auto wrap_in_fields(TupleType&& _tuple) {
  using CleanFieldNames = std::remove_cvref_t<FieldNames>;
  using CleanTuple = std::remove_cvref_t<TupleType>;
  if constexpr (rfl::internal::tuple::is_rfl_tuple_v<CleanTuple>) {
    if constexpr (!rfl::internal::has_flatten_fields<CleanTuple>()) {
      return rfl::internal::wrap_rfl_tuple_direct(
          static_cast<CleanFieldNames*>(nullptr), _tuple,
          std::make_index_sequence<rfl::tuple_size_v<CleanTuple>>{});
    } else {
      return rfl::internal::wrap_rfl_tuple_flatten<CleanFieldNames>(
          _tuple, std::make_index_sequence<rfl::tuple_size_v<CleanTuple>>{});
    }
  } else {
    return rfl::internal::wrap_std_tuple_impl<CleanFieldNames>(
        _tuple, std::make_index_sequence<rfl::tuple_size_v<CleanTuple>>{});
  }
}

}  // namespace rfl::internal

#endif
