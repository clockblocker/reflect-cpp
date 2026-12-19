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
struct ConciseCatalog {
  template <class T>
  static constexpr auto doc = rfl::no_doc;
};
struct FnCatalog {
  template <class T>
  static constexpr auto doc() noexcept {
    return rfl::no_doc;
  }
};
rfl::DocView concise_out_of_line_docs();
rfl::DocView concise_invalid_out_of_line_docs();
using ReadonlyWireDto = rfl::Readonly<ReadonlyWireTarget>;

struct ExternalCharArrayDto {
  int x = 1;
};

template <>
inline constexpr auto ConciseCatalog::doc<SharedWireDto> =
    rfl::checked_doc<SharedWireDto>(
        "Concise catalog description for SharedWireDto.",
        {
            {"max_clients", "Concise max simultaneous clients."},
            {"display_name", "Concise node label.",
             "Use node_title instead."},
            {"nullable_port", "Concise optional bound TCP port."},
        });

template <>
inline constexpr auto ConciseCatalog::doc<SwapRenameDto> =
    rfl::checked_doc<SwapRenameDto>(
        "Concise swapped rename DTO.",
        {
            {"a", "Concise doc for C++ member a (wire b)."},
            {"b", "Concise doc for C++ member b (wire a)."},
        });

template <>
inline constexpr auto ConciseCatalog::doc<ReusableSelectorDto> =
    rfl::checked_doc<ReusableSelectorDto>({
        {"input_name", "Concise reusable selector input name."},
        {"input_uuid", "Concise reusable selector input UUID."},
    });

template <>
inline constexpr auto ConciseCatalog::doc<FlattenedRequestDto> =
    rfl::checked_doc<FlattenedRequestDto>(
        "Concise request reusing ReusableSelectorDto via Flatten.",
        {
            {"enabled", "Concise whether the target is enabled."},
        });

template <>
inline constexpr auto ConciseCatalog::doc<FlattenedOverrideDto> =
    rfl::checked_doc<FlattenedOverrideDto>({
        {"input_name", "Concise overridden outer input name."},
        {"level", "Concise configured level."},
    });

template <>
inline constexpr auto ConciseCatalog::doc<OutOfLineProseDto> =
    rfl::doc_provider(&concise_out_of_line_docs);

template <>
constexpr auto FnCatalog::doc<ReusableSelectorDto>() noexcept {
  return rfl::checked_doc<ReusableSelectorDto>(
      "Function-template catalog selector.",
      {
          {"input_name", "Fn-catalog input name."},
          {"input_uuid", "Fn-catalog input UUID."},
      });
}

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

template <class T>
struct rfl::Documentation<test_wire_meta_docs::PartialWireDto<T>,
                          test_wire_meta_docs::FixtureCatalog> {
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "value",
       .description = (sizeof(T) == 4U ? "32-bit partial doc."
                                       : "Wide partial doc.")},
  };
};

// Out-of-line `static const char ...[];` declarations (bounds omitted in
// header, defined in test_wire_metadata_prose_tu.cpp).
template <>
struct rfl::Metadata<test_wire_meta_docs::ExternalCharArrayDto> {
  static const char description[];
};

template <>
struct rfl::Documentation<test_wire_meta_docs::ExternalCharArrayDto,
                          test_wire_meta_docs::FixtureCatalog> {
  static const char description[];
};

#endif  // RFL_TEST_WIRE_META_DOCS_FIXTURE_DOCS_HPP_
