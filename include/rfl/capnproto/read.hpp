#ifndef RFL_CAPNPROTO_READ_HPP_
#define RFL_CAPNPROTO_READ_HPP_

#include <capnp/dynamic.h>
#include <capnp/serialize-packed.h>
#include <kj/exception.h>
#include <kj/io.h>

#include <cstddef>
#include <exception>
#include <istream>
#include <iterator>
#include <type_traits>
#include <vector>

#include "../Processors.hpp"
#include "../SnakeCaseToCamelCase.hpp"
#include "../concepts.hpp"
#include "../internal/ptr_cast.hpp"
#include "../internal/wrap_in_rfl_array_t.hpp"
#include "Parser.hpp"
#include "Reader.hpp"
#include "Schema.hpp"
#include "get_root_name.hpp"
#include "to_schema.hpp"

namespace rfl::capnproto {

using InputObjectType = typename Reader::InputObjectType;
using InputVarType = typename Reader::InputVarType;

/// Parses an object from a CAPNPROTO var.
template <class T, class... Ps>
auto read(const InputVarType& _obj) {
  const auto r = Reader();
  return Parser<T, Processors<SnakeCaseToCamelCase, Ps...>>::read(r, _obj);
}

/// Parses an object from CAPNPROTO using reflection.
template <class T, class... Ps>
Result<internal::wrap_in_rfl_array_t<T>> read(
    const concepts::ByteLike auto* _bytes, const size_t _size,
    const Schema<T>& _schema) {
  if (_bytes == nullptr && _size > 0) {
    return error("Null byte pointer with non-zero size.");
  }
  try {
    const auto array_ptr = kj::ArrayPtr<const kj::byte>(
        internal::ptr_cast<const kj::byte*>(_bytes), _size);
    auto input_stream = kj::ArrayInputStream(array_ptr);
    auto message_reader = capnp::PackedMessageReader(input_stream);
    const auto root_name = get_root_name<std::remove_cv_t<T>, Ps...>();
    const auto root_schema = _schema.value().getNested(root_name.c_str());
    const auto input_var = InputVarType{
        message_reader.getRoot<capnp::DynamicStruct>(root_schema.asStruct())};
    return read<T, Ps...>(input_var);
  } catch (const kj::Exception&) {
    return error(Reader::current_exception_to_error());
  } catch (const std::exception& e) {
    return error(e.what());
  }
}

/// Parses an object from CAPNPROTO using reflection.
template <class T, class... Ps>
auto read(const char* _bytes, const size_t _size) {
  try {
    const auto schema = to_schema<std::remove_cvref_t<T>, Ps...>();
    return read<T, Ps...>(_bytes, _size, schema);
  } catch (const kj::Exception&) {
    return Result<internal::wrap_in_rfl_array_t<T>>(
        error(Reader::current_exception_to_error()));
  } catch (const std::exception& e) {
    return Result<internal::wrap_in_rfl_array_t<T>>(error(e.what()));
  }
}

/// Parses an object from CAPNPROTO using reflection.
template <class T, class... Ps>
auto read(const concepts::ContiguousByteContainer auto& _bytes,
          const Schema<T>& _schema) {
  return read<T, Ps...>(_bytes.data(), _bytes.size(), _schema);
}

/// Parses an object from CAPNPROTO using reflection.
template <class T, class... Ps>
auto read(const concepts::ContiguousByteContainer auto& _bytes) {
  return read<T, Ps...>(_bytes.data(), _bytes.size());
}

/// Parses an object from a stream.
template <class T, class... Ps>
auto read(std::istream& _stream) {
  std::istreambuf_iterator<char> begin(_stream), end;
  auto bytes = std::vector<char>(begin, end);
  return read<T, Ps...>(bytes.data(), bytes.size());
}

template <class T, class... Ps>
auto read(std::istream& _stream, const Schema<T>& _schema) {
  std::istreambuf_iterator<char> begin(_stream), end;
  auto bytes = std::vector<char>(begin, end);
  return read<T, Ps...>(bytes.data(), bytes.size(), _schema);
}

}  // namespace rfl::capnproto

#endif
