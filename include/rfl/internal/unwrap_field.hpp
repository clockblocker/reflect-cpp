#ifndef RFL_INTERNAL_UNWRAP_FIELD_HPP_
#define RFL_INTERNAL_UNWRAP_FIELD_HPP_

#include <cstdint>
#include <type_traits>

#include "StringLiteral.hpp"

namespace rfl {

template <internal::StringLiteral... _fields>
class Literal;

template <internal::StringLiteral _name, class T>
struct Rename;
template <internal::StringLiteral _name, class T>
struct Short;
template <class T>
struct Positional;
template <class T>
struct DefaultVal;
template <internal::StringLiteral _description, class T>
struct Description;
template <internal::StringLiteral _message,
          internal::StringLiteral _description, class T>
struct Deprecated;
template <class T>
struct Commented;
template <class T>
struct Attribute;

namespace internal {

template <class T, bool _skip_serialization, bool _skip_deserialization>
class Skip;

/// Zero-include extension trait specialized in `rfl/Validator.hpp` so
/// standalone headers (`Omittable.hpp`, `Present.hpp`, `bool_conv_guard.hpp`,
/// `avro/detail/is_avro_union_type.hpp`) can detect `rfl::Validator` without
/// pulling `Validator.hpp` / `Result.hpp` (preserving `-fno-exceptions`).
template <class T>
struct is_validator_extension : std::false_type {};

/// Explicit wire-key presence override attached by `rfl::Omittable` /
/// `rfl::Present`, independent of nullability of the underlying value type.
enum class PresenceMode : std::uint8_t { inherent, omittable, present };

/// Single recursive wrapper-peeling descriptor so nested wrappers (e.g.
/// `Rename<"x", DefaultVal<std::optional<int>>>`,
/// `Rename<"x", SkipSerialization<int>>`,
/// `Description<"d", DefaultVal<int>>`,
/// `Description<"d", Rename<"x", int>>`,
/// `Description<"meta", ExtraFields<int>>`,
/// `Rename<"id", Attribute<int>>`) yield consistent facts across
/// `wire::Record`, `is_rename_v`, `is_default_val_v`, `has_default_val_v`,
/// `is_attribute_v`, `is_extra_fields_v`, `is_required`, `RecordReader`,
/// `NamedTupleParser`, `Parser_default`, `cli/options.hpp`, and `to_schema`.
template <class T>
struct UnwrapFieldImpl {
  static constexpr bool is_wrapper = false;
  static constexpr bool is_commented = false;
  static constexpr bool defaulted = false;
  static constexpr bool skip_read = false;
  static constexpr bool skip_write = false;
  static constexpr bool is_attribute = false;
  static constexpr PresenceMode presence = PresenceMode::inherent;
  using Inner = T;
  using ValueType = T;
  using DefaultValType = void;
  using RenameName = void;
};

template <class T>
using UnwrapField = UnwrapFieldImpl<std::remove_cvref_t<T>>;

template <class T>
struct UnwrapPassthrough : UnwrapField<T> {
  static constexpr bool is_wrapper = true;
  static constexpr bool is_commented = false;
};

template <internal::StringLiteral N, class T>
struct UnwrapFieldImpl<Rename<N, T>> : UnwrapPassthrough<T> {
  using RenameName = Literal<N>;
};

template <internal::StringLiteral N, class T>
struct UnwrapFieldImpl<Short<N, T>> : UnwrapPassthrough<T> {};

template <class T>
struct UnwrapFieldImpl<Positional<T>> : UnwrapPassthrough<T> {};

template <class T>
struct UnwrapFieldImpl<DefaultVal<T>> : UnwrapPassthrough<T> {
  static constexpr bool defaulted = true;
  using DefaultValType = DefaultVal<T>;
};

template <class T, bool SkipSer, bool SkipDeser>
struct UnwrapFieldImpl<Skip<T, SkipSer, SkipDeser>> : UnwrapPassthrough<T> {
  static constexpr bool skip_read = SkipDeser || UnwrapField<T>::skip_read;
  static constexpr bool skip_write = SkipSer || UnwrapField<T>::skip_write;
};

template <internal::StringLiteral D, class T>
struct UnwrapFieldImpl<Description<D, T>> : UnwrapPassthrough<T> {};

template <internal::StringLiteral M, internal::StringLiteral D, class T>
struct UnwrapFieldImpl<Deprecated<M, D, T>> : UnwrapPassthrough<T> {};

template <class T>
struct UnwrapFieldImpl<Commented<T>> : UnwrapField<T> {
  static constexpr bool is_wrapper = false;
  static constexpr bool is_commented = true;
};

template <class T>
struct UnwrapFieldImpl<Attribute<T>> : UnwrapPassthrough<T> {
  static constexpr bool is_attribute = true;
};

template <class T>
inline constexpr bool is_commented_wrapper_v = []() consteval {
  if constexpr (requires { UnwrapField<T>::is_commented; }) {
    return static_cast<bool>(UnwrapField<T>::is_commented);
  } else {
    return false;
  }
}();

/// Transparent value-forwarding wrappers whose `.value()` exposes the wrapped
/// value directly without changing write semantics beyond `UnwrapField` rules.
template <class T>
inline constexpr bool is_value_wrapper_v = []() consteval {
  if constexpr (requires { UnwrapField<T>::is_wrapper; }) {
    return static_cast<bool>(UnwrapField<T>::is_wrapper);
  } else {
    return false;
  }
}();

/// True iff `T` is an outer passthrough (`is_wrapper`) or `Commented`
/// (`is_commented`) wrapper rather than a leaf or direct presence wrapper.
template <class T>
consteval bool is_passthrough_or_commented_wrapper() noexcept {
  return is_value_wrapper_v<T> || is_commented_wrapper_v<T>;
}

/// True iff `T` itself is an owning `PresenceMode::omittable` / `present`
/// wrapper (`rfl::Omittable`, `rfl::Present`, or custom D3 `UnwrapFieldImpl`
/// presence wrappers such as `WbOmittable` / `LocalPresent`, including ones
/// that omit `is_wrapper`/`is_commented`), rather than an outer passthrough or
/// commented wrapper propagating an inner field's `presence`.
template <class T>
consteval bool is_direct_presence_wrapper() noexcept {
  if constexpr (UnwrapField<T>::presence == PresenceMode::inherent) {
    return false;
  } else {
    return !is_passthrough_or_commented_wrapper<T>();
  }
}

/// Recursively peels pointers and transparent field wrappers (including
/// `Commented`) to obtain a reference to the unwrapped `Inner` value.
/// Deleted for rvalue arguments to prevent returning dangling references.
template <class T>
decltype(auto) unwrap_field_value(T& _val) noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (std::is_pointer_v<U>) {
    return unwrap_field_value(*_val);
  } else if constexpr (is_value_wrapper_v<U> || is_commented_wrapper_v<U>) {
    return unwrap_field_value(_val.value());
  } else {
    return (_val);
  }
}

template <class T>
void unwrap_field_value(const T&&) = delete;

}  // namespace internal
}  // namespace rfl

#endif
