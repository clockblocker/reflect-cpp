#ifndef RFL_INTERNAL_ISATTRIBUTE_HPP_
#define RFL_INTERNAL_ISATTRIBUTE_HPP_

#include <type_traits>

#include "unwrap_field.hpp"

namespace rfl::internal {

template <class T>
struct is_attribute
    : std::bool_constant<
          UnwrapField<std::remove_pointer_t<std::remove_cvref_t<T>>>::
              is_attribute> {};

template <class T>
constexpr bool is_attribute_v = is_attribute<T>::value;

}  // namespace rfl::internal

#endif
