#ifndef RFL_JSON_INTERNAL_TO_SCHEMA_IMPL_HPP_
#define RFL_JSON_INTERNAL_TO_SCHEMA_IMPL_HPP_

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "../../thirdparty/yyjson.h"
#endif

#include <string>

#include "../../common.hpp"
#include "../../parsing/schema/Definition.hpp"
#include "../SchemaOptions.hpp"

// Kept in namespace rfl::json (rather than rfl::json::internal) to preserve
// ABI/symbol compatibility with existing to_schema_internal_schema callers.
namespace rfl::json {

RFL_API std::string to_schema_internal_schema(
    const parsing::schema::Definition& internal_schema, const yyjson_write_flag,
    const bool _no_required, const std::string& comment = "");

RFL_API std::string to_schema_internal_schema(
    const parsing::schema::Definition& internal_schema, const bool _no_required,
    const SchemaOptions& _options);

}  // namespace rfl::json

#endif
