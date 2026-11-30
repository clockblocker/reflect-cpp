#ifndef RFL_SCHEMAEXTENSION_HPP_
#define RFL_SCHEMAEXTENSION_HPP_

#include <concepts>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "Generic.hpp"
#include "Object.hpp"

namespace rfl {

/// Optional Draft 2020-12 JSON Schema annotations (`title`, `examples`, and
/// arbitrary `x-*` extension properties) attachable via `rfl::SchemaExtension`.
struct SchemaAnnotations {
  std::optional<std::string> title = std::nullopt;
  std::optional<std::vector<Generic>> examples = std::nullopt;
  Object<Generic> extensions = {};

  bool empty() const noexcept {
    return (!title.has_value() || title->empty()) &&
           (!examples.has_value() || examples->empty()) &&
           extensions.empty();
  }
};

/// Specialize `rfl::SchemaExtension<T>` on a custom wrapper type (such as
/// `ConfigOption<T>`) or struct to attach `title`, `examples`, and arbitrary
/// `x-*` extension keywords to its generated JSON Schema node.
///
/// Supported members:
/// - `static rfl::SchemaAnnotations annotations();` AND/OR
/// - `static rfl::Object<rfl::Generic> extensions();`
/// - `static constexpr bool inline_schema = true;` (optional, for reflection
///   wrappers that should emit their schema inline rather than via `$defs`).
template <class T>
struct SchemaExtension {};

namespace internal {

template <class T>
concept HasSchemaExtensionAnnotationsFn = requires {
  { SchemaExtension<T>::annotations() } -> std::convertible_to<SchemaAnnotations>;
};

template <class T>
concept HasSchemaExtensionExtensionsFn = requires {
  { SchemaExtension<T>::extensions() } -> std::convertible_to<Object<Generic>>;
};

template <class T>
concept HasSchemaExtensionInlineFlag = requires {
  { SchemaExtension<T>::inline_schema } -> std::convertible_to<bool>;
};

template <class T>
consteval bool schema_extension_inline() {
  using U = std::remove_cvref_t<T>;
  if constexpr (HasSchemaExtensionInlineFlag<U>) {
    return static_cast<bool>(SchemaExtension<U>::inline_schema);
  } else {
    return false;
  }
}

template <class T>
inline constexpr bool schema_extension_inline_v = schema_extension_inline<T>();

template <class T>
inline constexpr bool has_schema_annotations_v =
    HasSchemaExtensionAnnotationsFn<std::remove_cvref_t<T>> ||
    HasSchemaExtensionExtensionsFn<std::remove_cvref_t<T>>;

template <class T>
inline SchemaAnnotations get_schema_annotations() {
  using U = std::remove_cvref_t<T>;
  SchemaAnnotations out;
  if constexpr (HasSchemaExtensionAnnotationsFn<U>) {
    auto ext = SchemaExtension<U>::annotations();
    if (ext.title && !ext.title->empty()) out.title = std::move(ext.title);
    if (ext.examples && !ext.examples->empty()) {
      out.examples = std::move(ext.examples);
    }
    for (const auto& [k, v] : ext.extensions) {
      out.extensions[k] = v;
    }
  }
  if constexpr (HasSchemaExtensionExtensionsFn<U>) {
    for (const auto& [k, v] : SchemaExtension<U>::extensions()) {
      out.extensions[k] = v;
    }
  }
  return out;
}

}  // namespace internal
}  // namespace rfl

#endif  // RFL_SCHEMAEXTENSION_HPP_
