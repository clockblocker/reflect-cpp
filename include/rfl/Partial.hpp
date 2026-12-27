#ifndef RFL_PARTIAL_HPP_
#define RFL_PARTIAL_HPP_

#include <type_traits>

#include "Field.hpp"
#include "NamedTuple.hpp"
#include "Omittable.hpp"
#include "internal/dto_utils.hpp"

namespace rfl {

namespace internal {

template <class FieldType>
struct dto_partial_field;

template <StringLiteral _name, class V>
struct dto_partial_field<Field<_name, V>> {
  using CleanV = std::remove_cvref_t<V>;
  using NewV = std::conditional_t<dto_should_preserve_field_v<CleanV>, CleanV,
                                  Omittable<strip_presence_wrappers_t<CleanV>>>;
  using type = Field<_name, NewV>;
};

template <class NT>
struct dto_partial_impl;

template <class... FieldTypes>
struct dto_partial_impl<NamedTuple<FieldTypes...>> {
  using type = NamedTuple<typename dto_partial_field<FieldTypes>::type...>;
};

}  // namespace internal

/// Makes every field of a reflected struct, `rfl::NamedTuple`, or
/// `rfl::Readonly<T>` omittable on the wire using `rfl::Omittable<FieldType>`,
/// without making non-nullable fields accept `null`.
///
/// Semantics:
/// - Non-nullable field `bool` -> `rfl::Omittable<bool>` (omission accepted,
///   `null` rejected, schema `{"type":"boolean"}` omitted from `required`).
/// - Nullable field `std::optional<bool>` ->
///   `rfl::Omittable<std::optional<bool>>` (tri-state PATCH: `{}` omitted,
///   `{"k":null}` present `std::nullopt` preserved on roundtrip,
///   `{"k":false}` present `false`).
/// - Idempotent: `rfl::Partial<rfl::Partial<T>>` is identical to
///   `rfl::Partial<T>`.
template <class T>
using Partial =
    typename internal::dto_partial_impl<internal::dto_named_tuple_t<T>>::type;

}  // namespace rfl

#endif  // RFL_PARTIAL_HPP_
