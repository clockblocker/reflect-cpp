#ifndef RFL_INTERNAL_STRINGS_UTF8_CONVERSIONS_HPP_
#define RFL_INTERNAL_STRINGS_UTF8_CONVERSIONS_HPP_

#include <optional>
#include <string>

#include "../../common.hpp"

namespace rfl::internal::strings {

/// Converts a UTF-8-encoded std::string to a std::wstring. Returns std::nullopt
/// if the input is not well-formed UTF-8.
RFL_API std::optional<std::wstring> utf8_to_wstring(const std::string& _str);

/// Converts a std::wstring to a UTF-8-encoded std::string. Returns std::nullopt
/// if the input contains unpaired surrogates or otherwise invalid code units.
RFL_API std::optional<std::string> wstring_to_utf8(const std::wstring& _str);

}  // namespace rfl::internal::strings

#endif
