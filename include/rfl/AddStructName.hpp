#ifndef RFL_ADDSTRUCTNAME_HPP_
#define RFL_ADDSTRUCTNAME_HPP_

#include <cstddef>
#include <type_traits>
#include <utility>

#include "Field.hpp"
#include "Literal.hpp"
#include "NamedTuple.hpp"
#include "Tuple.hpp"
#include "internal/StringLiteral.hpp"
#include "internal/get_type_name.hpp"
#include "internal/remove_namespaces.hpp"

namespace rfl {

template <internal::StringLiteral field_name_>
struct AddStructName {
  /// Adds the name of the struct as a new field.
  /// @param _view The view of the struct
  /// @return A new named tuple with the struct name added as a field
  template <class StructType, class... FieldTypes>
  static auto process(const NamedTuple<FieldTypes...>& _view) {
    using LiteralType = Literal<
        internal::remove_namespaces<internal::get_type_name<StructType>()>()>;
    using FieldType = Field<field_name_, LiteralType>;
    using ResultType = NamedTuple<FieldType, FieldTypes...>;
    using ResultValues = typename ResultType::Values;
    if constexpr (sizeof...(FieldTypes) == 0) {
      return ResultType(internal::from_values_tuple,
                        ResultValues(LiteralType()));
    } else {
      using Values = typename NamedTuple<FieldTypes...>::Values;
      const auto* const data =
          internal::tuple::StorageAccess<Values>::data(_view.values());
      constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
      return [&]<int... _is>(std::integer_sequence<int, _is...>) {
        return ResultType(
            internal::from_values_tuple,
            ResultValues(
                LiteralType(),
                internal::tuple::element_at<
                    typename std::remove_cvref_t<FieldTypes>::Type>(
                    data, pos[static_cast<std::size_t>(_is)])...));
      }(std::make_integer_sequence<int, static_cast<int>(sizeof...(FieldTypes))>());
    }
  }

  template <class StructType, class... FieldTypes>
  static auto process(NamedTuple<FieldTypes...>&& _view) {
    using LiteralType = Literal<
        internal::remove_namespaces<internal::get_type_name<StructType>()>()>;
    using FieldType = Field<field_name_, LiteralType>;
    using ResultType = NamedTuple<FieldType, FieldTypes...>;
    using ResultValues = typename ResultType::Values;
    if constexpr (sizeof...(FieldTypes) == 0) {
      return ResultType(internal::from_values_tuple,
                        ResultValues(LiteralType()));
    } else {
      using Values = typename NamedTuple<FieldTypes...>::Values;
      auto* const data =
          internal::tuple::StorageAccess<Values>::data(_view.values());
      constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
      return [&]<int... _is>(std::integer_sequence<int, _is...>) {
        return ResultType(
            internal::from_values_tuple,
            ResultValues(
                LiteralType(),
                std::move(internal::tuple::element_at<
                          typename std::remove_cvref_t<FieldTypes>::Type>(
                    data, pos[static_cast<std::size_t>(_is)]))...));
      }(std::make_integer_sequence<int, static_cast<int>(sizeof...(FieldTypes))>());
    }
  }
};

}  // namespace rfl

#endif
