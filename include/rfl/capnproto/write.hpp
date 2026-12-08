#ifndef RFL_CAPNPROTO_WRITE_HPP_
#define RFL_CAPNPROTO_WRITE_HPP_

#include <capnp/dynamic.h>
#include <capnp/message.h>
#include <capnp/schema-parser.h>
#include <capnp/schema.h>
#include <ostream>
#include <type_traits>
#include <vector>

#include "../SnakeCaseToCamelCase.hpp"
#include "../common.hpp"
//#include "../internal/strings/strings.hpp"
#include "../parsing/Parent.hpp"
#include "Parser.hpp"
//#include "Schema.hpp"
#include "Writer.hpp"
#include "get_root_name.hpp"
#include "to_schema.hpp"

namespace rfl::internal::capnproto {

RFL_API std::vector<char> write_packed_to_vector(
    capnp::MessageBuilder& _message_builder);

}  // namespace rfl::internal::capnproto

namespace rfl::capnproto {

/// Returns CAPNPROTO bytes.
template <class... Ps>
std::vector<char> write(const auto& _obj, const auto& _schema) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  using U = typename std::remove_cvref_t<decltype(_schema)>::Type;
  using ParentType = parsing::Parent<Writer>;
  static_assert(std::is_same<T, U>(),
                "The schema must be compatible with the type to write.");
  const auto root_name = get_root_name<T, Ps...>();
  const auto root_schema = _schema.value().getNested(root_name.c_str());
  capnp::MallocMessageBuilder message_builder;
  auto root =
      message_builder.initRoot<capnp::DynamicStruct>(root_schema.asStruct());
  const auto writer = Writer(&root);
  Parser<T, Processors<SnakeCaseToCamelCase, Ps...>>::write(
      writer, _obj, typename ParentType::Root{});
  return internal::capnproto::write_packed_to_vector(message_builder);
}

/// Returns CAPNPROTO bytes.
template <class... Ps>
std::vector<char> write(const auto& _obj) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  const auto schema = to_schema<T, Ps...>();
  return write<Ps...>(_obj, schema);
}

/// Writes a CAPNPROTO into an ostream.
template <class... Ps>
std::ostream& write(const auto& _obj, std::ostream& _stream) {
  auto buffer = write<Ps...>(_obj);
  _stream.write(buffer.data(), static_cast<std::streamsize>(buffer.size()));
  return _stream;
}

template <class... Ps>
std::ostream& write(const auto& _obj, const auto& _schema, std::ostream& _stream) {
  auto buffer = write<Ps...>(_obj, _schema);
  _stream.write(buffer.data(), static_cast<std::streamsize>(buffer.size()));
  return _stream;
}

}  // namespace rfl::capnproto

#endif
