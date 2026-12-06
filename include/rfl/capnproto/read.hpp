#ifndef RFL_CAPNPROTO_READ_HPP_
#define RFL_CAPNPROTO_READ_HPP_

#include <capnp/dynamic.h>
#include <capnp/message.h>
#include <capnp/serialize-packed.h>
#include <capnp/serialize.h>
#include <kj/array.h>
#include <kj/exception.h>
#include <kj/io.h>

#include <concepts>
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
#include "DirectCodec.hpp"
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

template <class Container>
concept ContiguousWordContainer =
    !std::convertible_to<const Container&, kj::ArrayPtr<const capnp::word>> &&
    requires(const Container& c) {
      { c.data() } -> std::convertible_to<const capnp::word*>;
      { c.size() } -> std::convertible_to<std::size_t>;
    };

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

/// Parses an object from packed CAPNPROTO bytes using reflection.
template <class T, class... Ps>
Result<internal::wrap_in_rfl_array_t<std::remove_cv_t<T>>> read(
    const concepts::ByteLike auto* _bytes, const size_t _size,
    const internal::capnproto::CompatibleSchema<T> auto& _schema,
    const capnp::ReaderOptions& _options = capnp::ReaderOptions{}) {
  if (_bytes == nullptr && _size > 0) {
    return error("Null byte pointer with non-zero size.");
  }
  try {
    const auto array_ptr = kj::ArrayPtr<const kj::byte>(
        internal::ptr_cast<const kj::byte*>(_bytes), _size);
    auto input_stream = kj::ArrayInputStream(array_ptr);
    auto message_reader = capnp::PackedMessageReader(input_stream, _options);
    using ObjType = std::remove_cvref_t<T>;
    if constexpr (internal::capnproto::can_use_direct_codec_v<ObjType, Ps...>) {
      if (const auto* plan =
              internal::capnproto::DirectPlanAccess::get<ObjType, Ps...>(
                  _schema)) [[likely]] {
        return internal::capnproto::read_root_direct<ObjType>(message_reader,
                                                              *plan);
      }
    }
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

/// Parses an object from packed CAPNPROTO bytes using reflection.
template <class T, class... Ps>
Result<internal::wrap_in_rfl_array_t<std::remove_cv_t<T>>> read(
    const concepts::ByteLike auto* _bytes, const size_t _size,
    const capnp::ReaderOptions& _options = capnp::ReaderOptions{}) {
  const auto& schema_res =
      schema_holder<std::remove_cvref_t<T>, Ps...>.schema_;
  if (!schema_res) [[unlikely]] {
    return error(schema_res.error());
  }
  return read<T, Ps...>(_bytes, _size, *schema_res, _options);
}

/// Parses an object from packed CAPNPROTO bytes using reflection.
template <class T, class... Ps>
auto read(const concepts::ContiguousByteContainer auto& _bytes,
          const internal::capnproto::CompatibleSchema<T> auto& _schema,
          const capnp::ReaderOptions& _options = capnp::ReaderOptions{}) {
  return read<T, Ps...>(_bytes.data(), _bytes.size(), _schema, _options);
}

/// Parses an object from packed CAPNPROTO bytes using reflection.
template <class T, class... Ps>
auto read(const concepts::ContiguousByteContainer auto& _bytes,
          const capnp::ReaderOptions& _options = capnp::ReaderOptions{}) {
  return read<T, Ps...>(_bytes.data(), _bytes.size(), _options);
}

/// Parses an object from a packed CAPNPROTO stream.
template <class T, class... Ps>
auto read(std::istream& _stream,
          const capnp::ReaderOptions& _options = capnp::ReaderOptions{}) {
  std::istreambuf_iterator<char> begin(_stream), end;
  auto bytes = std::vector<char>(begin, end);
  return read<T, Ps...>(bytes.data(), bytes.size(), _options);
}

/// Parses an object from a packed CAPNPROTO stream with an explicit schema.
template <class T, class... Ps>
auto read(std::istream& _stream,
          const internal::capnproto::CompatibleSchema<T> auto& _schema,
          const capnp::ReaderOptions& _options = capnp::ReaderOptions{}) {
  std::istreambuf_iterator<char> begin(_stream), end;
  auto bytes = std::vector<char>(begin, end);
  return read<T, Ps...>(bytes.data(), bytes.size(), _schema, _options);
}

/// Parses an object from unpacked CAPNPROTO words via FlatArrayMessageReader.
template <class T, class... Ps>
Result<internal::wrap_in_rfl_array_t<std::remove_cv_t<T>>> read_unpacked(
    const kj::ArrayPtr<const capnp::word> _words,
    const internal::capnproto::CompatibleSchema<T> auto& _schema,
    const capnp::ReaderOptions& _options = capnp::ReaderOptions{}) {
  try {
    auto message_reader = capnp::FlatArrayMessageReader(_words, _options);
    using ObjType = std::remove_cvref_t<T>;
    if constexpr (internal::capnproto::can_use_direct_codec_v<ObjType, Ps...>) {
      if (const auto* plan =
              internal::capnproto::DirectPlanAccess::get<ObjType, Ps...>(
                  _schema)) [[likely]] {
        return internal::capnproto::read_root_direct<ObjType>(message_reader,
                                                              *plan);
      }
    }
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

/// Parses an object from unpacked CAPNPROTO words via FlatArrayMessageReader.
template <class T, class... Ps>
Result<internal::wrap_in_rfl_array_t<std::remove_cv_t<T>>> read_unpacked(
    const kj::ArrayPtr<const capnp::word> _words,
    const capnp::ReaderOptions& _options = capnp::ReaderOptions{}) {
  const auto& schema_res =
      schema_holder<std::remove_cvref_t<T>, Ps...>.schema_;
  if (!schema_res) [[unlikely]] {
    return error(schema_res.error());
  }
  return read_unpacked<T, Ps...>(_words, *schema_res, _options);
}

/// Parses an object from a raw word buffer via FlatArrayMessageReader.
template <class T, class... Ps>
Result<internal::wrap_in_rfl_array_t<std::remove_cv_t<T>>> read_unpacked(
    const capnp::word* _words, const size_t _size,
    const internal::capnproto::CompatibleSchema<T> auto& _schema,
    const capnp::ReaderOptions& _options = capnp::ReaderOptions{}) {
  if (_words == nullptr && _size > 0) {
    return error("Null word pointer with non-zero size.");
  }
  return read_unpacked<T, Ps...>(kj::ArrayPtr<const capnp::word>(_words, _size),
                                 _schema, _options);
}

/// Parses an object from a raw word buffer via FlatArrayMessageReader.
template <class T, class... Ps>
Result<internal::wrap_in_rfl_array_t<std::remove_cv_t<T>>> read_unpacked(
    const capnp::word* _words, const size_t _size,
    const capnp::ReaderOptions& _options = capnp::ReaderOptions{}) {
  if (_words == nullptr && _size > 0) {
    return error("Null word pointer with non-zero size.");
  }
  return read_unpacked<T, Ps...>(kj::ArrayPtr<const capnp::word>(_words, _size),
                                 _options);
}

/// Parses an object from a contiguous word container (e.g. std::span or
/// std::array of capnp::word) via FlatArrayMessageReader.
template <class T, class... Ps>
auto read_unpacked(
    const internal::capnproto::ContiguousWordContainer auto& _words,
    const internal::capnproto::CompatibleSchema<T> auto& _schema,
    const capnp::ReaderOptions& _options = capnp::ReaderOptions{}) {
  return read_unpacked<T, Ps...>(_words.data(), _words.size(), _schema,
                                 _options);
}

/// Parses an object from a contiguous word container (e.g. std::span or
/// std::array of capnp::word) via FlatArrayMessageReader.
template <class T, class... Ps>
auto read_unpacked(
    const internal::capnproto::ContiguousWordContainer auto& _words,
    const capnp::ReaderOptions& _options = capnp::ReaderOptions{}) {
  return read_unpacked<T, Ps...>(_words.data(), _words.size(), _options);
}

}  // namespace rfl::capnproto

#endif
