#ifndef RFL_JSON_TOSCHEMA_HPP_
#define RFL_JSON_TOSCHEMA_HPP_

#include <string>

#include "../parsing/schema/make.hpp"
#include "Flags.hpp"
#include "Parser.hpp"
#include "Reader.hpp"
#include "Writer.hpp"
#include "internal/to_schema_impl.hpp"

namespace rfl::json {

/// Returns the JSON schema for a class.
///
/// Delegates into the single authoritative `rfl::schema::detail::SchemaBuilder`
/// via `LegacyParserHook<Reader, Writer>` so existing custom
/// `Parser<R, W, Custom, P>` specializations (both aggregate and non-aggregate)
/// continue to work without silent schema regressions (F-04).
///
/// For codec-free schema discovery with zero parser/Reader/Writer headers, use
/// `rfl::schema::make<T, Ps...>()` (with `rfl::SchemaOverride<T>` for custom
/// types) and `rfl::json::to_schema_internal_schema(...)`.
template <class T, class... Ps>
std::string to_schema(const WriteFlags _flag = write_default,
                      const std::string& comment = "") {
  const auto internal_schema =
      parsing::schema::make<Reader, Writer, T, Ps...>();
  return to_schema_internal_schema(internal_schema, _flag, comment);
}

}  // namespace rfl::json

#endif
