#ifndef RFL_JSON_SCHEMA_JSONSCHEMA_HPP_
#define RFL_JSON_SCHEMA_JSONSCHEMA_HPP_

#include <map>
#include <optional>
#include <string>

#include "../../Flatten.hpp"
#include "../../Literal.hpp"
#include "../../Rename.hpp"
#include "../../Variant.hpp"
#include "Type.hpp"

namespace rfl::json {

namespace schema {

template <class T>
struct JSONSchema {
  Rename<"$schema", Literal<"https://json-schema.org/draft/2020-12/schema">>
      schema{};
  rfl::Rename<"$comment", std::optional<std::string>> comment{};
  Flatten<T> root{};
  rfl::Rename<"$defs", std::map<std::string, Type>> definitions{};
};

}  // namespace schema

template <class T>
struct TypeHelper {};

template <class... Ts>
struct TypeHelper<rfl::Variant<Ts...>> {
  using JSONSchemaType = rfl::Variant<schema::JSONSchema<Ts>...>;
};

}  // namespace rfl::json

#endif
