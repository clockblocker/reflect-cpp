#ifndef RFL_ADDSTRUCTNAME_HPP_
#define RFL_ADDSTRUCTNAME_HPP_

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
  static constexpr bool preserves_bindings = true;
  static constexpr std::size_t added_prefix_fields = 1U;

  /// Adds the name of the struct as a new field.
  /// @param _view The view of the struct
  /// @return A new named tuple with the struct name added as a field
  template <class StructType, class... FieldTypes>
  static auto process(const NamedTuple<FieldTypes...>& _view) {
    using LiteralType = Literal<
        internal::remove_namespaces<internal::get_type_name<StructType>()>()>;
    using FieldType = Field<field_name_, LiteralType>;
    using ResultType = NamedTuple<FieldType, FieldTypes...>;
    if constexpr (sizeof...(FieldTypes) == 0) {
      return ResultType(FieldType(LiteralType()));
    } else {
      return [&]<int... _is>(std::integer_sequence<int, _is...>) {
        return ResultType(FieldType(LiteralType()),
                          FieldTypes(rfl::get<_is>(_view.values()))...);
      }(std::make_integer_sequence<int, static_cast<int>(sizeof...(FieldTypes))>());
    }
  }

  template <class StructType, class... FieldTypes>
  static auto process(NamedTuple<FieldTypes...>&& _view) {
    using LiteralType = Literal<
        internal::remove_namespaces<internal::get_type_name<StructType>()>()>;
    using FieldType = Field<field_name_, LiteralType>;
    using ResultType = NamedTuple<FieldType, FieldTypes...>;
    if constexpr (sizeof...(FieldTypes) == 0) {
      return ResultType(FieldType(LiteralType()));
    } else {
      return [&]<int... _is>(std::integer_sequence<int, _is...>) {
        return ResultType(
            FieldType(LiteralType()),
            FieldTypes(std::move(rfl::get<_is>(_view.values())))...);
      }(std::make_integer_sequence<int, static_cast<int>(sizeof...(FieldTypes))>());
    }
  }
};

}  // namespace rfl

#endif
