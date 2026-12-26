#ifndef RFL_JSON_SAVE_HPP_
#define RFL_JSON_SAVE_HPP_

#include <exception>
#include <string>

#include "../Result.hpp"
#include "../io/save_string.hpp"
#include "Flags.hpp"
#include "write.hpp"

namespace rfl {
namespace json {

/// Saves an object to a JSON file.
/// Serializes a C++ object to JSON and writes it to a file using compile-time
/// reflection.
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _fname The filename/path where the JSON file will be saved
/// @param _obj The object to serialize to JSON
/// @param _flag Native JSON write flags (e.g., `pretty`, `pretty_two_spaces`,
/// `escape_unicode`, `escape_slashes`, `newline_at_end`, `allow_inf_and_nan`,
/// `inf_and_nan_as_null`, default: `write_default`)
/// @return Result containing Nothing on success or an error message on failure
template <class... Ps>
Result<Nothing> save(const std::string& _fname, const auto& _obj,
                     const WriteFlags _flag = write_default) {
  try {
    const auto bytes = write<Ps...>(_obj, _flag);
    return rfl::io::save_string(
        _fname, bytes, [](const auto& text, auto& stream) {
          stream.write(text.data(), static_cast<std::streamsize>(text.size()));
        });
  } catch (const std::exception& e) {
    return error(e.what());
  }
}

}  // namespace json
}  // namespace rfl

#endif
