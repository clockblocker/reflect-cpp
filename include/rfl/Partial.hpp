#ifndef RFL_PARTIAL_HPP_
#define RFL_PARTIAL_HPP_

#include <type_traits>

#include "DefaultVal.hpp"
#include "Deprecated.hpp"
#include "Description.hpp"
#include "Field.hpp"
#include "NamedTuple.hpp"
#include "Omittable.hpp"
#include "Present.hpp"
#include "Rename.hpp"
#include "internal/dto_utils.hpp"
#include "internal/is_extra_fields.hpp"
#include "internal/is_skip.hpp"

namespace rfl {

namespace internal {

/// Strips outer presence modifiers (`Omittable`, `Present`, `DefaultVal`),
/// including `DefaultVal` nested directly inside `Description`, `Deprecated`,
/// or `Rename`, while preserving documentation, deprecation, validation, and
/// nullability (`std::optional`, smart pointers).
template <class T>
struct strip_presence_wrappers {
  using type = std::remove_cvref_t<T>;
};

template <class T>
struct strip_presence_wrappers<Omittable<T>>
    : strip_presence_wrappers<std::remove_cvref_t<T>> {};

template <class T>
struct strip_presence_wrappers<Present<T>>
    : strip_presence_wrappers<std::remove_cvref_t<T>> {};

template <class T>
struct strip_presence_wrappers<DefaultVal<T>>
    : strip_presence_wrappers<std::remove_cvref_t<T>> {};

template <StringLiteral _desc, class T>
struct strip_presence_wrappers<Description<_desc, T>> {
  using type =
      Description<_desc, typename strip_presence_wrappers<T>::type>;
};

template <StringLiteral _msg, StringLiteral _desc, class T>
struct strip_presence_wrappers<Deprecated<_msg, _desc, T>> {
  using type =
      Deprecated<_msg, _desc, typename strip_presence_wrappers<T>::type>;
};

template <StringLiteral _name, class T>
struct strip_presence_wrappers<Rename<_name, T>> {
  using type = Rename<_name, typename strip_presence_wrappers<T>::type>;
};

template <class T>
using strip_presence_wrappers_t =
    typename strip_presence_wrappers<std::remove_cvref_t<T>>::type;

template <class FieldType>
struct dto_partial_field;

template <StringLiteral _name, class V>
struct dto_partial_field<Field<_name, V>> {
  using CleanV = std::remove_cvref_t<V>;
  using NewV = std::conditional_t<
      is_extra_fields_v<CleanV> || is_skip_v<CleanV>, CleanV,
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
