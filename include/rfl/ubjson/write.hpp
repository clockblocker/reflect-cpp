#ifndef RFL_UBJSON_WRITE_HPP_
#define RFL_UBJSON_WRITE_HPP_

#include <cstdint>
// Silence a -Wmaybe-uninitialized false positive in jsoncons
// (utility/bigint.hpp).
#ifdef __GNUC__
#ifndef __clang__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#endif
#include <jsoncons_ext/ubjson/ubjson_encoder.hpp>
#ifdef __GNUC__
#ifndef __clang__
#pragma GCC diagnostic pop
#endif
#endif
#include <ostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "../parsing/Parent.hpp"
#include "Parser.hpp"

namespace rfl::ubjson {

/// Returns UBJSON bytes representation of the object.
/// UBJSON (Universal Binary JSON) is a compact binary format that mirrors
/// JSON's data model. Uses compile-time reflection to serialize a C++ object to
/// UBJSON format.
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _obj The object to serialize to UBJSON
/// @return A vector of chars containing the UBJSON binary representation
template <class... Ps>
std::vector<char> write(const auto& _obj) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  using ParentType = parsing::Parent<Writer>;
  std::vector<char> buffer;
  jsoncons::ubjson::basic_ubjson_encoder<
      jsoncons::bytes_sink<std::vector<char>>>
      encoder(buffer);
  const auto writer = Writer(&encoder);
  Parser<T, Processors<Ps...>>::write(writer, _obj,
                                      typename ParentType::Root{});
  encoder.flush();
  return buffer;
}

/// Writes a UBJSON representation into an ostream.
/// Uses compile-time reflection to serialize a C++ object to UBJSON and write
/// to a stream.
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _obj The object to serialize to UBJSON
/// @param _stream The output stream to write UBJSON binary data to
/// @return The output stream (for chaining)
template <class... Ps>
std::ostream& write(const auto& _obj, std::ostream& _stream) {
  const auto buffer = write<Ps...>(_obj);
  return _stream.write(buffer.empty() ? "" : buffer.data(),
                       static_cast<std::streamsize>(buffer.size()));
}

}  // namespace rfl::ubjson

#endif
