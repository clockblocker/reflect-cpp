#ifndef RFL_SCHEMANAME_HPP_
#define RFL_SCHEMANAME_HPP_

#include <concepts>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace rfl {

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
inline std::string get_schema_name() {
  using U = std::remove_cvref_t<T>;
  auto to_string = [](auto&& _s) -> std::string {
    using S = std::remove_cvref_t<decltype(_s)>;
    if constexpr (std::is_same_v<S, std::string>) {
      return std::forward<decltype(_s)>(_s);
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

}  // namespace internal
}  // namespace rfl

#endif  // RFL_SCHEMANAME_HPP_
