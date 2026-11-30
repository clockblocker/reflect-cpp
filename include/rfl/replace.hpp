#ifndef RFL_REPLACE_HPP_
#define RFL_REPLACE_HPP_

#include <type_traits>
#include <utility>

#include "NamedTuple.hpp"
#include "from_named_tuple.hpp"
#include "internal/is_named_tuple.hpp"
#include "to_named_tuple.hpp"

namespace rfl {

namespace internal {

template <class RField>
decltype(auto) forward_replace_arg(RField&& _field) {
  if constexpr (is_named_tuple_source_v<RField>) {
    return std::forward<RField>(_field);
  } else {
    return to_named_tuple(std::forward<RField>(_field));
  }
}

}  // namespace internal

/// Replaces one or several fields, returning a new version
/// with the non-replaced fields left unchanged.
template <class T, class RField, class... OtherRFields>
auto replace(T&& _t, RField&& _field, OtherRFields&&... _other_fields) {
  if constexpr (internal::is_named_tuple_v<T>) {
    return std::forward<T>(_t).replace(
        internal::forward_replace_arg(std::forward<RField>(_field)),
        internal::forward_replace_arg(
            std::forward<OtherRFields>(_other_fields))...);
  } else {
    return from_named_tuple<T>(
        to_named_tuple(std::forward<T>(_t))
            .replace(
                internal::forward_replace_arg(std::forward<RField>(_field)),
                internal::forward_replace_arg(
                    std::forward<OtherRFields>(_other_fields))...));
  }
}

/// Replaces one or several fields, returning a new version
/// with the non-replaced fields left unchanged.
template <class T, class RField, class... OtherRFields>
auto replace(const T& _t, RField&& _field, OtherRFields&&... _other_fields) {
  if constexpr (internal::is_named_tuple_v<T>) {
    return _t.replace(
        internal::forward_replace_arg(std::forward<RField>(_field)),
        internal::forward_replace_arg(
            std::forward<OtherRFields>(_other_fields))...);
  } else {
    return from_named_tuple<T>(to_named_tuple(_t).replace(
        internal::forward_replace_arg(std::forward<RField>(_field)),
        internal::forward_replace_arg(
            std::forward<OtherRFields>(_other_fields))...));
  }
}

}  // namespace rfl

#endif
