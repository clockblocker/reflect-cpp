#ifndef RFL_CAPNPROTO_WRITE_HPP_
#define RFL_CAPNPROTO_WRITE_HPP_

#include <capnp/dynamic.h>
#include <capnp/message.h>
#include <capnp/schema-parser.h>
#include <capnp/schema.h>
#include <capnp/serialize-packed.h>
#include <capnp/serialize.h>
#include <kj/array.h>
#include <kj/io.h>

#include <cstddef>
#include <ostream>
#include <type_traits>
#include <vector>

#include "../SnakeCaseToCamelCase.hpp"
#include "../internal/ptr_cast.hpp"
#include "../parsing/Parent.hpp"
#include "Parser.hpp"
#include "Schema.hpp"
#include "Writer.hpp"
#include "get_root_name.hpp"
#include "to_schema.hpp"

namespace rfl::internal::capnproto {

template <class... Ps, class T, class U>
void populate_message(const T& _obj, const rfl::capnproto::Schema<U>& _schema,
                      capnp::MallocMessageBuilder* _message_builder) {
  using ObjType = std::remove_cvref_t<T>;
  using SchemaType = typename rfl::capnproto::Schema<U>::Type;
  using ParentType = rfl::parsing::Parent<rfl::capnproto::Writer>;
  static_assert(std::is_same<ObjType, SchemaType>(),
                "The schema must be compatible with the type to write.");
  const auto root_name = rfl::capnproto::get_root_name<ObjType, Ps...>();
  const auto root_schema = _schema.value().getNested(root_name.c_str());
  auto root = _message_builder->initRoot<capnp::DynamicStruct>(
      root_schema.asStruct());
  const auto writer = rfl::capnproto::Writer(&root);
  rfl::capnproto::Parser<ObjType,
                         rfl::Processors<rfl::SnakeCaseToCamelCase, Ps...>>::
      write(writer, _obj, typename ParentType::Root{});
}

}  // namespace rfl::internal::capnproto

namespace rfl::capnproto {

/// Returns packed CAPNPROTO bytes.
template <class... Ps, class T, class U>
std::vector<char> write(const T& _obj, const Schema<U>& _schema) {
  capnp::MallocMessageBuilder message_builder;
  internal::capnproto::populate_message<Ps...>(_obj, _schema, &message_builder);
  kj::VectorOutputStream output_stream;
  capnp::writePackedMessage(output_stream, message_builder);
  auto arr_ptr = output_stream.getArray();
  return std::vector<char>(internal::ptr_cast<char*>(arr_ptr.begin()),
                           internal::ptr_cast<char*>(arr_ptr.end()));
}

/// Returns packed CAPNPROTO bytes.
template <class... Ps, class T>
std::vector<char> write(const T& _obj) {
  const auto& schema =
      schema_holder<std::remove_cvref_t<T>, Ps...>.schema_.value();
  return write<Ps...>(_obj, schema);
}

/// Returns unpacked CAPNPROTO words via capnp::messageToFlatArray.
template <class... Ps, class T, class U>
kj::Array<capnp::word> write_unpacked(const T& _obj, const Schema<U>& _schema) {
  capnp::MallocMessageBuilder message_builder;
  internal::capnproto::populate_message<Ps...>(_obj, _schema, &message_builder);
  return capnp::messageToFlatArray(message_builder);
}

/// Returns unpacked CAPNPROTO words via capnp::messageToFlatArray.
template <class... Ps, class T>
kj::Array<capnp::word> write_unpacked(const T& _obj) {
  const auto& schema =
      schema_holder<std::remove_cvref_t<T>, Ps...>.schema_.value();
  return write_unpacked<Ps...>(_obj, schema);
}

/// Writes a CAPNPROTO into an ostream.
template <class... Ps, class T>
std::ostream& write(const T& _obj, std::ostream& _stream) {
  auto buffer = write<Ps...>(_obj);
  _stream.write(buffer.data(), buffer.size());
  return _stream;
}

template <class... Ps, class T, class U>
std::ostream& write(const T& _obj, const Schema<U>& _schema,
                    std::ostream& _stream) {
  auto buffer = write<Ps...>(_obj, _schema);
  _stream.write(buffer.data(), buffer.size());
  return _stream;
}

}  // namespace rfl::capnproto

#endif
