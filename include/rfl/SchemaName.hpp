#ifndef RFL_SCHEMANAME_HPP_
#define RFL_SCHEMANAME_HPP_

#include <array>
#include <concepts>
#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "UnqualifiedSchemaNames.hpp"
#include "internal/get_type_name.hpp"
#include "internal/has_reflection_type_v.hpp"
#include "internal/has_reflector.hpp"
#include "internal/unwrap_field.hpp"

namespace rfl {

template <class T>
class ExtraFields;

template <class... FieldTypes>
class NamedTuple;

template <class... Ps>
struct Processors;

/// Specialize `rfl::SchemaName<T>` to override the `$defs` identifier emitted
/// for type `T`. Names must be stable, unique within the schema, start with an
/// ASCII letter, digit, or underscore, and use only ASCII letters, digits,
/// underscores, dots, and hyphens. An empty (or null) name keeps the default.
///
/// Provide one of the following members.
/// - `static constexpr std::string_view value = "ExportConfig";`
/// - `static std::string_view value();` (or returning `std::string`).
template <class T>
struct SchemaName {};

namespace internal {

template <class T>
concept HasSchemaNameTraitVar = requires {
  { SchemaName<T>::value } -> std::convertible_to<std::string_view>;
  requires !std::is_member_object_pointer_v<decltype(&SchemaName<T>::value)>;
};

template <class T>
concept HasSchemaNameTraitFn = requires {
  { SchemaName<T>::value() } -> std::convertible_to<std::string_view>;
};

template <class T>
inline constexpr bool has_schema_name_v =
    HasSchemaNameTraitVar<std::remove_cvref_t<T>> ||
    HasSchemaNameTraitFn<std::remove_cvref_t<T>>;

template <class T>
constexpr bool schema_name_value_is_nonempty(T&& _s) {
  using S = std::remove_cvref_t<T>;
  if constexpr (std::is_same_v<S, std::nullptr_t>) {
    return false;
  } else if constexpr (std::is_pointer_v<S>) {
    return _s != nullptr && _s[0] != '\0';
  } else {
    return !std::string_view(std::forward<T>(_s)).empty();
  }
}

template <class T>
concept HasConstexprEmptySchemaNameVar =
    HasSchemaNameTraitVar<T> &&
    requires {
      typename std::enable_if_t<
          !schema_name_value_is_nonempty(SchemaName<T>::value)>;
    };

template <class T>
concept HasConstexprEmptySchemaNameFn =
    HasSchemaNameTraitFn<T> &&
    requires {
      typename std::enable_if_t<
          !schema_name_value_is_nonempty(SchemaName<T>::value())>;
    };

template <class T>
consteval bool has_maybe_nonempty_schema_name() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (HasSchemaNameTraitFn<U>) {
    return !HasConstexprEmptySchemaNameFn<U>;
  } else if constexpr (HasSchemaNameTraitVar<U>) {
    return !HasConstexprEmptySchemaNameVar<U>;
  } else {
    return false;
  }
}

template <class T>
inline constexpr bool has_maybe_nonempty_schema_name_v =
    has_maybe_nonempty_schema_name<T>();

template <class T>
inline std::string get_schema_name() {
  using U = std::remove_cvref_t<T>;
  auto to_string = [](auto&& _s) -> std::string {
    using S = std::remove_cvref_t<decltype(_s)>;
    if constexpr (std::is_same_v<S, std::string>) {
      return std::forward<decltype(_s)>(_s);
    } else if constexpr (std::is_same_v<S, std::nullptr_t>) {
      return {};
    } else if constexpr (std::is_pointer_v<S>) {
      return _s ? std::string(_s) : std::string{};
    } else {
      return std::string(std::string_view(_s));
    }
  };
  if constexpr (HasSchemaNameTraitFn<U>) {
    return to_string(SchemaName<U>::value());
  } else if constexpr (HasSchemaNameTraitVar<U>) {
    return to_string(SchemaName<U>::value);
  } else {
    return {};
  }
}

template <class... FieldTypes>
class ReadonlyNamedTuple;

template <class T>
struct schema_name_readonly_unwrap {
  using type = std::remove_cvref_t<T>;
};

template <class... FieldTypes>
struct schema_name_readonly_unwrap<ReadonlyNamedTuple<FieldTypes...>> {
  using type = NamedTuple<FieldTypes...>;
};

template <class T>
using schema_name_fallback_t =
    typename schema_name_readonly_unwrap<std::remove_cvref_t<T>>::type;

template <class T>
struct is_schema_named_tuple : std::false_type {};

template <class... FieldTypes>
struct is_schema_named_tuple<NamedTuple<FieldTypes...>> : std::true_type {};

template <class T>
inline constexpr bool is_schema_named_tuple_v =
    is_schema_named_tuple<std::remove_cvref_t<T>>::value;

template <class T>
struct is_schema_readonly : std::false_type {};

template <class... FieldTypes>
struct is_schema_readonly<ReadonlyNamedTuple<FieldTypes...>> : std::true_type {
};

template <class T>
inline constexpr bool is_schema_readonly_v =
    is_schema_readonly<std::remove_cvref_t<T>>::value;

template <class T>
struct is_schema_std_array : std::false_type {};

template <class T, std::size_t N>
struct is_schema_std_array<std::array<T, N>> : std::true_type {};

template <class T>
inline constexpr bool is_schema_std_array_v =
    is_schema_std_array<std::remove_cvref_t<T>>::value;

template <class T>
struct is_schema_literal : std::false_type {};

template <StringLiteral... _fields>
struct is_schema_literal<Literal<_fields...>> : std::true_type {};

template <class T>
inline constexpr bool is_schema_literal_v =
    is_schema_literal<std::remove_cvref_t<T>>::value;

template <class T>
struct is_schema_extra_fields : std::false_type {};

template <class T>
struct is_schema_extra_fields<ExtraFields<T>> : std::true_type {};

template <class T>
inline constexpr bool is_schema_extra_fields_v =
    is_schema_extra_fields<std::remove_cvref_t<T>>::value;

template <class T>
concept IsSchemaValidator = requires {
  typename std::remove_cvref_t<T>::ReflectionType;
  typename std::remove_cvref_t<T>::ValueType;
  typename std::remove_cvref_t<T>::ValidationType;
  typename std::remove_cvref_t<T>::Constraints;
  requires std::same_as<typename std::remove_cvref_t<T>::ReflectionType,
                        typename std::remove_cvref_t<T>::ValueType>;
  { std::remove_cvref_t<T>::kHasFastIsValid } -> std::convertible_to<bool>;
};

template <class T>
concept HasSchemaReadonlyView =
    std::is_class_v<std::remove_cvref_t<T>> && !is_schema_readonly_v<T> &&
    requires(const std::remove_cvref_t<T>& _ro) {
      sizeof(std::remove_cvref_t<T>);
      typename std::remove_cvref_t<T>::RflReadonlyTag;
      _ro.named_tuple();
    } &&
    !std::is_volatile_v<std::remove_reference_t<decltype(std::declval<
        const std::remove_cvref_t<T>&>().named_tuple())>> &&
    is_schema_named_tuple_v<decltype(std::declval<
        const std::remove_cvref_t<T>&>().named_tuple())>;

template <class T>
consteval bool is_schema_defs_published() noexcept {
  using Raw = std::remove_cvref_t<T>;
  if constexpr (!std::is_class_v<Raw> && !std::is_enum_v<Raw>) {
    return false;
  } else if constexpr (std::is_enum_v<Raw>) {
    return has_read_reflector<Raw> || has_write_reflector<Raw>;
  } else if constexpr (is_schema_named_tuple_v<Raw> ||
                       is_schema_readonly_v<Raw> ||
                       is_schema_std_array_v<Raw> ||
                       is_schema_extra_fields_v<Raw> ||
                       is_schema_literal_v<Raw> || IsSchemaValidator<Raw>) {
    return false;
  } else if constexpr ((is_value_wrapper_v<Raw> ||
                        is_commented_wrapper_v<Raw>) &&
                       !has_read_reflector<Raw> &&
                       !has_write_reflector<Raw>) {
    return false;
  } else if constexpr (!requires { sizeof(Raw); }) {
    return false;
  } else {
    return std::is_aggregate_v<Raw> || has_reflection_type_v<Raw> ||
           has_read_reflector<Raw> || has_write_reflector<Raw> ||
           HasSchemaReadonlyView<Raw>;
  }
}

inline std::string sanitize_schema_type_name(std::string _out) {
  for (auto& ch : _out) {
    const unsigned char uch = static_cast<unsigned char>(ch);
    const bool alnum = (uch >= 'A' && uch <= 'Z') ||
                       (uch >= 'a' && uch <= 'z') ||
                       (uch >= '0' && uch <= '9');
    if (!alnum) {
      ch = '_';
    }
  }
  return _out;
}

template <class P>
struct HasUnqualifiedSchemaNames : std::false_type {};

template <>
struct HasUnqualifiedSchemaNames<UnqualifiedSchemaNames> : std::true_type {};

template <class... Ps>
struct HasUnqualifiedSchemaNames<Processors<Ps...>>
    : std::bool_constant<
          (HasUnqualifiedSchemaNames<std::remove_cvref_t<Ps>>::value || ...)> {
};

template <class... Ps>
inline constexpr bool unqualified_schema_names_v =
    (HasUnqualifiedSchemaNames<std::remove_cvref_t<Ps>>::value || ...);

constexpr bool is_schema_ident_start(const char _c) noexcept {
  return (_c >= 'A' && _c <= 'Z') || (_c >= 'a' && _c <= 'z') || _c == '_';
}

constexpr bool is_schema_ident_char(const char _c) noexcept {
  return is_schema_ident_start(_c) || (_c >= '0' && _c <= '9');
}

/// Conservative identifier-only extraction of an unqualified C++ type name
/// from a compiler type-name string. Strips leading MSVC `struct`/`class`/
/// `enum` keywords, requires every `::`-separated qualifier segment to be a
/// plain ASCII C++ identifier (rejecting templates `<...>`, anonymous
/// namespaces, local/unnamed types, pointers, arrays, and spaces), and returns
/// the final unqualified identifier (or empty view on fallback).
constexpr std::string_view infer_unqualified_schema_name(
    std::string_view _raw) noexcept {
  while (!_raw.empty() && _raw.front() == ' ') {
    _raw.remove_prefix(1);
  }
  while (!_raw.empty() && _raw.back() == ' ') {
    _raw.remove_suffix(1);
  }
  if (_raw.starts_with("struct ")) {
    _raw.remove_prefix(7);
  } else if (_raw.starts_with("class ")) {
    _raw.remove_prefix(6);
  } else if (_raw.starts_with("enum class ")) {
    _raw.remove_prefix(11);
  } else if (_raw.starts_with("enum struct ")) {
    _raw.remove_prefix(12);
  } else if (_raw.starts_with("enum ")) {
    _raw.remove_prefix(5);
  }
  while (!_raw.empty() && _raw.front() == ' ') {
    _raw.remove_prefix(1);
  }
  if (_raw.starts_with("::")) {
    _raw.remove_prefix(2);
  }
  if (_raw.empty()) {
    return {};
  }
  std::string_view last_seg{};
  std::size_t pos = 0;
  while (pos < _raw.size()) {
    const std::size_t next = _raw.find("::", pos);
    const std::string_view seg = (next == std::string_view::npos)
                                     ? _raw.substr(pos)
                                     : _raw.substr(pos, next - pos);
    if (seg.empty() || !is_schema_ident_start(seg.front())) {
      return {};
    }
    for (std::size_t i = 1; i < seg.size(); ++i) {
      if (!is_schema_ident_char(seg[i])) {
        return {};
      }
    }
    last_seg = seg;
    if (next == std::string_view::npos) {
      break;
    }
    pos = next + 2;
    if (pos >= _raw.size()) {
      return {};
    }
  }
  return last_seg;
}

}  // namespace internal

/// True when `T` (or its unwrapped `rfl::Readonly<T>` underlying tuple)
/// specializes `rfl::SchemaName`.
template <class T>
inline constexpr bool has_schema_name_v =
    internal::has_schema_name_v<std::remove_cvref_t<T>> ||
    internal::has_schema_name_v<internal::schema_name_fallback_t<T>>;

/// Returns an owned copy of the `rfl::SchemaName<T>` override (empty if none
/// or null). Safe for static literals, nullable C-strings, and by-value
/// `std::string value()` providers. Unwraps `rfl::Readonly<T>` automatically
/// when `rfl::SchemaName<T>` is not specialized directly (or returns empty).
template <class T>
inline std::string schema_name() {
  using Raw = std::remove_cvref_t<T>;
  using Fallback = internal::schema_name_fallback_t<Raw>;
  if constexpr (internal::has_schema_name_v<Raw>) {
    auto name = internal::get_schema_name<Raw>();
    if (!name.empty()) {
      return name;
    }
  }
  if constexpr (!std::is_same_v<Raw, Fallback> &&
                internal::has_schema_name_v<Fallback>) {
    return internal::get_schema_name<Fallback>();
  } else {
    return {};
  }
}

/// Returns the conservative unqualified C++ identifier inferred from `T`
/// (after unwrapping `rfl::Readonly<T>`), or an empty view when `T` is a
/// template, projected `rfl::NamedTuple`, anonymous/local/unnamed type, or
/// non-class/non-enum type.
template <class T>
constexpr std::string_view inferred_schema_name() noexcept {
  using Raw = internal::schema_name_fallback_t<std::remove_cvref_t<T>>;
  if constexpr (!std::is_class_v<Raw> && !std::is_enum_v<Raw>) {
    return {};
  } else if constexpr (internal::is_schema_named_tuple_v<Raw>) {
    return {};
  } else {
    constexpr std::string_view raw = internal::get_type_name_str_view<Raw>();
    return internal::infer_unqualified_schema_name(raw);
  }
}

/// True when `rfl::inferred_schema_name<T>()` produces a non-empty stable
/// unqualified identifier.
template <class T>
inline constexpr bool has_inferred_schema_name_v =
    !inferred_schema_name<T>().empty();

/// Returns the effective `$defs` schema name for `T` under processor list
/// `Ps...` (accepting either `rfl::UnqualifiedSchemaNames` directly or inside
/// `rfl::Processors<...>`):
/// - Explicit `rfl::SchemaName<T>` always wins (including on projected
///   `rfl::NamedTuple` aliases, `rfl::Readonly<T>`, and published string
///   enums).
/// - Inline-only types without explicit `rfl::SchemaName<T>` (`rfl::NamedTuple`,
///   `rfl::Readonly<T>`, inline standard-library/wrapper types, non-reflected
///   enums, and primitives) return empty.
/// - With `rfl::UnqualifiedSchemaNames`, `$defs`-published named classes,
///   custom structural views, and reflected enums return
///   `rfl::inferred_schema_name<T>()` when available.
/// - Otherwise falls back to the full sanitized type name matching default
///   schema generation.
template <class T, class... Ps>
inline std::string resolved_schema_name() {
  using Raw = std::remove_cvref_t<T>;
  if (auto explicit_name = schema_name<Raw>(); !explicit_name.empty()) {
    return explicit_name;
  }
  if constexpr (!internal::is_schema_defs_published<Raw>()) {
    return {};
  } else if constexpr (internal::unqualified_schema_names_v<Ps...> &&
                       has_inferred_schema_name_v<Raw>) {
    return std::string(inferred_schema_name<Raw>());
  } else {
    return internal::sanitize_schema_type_name(
        std::string(internal::get_type_name_str_view<Raw>()));
  }
}

}  // namespace rfl

#endif  // RFL_SCHEMANAME_HPP_
