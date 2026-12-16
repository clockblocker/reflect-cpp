#ifndef RFL_JSON_LOAD_HPP_
#define RFL_JSON_LOAD_HPP_

#include <string>

#include "../Result.hpp"
#include "../internal/wrap_in_rfl_array_t.hpp"
#include "Flags.hpp"
#include "internal/stream_io.hpp"
#include "read.hpp"

namespace rfl {
namespace json {

/// Loads an object from a JSON file (strict RFC 8259 default).
/// Separate 1-arg overload avoids instantiating flagged read paths when no
/// runtime flags are passed.
/// @tparam T The type to parse into
/// @tparam Ps Processors to apply during parsing (transforms the data)
/// @param _fname The filename/path of the JSON file to load
/// @return Result containing either the parsed object of type T or an error
/// message
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> load(const std::string& _fname) {
  return internal::load_file_string(_fname).and_then(
      [](const std::string& _str) { return read<T, Ps...>(_str); });
}

/// Loads an object from a JSON file with explicit native JSON read flags.
/// @tparam T The type to parse into
/// @tparam Ps Processors to apply during parsing (transforms the data)
/// @param _fname The filename/path of the JSON file to load
/// @param _flag Explicit native JSON read flags
/// @return Result containing either the parsed object of type T or an error
/// message
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> load(const std::string& _fname,
                                                   const ReadFlag _flag) {
  return internal::load_file_string(_fname).and_then(
      [_flag](const std::string& _str) { return read<T, Ps...>(_str, _flag); });
}

}  // namespace json
}  // namespace rfl

#endif
