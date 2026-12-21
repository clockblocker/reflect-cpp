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
  /// Adds the name of the struct as a new field.
  /// @param _view The view of the struct
  /// @return A new named tuple with the struct name added as a field
  template <class StructType, class... FieldTypes>
  static auto process(const NamedTuple<FieldTypes...>& _view) {
    return prepend_name<StructType>(_view);
  }

  template <class StructType, class... FieldTypes>
  static auto process(NamedTuple<FieldTypes...>&& _view) {
    return prepend_name<StructType>(std::move(_view));
  }

 private:
  template <class StructType, class ViewType, class... FieldTypes>
  static auto prepend_name_impl(ViewType&& _view,
                                const NamedTuple<FieldTypes...>*) {
    using LiteralType = Literal<
        internal::remove_namespaces<internal::get_type_name<StructType>()>()>;
    using FieldType = Field<field_name_, LiteralType>;
    using ResultType =
        NamedTuple<FieldType, std::remove_cvref_t<FieldTypes>...>;
    if constexpr (sizeof...(FieldTypes) == 0) {
      return ResultType(LiteralType());
    } else {
      return [&]<int... _is>(std::integer_sequence<int, _is...>) {
        if constexpr (std::is_lvalue_reference_v<ViewType>) {
          return ResultType(LiteralType(), rfl::get<_is>(_view.values())...);
        } else {
          return ResultType(
              LiteralType(),
              std::forward<typename std::remove_cvref_t<FieldTypes>::Type>(
                  rfl::get<_is>(_view.values()))...);
        }
      }(std::make_integer_sequence<int,
                                   static_cast<int>(sizeof...(FieldTypes))>());
    }
  }

  template <class StructType, class ViewType>
  static auto prepend_name(ViewType&& _view) {
    using NT = std::remove_cvref_t<ViewType>;
    return prepend_name_impl<StructType>(std::forward<ViewType>(_view),
                                         static_cast<const NT*>(nullptr));
  }
};

}  // namespace rfl

#endif
