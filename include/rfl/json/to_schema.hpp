#ifndef RFL_JSON_TOSCHEMA_HPP_
#define RFL_JSON_TOSCHEMA_HPP_

#include <string>

#include "../Processors.hpp"
#include "../internal/default_if_missing_v.hpp"
#include "../parsing/schema/Type.hpp"
#include "../parsing/schema/make.hpp"
#include "Flags.hpp"
#include "Reader.hpp"
#include "SchemaOptions.hpp"
#include "Writer.hpp"
#include "internal/to_schema_impl.hpp"

namespace rfl::json {

/// Returns the JSON schema for a class.
template <class T, class... Ps>
std::string to_schema(const WriteFlag _flag = 0,
                      const std::string& comment = "") {
  using P = Processors<Ps...>;
  const auto internal_schema = parsing::schema::make<Reader, Writer, T, P>();
  return to_schema_internal_schema(
      internal_schema, _flag, rfl::internal::default_if_missing_v<P>, comment);
}

/// Returns the JSON schema for a class with customizable formatting and
/// dialect options (e.g. `SchemaOptions::mcp()`,
/// `SchemaOptions::openai_strict()`).
template <class T, class... Ps>
std::string to_schema(const SchemaOptions& _options) {
  using P = Processors<Ps...>;
  const auto internal_schema = parsing::schema::make<Reader, Writer, T, P>();
  return to_schema_internal_schema(internal_schema, _options,
                                   rfl::internal::default_if_missing_v<P>);
}

}  // namespace rfl::json

#endif
