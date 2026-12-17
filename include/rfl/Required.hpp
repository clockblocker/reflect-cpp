#ifndef RFL_REQUIRED_HPP_
#define RFL_REQUIRED_HPP_

#include <type_traits>

#include "Field.hpp"
#include "NamedTuple.hpp"
#include "Partial.hpp"
#include "Present.hpp"
#include "internal/dto_utils.hpp"
#include "internal/is_extra_fields.hpp"
#include "internal/is_skip.hpp"
#include "parsing/is_required.hpp"

namespace rfl {

namespace internal {

template <class FieldType>
struct dto_required_field;

template <StringLiteral _name, class V>
struct dto_required_field<Field<_name, V>> {
  using CleanV = std::remove_cvref_t<V>;
  using Stripped = strip_presence_wrappers_t<CleanV>;
  using NewV = std::conditional_t<
      is_extra_fields_v<CleanV> || is_skip_v<CleanV>, CleanV,
      std::conditional_t<parsing::is_required<Stripped, false>(), Stripped,
                         Present<Stripped>>>;
  using type = Field<_name, NewV>;
};

template <class NT>
struct dto_required_impl;

template <class... FieldTypes>
struct dto_required_impl<NamedTuple<FieldTypes...>> {
  using type = NamedTuple<typename dto_required_field<FieldTypes>::type...>;
};

}  // namespace internal

/// Restores wire presence (requiredness) on every field of a reflected struct,
/// `rfl::NamedTuple`, or `rfl::Readonly<T>` independently of nullability.
///
/// Semantics:
/// - `rfl::Omittable<bool>` or `rfl::DefaultVal<bool>` -> `bool` (required,
///   non-null). For non-nullable structs, `rfl::Required<rfl::Partial<T>>` is
///   identical to `rfl::named_tuple_t<T>`.
/// - `std::optional<bool>` or `rfl::Omittable<std::optional<bool>>` ->
///   `rfl::Present<std::optional<bool>>` (key required on the wire, explicit
///   `null` still accepted and emitted, JSON Schema lists key in `required`
///   with `anyOf: [boolean, null]`).
/// - Idempotent: `rfl::Required<rfl::Required<T>>` is identical to
///   `rfl::Required<T>`, and `rfl::Required<rfl::Partial<T>>` is identical to
///   `rfl::Required<T>`.
template <class T>
using Required =
    typename internal::dto_required_impl<internal::dto_named_tuple_t<T>>::type;

}  // namespace rfl

#endif  // RFL_REQUIRED_HPP_
