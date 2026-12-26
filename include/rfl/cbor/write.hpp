#ifndef RFL_CBOR_WRITE_HPP_
#define RFL_CBOR_WRITE_HPP_

#include <cstdint>
// Silence a -Wmaybe-uninitialized false positive in jsoncons
// (utility/bigint.hpp).
#ifdef __GNUC__
#ifndef __clang__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#endif
#include <jsoncons_ext/cbor/cbor_encoder.hpp>
#ifdef __GNUC__
#ifndef __clang__
#pragma GCC diagnostic pop
#endif
#endif
#include <ostream>
#include <type_traits>
#include <vector>

#include "../parsing/Parent.hpp"
#include "Parser.hpp"

namespace rfl::cbor {

/// Returns CBOR bytes representation of the object.
/// CBOR (Concise Binary Object Representation) is a binary data format similar
/// to JSON but more compact. Uses compile-time reflection to serialize a C++
/// object to CBOR format.
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _obj The object to serialize to CBOR
/// @return A vector of chars containing the CBOR binary representation
template <class... Ps>
std::vector<char> write(const auto& _obj) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  using ParentType = parsing::Parent<Writer>;
  std::vector<char> buffer;
  jsoncons::cbor::basic_cbor_encoder<jsoncons::bytes_sink<std::vector<char>>>
      encoder(buffer);
  const auto writer = Writer(&encoder);
  Parser<T, Processors<Ps...>>::write(writer, _obj,
                                      typename ParentType::Root{});
  encoder.flush();
  return buffer;
}

/// Writes a CBOR representation into an ostream.
/// Uses compile-time reflection to serialize a C++ object to CBOR and write to
/// a stream.
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _obj The object to serialize to CBOR
/// @param _stream The output stream to write CBOR binary data to
/// @return The output stream (for chaining)
template <class... Ps>
std::ostream& write(const auto& _obj, std::ostream& _stream) {
  const auto buffer = write<Ps...>(_obj);
  return _stream.write(buffer.empty() ? "" : buffer.data(),
                       static_cast<std::streamsize>(buffer.size()));
}

}  // namespace rfl::cbor

#endif
