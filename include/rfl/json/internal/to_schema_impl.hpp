#ifndef RFL_JSON_INTERNAL_TO_SCHEMA_IMPL_HPP_
#define RFL_JSON_INTERNAL_TO_SCHEMA_IMPL_HPP_

#include <string>

#include "../../common.hpp"
#include "../../parsing/schema/Definition.hpp"
#include "../Flags.hpp"
#include "../SchemaOptions.hpp"

// Out-of-line JSON Schema emitter over native rfl::json::Writer.
namespace rfl::json {

RFL_API std::string to_schema_internal_schema(
    const parsing::schema::Definition& internal_schema,
    const SchemaOptions& _options);

RFL_API std::string to_schema_internal_schema(
    const parsing::schema::Definition& internal_schema, const WriteFlags _flag,
    const std::string& comment = "");

}  // namespace rfl::json

#endif
