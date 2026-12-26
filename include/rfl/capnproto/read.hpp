#ifndef RFL_CAPNPROTO_READ_HPP_
#define RFL_CAPNPROTO_READ_HPP_

#include <capnp/dynamic.h>
#include <capnp/serialize-packed.h>
#include <kj/array.h>
#include <kj/exception.h>
#include <kj/io.h>

#include <cstddef>
#include <exception>
#include <istream>
#include <type_traits>
#include <vector>

#include "../Processors.hpp"
#include "../SnakeCaseToCamelCase.hpp"
#include "../concepts.hpp"
#include "../internal/ptr_cast.hpp"
#include "../internal/wrap_in_rfl_array_t.hpp"
#include "../io/read_stream.hpp"
#include "Parser.hpp"
#include "Reader.hpp"
#include "Schema.hpp"
#include "get_root_name.hpp"
#include "to_schema.hpp"

namespace rfl::internal::capnproto {

template <class S>
struct is_schema : std::false_type {};

template <class U>
struct is_schema<rfl::capnproto::Schema<U>> : std::true_type {};

template <class S, class T>
concept CompatibleSchema =
    is_schema<std::remove_cvref_t<S>>::value &&
    std::is_same_v<typename std::remove_cvref_t<S>::Type,
                   std::remove_cvref_t<T>>;

}  // namespace rfl::internal::capnproto

namespace rfl::capnproto {

using InputObjectType = typename Reader::InputObjectType;
using InputVarType = typename Reader::InputVarType;

/// Parses an object from a CAPNPROTO var.
template <class T, class... Ps>
auto read(const InputVarType& _obj) {
  const auto r = Reader();
  return Parser<std::remove_cv_t<T>,
                Processors<SnakeCaseToCamelCase, Ps...>>::read(r, _obj);
}

/// Parses an object from CAPNPROTO using reflection.
template <class T, class... Ps>
Result<internal::wrap_in_rfl_array_t<std::remove_cv_t<T>>> read(
    const concepts::ByteLike auto* _bytes, const size_t _size,
    const internal::capnproto::CompatibleSchema<T> auto& _schema) {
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
  } catch (const kj::Exception& e) {
    return error(e.getDescription().cStr());
  } catch (const std::exception& e) {
    return error(e.what());
  } catch (...) {
    return error("Unknown Cap'n Proto error.");
  }
}

/// Parses an object from CAPNPROTO using reflection.
template <class T, class... Ps>
Result<internal::wrap_in_rfl_array_t<std::remove_cv_t<T>>> read(
    const concepts::ByteLike auto* _bytes, const size_t _size) {
  try {
    const auto schema = to_schema<std::remove_cvref_t<T>, Ps...>();
    return read<T, Ps...>(_bytes, _size, schema);
  } catch (const kj::Exception& e) {
    return error(e.getDescription().cStr());
  } catch (const std::exception& e) {
    return error(e.what());
  } catch (...) {
    return error("Unknown Cap'n Proto error.");
  }
}

/// Parses an object from CAPNPROTO using reflection.
template <class T, class... Ps>
auto read(const concepts::ContiguousByteContainer auto& _bytes,
          const internal::capnproto::CompatibleSchema<T> auto& _schema) {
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
  return io::internal::read_stream<std::vector<char>>(_stream).and_then(
      [](const auto& _bytes) {
        return read<T, Ps...>(_bytes.data(), _bytes.size());
      });
}

template <class T, class... Ps>
auto read(std::istream& _stream,
          const internal::capnproto::CompatibleSchema<T> auto& _schema) {
  return io::internal::read_stream<std::vector<char>>(_stream).and_then(
      [&_schema](const auto& _bytes) {
        return read<T, Ps...>(_bytes.data(), _bytes.size(), _schema);
      });
}

}  // namespace rfl::capnproto

#endif
