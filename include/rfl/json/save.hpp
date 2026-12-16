#ifndef RFL_JSON_SAVE_HPP_
#define RFL_JSON_SAVE_HPP_

#include <iosfwd>
#include <string>
#include <type_traits>

#include "../Result.hpp"
#include "Flags.hpp"
#include "internal/stream_io.hpp"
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
  using T = std::remove_cvref_t<decltype(_obj)>;
  const auto write_fn = [](const void* const _ptr, std::ostream& _os) {
    write<Ps...>(*static_cast<const T*>(_ptr), _os);
  };
  return internal::save_file_via_stream(_fname, __builtin_addressof(_obj),
                                        write_fn);
}

/// Saves an object to a JSON file with explicit JSON write flags (e.g.
/// `rfl::json::pretty`).
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _fname The filename/path where the JSON file will be saved
/// @param _obj The object to serialize to JSON
/// @param _flag Explicit JSON write flags for formatting
/// @return Result containing Nothing on success or an error message on failure
template <class... Ps>
Result<Nothing> save(const std::string& _fname, const auto& _obj,
                     const WriteFlag _flag) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  struct Ctx {
    const T* obj;
    WriteFlag flag;
  };
  const Ctx ctx{__builtin_addressof(_obj), _flag};
  const auto write_fn = [](const void* const _ptr, std::ostream& _os) {
    const auto* const c = static_cast<const Ctx*>(_ptr);
    write<Ps...>(*c->obj, _os, c->flag);
  };
  return internal::save_file_via_stream(_fname, &ctx, write_fn);
}

}  // namespace json
}  // namespace rfl

#endif
