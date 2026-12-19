#ifndef RFL_TEST_WIRE_META_DOCS_FIXTURE_DTO_HPP_
#define RFL_TEST_WIRE_META_DOCS_FIXTURE_DTO_HPP_

// Deliberately minimal DTO-only header: includes ONLY <rfl/WireMetadata.hpp>
// and value wrappers — NO <rfl/Metadata.hpp>, NO <rfl/Documentation.hpp>,
// NO <rfl/SchemaName.hpp>, NO JSON/MessagePack/RPC/parser headers.

#include <cstdint>
#include <optional>
#include <string>

#include <rfl/Flatten.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Present.hpp>
#include <rfl/WireMetadata.hpp>

namespace test_wire_meta_docs {

struct SharedWireDto {
  int max_clients = 32;
  std::string display_name = "default-node";
  std::string write_secret = "hidden";
  int runtime_counter = 99;
  std::optional<int> nullable_port = std::nullopt;
  rfl::Omittable<bool> optional_flag{};
  rfl::Present<std::optional<std::string>> required_nullable = std::nullopt;
};

struct SwapRenameDto {
  int a = 1;
  int b = 2;
};

struct StructDefaultDto {
  int width = 1920;
  int height = 1080;
  std::string label = "hd";
};

struct ReusableSelectorDto {
  std::optional<std::string> input_name = std::nullopt;
  std::optional<std::string> input_uuid = std::nullopt;
};

struct FlattenedRequestDto {
  rfl::Flatten<ReusableSelectorDto> selector{};
  bool enabled = true;
};

struct FlattenedOverrideDto {
  rfl::Flatten<ReusableSelectorDto> selector{};
  int level = 5;
};

struct OutOfLineProseDto {
  int max_items = 10;
  std::string tag = "v1";
};

struct ReadonlyWireTarget {
  bool track1 = true;
  bool track2 = false;
};

struct TaggedAltA {
  int alpha_count = 7;
};

struct TaggedAltB {
  std::string beta_label = "ok";
};

template <class T>
struct PartialWireDto {
  T value = {};
  T local = {};
};

}  // namespace test_wire_meta_docs

template <>
struct rfl::WireMetadata<test_wire_meta_docs::SharedWireDto> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "max_clients", .rename = "maxClients", .default_if_missing = true},
      {.name = "write_secret", .skip_write = true},
      {.name = "runtime_counter", .skip_read = true, .skip_write = true},
  };
};

template <>
struct rfl::WireMetadata<test_wire_meta_docs::SwapRenameDto> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "a", .rename = "b"},
      {.name = "b", .rename = "a"},
  };
};

template <>
struct rfl::WireMetadata<test_wire_meta_docs::StructDefaultDto> {
  static constexpr bool default_if_missing = true;
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "label", .rename = "presetLabel"},
  };
};

template <>
struct rfl::WireMetadata<test_wire_meta_docs::OutOfLineProseDto> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "max_items", .rename = "maxItems", .default_if_missing = true},
  };
};

template <>
struct rfl::WireMetadata<test_wire_meta_docs::ReadonlyWireTarget> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "track1", .rename = "1"},
      {.name = "track2", .rename = "2"},
  };
};

template <>
struct rfl::WireMetadata<test_wire_meta_docs::TaggedAltA> {
  static constexpr bool default_if_missing = true;
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "alpha_count", .rename = "alphaCount"},
  };
};

// Partial specialization with unbounded C-array `fields[]` and dependent
// initializer (regression for Clang lazy array-bound instantiation across TUs).
template <class T>
struct rfl::WireMetadata<test_wire_meta_docs::PartialWireDto<T>> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "value", .rename = (sizeof(T) == 4U ? "word" : "wide")},
      {.name = "local", .skip_write = true},
  };
};

namespace test_wire_meta_docs {

struct RuntimeTuSnapshot {
  std::string shared_json;
  std::string shared_schema;
  std::string swap_json;
  std::string swap_schema;
  std::string flattened_schema;
  std::string out_of_line_schema;
  std::string shared_introspect_summary;
  std::string partial_wire_json;
  std::size_t partial_wire_meta_count = 0;
  bool partial_wire_mp_ok = false;
  bool codecs_and_projections_ok = false;
};

struct OrderTuSnapshot {
  std::string shared_undoc_schema;
  std::string shared_doc_schema;
  std::string swap_doc_schema;
  std::string out_of_line_doc_schema;
  std::string shared_undoc_introspect;
  std::string shared_doc_introspect;
  std::string partial_wire_json;
  std::size_t partial_wire_meta_count = 0;
  bool partial_wire_mp_ok = false;
};

RuntimeTuSnapshot collect_runtime_tu_snapshot();
OrderTuSnapshot collect_reverse_include_order_snapshot();

}  // namespace test_wire_meta_docs

#endif  // RFL_TEST_WIRE_META_DOCS_FIXTURE_DTO_HPP_
