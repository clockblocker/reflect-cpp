// Out-of-line prose definition TU: editing prose strings here only recompiles
// this single .cpp file (zero runtime DTO/codec headers touched).

#include "wire_meta_docs_fixture_docs.hpp"

#include <array>
#include <rfl/SchemaName.hpp>

template <>
struct rfl::SchemaName<test_wire_meta_docs::ExternalCharArrayDto> {
  static const char value[];
};

const char rfl::Metadata<
    test_wire_meta_docs::ExternalCharArrayDto>::description[] =
    "External legacy char array desc.";

const char rfl::Documentation<
    test_wire_meta_docs::ExternalCharArrayDto,
    test_wire_meta_docs::FixtureCatalog>::description[] =
    "External catalog char array desc.";

const char rfl::SchemaName<
    test_wire_meta_docs::ExternalCharArrayDto>::value[] =
    "ExternalCharArrayNamed";

std::string_view rfl::Documentation<
    test_wire_meta_docs::OutOfLineProseDto,
    test_wire_meta_docs::FixtureCatalog>::description() {
  return "Out-of-line prose description defined in its own .cpp.";
}

std::span<const rfl::FieldDoc> rfl::Documentation<
    test_wire_meta_docs::OutOfLineProseDto,
    test_wire_meta_docs::FixtureCatalog>::fields() {
  static constexpr std::array<rfl::FieldDoc, 2> kFields = {{
      {.name = "max_items", .description = "Out-of-line max items limit."},
      {.name = "tag",
       .description = "Out-of-line tag.",
       .deprecation_message = "Use version instead."},
  }};
  return kFields;
}

namespace test_wire_meta_docs {

rfl::DocView concise_out_of_line_docs() {
  static constexpr std::array<rfl::FieldDoc, 2> kFields = {{
      {.name = "max_items", .description = "Concise out-of-line max items."},
      {.name = "tag",
       .description = "Concise out-of-line tag.",
       .deprecation_message = "Use version instead."},
  }};
  return {.description = "Concise out-of-line prose from .cpp.",
          .fields = kFields};
}

rfl::DocView concise_invalid_out_of_line_docs() {
  static constexpr std::array<rfl::FieldDoc, 2> kFields = {{
      {.name = "max_items", .description = "Valid field."},
      {.name = "nonexistent_field", .description = "Runtime typo."},
  }};
  return {.description = "Invalid out-of-line prose.", .fields = kFields};
}

}  // namespace test_wire_meta_docs
