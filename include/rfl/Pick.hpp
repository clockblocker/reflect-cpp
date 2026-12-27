#ifndef RFL_PICK_HPP_
#define RFL_PICK_HPP_

#include <type_traits>
#include <utility>

#include "internal/StringLiteral.hpp"
#include "internal/dto_utils.hpp"

namespace rfl {

/// Selects a subset of fields from a reflected struct, `rfl::NamedTuple`, or
/// `rfl::Readonly<T>`, producing a new `rfl::NamedTuple` in the exact order
/// listed in `_names...`.
///
/// Compile-time checks:
/// - Fails with a clear `static_assert` if any name in `_names...` does not
///   exist on `T`.
/// - Fails with a clear `static_assert` if `_names...` contains duplicates.
/// - Honors `rfl::Rename` and `rfl::Metadata<T>` wire renames.
template <class T, internal::StringLiteral... _names>
using Pick =
    typename internal::dto_pick_impl<internal::dto_named_tuple_t<T>,
                                     _names...>::type;

/// Projects `_t` into `rfl::Pick<T, _names...>`, copying from lvalues and
/// moving from rvalues without touching unpicked fields.
template <internal::StringLiteral... _names, class T>
auto pick(T&& _t) -> Pick<std::remove_cvref_t<T>, _names...> {
  using Result = Pick<std::remove_cvref_t<T>, _names...>;
  auto view = internal::dto_to_view(_t);
  return internal::dto_project_values_from_view<Result, T&&>(view);
}

/// Returns a zero-copy pointer view containing only `_names...` from `_t`
/// (preserving `const` qualification when `_t` is `const` or `rfl::Readonly`).
template <internal::StringLiteral... _names, class T>
  requires(!std::is_pointer_v<std::remove_cvref_t<T>>)
auto pick_view(T& _t) {
  auto view = internal::dto_to_view(_t);
  return internal::dto_pick_view_from_view<decltype(view), _names...>(view);
}

template <internal::StringLiteral... _names, class T>
auto pick_view(T* _t) {
  auto view = internal::dto_to_view(_t);
  return internal::dto_pick_view_from_view<decltype(view), _names...>(view);
}

template <internal::StringLiteral... _names, class T>
  requires(!std::is_pointer_v<std::remove_cvref_t<T>>)
void pick_view(const T&&) = delete;

}  // namespace rfl

#endif  // RFL_PICK_HPP_
