#ifndef RFL_MSGPACK_WRITE_HPP_
#define RFL_MSGPACK_WRITE_HPP_

#include <msgpack.h>

#include <cstddef>
#include <ostream>
#include <type_traits>
#include <vector>

#include "../Processors.hpp"
#include "../Result.hpp"
#include "../internal/exceptions.hpp"
#include "../parsing/Parent.hpp"
#include "Parser.hpp"

namespace rfl::msgpack {

namespace internal {

extern "C" {
#if (defined(__GNUC__) || defined(__clang__)) && !defined(_WIN32) && \
    !defined(__CYGWIN__)
[[gnu::visibility("hidden")]]
#endif
inline int rfl_msgpack_vector_write(void* _data, const char* _buf,
                                    std::size_t _len) noexcept {
  if (_len == 0U) {
    return 0;
  }
  if (_buf == nullptr || _data == nullptr) {
    return -1;
  }
  auto* const vec = static_cast<std::vector<char>*>(_data);
#if RFL_HAS_EXCEPTIONS
  try {
    vec->insert(vec->end(), _buf, _buf + _len);
    return 0;
  } catch (...) {
    return -1;
  }
#else
  vec->insert(vec->end(), _buf, _buf + _len);
  return 0;
#endif
}
}

}  // namespace internal

/// Returns MSGPACK bytes representation of the object.
/// MessagePack is an efficient binary serialization format similar to JSON but more compact.
/// Uses compile-time reflection to serialize a C++ object to MSGPACK format.
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _obj The object to serialize to MSGPACK
/// @return A vector of chars containing the MSGPACK binary representation
template <class... Ps>
std::vector<char> write(const auto& _obj) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  using ParentType = parsing::Parent<Writer>;
  std::vector<char> buffer;
  msgpack_packer pk;
  msgpack_packer_init(&pk, &buffer, &internal::rfl_msgpack_vector_write);
  auto w = Writer(&pk);
  Parser<T, Processors<Ps...>>::write(w, _obj, typename ParentType::Root{});
  return buffer;
}

/// Writes a MSGPACK representation into an ostream.
/// Uses compile-time reflection to serialize a C++ object to MSGPACK and write to a stream.
/// @tparam Ps Processors to apply during serialization (transforms the data)
/// @param _obj The object to serialize to MSGPACK
/// @param _stream The output stream to write MSGPACK binary data to
/// @return The output stream (for chaining)
template <class... Ps>
std::ostream& write(const auto& _obj, std::ostream& _stream) {
  const auto buffer = write<Ps...>(_obj);
  return _stream.write(buffer.empty() ? "" : buffer.data(),
                       static_cast<std::streamsize>(buffer.size()));
}

}  // namespace rfl::msgpack

#endif
