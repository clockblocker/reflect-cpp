#ifndef RFL_JSON_SCHEMAOPTIONS_HPP_
#define RFL_JSON_SCHEMAOPTIONS_HPP_

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "../thirdparty/yyjson.h"
#endif

#include <string>

namespace rfl::json {

/// Formatting and structural options for `rfl::json::to_schema`.
struct SchemaOptions {
  /// yyjson write flags (for example, `YYJSON_WRITE_PRETTY`).
  yyjson_write_flag flag = 0;

  /// Optional top-level `"$comment"` string.
  std::string comment = "";

  /// When true and the root schema is a `$ref` into `$defs`, inline that
  /// definition directly into the root schema object. If the root definition is
  /// not referenced recursively, it is omitted from `$defs`.
  bool inline_root = false;

  /// When true, omit the top-level `"$schema"` keyword.
  bool omit_schema_keyword = false;

  /// When true, omit `"$defs": {}` when no definitions are emitted.
  bool omit_empty_defs = false;

  /// When true, emit `std::optional<T>` properties directly as `T`'s schema
  /// (still excluding them from `"required"`) instead of wrapping in
  /// `{"anyOf":[T,{"type":"null"}]}`.
  bool unwrap_optionals = false;

  /// When true, omit `"required": []` on object schemas with no required
  /// fields.
  bool omit_empty_required = false;

  /// Preset producing a flat, inline JSON Schema object suitable for MCP
  /// `tools/list`, OpenAI function calling, and Anthropic `input_schema`.
  static SchemaOptions flat(const yyjson_write_flag _flag = 0) {
    return SchemaOptions{
        .flag = _flag,
        .comment = "",
        .inline_root = true,
        .omit_schema_keyword = true,
        .omit_empty_defs = true,
        .unwrap_optionals = true,
        .omit_empty_required = true,
    };
  }
};

}  // namespace rfl::json

#endif
