#ifndef RFL_INTERNAL_ISDEFAULTVAL_HPP_
#define RFL_INTERNAL_ISDEFAULTVAL_HPP_

#include <type_traits>

#include "../DefaultVal.hpp"
#include "unwrap_field.hpp"

namespace rfl::internal {

template <class T>
struct is_direct_default_val : std::false_type {};

template <class T>
struct is_direct_default_val<DefaultVal<T>> : std::true_type {};

template <class T>
inline constexpr bool is_direct_default_val_v =
    is_direct_default_val<std::remove_cvref_t<T>>::value;

template <class T>
struct is_default_val
    : std::bool_constant<
          UnwrapField<std::remove_cvref_t<T>>::defaulted> {};

template <class T>
constexpr bool is_default_val_v =
    is_default_val<std::remove_cvref_t<std::remove_pointer_t<T>>>::value;

/// Returns the DefaultVal inside a field for which is_default_val_v is true.
template <class T>
const DefaultVal<T>& get_default_val(const DefaultVal<T>& _field) noexcept {
  return _field;
}

template <class T>
  requires is_default_val_v<T>
const auto& get_default_val(const T& _field) noexcept {
  return get_default_val(_field.value());
}

/// The DefaultVal type inside a field for which is_default_val_v is true.
template <class T>
using default_val_t = typename UnwrapField<
    std::remove_cvref_t<std::remove_pointer_t<T>>>::DefaultValType;

}  // namespace rfl::internal

#endif
