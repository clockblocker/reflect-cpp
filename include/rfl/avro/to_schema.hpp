#ifndef RFL_AVRO_TOSCHEMA_HPP_
#define RFL_AVRO_TOSCHEMA_HPP_

#include <string>

#include "../Processors.hpp"
#include "../common.hpp"
#include "../parsing/schema/make.hpp"
#include "Parser.hpp"
#include "Reader.hpp"
#include "Schema.hpp"
#include "Writer.hpp"

namespace rfl::avro {

/// Converts an internal schema definition to JSON representation.
/// This is used internally to generate Avro schema JSON.
/// @param internal_schema The internal schema definition
/// @return A JSON string representing the Avro schema
RFL_API std::string to_json_representation(
    const parsing::schema::Definition& internal_schema);

/// Generates an Avro schema for the given C++ type.
/// Uses reflection to analyze the type structure and creates a corresponding Avro schema.
/// Note: Intentionally uncached because libavro-c's `avro_generic_value_new` /
/// `avro_value_decref` mutate `avro_value_iface_t` refcounts through
/// `avro_refcount_{inc,dec}` (plain `volatile int` load before atomic RMW, or
/// non-atomic under `AVRO_NON_ATOMIC_REFCOUNT`), which is not provably
/// data-race-free across concurrent threads sharing a cached `Schema<T>`.
/// @tparam T The C++ type to generate a schema for
/// @tparam Ps Optional processors that may affect schema generation
/// @return A Schema object that can be used for reading/writing Avro data
template <class T, class... Ps>
Schema<T> to_schema() {
  const auto internal_schema =
      parsing::schema::make<Reader, Writer, T, Processors<Ps...>>();
  const auto json_str = to_json_representation(internal_schema);
  return Schema<T>::from_json(json_str).value();
}
}  // namespace rfl::avro

#endif
