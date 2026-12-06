#ifndef RFL_INTERNAL_BASE64_HPP_
#define RFL_INTERNAL_BASE64_HPP_

#include <string>
#include <string_view>

#include "../Bytestring.hpp"
#include "../Result.hpp"
#include "../common.hpp"

namespace rfl::internal {

/// Encodes bytes using the standard Base64 alphabet and padding (RFC 4648).
RFL_API std::string encode_base64(const Bytestring& _bytes);

/// Accepts standard and URL-safe Base64, with or without padding, as in
/// ProtoJSON. Invalid characters, lengths and padding are rejected.
RFL_API Result<Bytestring> decode_base64(std::string_view _encoded);

}  // namespace rfl::internal

#endif
