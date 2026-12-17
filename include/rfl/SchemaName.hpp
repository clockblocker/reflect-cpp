#ifndef RFL_SCHEMANAME_HPP_
#define RFL_SCHEMANAME_HPP_

#include <concepts>
#include <string>
#include <string_view>
#include <type_traits>

namespace rfl {

/// Specialize `rfl::SchemaName<T>` to override the `$defs` identifier emitted
/// for type `T`. Names must be stable, unique within the schema, and use
/// only ASCII letters, digits, underscores, dots and hyphens. An empty
/// name keeps the generated identifier.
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
  if constexpr (HasSchemaNameTraitFn<U>) {
    if constexpr (std::is_same_v<
                      std::remove_cvref_t<decltype(SchemaName<U>::value())>,
                      std::string>) {
      return SchemaName<U>::value();
    } else {
      return std::string(std::string_view(SchemaName<U>::value()));
    }
  } else if constexpr (HasSchemaNameTraitVar<U>) {
    return std::string(std::string_view(SchemaName<U>::value));
  } else {
    return {};
  }
}

}  // namespace internal
}  // namespace rfl

#endif  // RFL_SCHEMANAME_HPP_
