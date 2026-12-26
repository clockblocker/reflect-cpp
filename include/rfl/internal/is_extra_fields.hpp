#ifndef RFL_INTERNAL_ISEXTRAFIELDS_HPP_
#define RFL_INTERNAL_ISEXTRAFIELDS_HPP_

#include <type_traits>

#include "../ExtraFields.hpp"
#include "unwrap_field.hpp"

namespace rfl::internal {

template <class T>
struct is_extra_fields_leaf : std::false_type {};

template <class T>
struct is_extra_fields_leaf<ExtraFields<T>> : std::true_type {};

template <class T>
struct is_extra_fields
    : is_extra_fields_leaf<typename UnwrapField<
          std::remove_pointer_t<std::remove_cvref_t<T>>>::Inner> {};

template <class T>
constexpr bool is_extra_fields_v = is_extra_fields<T>::value;

}  // namespace rfl::internal

#endif
