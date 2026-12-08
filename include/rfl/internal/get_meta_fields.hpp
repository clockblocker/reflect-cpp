#ifndef RFL_INTERNAL_GETMETAFIELDS_HPP_
#define RFL_INTERNAL_GETMETAFIELDS_HPP_

#include <array>
#include <string>
#include <type_traits>

#include "../MetaField.hpp"
#include "get_type_name.hpp"

namespace rfl {

template <class... FieldTypes>
class NamedTuple;

namespace internal {

template <class... FieldTypes>
auto get_meta_fields_impl(NamedTuple<FieldTypes...>*) {
  return std::array<MetaField, sizeof...(FieldTypes)>{
      MetaField(std::string(std::remove_cvref_t<FieldTypes>::name()),
                std::string(rfl::internal::get_type_name_str_view<
                            typename std::remove_cvref_t<FieldTypes>::Type>()))...};
}

template <class NamedTupleType>
auto get_meta_fields() {
  return rfl::internal::get_meta_fields_impl(
      static_cast<std::remove_cvref_t<NamedTupleType>*>(nullptr));
}

}  // namespace internal
}  // namespace rfl

#endif
