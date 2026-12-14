#ifndef RFL_JSON_INTERNAL_DIRECTGENERIC_HPP_
#define RFL_JSON_INTERNAL_DIRECTGENERIC_HPP_

#include <iosfwd>
#include <string>
#include <string_view>

#include "../../Generic.hpp"
#include "../../common.hpp"

namespace rfl::json::internal {

struct DirectJsonBuf;

/// Streams a single JSON value starting at `_p` directly into `_out` with zero
/// intermediate yyjson_doc DOM. Returns pointer right after the value, or
/// nullptr on invalid JSON / depth > 256.
RFL_API const char* stream_read_generic_value(const char* _p, const char* _end,
                                              Generic& _out, int _depth = 0);

/// Speculatively parses a complete JSON document into `rfl::Generic` in one
/// pass without allocating a `yyjson_doc` DOM. Returns `true` on success;
/// returns `false` on any syntax error so caller can fall back to `yyjson`
/// for exact diagnostic error messages.
RFL_API bool try_read_generic_direct(std::string_view _json_str, Generic& _out);

/// Writes `rfl::Generic` directly into `_buf` (compact RFC 8259 JSON, zero
/// `yyjson_mut_doc`, zero `Writer` overhead).
RFL_API void write_generic_into_buf(DirectJsonBuf& _buf, const Generic& _val);

/// Serializes `rfl::Generic` directly to a compact JSON `std::string`.
RFL_API std::string write_generic_direct_str(const Generic& _val);

/// Serializes `rfl::Generic` directly into an existing `std::string` buffer.
RFL_API void write_generic_direct_into(const Generic& _val, std::string& _out);

/// Serializes `rfl::Generic` directly to an `std::ostream`.
RFL_API void write_generic_direct_stream(const Generic& _val,
                                         std::ostream& _stream);

}  // namespace rfl::json::internal

#endif
