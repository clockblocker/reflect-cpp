#ifndef RFL_UNQUALIFIEDSCHEMANAMES_HPP_
#define RFL_UNQUALIFIEDSCHEMANAMES_HPP_

namespace rfl {

/// Opt-in schema-generation marker processor: emits the unqualified C++
/// identifier as the `$defs` schema name for plain non-template named types
/// (for example `my::ns::ExportConfig` -> `"ExportConfig"`), while preserving
/// explicit `rfl::SchemaName<T>` overrides and full duplicate-name collision
/// detection via `finalize_definition_names`.
///
/// Conservative fallback: templates, anonymous/local/unnamed types, projected
/// `rfl::NamedTuple` aliases, and `rfl::Readonly<T>` do not infer unqualified
/// names and keep their existing behavior unless `rfl::SchemaName` is
/// specialized explicitly.
///
/// Has zero effect on runtime serialization or deserialization (stripped by
/// `Processors`, `DirectJson`, and `DirectMsgPack`).
struct UnqualifiedSchemaNames {
  static constexpr bool is_marker_processor = true;
  static constexpr bool is_schema_name_policy = true;
};

}  // namespace rfl

#endif  // RFL_UNQUALIFIEDSCHEMANAMES_HPP_
