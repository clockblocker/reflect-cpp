#ifndef RFL_TEST_WIRE_META_DOCS_FIXTURE_DOCS_HPP_
#define RFL_TEST_WIRE_META_DOCS_FIXTURE_DOCS_HPP_

// Exporter-only documentation header: included ONLY by documentation/exporter
// TUs, NEVER by runtime codec TUs. Keeps <rfl/SchemaName.hpp> completely
// optional.

#include <rfl/Documentation.hpp>
#include <rfl/Readonly.hpp>

#include "wire_meta_docs_fixture_dto.hpp"

namespace test_wire_meta_docs {

struct FixtureCatalog {};
struct AltCatalog {};
using ReadonlyWireDto = rfl::Readonly<ReadonlyWireTarget>;

}  // namespace test_wire_meta_docs

template <>
struct rfl::Documentation<test_wire_meta_docs::SharedWireDto,
                          test_wire_meta_docs::FixtureCatalog> {
  static constexpr std::string_view description =
      "Fixture catalog description for SharedWireDto.";
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "max_clients", .description = "Maximum simultaneous clients."},
      {.name = "display_name",
       .description = "Human-readable node label.",
       .deprecation_message = "Use node_title instead."},
      {.name = "nullable_port", .description = "Optional bound TCP port."},
  };
};

template <>
struct rfl::Documentation<test_wire_meta_docs::SharedWireDto,
                          test_wire_meta_docs::AltCatalog> {
  static constexpr std::string_view description =
      "Alternate catalog description for SharedWireDto.";
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "max_clients", .description = "Alt max clients prose."},
  };
};

template <>
struct rfl::Documentation<test_wire_meta_docs::SwapRenameDto,
                          test_wire_meta_docs::FixtureCatalog> {
  static constexpr std::string_view description = "Swapped rename DTO.";
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "a", .description = "Doc for C++ member a (wire b)."},
      {.name = "b", .description = "Doc for C++ member b (wire a)."},
  };
};

template <>
struct rfl::Documentation<test_wire_meta_docs::ReusableSelectorDto,
                          test_wire_meta_docs::FixtureCatalog> {
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "input_name", .description = "Reusable selector input name."},
      {.name = "input_uuid", .description = "Reusable selector input UUID."},
  };
};

template <>
struct rfl::Documentation<test_wire_meta_docs::FlattenedRequestDto,
                          test_wire_meta_docs::FixtureCatalog> {
  static constexpr std::string_view description =
      "Request reusing ReusableSelectorDto via Flatten.";
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "enabled", .description = "Whether the target is enabled."},
  };
};

template <>
struct rfl::Documentation<test_wire_meta_docs::FlattenedOverrideDto,
                          test_wire_meta_docs::FixtureCatalog> {
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "input_name", .description = "Overridden outer input name."},
      {.name = "level", .description = "Configured level."},
  };
};

// Out-of-line `.cpp` prose provider (definitions live in
// test_wire_metadata_prose_tu.cpp for zero header rebuilds on prose edits).
template <>
struct rfl::Documentation<test_wire_meta_docs::OutOfLineProseDto,
                          test_wire_meta_docs::FixtureCatalog> {
  static std::string_view description();
  static std::span<const rfl::FieldDoc> fields();
};

template <>
struct rfl::Documentation<test_wire_meta_docs::ReadonlyWireDto,
                          test_wire_meta_docs::FixtureCatalog> {
  static constexpr std::string_view description =
      "Readonly wire-renamed audio track map.";
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "1", .description = "Track 1 enabled."},
      {.name = "2", .description = "Track 2 enabled."},
  };
};

template <>
struct rfl::Documentation<test_wire_meta_docs::TaggedAltA,
                          test_wire_meta_docs::FixtureCatalog> {
  static constexpr std::string_view description = "Tagged alternative A.";
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "alpha_count", .description = "Alpha counter."},
  };
};

#endif  // RFL_TEST_WIRE_META_DOCS_FIXTURE_DOCS_HPP_
