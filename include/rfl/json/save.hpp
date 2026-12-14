#ifndef RFL_JSON_SAVE_HPP_
#define RFL_JSON_SAVE_HPP_

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "../thirdparty/yyjson.h"
#endif

#include <string>

#include "../Result.hpp"
#include "../io/save_string.hpp"
#include "write.hpp"

namespace rfl {
namespace json {

/// Saves an object to a JSON file (default compact format).
/// Separate 2-arg overload forwards the default compact write overload of
/// `write.hpp` without passing a runtime flag argument.
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _fname The filename/path where the JSON file will be saved
/// @param _obj The object to serialize to JSON
/// @return Result containing Nothing on success or an error message on failure
template <class... Ps>
Result<Nothing> save(const std::string& _fname, const auto& _obj) {
  const auto write_func = [](const auto& _obj_ref, auto& _stream) -> auto& {
    return write<Ps...>(_obj_ref, _stream);
  };
  return rfl::io::save_string(_fname, _obj, write_func);
}

/// Saves an object to a JSON file with explicit yyjson write flags (e.g.
/// `rfl::json::pretty`).
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _fname The filename/path where the JSON file will be saved
/// @param _obj The object to serialize to JSON
/// @param _flag Explicit yyjson flags for formatting
/// @return Result containing Nothing on success or an error message on failure
template <class... Ps>
Result<Nothing> save(const std::string& _fname, const auto& _obj,
                     const yyjson_write_flag _flag) {
  const auto write_func = [_flag](const auto& _obj_ref,
                                  auto& _stream) -> auto& {
    return write<Ps...>(_obj_ref, _stream, _flag);
  };
  return rfl::io::save_string(_fname, _obj, write_func);
}

}  // namespace json
}  // namespace rfl

#endif
