#ifndef RFL_EXTEND_HPP_
#define RFL_EXTEND_HPP_

#include <type_traits>
#include <utility>

#include "internal/dto_utils.hpp"

namespace rfl {

/// Appends additional `rfl::Field<Name, Type>`, `rfl::NamedTuple<...>`, or
/// reflected struct fields onto a base struct, `rfl::NamedTuple`, or
/// `rfl::Readonly<T>`, producing a new `rfl::NamedTuple`.
///
/// Compile-time checks:
/// - Fails with a clear `static_assert` on any field-name collision between
///   `T` and `Extensions...` (or within `Extensions...`). Compose with
///   `rfl::Omit` first to intentionally replace an existing field's type.
template <class T, class... Extensions>
using Extend =
    typename internal::dto_extend_impl<internal::dto_named_tuple_t<T>,
                                       Extensions...>::type;

/// Constructs `rfl::Extend<Base, Extensions...>` by combining `_base` with one
/// or more `rfl::Field`, `rfl::NamedTuple`, or reflected struct values.
template <class Base, class... Extensions>
auto extend(Base&& _base, Extensions&&... _exts)
    -> Extend<std::remove_cvref_t<Base>, std::remove_cvref_t<Extensions>...> {
  using Result =
      Extend<std::remove_cvref_t<Base>, std::remove_cvref_t<Extensions>...>;
  return internal::dto_merge_named_tuples<Result>(
      internal::dto_arg_to_named_tuple(std::forward<Base>(_base)),
      internal::dto_arg_to_named_tuple(std::forward<Extensions>(_exts))...);
}

}  // namespace rfl

#endif  // RFL_EXTEND_HPP_
