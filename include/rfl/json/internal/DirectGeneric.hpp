#ifndef RFL_JSON_INTERNAL_DIRECTGENERIC_HPP_
#define RFL_JSON_INTERNAL_DIRECTGENERIC_HPP_

#include <iosfwd>
#include <string>
#include <string_view>

#include "../../Generic.hpp"
#include "../../Result.hpp"
#include "../../common.hpp"
#include "../Flags.hpp"

namespace rfl::json::internal {

struct DirectJsonBuf;

/// Streams a single JSON value starting at `_p` directly into `_out` with zero
/// intermediate DOM. Returns pointer right after the value, or nullptr on
/// invalid JSON. Supports arbitrary nesting depth via cold iterative fallback.
RFL_API const char* stream_read_generic_value(const char* _p, const char* _end,
                                              Generic& _out, int _depth = 0);

/// Parses a complete JSON document into `rfl::Generic` in one pass.
RFL_API bool try_read_generic_direct(std::string_view _json_str, Generic& _out);

/// Parses a complete JSON document into `rfl::Generic` with optional native
/// `ReadFlag`s, returning descriptive native syntax errors on failure.
RFL_API Result<Generic> read_generic_direct_result(std::string_view _json_str,
                                                   ReadFlag _flag = 0);

/// Writes `rfl::Generic` directly into `_buf` (compact RFC 8259 JSON).
RFL_API void write_generic_into_buf(DirectJsonBuf& _buf, const Generic& _val);

/// Serializes `rfl::Generic` directly to a compact JSON `std::string`.
RFL_API std::string write_generic_direct_str(const Generic& _val);

/// Serializes `rfl::Generic` with optional native `WriteFlag`s.
RFL_API std::string write_generic_direct_flags_str(const Generic& _val,
                                                   WriteFlag _flag);

/// Serializes `rfl::Generic` directly into an existing `std::string` buffer.
RFL_API void write_generic_direct_into(const Generic& _val, std::string& _out);

/// Serializes `rfl::Generic` with optional native `WriteFlag`s into `_out`.
RFL_API void write_generic_direct_flags_into(const Generic& _val,
                                             std::string& _out,
                                             WriteFlag _flag);

/// Serializes `rfl::Generic` directly to an `std::ostream`.
RFL_API void write_generic_direct_stream(const Generic& _val,
                                         std::ostream& _stream);

/// Serializes `rfl::Generic` with optional native `WriteFlag`s to `_stream`.
RFL_API void write_generic_direct_flags_stream(const Generic& _val,
                                               std::ostream& _stream,
                                               WriteFlag _flag);

}  // namespace rfl::json::internal

#endif
