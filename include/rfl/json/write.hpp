#ifndef RFL_JSON_WRITE_HPP_
#define RFL_JSON_WRITE_HPP_

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "../thirdparty/yyjson.h"
#endif

#include <ostream>
#include <string>

#include "../Processors.hpp"
#include "../parsing/Parent.hpp"
#include "Parser.hpp"
#include "internal/stream_io.hpp"

namespace rfl {
namespace json {

/// Convenient alias for the YYJSON pretty flag
inline constexpr yyjson_write_flag pretty = YYJSON_WRITE_PRETTY;

/// Returns a JSON string representation of the object.
/// Uses compile-time reflection to serialize a C++ object to JSON format.
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _obj The object to serialize to JSON
/// @param _flag Optional yyjson flags for formatting (use `pretty` for
/// pretty-printing, default: 0)
/// @return JSON string representation of the object
/// @throws std::runtime_error if serialization fails
template <class... Ps>
std::string write(const auto& _obj, const yyjson_write_flag _flag = 0) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  using ParentType = parsing::Parent<Writer>;
  auto w = Writer();
  Parser<T, Processors<Ps...>>::write(w, _obj, typename ParentType::Root{});
  return internal::write_doc_to_string(w.doc(), _flag);
}

/// Writes a JSON representation into a caller-supplied string buffer, reusing
/// its existing heap capacity when possible.
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _obj The object to serialize to JSON
/// @param _out The destination string to overwrite with JSON bytes
/// @param _flag Optional yyjson flags for formatting (use `pretty` for
/// pretty-printing, default: 0)
/// @return Reference to `_out` (for chaining)
/// @throws std::runtime_error if serialization fails
template <class... Ps>
std::string& write(const auto& _obj, std::string& _out,
                   const yyjson_write_flag _flag = 0) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  using ParentType = parsing::Parent<Writer>;
  auto w = Writer();
  Parser<T, Processors<Ps...>>::write(w, _obj, typename ParentType::Root{});
  internal::write_doc_to_string_into(w.doc(), _flag, _out);
  return _out;
}

/// Writes a JSON representation into an ostream.
/// Uses compile-time reflection to serialize a C++ object to JSON and write to
/// a stream.
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _obj The object to serialize to JSON
/// @param _stream The output stream to write JSON to
/// @param _flag Optional yyjson flags for formatting (use `pretty` for
/// pretty-printing, default: 0)
/// @return The output stream (for chaining)
/// @throws std::runtime_error if serialization fails
template <class... Ps>
std::ostream& write(const auto& _obj, std::ostream& _stream,
                    const yyjson_write_flag _flag = 0) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  using ParentType = parsing::Parent<Writer>;
  auto w = Writer();
  Parser<T, Processors<Ps...>>::write(w, _obj, typename ParentType::Root{});
  return internal::write_doc_to_ostream(w.doc(), _stream, _flag);
}

}  // namespace json
}  // namespace rfl

#endif
