#ifndef RFL_PARSING_SCHEMA_POLICY_HPP_
#define RFL_PARSING_SCHEMA_POLICY_HPP_

#include <cstdint>

namespace rfl::parsing::schema {

/// Controls how `std::bitset<N>` is represented in generated schemas.
enum class BitsetMode : std::uint8_t {
  string_pattern,
  bytestring,
};

/// Controls which field directions are included in generated schemas.
enum class DirectionMode : std::uint8_t {
  input,          // Default: omits skip_read; matches parser input schemas
  output,         // Response schema: omits skip_write; includes skip_read
  bidirectional,  // Omits only fields skipped in both directions
};

/// Value-typed format-neutral schema generation policy replacing `<R, W>`.
struct Policy {
  bool schemaful = false;
  bool all_required = false;  // combined via (all_required || no_optionals_v<P>)
  bool ignore_empty_containers = false;
  bool allow_generic = true;
  bool allow_skip = true;
  bool emit_defaults = true;        // false for binary schemas (Avro, Cap'n Proto)
  bool force_field_names = false;   // true for XML/Env where NoFieldNames is ignored
  BitsetMode bitset_mode = BitsetMode::string_pattern;
  DirectionMode direction = DirectionMode::input;
};

/// Default policy for JSON Schema, OpenAPI, TypeScript, RPC manifests, and
/// format-independent reflection discovery (`-DREFLECTCPP_JSON=OFF`).
inline constexpr Policy kDefaultPolicy{};

/// Policy for schemaful binary formats (Avro, Cap'n Proto).
inline constexpr Policy kSchemafulBinaryPolicy{
    .schemaful = true,
    .all_required = true,
    .ignore_empty_containers = false,
    .allow_generic = false,
    .allow_skip = false,
    .emit_defaults = false,
    .force_field_names = false,
    .bitset_mode = BitsetMode::bytestring,
    .direction = DirectionMode::input,
};

}  // namespace rfl::parsing::schema

#endif
