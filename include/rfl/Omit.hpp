#ifndef RFL_OMIT_HPP_
#define RFL_OMIT_HPP_

#include <type_traits>
#include <utility>

#include "internal/StringLiteral.hpp"
#include "internal/dto_utils.hpp"

namespace rfl {

/// Removes one or more fields from a reflected struct, `rfl::NamedTuple`, or
/// `rfl::Readonly<T>`, producing a new `rfl::NamedTuple` preserving the source
/// field order.
///
/// Compile-time checks:
/// - Fails with a clear `static_assert` if any name in `_names...` does not
///   exist on `T`.
/// - Fails with a clear `static_assert` if `_names...` contains duplicates.
/// - Honors `rfl::Rename` and `rfl::Metadata<T>` wire renames.
template <class T, internal::StringLiteral... _names>
using Omit =
    typename internal::dto_omit_impl<internal::dto_named_tuple_t<T>,
                                     _names...>::type;

/// Projects `_t` into `rfl::Omit<T, _names...>`, copying from lvalues and
/// moving from rvalues without touching omitted fields.
template <internal::StringLiteral... _names, class T>
auto omit(T&& _t) -> Omit<std::remove_cvref_t<T>, _names...> {
  using Result = Omit<std::remove_cvref_t<T>, _names...>;
  constexpr bool kMove = !std::is_lvalue_reference_v<T>;
  auto view = internal::dto_to_view(_t);
  return internal::dto_project_values_from_view<Result, kMove>(view);
}

/// Returns a zero-copy pointer view of `_t` excluding `_names...`
/// (preserving `const` qualification when `_t` is `const` or `rfl::Readonly`).
template <internal::StringLiteral... _names, class T>
auto omit_view(T& _t) {
  auto view = internal::dto_to_view(_t);
  return internal::dto_omit_view_from_view<decltype(view), _names...>(view);
}

template <internal::StringLiteral... _names, class T>
void omit_view(const T&&) = delete;

}  // namespace rfl

#endif  // RFL_OMIT_HPP_
