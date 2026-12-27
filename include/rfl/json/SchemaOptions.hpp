#ifndef RFL_JSON_SCHEMAOPTIONS_HPP_
#define RFL_JSON_SCHEMAOPTIONS_HPP_

#include <string>

#include "Flags.hpp"

namespace rfl::json {

/// Controls how `rfl::json::to_schema` handles `$ref` and `$defs`.
enum class InlineDefs {
  /// Default Draft 2020-12 output: keep root `$ref` and emit `$defs`.
  none,
  /// Inline the root `$ref` into the top-level schema and keep `$defs` only
  /// for nested references.
  root,
  /// Inline the root and all acyclic `$ref`s throughout the schema, keeping
  /// `$ref` + `$defs` only for cyclic/recursive definitions.
  all_acyclic,
};

/// Controls how `std::optional<T>` is rendered in JSON Schema.
enum class OptionalStyle {
  /// Default: `{"anyOf": [<T>, {"type": "null"}]}` (omitted from `required`).
  nullable_any_of,
  /// Unwrap `std::optional<T>` directly to `<T>` (omitted from `required`).
  /// Ideal for MCP tool `inputSchema` and doc generators that inspect
  /// `properties[k].type` / `.minimum` / `.enum` directly.
  unwrapped,
  /// Emit `{"type": ["<t>", "null"]}` when unambiguous (simple typed schemas
  /// without `enum`, `const`, `$ref`, or combinators), falling back to
  /// `{"anyOf": [<T>, {"type": "null"}]}` otherwise.
  nullable_type_array,
};

/// Formatting and dialect options for `rfl::json::to_schema`.
struct SchemaOptions {
  /// JSON serialization flags (`rfl::json::pretty`, etc.).
  WriteFlags write_flags = write_default;

  /// Optional top-level `$comment` value (omitted when empty).
  std::string comment = {};

  /// Omit the top-level `"$schema"` keyword (common when embedding schemas
  /// inside MCP `tools/list` `inputSchema` or OpenAI function parameters).
  bool omit_schema_keyword = false;

  /// Omit `"$defs": {}` when no definitions are emitted.
  bool omit_empty_defs = false;

  /// Omit `"required": []` on objects that have no required properties.
  bool omit_empty_required = false;

  /// Controls `$ref` inlining (`none`, `root`, or `all_acyclic`).
  InlineDefs inline_defs = InlineDefs::none;

  /// Controls how `std::optional<T>` is rendered (`nullable_any_of`,
  /// `unwrapped`, or `nullable_type_array`).
  OptionalStyle optional_style = OptionalStyle::nullable_any_of;

  /// Include every object property in `"required"` (even `std::optional<T>`
  /// and `rfl::DefaultVal<T>`). Required by OpenAI Structured Outputs
  /// (`strict: true`), where optional fields are represented via nullable
  /// types rather than key omission. Overrides `rfl::DefaultIfMissing` for
  /// schema emission.
  bool all_properties_required = false;

  /// Emit `"additionalProperties": false` on every object schema even when
  /// `rfl::NoExtraFields` was not passed. Required by OpenAI Structured
  /// Outputs (`strict: true`).
  bool force_additional_properties_false = false;

  /// Avoid sibling keywords alongside `"$ref"` (e.g. `description`, `default`)
  /// by wrapping annotated `$ref` nodes in `{"anyOf": [{"$ref": ...}]}` as
  /// required by OpenAI Structured Outputs and Draft-07 validators.
  bool no_ref_siblings = false;

  /// Preset for MCP `tools/list` `inputSchema`: flat inline acyclic defs,
  /// unwrapped optionals, no `$schema`, and no empty `$defs` or `required`.
  static SchemaOptions mcp(const WriteFlags _write_flags = write_default) {
    SchemaOptions opts;
    opts.write_flags = _write_flags;
    opts.omit_schema_keyword = true;
    opts.omit_empty_defs = true;
    opts.omit_empty_required = true;
    opts.inline_defs = InlineDefs::all_acyclic;
    opts.optional_style = OptionalStyle::unwrapped;
    return opts;
  }

  /// Preset for OpenAI Structured Outputs / strict function calling
  /// (`strict: true`): flat inline acyclic defs, no `$schema`, no empty
  /// `$defs`, every property in `"required"`, `"additionalProperties": false`
  /// on every object, no `$ref` siblings, and nullable `type: ["<t>", "null"]`
  /// (falling back to `anyOf` for `$ref`/enums/combinators) for optionals.
  static SchemaOptions openai_strict(
      const WriteFlags _write_flags = write_default) {
    SchemaOptions opts;
    opts.write_flags = _write_flags;
    opts.omit_schema_keyword = true;
    opts.omit_empty_defs = true;
    opts.inline_defs = InlineDefs::all_acyclic;
    opts.optional_style = OptionalStyle::nullable_type_array;
    opts.all_properties_required = true;
    opts.force_additional_properties_false = true;
    opts.no_ref_siblings = true;
    return opts;
  }
};

}  // namespace rfl::json

#endif
