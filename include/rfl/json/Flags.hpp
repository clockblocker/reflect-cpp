#ifndef RFL_JSON_FLAGS_HPP_
#define RFL_JSON_FLAGS_HPP_

#include <cstdint>

namespace rfl::json {

/// Bitmask of optional flags accepted by `rfl::json::read` / `rfl::json::load`.
using ReadFlag = std::uint32_t;

/// Bitmask of optional flags accepted by `rfl::json::write` / `rfl::json::save`
/// / `rfl::json::to_schema`.
using WriteFlag = std::uint32_t;

/// Default strict RFC 8259 reading mode (zero flags).
inline constexpr ReadFlag read_default = 0U;

/// Allow a trailing comma before `}` or `]` when reading JSON.
inline constexpr ReadFlag allow_trailing_commas = 1U << 0;

/// Allow C/C++ style `//` and `/* ... */` comments when reading JSON.
inline constexpr ReadFlag allow_comments = 1U << 1;

/// Skip a leading UTF-8 BOM (`\xEF\xBB\xBF`) when reading JSON.
inline constexpr ReadFlag allow_bom = 1U << 2;

/// Allow non-standard `NaN` / `Infinity` / `-Infinity` literals when reading
/// or writing JSON.
inline constexpr std::uint32_t allow_inf_and_nan = 1U << 3;

/// Default compact RFC 8259 writing mode (zero flags).
inline constexpr WriteFlag write_default = 0U;

/// Write JSON pretty-printed with 4-space indentation.
inline constexpr WriteFlag pretty = 1U << 0;

/// Write JSON pretty-printed with 2-space indentation.
inline constexpr WriteFlag pretty_two_spaces = 1U << 1;

/// Escape non-ASCII UTF-8 characters as `\uXXXX` (or UTF-16 surrogate pairs).
inline constexpr WriteFlag escape_unicode = 1U << 2;

/// Escape forward slashes `/` as `\/` inside JSON strings.
inline constexpr WriteFlag escape_slashes = 1U << 4;

/// Append a trailing newline `\n` after the serialized JSON document.
inline constexpr WriteFlag newline_at_end = 1U << 5;

}  // namespace rfl::json

#endif
