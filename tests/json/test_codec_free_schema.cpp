#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

// Primary codec-free schema entry point (must pull ZERO parser/codec headers).
#include <rfl/schema/make.hpp>

// Supporting reflect-cpp type & processor headers (none of these pull parsers).
#include <rfl/AddStructName.hpp>
#include <rfl/AddTagsToVariants.hpp>
#include <rfl/AllOf.hpp>
#include <rfl/AnyOf.hpp>
#include <rfl/Attribute.hpp>
#include <rfl/Box.hpp>
#include <rfl/Bytestring.hpp>
#include <rfl/Commented.hpp>
#include <rfl/DefaultIfMissing.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/Deprecated.hpp>
#include <rfl/Description.hpp>
#include <rfl/DurationsAsCount.hpp>
#include <rfl/ExtraFields.hpp>
#include <rfl/Field.hpp>
#include <rfl/Generic.hpp>
#include <rfl/IntegerBounds.hpp>
#include <rfl/Literal.hpp>
#include <rfl/NamedTuple.hpp>
#include <rfl/NoExtraFields.hpp>
#include <rfl/NoFieldNames.hpp>
#include <rfl/NoOptionals.hpp>
#include <rfl/PatternValidator.hpp>
#include <rfl/Positional.hpp>
#include <rfl/Ref.hpp>
#include <rfl/Rename.hpp>
#include <rfl/Result.hpp>
#include <rfl/SchemaOverride.hpp>
#include <rfl/Short.hpp>
#include <rfl/Size.hpp>
#include <rfl/Skip.hpp>
#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/StringifyMapKeys.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/Tuple.hpp>
#include <rfl/UnderlyingEnums.hpp>
#include <rfl/Validator.hpp>
#include <rfl/Variant.hpp>
#include <rfl/VariantsAsOneOf.hpp>
#include <rfl/Vectorstring.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/patterns.hpp>

// (a) Compile-time isolation check: rfl/schema/make.hpp MUST NOT include any
// parser, executor, reader, or writer header.
#if defined(RFL_PARSING_PARSER_HPP_) ||             \
    defined(RFL_PARSING_PARSER_DEFAULT_HPP_) ||     \
    defined(RFL_PARSING_NAMEDTUPLEPARSER_HPP_) ||   \
    defined(RFL_PARSING_PULLREADER_HPP_) ||         \
    defined(RFL_PARSING_RECORDREADER_HPP_) ||       \
    defined(RFL_PARSING_RECORDSLOTS_HPP_) ||        \
    defined(RFL_PARSING_VIEWREADER_HPP_) ||         \
    defined(RFL_PARSING_FIELDSTORAGE_HPP_) ||       \
    defined(RFL_PARSING_PARENT_HPP_) ||             \
    defined(RFL_PARSING_READOWNERSHIP_HPP_) ||      \
    defined(RFL_JSON_READER_HPP_) ||                \
    defined(RFL_JSON_WRITER_HPP_)
#error "rfl/schema/make.hpp pulled a parser or codec header!"
#endif

#ifndef REFLECTCPP_TEST_NO_JSON
#include <rfl/json/internal/to_schema_impl.hpp>

// Codec-free JSON schema rendering (`rfl/schema/make.hpp` +
// `rfl/json/internal/to_schema_impl.hpp`) MUST pull ZERO parser/Reader/Writer
// headers. The legacy backward-compatible facade `rfl/json/to_schema.hpp`
// bridges custom `Parser<R, W, Custom, P>` specializations into the same
// single `SchemaBuilder` (F-04) and is included later in the parity section.
#if defined(RFL_PARSING_PARSER_HPP_) ||             \
    defined(RFL_PARSING_PARSER_DEFAULT_HPP_) ||     \
    defined(RFL_PARSING_NAMEDTUPLEPARSER_HPP_) ||   \
    defined(RFL_PARSING_PULLREADER_HPP_) ||         \
    defined(RFL_PARSING_RECORDREADER_HPP_) ||       \
    defined(RFL_PARSING_RECORDSLOTS_HPP_) ||        \
    defined(RFL_PARSING_VIEWREADER_HPP_) ||         \
    defined(RFL_PARSING_FIELDSTORAGE_HPP_) ||       \
    defined(RFL_PARSING_PARENT_HPP_) ||             \
    defined(RFL_PARSING_READOWNERSHIP_HPP_) ||      \
    defined(RFL_JSON_READER_HPP_) ||                \
    defined(RFL_JSON_WRITER_HPP_)
#error "rfl/schema/make.hpp + to_schema_impl.hpp pulled Reader, Writer, or Parser headers!"
#endif
#endif

namespace test_codec_free_schema {

enum class Color { red, green, blue };

enum class DescribedStatus { ok, warn, fail };

struct Circle {
  double radius = 1.0;
};

struct Rectangle {
  double width = 2.0;
  double height = 3.0;
};

struct DefaultTaggedAlt {
  rfl::DefaultVal<std::string> label = std::string("default-alt");
  int count = 0;
};

struct PlainTaggedAlt {
  int code = 0;
};

struct RecursiveNode {
  std::string name;
  std::vector<RecursiveNode> children;
  std::unique_ptr<RecursiveNode> next;
};

struct SnakeConfig {
  int retry_count = 3;
  bool auto_start = true;
  std::optional<std::string> empty_opt = std::nullopt;
  rfl::SkipSerialization<int> hidden = 99;
};

struct NestedDefaultsAndWrappers {
  rfl::Description<"Server port", rfl::DefaultVal<int>> port = 8080;
  rfl::Deprecated<"Use endpoint", "Old host", rfl::DefaultVal<std::string>>
      host = std::string("127.0.0.1");
  rfl::Attribute<rfl::DefaultVal<int>> attr_id = 7;
  rfl::Rename<"wireName", rfl::Description<"Renamed default",
                                           rfl::DefaultVal<std::string>>>
      renamed = std::string("alpha");
  rfl::Short<"v", rfl::Positional<rfl::Commented<rfl::DefaultVal<bool>>>>
      verbose = true;
  rfl::DefaultVal<SnakeConfig> config = SnakeConfig{};
  rfl::SkipDeserialization<int> server_assigned = 42;
  rfl::SkipSerialization<std::string> write_only_secret = "s";
  rfl::Skip<int> fully_skipped = 0;
};

struct NonWritableReflection {
  int x = 0;
  struct Inner {
    int v = 0;
  };
  using ReflectionType = Inner;
  NonWritableReflection() = default;
  explicit NonWritableReflection(Inner&& _in) : x(_in.v) {}
};

struct WithNonWritableDefault {
  rfl::DefaultVal<NonWritableReflection> item;
};

struct ReflectedValue {
  int raw = 0;
};

struct SchemaOverriddenUuid {
  std::uint64_t hi = 0;
  std::uint64_t lo = 0;
};

struct Rejection {
  int code = 0;
  std::string message;
};

using Age = rfl::Validator<unsigned int, rfl::Minimum<0>, rfl::Maximum<130>>;
using NonEmptyTags =
    rfl::Validator<std::vector<std::string>, rfl::Size<rfl::Minimum<1>>>;
using FieldShapes = rfl::Variant<rfl::Field<"circle", Circle>,
                                 rfl::Field<"rect", Rectangle>>;

struct ComplexDto {
  rfl::Rename<"id", std::uint64_t> identifier;
  std::int32_t i32;
  std::int64_t i64;
  std::uint32_t u32;
  float f32;
  double f64;
  bool active;
  std::bitset<8> mask;
  std::filesystem::path filepath;
  rfl::Bytestring bytes;
  rfl::Vectorstring chars;
  std::optional<std::string> maybe_note;
  std::shared_ptr<Circle> shared_circle;
  std::unique_ptr<Rectangle> unique_rect;
  rfl::Ref<Circle> ref_circle;
  rfl::Box<Rectangle> box_rect;
  std::array<int, 3> fixed_arr;
  std::vector<std::string> tags;
  std::map<std::string, int> scores;
  std::map<int, double> numeric_map;
  std::tuple<Color, int, std::string> tup;
  rfl::Tuple<bool, double> rfl_tup;
  std::pair<std::string, int> kv_pair;
  std::variant<int, std::string, Circle> std_var;
  rfl::Variant<Circle, Rectangle> rfl_var;
  FieldShapes field_var;
  rfl::TaggedUnion<"shape", Circle, Rectangle> tagged;
  rfl::TaggedUnion<"kind", DefaultTaggedAlt, PlainTaggedAlt> tagged_defaults;
  rfl::Literal<"v1", "v2"> version;
  Color color;
  DescribedStatus status;
  Age age;
  NonEmptyTags validated_tags;
  rfl::Email email;
  rfl::Generic dynamic_payload;
  rfl::Result<int> outcome;
  ReflectedValue reflected;
  RecursiveNode tree;
  NestedDefaultsAndWrappers nested_defaults;
  std::chrono::system_clock::time_point created_at;
  std::wstring wide_label;
  std::string_view view_label;
  std::span<int> span_vals;
  rfl::ExtraFields<std::string> extra;
};

struct StrictObject {
  std::string key;
  std::optional<int> value;
  Circle nested;
};

struct WithOverrideDto {
  SchemaOverriddenUuid uuid;
  std::vector<SchemaOverriddenUuid> history;
};

struct WithMapKeys {
  std::map<Color, int> by_color;
};

struct WithDuration {
  std::chrono::milliseconds timeout;
};

}  // namespace test_codec_free_schema

template <>
struct rfl::config::enum_descriptions<test_codec_free_schema::DescribedStatus> {
  static constexpr bool has_descriptions = true;
  static constexpr std::string_view get(
      test_codec_free_schema::DescribedStatus v) {
    switch (v) {
      case test_codec_free_schema::DescribedStatus::ok:
        return "Operation succeeded";
      case test_codec_free_schema::DescribedStatus::warn:
        return "Completed with warnings";
      case test_codec_free_schema::DescribedStatus::fail:
        return "Operation failed";
      default:
        return "";
    }
  }
};

namespace rfl {

template <>
struct Reflector<test_codec_free_schema::ReflectedValue> {
  using ReflType = std::string;
  static test_codec_free_schema::ReflectedValue to(const std::string& s) {
    return test_codec_free_schema::ReflectedValue{static_cast<int>(s.size())};
  }
  static std::string from(const test_codec_free_schema::ReflectedValue& v) {
    return std::to_string(v.raw);
  }
};

template <>
struct SchemaOverride<test_codec_free_schema::SchemaOverriddenUuid> {
  static constexpr bool enabled = true;

  template <class ProcessorsType>
  static parsing::schema::Type to_schema(
      std::map<std::string, parsing::schema::Type>*) {
    return parsing::schema::Type{parsing::schema::Type::Validated{
        .type_ = Ref<parsing::schema::Type>::make(
            parsing::schema::Type{parsing::schema::Type::String{}}),
        .validation_ = parsing::schema::ValidationType{
            parsing::schema::ValidationType::Regex{
                "^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$"}}}};
  }
};

}  // namespace rfl

namespace test_codec_free_schema {

// Instantiate codec-free schema builders BEFORE any parser headers are ever
// seen by the compiler.
template <class T, class... Ps>
rfl::parsing::schema::Definition make_codec_free_only() {
  return rfl::schema::make<T, Ps...>();
}

template <rfl::parsing::schema::Policy Pol, class T, class... Ps>
rfl::parsing::schema::Definition make_codec_free_policy_only() {
  return rfl::schema::make_with_policy<Pol, T, Ps...>();
}

#ifndef REFLECTCPP_TEST_NO_JSON
template <class T, class... Ps>
std::string json_schema_codec_free_only() {
  return rfl::json::to_schema_internal_schema(rfl::schema::make<T, Ps...>(),
                                              rfl::json::write_default);
}
#endif

TEST(codec_free_schema, works_standalone_without_parsers_or_json) {
  const auto def = make_codec_free_only<ComplexDto>();
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      def.root_.variant_));
  EXPECT_FALSE(def.definitions_.empty());

  // SchemaOverride<SchemaOverriddenUuid> produces validated regex string.
  const auto ov_def = make_codec_free_only<WithOverrideDto>();
  const auto it = ov_def.definitions_.find(
      "test_codec_free_schema__WithOverrideDto");
  ASSERT_NE(it, ov_def.definitions_.end());
  const auto* obj =
      rfl::get_if<rfl::parsing::schema::Type::Object>(&it->second.variant_);
  ASSERT_NE(obj, nullptr);
  const auto uuid_prop = obj->types_.get("uuid");
  ASSERT_TRUE(uuid_prop.has_value());
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Validated>(
      uuid_prop->variant_));

  // Schemaful binary policy: bitset -> Bytestring, enum -> Integer,
  // TaggedUnion -> unwrapped AnyOf (mutually_exclusive_ == false),
  // IntegerBounds suppressed.
  using rfl::parsing::schema::kSchemafulBinaryPolicy;
  const auto bits_def =
      make_codec_free_policy_only<kSchemafulBinaryPolicy, std::bitset<12>>();
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Bytestring>(
      bits_def.root_.variant_));

  const auto enum_def =
      make_codec_free_policy_only<kSchemafulBinaryPolicy, Color>();
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Integer>(
      enum_def.root_.variant_));

  const auto tu_def = make_codec_free_policy_only<
      kSchemafulBinaryPolicy, rfl::TaggedUnion<"shape", Circle, Rectangle>>();
  const auto* any_of =
      rfl::get_if<rfl::parsing::schema::Type::AnyOf>(&tu_def.root_.variant_);
  ASSERT_NE(any_of, nullptr);
  EXPECT_FALSE(any_of->mutually_exclusive_);
  ASSERT_EQ(any_of->types_.size(), 2u);

  const auto i16_def = make_codec_free_policy_only<kSchemafulBinaryPolicy,
                                                   std::int16_t,
                                                   rfl::IntegerBounds>();
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Integer>(
      i16_def.root_.variant_));

  // DirectionMode policy: input omits skip_read, output omits skip_write and
  // includes skip_read, bidirectional includes both and omits full Skip.
  constexpr rfl::parsing::schema::Policy kOutputPolicy{
      .direction = rfl::parsing::schema::DirectionMode::output};
  constexpr rfl::parsing::schema::Policy kBidiPolicy{
      .direction = rfl::parsing::schema::DirectionMode::bidirectional};

  const auto in_def = make_codec_free_only<NestedDefaultsAndWrappers>();
  const auto out_def =
      make_codec_free_policy_only<kOutputPolicy, NestedDefaultsAndWrappers>();
  const auto bidi_def =
      make_codec_free_policy_only<kBidiPolicy, NestedDefaultsAndWrappers>();

  const auto get_props = [](const rfl::parsing::schema::Definition& d) {
    const auto& t =
        d.definitions_.at("test_codec_free_schema__NestedDefaultsAndWrappers");
    return rfl::get<rfl::parsing::schema::Type::Object>(t.variant_);
  };
  const auto in_obj = get_props(in_def);
  const auto out_obj = get_props(out_def);
  const auto bidi_obj = get_props(bidi_def);

  EXPECT_FALSE(in_obj.types_.get("server_assigned").has_value());
  EXPECT_TRUE(in_obj.types_.get("write_only_secret").has_value());
  EXPECT_FALSE(in_obj.types_.get("fully_skipped").has_value());

  EXPECT_TRUE(out_obj.types_.get("server_assigned").has_value());
  EXPECT_FALSE(out_obj.types_.get("write_only_secret").has_value());
  EXPECT_FALSE(out_obj.types_.get("fully_skipped").has_value());

  EXPECT_TRUE(bidi_obj.types_.get("server_assigned").has_value());
  EXPECT_TRUE(bidi_obj.types_.get("write_only_secret").has_value());
  EXPECT_FALSE(bidi_obj.types_.get("fully_skipped").has_value());
}

}  // namespace test_codec_free_schema

#ifndef REFLECTCPP_TEST_NO_JSON

// Now include legacy codec/parser headers ONLY in the second half of the TU to
// verify byte-for-byte parity with legacy Parser::to_schema and the backward-
// compatibility bridge `rfl::parsing::schema::make<R, W, T, P>()`.
#include <rfl/AllowRawPtrs.hpp>
#include <rfl/json/Reader.hpp>
#include <rfl/json/Writer.hpp>
#include <rfl/json/read.hpp>
#include <rfl/json/to_schema.hpp>
#include <rfl/json/write.hpp>
#include <rfl/parsing/Parser.hpp>
#include <rfl/parsing/schema/make.hpp>
#include <rfl/to_generic.hpp>

namespace test_codec_free_schema {

struct LegacyCustomParserType {
  int raw = 0;
};

}  // namespace test_codec_free_schema

namespace rfl::parsing {

template <class R, class W, class ProcessorsType>
struct Parser<R, W, test_codec_free_schema::LegacyCustomParserType,
              ProcessorsType> {
  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::String{}};
  }
};

}  // namespace rfl::parsing

namespace test_codec_free_schema {

template <class T, class... Ps>
std::string legacy_direct_parser_json_schema() {
  using P = rfl::Processors<Ps...>;
  std::map<std::string, rfl::parsing::schema::Type> defs;
  auto root =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, T, P>::
          to_schema(&defs);
  const rfl::parsing::schema::Definition def{.root_ = std::move(root),
                                             .definitions_ = std::move(defs)};
  return rfl::json::to_schema_internal_schema(def, rfl::json::write_default);
}

template <class T, class... Ps>
std::string legacy_bridge_json_schema() {
  using P = rfl::Processors<Ps...>;
  const auto def =
      rfl::parsing::schema::make<rfl::json::Reader, rfl::json::Writer, T, P>();
  return rfl::json::to_schema_internal_schema(def, rfl::json::write_default);
}

template <class T, class... Ps>
void expect_byte_for_byte_identical() {
  const auto codec_free = json_schema_codec_free_only<T, Ps...>();
  const auto bridge = legacy_bridge_json_schema<T, Ps...>();
  const auto direct_parser = legacy_direct_parser_json_schema<T, Ps...>();
  EXPECT_EQ(codec_free, direct_parser);
  EXPECT_EQ(bridge, direct_parser);
}

TEST(codec_free_schema, byte_for_byte_identical_complex_dto_and_processors) {
  expect_byte_for_byte_identical<ComplexDto>();
  expect_byte_for_byte_identical<ComplexDto, rfl::SnakeCaseToCamelCase>();
  expect_byte_for_byte_identical<ComplexDto, rfl::DefaultIfMissing>();
  expect_byte_for_byte_identical<ComplexDto, rfl::UnderlyingEnums>();
  expect_byte_for_byte_identical<ComplexDto, rfl::VariantsAsOneOf>();
  expect_byte_for_byte_identical<ComplexDto, rfl::AddTagsToVariants>();
  expect_byte_for_byte_identical<ComplexDto, rfl::IntegerBounds>();
  expect_byte_for_byte_identical<ComplexDto, rfl::NoOptionals>();
  expect_byte_for_byte_identical<
      ComplexDto, rfl::Processors<rfl::SnakeCaseToCamelCase>>();
}

TEST(codec_free_schema, byte_for_byte_identical_focused_features) {
  // Nested Description<DefaultVal>, Deprecated<DefaultVal>, Attribute<DefaultVal>
  expect_byte_for_byte_identical<NestedDefaultsAndWrappers>();
  expect_byte_for_byte_identical<NestedDefaultsAndWrappers,
                                 rfl::SnakeCaseToCamelCase>();
  expect_byte_for_byte_identical<NestedDefaultsAndWrappers, rfl::NoFieldNames>();
  expect_byte_for_byte_identical<WithNonWritableDefault>();

  // Recursive structs
  expect_byte_for_byte_identical<RecursiveNode>();

  // TaggedUnion, Variant, FieldVariant, VariantsAsOneOf, AddTagsToVariants
  expect_byte_for_byte_identical<
      rfl::TaggedUnion<"shape", Circle, Rectangle>>();
  expect_byte_for_byte_identical<
      rfl::TaggedUnion<"kind", DefaultTaggedAlt, PlainTaggedAlt>>();
  expect_byte_for_byte_identical<rfl::Variant<Circle, Rectangle>>();
  expect_byte_for_byte_identical<rfl::Variant<Circle, Rectangle>,
                                 rfl::VariantsAsOneOf>();
  expect_byte_for_byte_identical<rfl::Variant<Circle, Rectangle>,
                                 rfl::AddTagsToVariants>();
  expect_byte_for_byte_identical<FieldShapes, rfl::VariantsAsOneOf>();

  // Enums, enum_descriptions, UnderlyingEnums
  expect_byte_for_byte_identical<Color>();
  expect_byte_for_byte_identical<Color, rfl::UnderlyingEnums>();
  expect_byte_for_byte_identical<DescribedStatus>();
  expect_byte_for_byte_identical<DescribedStatus, rfl::UnderlyingEnums>();

  // Validators, ExtraFields, NoExtraFields, DefaultIfMissing
  expect_byte_for_byte_identical<Age>();
  expect_byte_for_byte_identical<NonEmptyTags>();
  expect_byte_for_byte_identical<StrictObject, rfl::NoExtraFields>();
  expect_byte_for_byte_identical<StrictObject, rfl::DefaultIfMissing>();

  // C-arrays, rfl::internal::Array, std::atomic, std::atomic_flag
  expect_byte_for_byte_identical<int[2]>();
  expect_byte_for_byte_identical<int[2][3]>();
  expect_byte_for_byte_identical<rfl::internal::Array<int[3]>>();
  expect_byte_for_byte_identical<std::atomic<int>>();
  expect_byte_for_byte_identical<std::atomic_flag>();

  // Result, Reflector, SchemaOverride, StringifyMapKeys, DurationsAsCount
  expect_byte_for_byte_identical<rfl::Result<int>>();
  expect_byte_for_byte_identical<ReflectedValue>();
  expect_byte_for_byte_identical<WithOverrideDto>();
  expect_byte_for_byte_identical<WithMapKeys>();
  expect_byte_for_byte_identical<WithMapKeys, rfl::StringifyMapKeys>();
  expect_byte_for_byte_identical<WithMapKeys, rfl::StringifyMapKeys,
                                 rfl::UnderlyingEnums>();
  expect_byte_for_byte_identical<WithDuration, rfl::DurationsAsCount>();

  // Codec-free duration emits clean codec-independent $defs (no json::Reader!)
  const auto dur_schema = json_schema_codec_free_only<WithDuration>();
  EXPECT_EQ(dur_schema.find("Reader"), std::string::npos) << dur_schema;
  EXPECT_EQ(dur_schema.find("Writer"), std::string::npos) << dur_schema;
  EXPECT_NE(dur_schema.find(R"("count":{"type":"integer"})"),
            std::string::npos)
      << dur_schema;
  EXPECT_NE(dur_schema.find(R"("nanoseconds")"), std::string::npos)
      << dur_schema;
}

struct RichDefaults {
  rfl::DefaultVal<Color> color = Color::green;
  rfl::DefaultVal<std::bitset<4>> bits = std::bitset<4>{0b1010};
  rfl::DefaultVal<std::chrono::seconds> dur = std::chrono::seconds{42};
  rfl::DefaultVal<std::chrono::sys_seconds> tp =
      std::chrono::sys_seconds{std::chrono::seconds{1700000000}};
  rfl::DefaultVal<std::filesystem::path> path =
      std::filesystem::path{"/tmp/data.json"};
  rfl::DefaultVal<std::vector<int>> vec = std::vector<int>{1, 2, 3};
  rfl::DefaultVal<std::map<std::string, int>> mp =
      std::map<std::string, int>{{"a", 1}, {"b", 2}};
  rfl::DefaultVal<std::optional<int>> opt_null = std::nullopt;
  rfl::DefaultVal<std::optional<int>> opt_some = 9;
  rfl::DefaultVal<rfl::Literal<"x", "y">> lit = rfl::Literal<"x", "y">::make<"y">();
  rfl::DefaultVal<rfl::Result<int>> res_ok = 7;
  rfl::DefaultVal<rfl::Result<int>> res_err = rfl::error("nope");
};

TEST(codec_free_schema, nested_defaults_emit_expected_json_values) {
  const auto schema =
      json_schema_codec_free_only<NestedDefaultsAndWrappers,
                                  rfl::SnakeCaseToCamelCase>();
  EXPECT_NE(schema.find(R"("default":8080)"), std::string::npos) << schema;
  EXPECT_NE(schema.find(R"("default":"127.0.0.1")"), std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("default":7)"), std::string::npos) << schema;
  EXPECT_NE(schema.find(R"("default":"alpha")"), std::string::npos) << schema;
  EXPECT_NE(schema.find(R"("default":true)"), std::string::npos) << schema;
  EXPECT_NE(schema.find(R"("default":{"retryCount":3,"autoStart":true})"),
            std::string::npos)
      << schema;
  EXPECT_EQ(schema.find("serverAssigned"), std::string::npos) << schema;
  EXPECT_EQ(schema.find("fullySkipped"), std::string::npos) << schema;

  // Verify rich DefaultVal types materialize identically to rfl::to_generic
  expect_byte_for_byte_identical<RichDefaults, rfl::DurationsAsCount>();
  expect_byte_for_byte_identical<RichDefaults, rfl::DurationsAsCount,
                                 rfl::UnderlyingEnums>();
  const auto rich_schema = json_schema_codec_free_only<RichDefaults>();
  EXPECT_NE(rich_schema.find(R"("default":"green")"), std::string::npos);
  EXPECT_NE(rich_schema.find(R"("default":"1010")"), std::string::npos);
  EXPECT_NE(rich_schema.find(R"("default":{"count":42,"unit":"seconds"})"),
            std::string::npos);
  EXPECT_NE(rich_schema.find(R"("default":"2023-11-14T22:13:20Z")"),
            std::string::npos);
  EXPECT_NE(rich_schema.find(R"("default":"/tmp/data.json")"),
            std::string::npos);
  EXPECT_NE(rich_schema.find(R"("default":[1,2,3])"), std::string::npos);
  EXPECT_NE(rich_schema.find(R"("default":{"a":1,"b":2})"), std::string::npos);
  EXPECT_NE(rich_schema.find(R"("default":null)"), std::string::npos);
  EXPECT_NE(rich_schema.find(R"("default":9)"), std::string::npos);
  EXPECT_NE(rich_schema.find(R"("default":"y")"), std::string::npos);
  EXPECT_NE(rich_schema.find(R"("default":7)"), std::string::npos);
  EXPECT_NE(rich_schema.find(R"("default":{"error":"nope"})"),
            std::string::npos);
}

TEST(codec_free_schema, legacy_custom_parser_bridge_preserved) {
  struct Holder {
    LegacyCustomParserType custom;
    SchemaOverriddenUuid uuid;
  };
  const auto bridged = legacy_bridge_json_schema<Holder>();
  EXPECT_NE(bridged.find(R"("custom":{"type":"string"})"), std::string::npos)
      << bridged;
  EXPECT_NE(bridged.find(R"("pattern":"^[0-9a-f]{8}-)"), std::string::npos)
      << bridged;

  // F-04: Public rfl::json::to_schema<Holder>() MUST ALSO preserve legacy
  // custom Parser<R, W, Custom, P> (both non-aggregate and aggregate) without
  // silently emitting raw member schemas.
  const auto public_json = rfl::json::to_schema<Holder>();
  EXPECT_EQ(public_json, bridged);
}

// ---------------------------------------------------------------------------
// CP 4.2 (SIMP-67..71 & Research F-01..F-09): Single-Owner Emission & Schema
// ---------------------------------------------------------------------------

struct CStrRefl {
  using ReflectionType = std::string;
  const char* reflection() const { return "hello-cstr"; }
};

struct CustomAggWithParser {
  int raw_secret_field = 7;
};

struct NestedSkipSecret {
  rfl::DefaultVal<std::vector<rfl::SkipSerialization<std::string>>> secrets =
      std::vector<rfl::SkipSerialization<std::string>>{
          rfl::SkipSerialization<std::string>("DO_NOT_LEAK")};
};

struct NestedExtraCollisionInner {
  int id = 1;
  rfl::ExtraFields<int> extra = [] {
    rfl::ExtraFields<int> e;
    e["id"] = 999;
    return e;
  }();
};

struct NestedExtraCollisionOuter {
  rfl::DefaultVal<NestedExtraCollisionInner> inner =
      NestedExtraCollisionInner{};
};

struct NestedNullExtraPtrInner {
  int id = 1;
  rfl::ExtraFields<int>* extra = nullptr;
};

struct NestedNullExtraPtrOuter {
  rfl::DefaultVal<NestedNullExtraPtrInner> inner = NestedNullExtraPtrInner{};
};

struct MapDefaultsRow {
  rfl::DefaultVal<std::map<bool, int>> bmap =
      std::map<bool, int>{{false, 1}, {true, 2}};
  rfl::DefaultVal<std::map<double, int>> dmap = std::map<double, int>{{1.5, 3}};
};

struct SpanSchemaRow {
  std::span<char> chars;
  std::span<std::byte> bytes;
  std::span<const int> ints;
};

struct ReflCStrRow {
  rfl::DefaultVal<CStrRefl> label = CStrRefl{};
};

struct DurationAddStructRow {
  rfl::DefaultVal<std::chrono::seconds> dur = std::chrono::seconds{5};
};

struct OutputDirectionRow {
  int required_int = 1;
  rfl::DefaultVal<int> defaulted_int = 2;
  std::optional<int> opt_int;
  rfl::SkipDeserialization<int> write_only = 3;
  rfl::SkipSerialization<int> read_only = 4;
};

struct VariantOptFieldRow {
  using FV = rfl::Variant<rfl::Field<"a", std::optional<int>>,
                          rfl::Field<"b", std::string>>;
  rfl::DefaultVal<FV> fv = rfl::Field<"a", std::optional<int>>{std::nullopt};
};

struct OverrideWithDefaultRow {
  rfl::DefaultVal<SchemaOverriddenUuid> uuid = SchemaOverriddenUuid{1, 2};
};

}  // namespace test_codec_free_schema

namespace rfl::parsing {
template <class R, class W, class ProcessorsType>
struct Parser<R, W, test_codec_free_schema::CustomAggWithParser,
              ProcessorsType> {
  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::String{}};
  }
};
}  // namespace rfl::parsing

namespace test_codec_free_schema {

TEST(codec_free_schema, cp42_single_owner_emission_and_schema_regressions) {
  // F-01 / SIMP-68(1): DefaultVal<vector<SkipSerialization<string>>> MUST emit
  // [null], matching rfl::json::write (NEVER leaking "DO_NOT_LEAK").
  const auto wire_secret = rfl::json::write(NestedSkipSecret{});
  EXPECT_EQ(wire_secret, R"({"secrets":[null]})");
  const auto schema_secret = rfl::json::to_schema<NestedSkipSecret>();
  EXPECT_EQ(schema_secret.find("DO_NOT_LEAK"), std::string::npos)
      << schema_secret;
  EXPECT_NE(schema_secret.find(R"("default":[null])"), std::string::npos)
      << schema_secret;

  // F-07(b) / SIMP-68(2): ExtraFields collision check throws identically in
  // schema default materialization and ordinary writes.
  EXPECT_THROW(rfl::json::write(NestedExtraCollisionOuter{}),
               std::runtime_error);
  EXPECT_THROW(rfl::schema::make<NestedExtraCollisionOuter>(),
               std::runtime_error);

  // SIMP-68(3): Null ExtraFields<int>* pointer in nested default does not UB
  // and matches rfl::json::write identically.
  EXPECT_EQ(rfl::json::write(NestedNullExtraPtrOuter{}),
            R"({"inner":{"id":1}})");
  const auto null_ptr_schema = rfl::json::to_schema<NestedNullExtraPtrOuter>();
  EXPECT_NE(null_ptr_schema.find(R"("default":{"id":1})"), std::string::npos)
      << null_ptr_schema;

  // F-04 / SIMP-68(4): Existing aggregate with custom Parser<R,W,T,P> gets its
  // custom schema via public rfl::json::to_schema (no silent raw-field leak).
  const auto agg_schema = rfl::json::to_schema<CustomAggWithParser>();
  EXPECT_NE(agg_schema.find(R"("type":"string")"), std::string::npos)
      << agg_schema;
  EXPECT_EQ(agg_schema.find("raw_secret_field"), std::string::npos)
      << agg_schema;

  // F-02 / SIMP-68(5): map<bool,int> ("0"/"1") and map<double,int> ("1.500000")
  // match rfl::json::write<rfl::StringifyMapKeys> identically.
  const auto wire_maps =
      rfl::json::write<rfl::StringifyMapKeys>(MapDefaultsRow{});
  EXPECT_NE(wire_maps.find(R"("0":1,"1":2)"), std::string::npos) << wire_maps;
  EXPECT_NE(wire_maps.find(R"("1.500000":3)"), std::string::npos) << wire_maps;
  const auto schema_maps =
      rfl::json::to_schema<MapDefaultsRow, rfl::StringifyMapKeys>();
  EXPECT_NE(schema_maps.find(R"("default":{"0":1,"1":2})"), std::string::npos)
      << schema_maps;
  EXPECT_NE(schema_maps.find(R"("default":{"1.500000":3})"), std::string::npos)
      << schema_maps;

  // F-05 / SIMP-68(6) / SIMP-98 / SIMP-108(4): std::span<char> -> Type::String
  // (matching ParserSpan), std::span<std::byte> -> Bytestring,
  // std::span<const int> -> array of integer.
  const auto span_schema = rfl::json::to_schema<SpanSchemaRow>();
  EXPECT_NE(span_schema.find(R"("chars":{"type":"string"})"), std::string::npos)
      << span_schema;
  EXPECT_NE(span_schema.find(R"("bytes":{"type":"string","contentEncoding":"base64"})"),
            std::string::npos)
      << span_schema;
  EXPECT_NE(span_schema.find(R"("ints":{"type":"array","items":{"type":"integer"}})"),
            std::string::npos)
      << span_schema;

  // SIMP-68(7): ReflectionType = std::string with reflection() returning
  // const char* emits the full string "hello-cstr" (NOT char integer 104).
  const auto wire_cstr = rfl::json::write(ReflCStrRow{});
  EXPECT_EQ(wire_cstr, R"({"label":"hello-cstr"})");
  const auto schema_cstr = rfl::json::to_schema<ReflCStrRow>();
  EXPECT_NE(schema_cstr.find(R"("default":"hello-cstr")"), std::string::npos)
      << schema_cstr;

  // F-03 / SIMP-69: Duration + AddStructName shares RType identity across
  // write, read, and schema defaults.
  const auto wire_dur =
      rfl::json::write<rfl::AddStructName<"kind">>(DurationAddStructRow{});
  EXPECT_NE(wire_dur.find(R"("kind":"RType")"), std::string::npos) << wire_dur;
  const auto schema_dur =
      rfl::json::to_schema<DurationAddStructRow, rfl::AddStructName<"kind">>();
  EXPECT_NE(schema_dur.find(R"("kind":"RType")"), std::string::npos)
      << schema_dur;
  EXPECT_EQ(schema_dur.find("DurationRepr"), std::string::npos) << schema_dur;

  // F-06 / SIMP-68(8): DirectionMode::output keeps required_int, defaulted_int,
  // and write_only required even under rfl::DefaultIfMissing, while omitting
  // read_only (SkipSerialization).
  constexpr rfl::parsing::schema::Policy kOutPol{
      .direction = rfl::parsing::schema::DirectionMode::output,
  };
  const auto out_def =
      rfl::schema::make_with_policy<kOutPol, OutputDirectionRow,
                                    rfl::DefaultIfMissing>();
  const auto out_json =
      rfl::json::to_schema_internal_schema(out_def, rfl::json::write_default);
  EXPECT_NE(out_json.find(R"("required":["required_int","defaulted_int","write_only"])"),
            std::string::npos)
      << out_json;
  EXPECT_EQ(out_json.find("read_only"), std::string::npos) << out_json;

  // F-07(a): FieldVariant empty optional omits key (matching rfl::json::write).
  const auto wire_fv = rfl::json::write(VariantOptFieldRow{});
  EXPECT_EQ(wire_fv, R"({"fv":{}})");
  const auto schema_fv = rfl::json::to_schema<VariantOptFieldRow>();
  EXPECT_NE(schema_fv.find(R"("default":{})"), std::string::npos) << schema_fv;

  // F-08: SchemaOverride<T> + DefaultVal<T> does not emit mismatched object
  // default for a string-typed aggregate override.
  const auto ov_schema = rfl::json::to_schema<OverrideWithDefaultRow>();
  EXPECT_NE(ov_schema.find(R"("pattern":"^[0-9a-f]{8}-)"), std::string::npos)
      << ov_schema;
  EXPECT_EQ(ov_schema.find(R"("default":{)"), std::string::npos) << ov_schema;
}

// ---------------------------------------------------------------------------
// CP 4.3 (SIMP-73..78) compiled reproductions & invariants
// ---------------------------------------------------------------------------

enum class Simp75Color { red, blue };

struct Simp75ReflNumKey {
  using ReflectionType = int;
  int v = 0;
  int reflection() const { return v; }
  auto operator<=>(const Simp75ReflNumKey&) const = default;
};

struct Simp75ReflStrKey {
  using ReflectionType = std::string;
  std::string s;
  const std::string& reflection() const { return s; }
  auto operator<=>(const Simp75ReflStrKey&) const = default;
};

struct Simp75StructReflKey {
  int a = 0;
  auto operator<=>(const Simp75StructReflKey&) const = default;
};

struct Simp75ReadOnlyReflected {
  int secret = 7;
};

enum class Simp75ReflectedEnum { alpha, beta };

struct Simp74UnsignedRow {
  rfl::DefaultVal<unsigned> u32 = 42u;
  rfl::DefaultVal<std::uint64_t> max_i64 =
      static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)());
};

struct Simp74OverflowRow {
  rfl::DefaultVal<std::uint64_t> too_big =
      static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)()) +
      1ULL;
};

struct Simp74MaxU64Row {
  rfl::DefaultVal<std::uint64_t> max_u64 =
      (std::numeric_limits<std::uint64_t>::max)();
};

struct Simp74InnerDef {
  rfl::DefaultVal<int> n = 7;
};

struct Simp74OuterDef {
  rfl::DefaultVal<Simp74InnerDef> inner = Simp74InnerDef{};
};

struct Simp75MapsWithoutStringify {
  rfl::DefaultVal<std::map<int, double>> int_map = std::map<int, double>{{1, 2.5}};
  rfl::DefaultVal<std::map<bool, std::string>> bool_map =
      std::map<bool, std::string>{{false, "no"}, {true, "yes"}};
  rfl::DefaultVal<std::map<Simp75ReflNumKey, int>> refl_num_map =
      std::map<Simp75ReflNumKey, int>{{Simp75ReflNumKey{9}, 10}};
  rfl::DefaultVal<std::map<Simp75ReflStrKey, int>> refl_str_map =
      std::map<Simp75ReflStrKey, int>{{Simp75ReflStrKey{"k"}, 11}};
  rfl::DefaultVal<std::map<Simp75Color, int>> enum_map =
      std::map<Simp75Color, int>{{Simp75Color::red, 1}};
};

struct Simp75StructReflMapRow {
  rfl::DefaultVal<std::map<Simp75StructReflKey, int>> m =
      std::map<Simp75StructReflKey, int>{{Simp75StructReflKey{3}, 4}};
};

struct Simp75DriftsRow {
  rfl::DefaultVal<std::filesystem::path> p =
      std::filesystem::path(u8"/tmp/caf\u00e9");
  rfl::DefaultVal<Simp75ReflectedEnum> e = Simp75ReflectedEnum::alpha;
  rfl::DefaultVal<rfl::Generic> g = rfl::Generic(42);
  rfl::DefaultVal<Simp75ReadOnlyReflected> ro = Simp75ReadOnlyReflected{99};
};

struct Simp77PositionalSkipRow {
  int keep = 1;
  rfl::SkipSerialization<int> secret = 999;
};

struct Simp78OptOverrideRow {
  rfl::DefaultVal<std::optional<SchemaOverriddenUuid>> opt_id =
      std::optional<SchemaOverriddenUuid>{SchemaOverriddenUuid{1, 2}};
};

}  // namespace test_codec_free_schema

namespace rfl {
template <>
struct Reflector<test_codec_free_schema::Simp75StructReflKey> {
  struct ReflType {
    int a;
  };
  static ReflType from(const test_codec_free_schema::Simp75StructReflKey& v) {
    return ReflType{v.a};
  }
  static test_codec_free_schema::Simp75StructReflKey to(const ReflType& r) {
    return test_codec_free_schema::Simp75StructReflKey{r.a};
  }
};

template <>
struct Reflector<test_codec_free_schema::Simp75ReadOnlyReflected> {
  struct ReflType {
    int x;
  };
  static test_codec_free_schema::Simp75ReadOnlyReflected to(const ReflType& r) {
    return test_codec_free_schema::Simp75ReadOnlyReflected{r.x};
  }
};

template <>
struct Reflector<test_codec_free_schema::Simp75ReflectedEnum> {
  using ReflType = std::string;
  static std::string from(test_codec_free_schema::Simp75ReflectedEnum e) {
    return e == test_codec_free_schema::Simp75ReflectedEnum::alpha
               ? "CUSTOM_ALPHA"
               : "CUSTOM_BETA";
  }
  static test_codec_free_schema::Simp75ReflectedEnum to(const std::string& s) {
    return s == "CUSTOM_ALPHA"
               ? test_codec_free_schema::Simp75ReflectedEnum::alpha
               : test_codec_free_schema::Simp75ReflectedEnum::beta;
  }
};
}  // namespace rfl

namespace test_codec_free_schema {

TEST(codec_free_schema, cp43_simp73_to_78_compiled_reproductions) {
  // SIMP-73(2): passing an already-packed Processors<...> to
  // parsing::schema::make (as Avro/Cap'n Proto do) must NOT double-wrap into
  // Processors<Processors<...>> and must still match CustomAggWithParser.
  const auto packed_def =
      rfl::parsing::schema::make<rfl::json::Reader, rfl::json::Writer,
                                 CustomAggWithParser, rfl::Processors<>>();
  const auto packed_json =
      rfl::json::to_schema_internal_schema(packed_def, rfl::json::write_default);
  EXPECT_NE(packed_json.find(R"("type":"string")"), std::string::npos)
      << packed_json;
  EXPECT_EQ(packed_json.find("raw_secret_field"), std::string::npos)
      << packed_json;

  // SIMP-74(1): DefaultVal<unsigned> / uint64_t <= INT64_MAX compiles & emits
  // exact JSON default; INT64_MAX+1 & UINT64_MAX throw std::overflow_error
  // instead of silently wrapping negative.
  const auto u_schema = rfl::json::to_schema<Simp74UnsignedRow>();
  EXPECT_NE(u_schema.find(R"("default":42)"), std::string::npos) << u_schema;
  EXPECT_NE(u_schema.find(R"("default":9223372036854775807)"),
            std::string::npos)
      << u_schema;
  EXPECT_THROW((void)rfl::schema::make<Simp74OverflowRow>(),
               std::overflow_error);
  EXPECT_THROW((void)rfl::schema::make<Simp74MaxU64Row>(), std::overflow_error);

  // SIMP-74(2): Nested DefaultVal<T> under NoOptionals & NoFieldNames
  // (const DefaultVal<int>* pointer path through emit_record_member).
  const auto no_opt_schema =
      rfl::json::to_schema<Simp74OuterDef, rfl::NoOptionals>();
  EXPECT_NE(no_opt_schema.find(R"("default":{"n":7})"), std::string::npos)
      << no_opt_schema;
  const auto no_fn_schema =
      rfl::json::to_schema<Simp74OuterDef, rfl::NoFieldNames>();
  EXPECT_NE(no_fn_schema.find(R"("default":[7])"), std::string::npos)
      << no_fn_schema;

  // SIMP-75(1): Numeric, bool, and ReflectionType maps WITHOUT StringifyMapKeys
  // emit objects across write, schema, and defaults; enum map without
  // StringifyMapKeys emits array of 2-tuples; enum map WITH StringifyMapKeys
  // emits object; struct-reflected map WITH StringifyMapKeys stays array.
  const auto wire_m = rfl::json::write(Simp75MapsWithoutStringify{});
  EXPECT_NE(wire_m.find(R"("int_map":{"1":2.5})"), std::string::npos) << wire_m;
  EXPECT_NE(wire_m.find(R"("bool_map":{"0":"no","1":"yes"})"),
            std::string::npos)
      << wire_m;
  EXPECT_NE(wire_m.find(R"("refl_num_map":{"9":10})"), std::string::npos)
      << wire_m;
  EXPECT_NE(wire_m.find(R"("refl_str_map":{"k":11})"), std::string::npos)
      << wire_m;
  EXPECT_NE(wire_m.find(R"("enum_map":[["red",1]])"), std::string::npos)
      << wire_m;

  const auto schema_m = rfl::json::to_schema<Simp75MapsWithoutStringify>();
  EXPECT_NE(schema_m.find(R"("default":{"1":2.5})"), std::string::npos)
      << schema_m;
  EXPECT_NE(schema_m.find(R"("default":{"0":"no","1":"yes"})"),
            std::string::npos)
      << schema_m;
  EXPECT_NE(schema_m.find(R"("default":{"9":10})"), std::string::npos)
      << schema_m;
  EXPECT_NE(schema_m.find(R"("default":{"k":11})"), std::string::npos)
      << schema_m;
  EXPECT_NE(schema_m.find(R"("default":[["red",1]])"), std::string::npos)
      << schema_m;

  const auto schema_m_str =
      rfl::json::to_schema<Simp75MapsWithoutStringify, rfl::StringifyMapKeys>();
  EXPECT_NE(schema_m_str.find(R"("default":{"red":1})"), std::string::npos)
      << schema_m_str;

  const auto wire_srm =
      rfl::json::write<rfl::StringifyMapKeys>(Simp75StructReflMapRow{});
  EXPECT_EQ(wire_srm, R"({"m":[[{"a":3},4]]})");
  const auto schema_srm =
      rfl::json::to_schema<Simp75StructReflMapRow, rfl::StringifyMapKeys>();
  EXPECT_NE(schema_srm.find(R"("default":[[{"a":3},4]])"), std::string::npos)
      << schema_srm;

  // SIMP-75(2): UTF-8 path, Reflector<Enum>::from, Generic+AddNamespacedTagsToVariants,
  // and read-only Reflector CanWriteGeneric guard.
  const auto schema_drifts =
      rfl::json::to_schema<Simp75DriftsRow, rfl::AddNamespacedTagsToVariants>();
  EXPECT_NE(schema_drifts.find(std::string("\"default\":\"/tmp/caf\xc3\xa9\"")),
            std::string::npos)
      << schema_drifts;
  EXPECT_NE(schema_drifts.find(R"("default":"CUSTOM_ALPHA")"),
            std::string::npos)
      << schema_drifts;
  const auto expected_g_wire =
      rfl::json::write<rfl::AddNamespacedTagsToVariants>(rfl::Generic(42));
  EXPECT_NE(schema_drifts.find("\"default\":" + expected_g_wire),
            std::string::npos)
      << schema_drifts;
  EXPECT_EQ(schema_drifts.find("99"), std::string::npos) << schema_drifts;

  // SIMP-77: NoFieldNames + DirectionMode::output + SkipSerialization emits
  // {"type":"null"}, NOT {"type":"string","enum":["null"]}.
  constexpr rfl::parsing::schema::Policy kOutPol{
      .direction = rfl::parsing::schema::DirectionMode::output,
  };
  const auto pos_out =
      rfl::schema::make_with_policy<kOutPol, Simp77PositionalSkipRow,
                                    rfl::NoFieldNames>();
  const auto pos_out_json =
      rfl::json::to_schema_internal_schema(pos_out, rfl::json::write_default);
  EXPECT_NE(pos_out_json.find(R"({"type":"null"})"), std::string::npos)
      << pos_out_json;
  EXPECT_EQ(pos_out_json.find(R"("enum":["null"])"), std::string::npos)
      << pos_out_json;

  // SIMP-78: DefaultVal<optional<Overridden>> suppresses mismatched default,
  // and std::span<const char> / std::span<const std::byte> writes match schema.
  const auto opt_ov = rfl::json::to_schema<Simp78OptOverrideRow>();
  EXPECT_EQ(opt_ov.find(R"("default":{)"), std::string::npos) << opt_ov;

  const char raw_chars[] = {'h', 'i'};
  EXPECT_EQ(rfl::json::write(std::span<const char>(raw_chars, 2)), R"("hi")");
  const std::byte raw_bytes[] = {std::byte{0x61}, std::byte{0x62}};
  EXPECT_EQ(rfl::json::write(std::span<const std::byte>(raw_bytes, 2)),
            R"("YWI=")");

  // NB-5: BitsetMode::bytestring uses MSB-first internal::bitset_to_bytes
  // (matching ParserBitset::write, NOT reversed LSB-first).
  {
    struct BitsetRow {
      rfl::DefaultVal<std::bitset<8>> bits = std::bitset<8>("10000000");
    };
    constexpr rfl::parsing::schema::Policy kBinPol{
        .bitset_mode = rfl::parsing::schema::BitsetMode::bytestring,
    };
    const auto bs_def = rfl::schema::make_with_policy<kBinPol, BitsetRow>();
    const auto bs_json =
        rfl::json::to_schema_internal_schema(bs_def, rfl::json::write_default);
    const auto expected_b64 = rfl::internal::encode_base64(
        rfl::internal::bitset_to_bytes<rfl::Bytestring>(
            std::bitset<8>("10000000")));
    EXPECT_NE(bs_json.find("\"default\":\"" + expected_b64 + "\""),
              std::string::npos)
        << bs_json;
  }

  // NB-6: DefaultVal<CustomAggWithParser> must not leak raw_secret_field or
  // fail compilation under LegacyParserHook.
  {
    struct DefaultCustomAggRow {
      rfl::DefaultVal<CustomAggWithParser> custom = CustomAggWithParser{777};
    };
    const auto c_schema = rfl::json::to_schema<DefaultCustomAggRow>();
    EXPECT_NE(c_schema.find(R"("type":"string")"), std::string::npos)
        << c_schema;
    EXPECT_EQ(c_schema.find("777"), std::string::npos) << c_schema;
    EXPECT_EQ(c_schema.find("raw_secret_field"), std::string::npos) << c_schema;
  }

  // NB-8: Null ExtraFields* does not crash NamedTuple::num_fields().
  {
    rfl::ExtraFields<int>* null_extra = nullptr;
    const auto nt = rfl::make_named_tuple(
        rfl::make_field<"id">(1),
        rfl::make_field<"extra">(null_extra));
    EXPECT_EQ(nt.num_fields(), 1U);
  }
}

// ===========================================================================
// CP 4.4 / SIMP-79..87 + CP43-1..6 compiled regressions
// ===========================================================================
struct InheritedCustomInt {
  int raw = 0;
};

struct ConstCharReflType {
  std::string text;
};

struct AggIntKey {
  using ReflectionType = int;
  int value = 0;
  auto operator<=>(const AggIntKey&) const = default;
};

struct BitsetHelperUser {
  std::bitset<8> bits;
  static std::bitset<8> from_class(const BitsetHelperUser& u) { return u.bits; }
};

struct CustomDeleter87 {
  void operator()(int* p) const noexcept { delete p; }
};

}  // namespace test_codec_free_schema

namespace rfl {
template <>
struct Reflector<test_codec_free_schema::ConstCharReflType> {
  using ReflType = std::string;
  static const char* from(const test_codec_free_schema::ConstCharReflType& v) {
    return v.text.c_str();
  }
  static test_codec_free_schema::ConstCharReflType to(const std::string& s) {
    return {s};
  }
};
}  // namespace rfl

namespace rfl::parsing {
template <class R, class W, class ProcessorsType>
struct Parser<R, W, test_codec_free_schema::InheritedCustomInt, ProcessorsType>
    : Parser<R, W, int, ProcessorsType> {
  static Result<test_codec_free_schema::InheritedCustomInt> read(
      const R& _r, const typename R::InputVarType& _var) {
    return Parser<R, W, int, ProcessorsType>::read(_r, _var).transform(
        [](int v) { return test_codec_free_schema::InheritedCustomInt{v}; });
  }
  template <class P>
  static void write(const W& _w,
                    const test_codec_free_schema::InheritedCustomInt& _v,
                    const P& _p) {
    Parser<R, W, int, ProcessorsType>::write(_w, _v.raw, _p);
  }
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* /*_definitions*/) {
    return schema::Type{schema::Type::String{}};
  }
};

template <class R, class W, class ProcessorsType>
struct Parser<R, W, test_codec_free_schema::BitsetHelperUser, ProcessorsType> {
  static Result<test_codec_free_schema::BitsetHelperUser> read(
      const R& _r, const typename R::InputVarType& _var) {
    return Parser<R, W, std::bitset<8>, ProcessorsType>::read(_r, _var)
        .transform([](std::bitset<8> b) {
          return test_codec_free_schema::BitsetHelperUser{b};
        });
  }
  template <class P>
  static void write(const W& _w,
                    const test_codec_free_schema::BitsetHelperUser& _v,
                    const P& _p) {
    Parser<R, W, std::bitset<8>, ProcessorsType>::write(_w, _v.bits, _p);
  }
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return Parser<R, W, std::bitset<8>, ProcessorsType>::to_schema(
        _definitions);
  }
};
}  // namespace rfl::parsing

namespace test_codec_free_schema {

TEST(codec_free_schema, cp44_simp80_to_87_compiled_reproductions) {
  // SIMP-80 / CP43-3: Direct NamedTupleParser::to_schema, ParserBitset::to_schema,
  // CustomParser-style delegation to std::bitset<8>, and inherited DefaultDispatch.
  {
    std::map<std::string, rfl::parsing::schema::Type> defs;
    using NT = rfl::NamedTuple<rfl::Field<"x", int>>;
    const auto nt_type =
        rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, NT,
                             rfl::Processors<>>::to_schema(&defs);
    EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
        nt_type.variant_));

    const auto bs_type =
        rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                             std::bitset<8>, rfl::Processors<>>::to_schema(&defs);
    EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Validated>(
        bs_type.variant_));

    const auto user_bs_schema = rfl::json::to_schema<BitsetHelperUser>();
    EXPECT_NE(user_bs_schema.find(R"re("pattern":"^[01]{8}(?![\\s\\S])")re"),
              std::string::npos)
        << user_bs_schema;

    // Inherited DefaultDispatch MUST NOT hide explicit user to_schema override!
    struct InheritedHolder {
      InheritedCustomInt x;
    };
    const auto inh_schema = rfl::json::to_schema<InheritedHolder>();
    EXPECT_NE(inh_schema.find(R"("type":"string")"), std::string::npos)
        << inh_schema;
  }

  // SIMP-81 / CP43-2: JSON Vectorstring read/write, std::span<char> read/write,
  // to_generic(span<const char>), and fixed-extent std::span<int, 3>.
  {
    const char raw[] = {'h', 'i'};
    const std::span<const char> sp(raw, 2);
    const auto wire = rfl::json::write(sp);
    EXPECT_EQ(wire, R"("hi")");

    const auto vs = rfl::json::read<rfl::Vectorstring>(wire);
    ASSERT_TRUE(vs) << vs.error().what();
    EXPECT_EQ(*vs, (rfl::Vectorstring{'h', 'i'}));

    const auto sp_dec =
        rfl::json::read<std::span<char>, rfl::AllowRawPtrs>(wire);
    ASSERT_TRUE(sp_dec) << sp_dec.error().what();
    EXPECT_EQ(std::string(sp_dec->data(), sp_dec->size()), "hi");
    delete[] sp_dec->data();

    const auto gen = rfl::to_generic(sp);
    ASSERT_TRUE(gen.to_string().has_value());
    EXPECT_EQ(*gen.to_string(), "hi");

    int fixed_arr[3] = {10, 20, 30};
    const std::span<const int, 3> fsp(fixed_arr);
    EXPECT_EQ(rfl::json::write(fsp), "[10,20,30]");
    const auto ok_fsp =
        rfl::json::read<std::span<int, 3>, rfl::AllowRawPtrs>("[10,20,30]");
    ASSERT_TRUE(ok_fsp) << ok_fsp.error().what();
    EXPECT_EQ((*ok_fsp)[0], 10);
    EXPECT_EQ((*ok_fsp)[2], 30);
    delete[] ok_fsp->data();

    const auto bad_fsp =
        rfl::json::read<std::span<int, 3>, rfl::AllowRawPtrs>("[10,20]");
    EXPECT_FALSE(bad_fsp);

    struct FixedSpanRow {
      std::span<const int, 3> triple;
    };
    const auto fsp_schema = rfl::json::to_schema<FixedSpanRow>();
    EXPECT_NE(fsp_schema.find(R"("minItems":3)"), std::string::npos)
        << fsp_schema;
    EXPECT_NE(fsp_schema.find(R"("maxItems":3)"), std::string::npos)
        << fsp_schema;
  }

  // SIMP-82 / CP43-4: Recursive can_emit_default suppresses defaults for
  // wrapped/container/nested CustomAggWithParser without breaking recursion.
  {
    struct NestedCustomHolder {
      CustomAggWithParser inner = CustomAggWithParser{777};
    };
    struct WrappedCustomDefaults {
      rfl::DefaultVal<std::optional<CustomAggWithParser>> opt =
          CustomAggWithParser{777};
      rfl::DefaultVal<std::vector<CustomAggWithParser>> vec =
          std::vector<CustomAggWithParser>{CustomAggWithParser{777}};
      rfl::DefaultVal<std::map<std::string, CustomAggWithParser>> mp =
          std::map<std::string, CustomAggWithParser>{{"k", CustomAggWithParser{777}}};
      rfl::DefaultVal<NestedCustomHolder> nested = NestedCustomHolder{};
    };
    const auto s = rfl::json::to_schema<WrappedCustomDefaults>();
    EXPECT_EQ(s.find("raw_secret_field"), std::string::npos) << s;
    EXPECT_EQ(s.find("777"), std::string::npos) << s;
  }

  // SIMP-83: Reflector<U>::ReflType coercion (const char* -> std::string).
  {
    struct ConstCharReflRow {
      rfl::DefaultVal<ConstCharReflType> msg = ConstCharReflType{"hello"};
    };
    const auto s = rfl::json::to_schema<ConstCharReflRow>();
    EXPECT_NE(s.find(R"("default":"hello")"), std::string::npos) << s;
    EXPECT_EQ(s.find(R"("default":104)"), std::string::npos) << s;
  }

  // SIMP-84: Schemaful policy does not wrap variant alternatives with
  // AddTagsToVariants / AddNamespacedTagsToVariants.
  {
    struct A84 {
      int a = 1;
    };
    struct B84 {
      std::string b = "x";
    };
    constexpr rfl::parsing::schema::Policy kSchemafulPol{
        .schemaful = true,
        .all_required = true,
        .allow_generic = false,
        .allow_skip = false,
        .emit_defaults = false,
    };
    const auto def = rfl::schema::make_with_policy<
        kSchemafulPol, rfl::Variant<A84, B84>, rfl::AddTagsToVariants>();
    const auto* any =
        rfl::get_if<rfl::parsing::schema::Type::AnyOf>(&def.root_.variant_);
    ASSERT_NE(any, nullptr);
    ASSERT_EQ(any->types_.size(), 2U);
    EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
        any->types_[0].variant_));
    EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
        any->types_[1].variant_));
  }

  // SIMP-86(2): Single-member ReflectionType aggregate map keys work across
  // write, read, schema, and DefaultVal materialization.
  {
    struct AggKeyMapRow {
      rfl::DefaultVal<std::map<AggIntKey, int>> m =
          std::map<AggIntKey, int>{{AggIntKey{7}, 42}};
    };
    const AggKeyMapRow row{};
    const auto wire = rfl::json::write(row);
    EXPECT_EQ(wire, R"({"m":{"7":42}})");
    const auto parsed = rfl::json::read<AggKeyMapRow>(wire);
    ASSERT_TRUE(parsed) << parsed.error().what();
    EXPECT_EQ(parsed->m.value().at(AggIntKey{7}), 42);
    const auto s = rfl::json::to_schema<AggKeyMapRow>();
    EXPECT_NE(s.find(R"("additionalProperties":{"type":"integer"})"),
              std::string::npos)
        << s;
    EXPECT_NE(s.find(R"("default":{"7":42})"), std::string::npos) << s;
  }

  // SIMP-87(3) / CP43-5: Custom-deleter unique_ptr is not matched as
  // wire_traits::is_unique_ptr_v (matching ParserUniquePtr & is_required).
  static_assert(rfl::internal::wire_traits::is_unique_ptr_v<
                std::unique_ptr<int>>);
  static_assert(!rfl::internal::wire_traits::is_unique_ptr_v<
                std::unique_ptr<int, CustomDeleter87>>);
}

struct CopyOnlyMember100 {
  static inline int live = 0;
  std::string tag;
  explicit CopyOnlyMember100(std::string s) : tag(std::move(s)) { ++live; }
  CopyOnlyMember100(const CopyOnlyMember100& o) : tag(o.tag) { ++live; }
  CopyOnlyMember100(CopyOnlyMember100&&) = delete;
  CopyOnlyMember100& operator=(const CopyOnlyMember100&) = delete;
  CopyOnlyMember100& operator=(CopyOnlyMember100&&) = delete;
  ~CopyOnlyMember100() { --live; }
};

struct CopyOnlyHolder100 {
  CopyOnlyMember100 member;
  explicit CopyOnlyHolder100(std::string s) : member(std::move(s)) {}
  CopyOnlyHolder100(const CopyOnlyHolder100& o) : member(o.member) {}
  CopyOnlyHolder100(CopyOnlyHolder100&&) = delete;
  CopyOnlyHolder100& operator=(const CopyOnlyHolder100&) = delete;
  CopyOnlyHolder100& operator=(CopyOnlyHolder100&&) = delete;
};

struct BasicDerivedCustom101 {
  int v = 0;
};

struct BasicDerivedNonOverriding106 {
  int v = 0;
};

struct BasicDerivedDelegating106 {
  int v = 0;
};

class OpaqueId113 {
 private:
  int id_ = 0;

 public:
  OpaqueId113() = default;
  explicit OpaqueId113(int _id) : id_(_id) {}
  int value() const { return id_; }
};

class OpaqueElem113 {
 private:
  int raw_ = 0;

 public:
  OpaqueElem113() = default;
  int raw() const { return raw_; }
};

struct OuterDefaultOverrideTag108 {
  int v = 0;
};

using OuterWrappedDefault108 =
    rfl::Description<"outer-desc", rfl::DefaultVal<OuterDefaultOverrideTag108>>;

class OpaqueReflDefault115 {
 private:
  int secret_ = 42;

 public:
  OpaqueReflDefault115() = default;
  int secret() const { return secret_; }
};

using DirectReflDefault115 = rfl::DefaultVal<OpaqueReflDefault115>;
using OuterReflDescDefault115 =
    rfl::Description<"refl-outer", rfl::DefaultVal<OpaqueReflDefault115>>;

}  // namespace test_codec_free_schema

namespace rfl {
template <>
struct Reflector<test_codec_free_schema::DirectReflDefault115> {
  using ReflType = std::string;
  static ReflType from(const test_codec_free_schema::DirectReflDefault115&) {
    return "direct-refl";
  }
  static test_codec_free_schema::DirectReflDefault115 to(const ReflType&) {
    return test_codec_free_schema::DirectReflDefault115{};
  }
};

template <>
struct Reflector<test_codec_free_schema::OuterReflDescDefault115> {
  using ReflType = std::string;
  static ReflType from(const test_codec_free_schema::OuterReflDescDefault115&) {
    return "outer-refl";
  }
  static test_codec_free_schema::OuterReflDescDefault115 to(const ReflType&) {
    return test_codec_free_schema::OuterReflDescDefault115{};
  }
};
template <>
struct SchemaOverride<test_codec_free_schema::OuterWrappedDefault108> {
  static constexpr bool enabled = true;
  template <class ProcessorsType>
  static parsing::schema::Type to_schema(
      std::map<std::string, parsing::schema::Type>*) {
    return parsing::schema::Type{parsing::schema::Type::String{}};
  }
};
}  // namespace rfl

namespace rfl::parsing {
template <class R, class W, class ProcessorsType>
struct Parser<R, W, test_codec_free_schema::BasicDerivedCustom101,
              ProcessorsType>
    : ParserBasicType<R, W, test_codec_free_schema::BasicDerivedCustom101,
                      ProcessorsType> {
  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::String{}};
  }
};

template <class R, class W, class ProcessorsType>
struct Parser<R, W, test_codec_free_schema::BasicDerivedNonOverriding106,
              ProcessorsType>
    : ParserBasicType<R, W,
                      test_codec_free_schema::BasicDerivedNonOverriding106,
                      ProcessorsType> {};

template <class R, class W, class ProcessorsType>
struct Parser<R, W, test_codec_free_schema::BasicDerivedDelegating106,
              ProcessorsType>
    : ParserBasicType<R, W, test_codec_free_schema::BasicDerivedDelegating106,
                      ProcessorsType> {
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return ParserBasicType<
        R, W, test_codec_free_schema::BasicDerivedDelegating106,
        ProcessorsType>::to_schema(_definitions);
  }
};

template <class R, class W, class ProcessorsType>
struct Parser<R, W, test_codec_free_schema::OpaqueId113, ProcessorsType>
    : ParserBasicType<R, W, test_codec_free_schema::OpaqueId113,
                      ProcessorsType> {
  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::String{}};
  }
};

template <class R, class W, class ProcessorsType>
struct Parser<R, W, std::array<test_codec_free_schema::OpaqueElem113, 4>,
              ProcessorsType>
    : ParserArray<R, W, test_codec_free_schema::OpaqueElem113, 4,
                  ProcessorsType> {
  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::String{}};
  }
};
}  // namespace rfl::parsing

namespace test_codec_free_schema {

TEST(codec_free_schema, cp45_simp98_to_101_compiled_reproductions) {
  // SIMP-98: span<char> schema aligns with ParserSpan (Type::String) and
  // fixed-extent std::span<const int, 3> round-trips via std::array<int, 3>.
  {
    const auto s_char = rfl::json::to_schema<std::span<const char>>();
    EXPECT_NE(s_char.find(R"("type":"string")"), std::string::npos) << s_char;
    const int src[3] = {10, 20, 30};
    const auto wire = rfl::json::write(std::span<const int, 3>(src));
    EXPECT_EQ(wire, "[10,20,30]");
    const auto parsed =
        rfl::json::read<std::span<int, 3>, rfl::AllowRawPtrs>(wire);
    ASSERT_TRUE(parsed) << parsed.error().what();
    EXPECT_EQ((*parsed)[0], 10);
    EXPECT_EQ((*parsed)[1], 20);
    EXPECT_EQ((*parsed)[2], 30);
    delete[] parsed->data();
  }

  // SIMP-99: rfl::Field variant alternative holding CustomAggWithParser must
  // NOT leak raw_secret_field into JSON Schema default!
  {
    struct FieldVariantDefaultRow {
      rfl::DefaultVal<
          std::variant<rfl::Field<"a", CustomAggWithParser>, rfl::Field<"b", int>>>
          v = rfl::Field<"a", CustomAggWithParser>(CustomAggWithParser{777});
    };
    const auto s = rfl::json::to_schema<FieldVariantDefaultRow>();
    EXPECT_EQ(s.find("raw_secret_field"), std::string::npos) << s;
    EXPECT_EQ(s.find("777"), std::string::npos) << s;
  }

  // SIMP-100: (1) copy-only aliased Variant assignment stages before
  // destruction (zero UAF under ASan); (2) emplace<T> rejects non-alternatives.
  {
    CopyOnlyMember100::live = 0;
    {
      using V = rfl::Variant<CopyOnlyMember100, CopyOnlyHolder100>;
      const CopyOnlyHolder100 h1(
          "aliased-copy-only-payload-long-string-for-heap");
      V v(h1);
      v = rfl::get<CopyOnlyHolder100>(v).member;
      ASSERT_TRUE(rfl::holds_alternative<CopyOnlyMember100>(v));
      EXPECT_EQ(rfl::get<CopyOnlyMember100>(v).tag,
                "aliased-copy-only-payload-long-string-for-heap");

      const CopyOnlyHolder100 h2(
          "second-copy-only-payload-long-string-for-heap");
      V v2(h2);
      v = v2;
      ASSERT_TRUE(rfl::holds_alternative<CopyOnlyHolder100>(v));
      EXPECT_EQ(rfl::get<CopyOnlyHolder100>(v).member.tag,
                "second-copy-only-payload-long-string-for-heap");

      // Non-alternative type is rejected by Variant::emplace<T> constraint!
      constexpr auto can_emplace_bogus = []<class X>(std::type_identity<X>) {
        return requires(X& x) { x.template emplace<std::array<char, 64>>(); };
      };
      static_assert(!can_emplace_bogus(std::type_identity<V>{}));
    }
    EXPECT_EQ(CopyOnlyMember100::live, 0);
  }

  // SIMP-101(2): User Parser inheriting ParserBasicType keeps its own
  // explicit to_schema override honored by LegacyParserHook.
  {
    const auto s = rfl::json::to_schema<BasicDerivedCustom101>();
    EXPECT_NE(s.find(R"("type":"string")"), std::string::npos) << s;
  }

  // SIMP-106: Non-overriding ParserBasicType subclass AND explicit base-class
  // delegating subclass must NOT infinitely recurse in LegacyParserHook or
  // ParserBasicType::to_schema.
  {
    using Hook = rfl::parsing::schema::detail::LegacyParserHook<
        rfl::json::Reader, rfl::json::Writer>;
    static_assert(
        Hook::template is_custom<BasicDerivedCustom101, rfl::Processors<>>());
    static_assert(!Hook::template is_custom<BasicDerivedNonOverriding106,
                                            rfl::Processors<>>());
    const auto s_non = rfl::json::to_schema<BasicDerivedNonOverriding106>();
    EXPECT_NE(s_non.find(R"("v":{"type":"integer"})"), std::string::npos)
        << s_non;
    const auto s_del = rfl::json::to_schema<BasicDerivedDelegating106>();
    EXPECT_NE(s_del.find(R"("v":{"type":"integer"})"), std::string::npos)
        << s_del;
  }

  // SIMP-107: Raw pointers to Field / Description / Deprecated inside
  // DefaultVal must compile cleanly without instantiating U::Type on pointer.
  {
    using Hook = rfl::parsing::schema::detail::LegacyParserHook<
        rfl::json::Reader, rfl::json::Writer>;
    static_assert(rfl::parsing::schema::detail::can_emit_default_node<
                  rfl::Field<"fld-ptr", int>*, rfl::Processors<>, Hook>());
    struct PtrWrapperDefaultsRow107 {
      rfl::DefaultVal<rfl::Description<"desc-ptr", int>*> a = nullptr;
      rfl::DefaultVal<rfl::Deprecated<"msg", "dep-ptr", int>*> b = nullptr;
      rfl::DefaultVal<rfl::Literal<"x", "y">*> c = nullptr;
    };
    const auto s =
        rfl::json::to_schema<PtrWrapperDefaultsRow107, rfl::AllowRawPtrs>();
    EXPECT_NE(s.find(R"("a")"), std::string::npos) << s;
    EXPECT_NE(s.find(R"("b")"), std::string::npos) << s;
    EXPECT_NE(s.find(R"("c")"), std::string::npos) << s;
  }

  // SIMP-113: Non-aggregate OpaqueId inheriting ParserBasicType AND
  // std::array<OpaqueElem, 4> inheriting ParserArray with explicit to_schema
  // MUST NOT ODR-use/instantiate dead Base::to_schema!
  {
    const auto s_opaque = rfl::json::to_schema<OpaqueId113>();
    EXPECT_NE(s_opaque.find(R"("type":"string")"), std::string::npos)
        << s_opaque;
    const auto s_arr =
        rfl::json::to_schema<std::array<OpaqueElem113, 4>>();
    EXPECT_NE(s_arr.find(R"("type":"string")"), std::string::npos) << s_arr;
  }

  // SIMP-108 & SIMP-114: (1) copy-only const T&& aliased Variant assignment
  // stages cleanly without UAF; (2) emplace<T&> & emplace<const T> SFINAE-fail;
  // (3) outer SchemaOverride on wrapper around DefaultVal suppresses raw
  // default emission; (4) direct Type::String assertion on
  // rfl::schema::make<std::span<const char>>().
  {
    CopyOnlyMember100::live = 0;
    {
      using V = rfl::Variant<CopyOnlyMember100, CopyOnlyHolder100>;
      const CopyOnlyHolder100 h(
          "const-rvalue-aliased-copy-only-payload-long-string");
      V v(h);
      const CopyOnlyMember100& aliased = rfl::get<CopyOnlyHolder100>(v).member;
      v = std::move(aliased);
      ASSERT_TRUE(rfl::holds_alternative<CopyOnlyMember100>(v));
      EXPECT_EQ(rfl::get<CopyOnlyMember100>(v).tag,
                "const-rvalue-aliased-copy-only-payload-long-string");

      constexpr auto can_emplace_ref = []<class X>(std::type_identity<X>) {
        return requires(X& x) { x.template emplace<CopyOnlyMember100&>(); };
      };
      static_assert(!can_emplace_ref(std::type_identity<V>{}));
      constexpr auto can_emplace_const = []<class X>(std::type_identity<X>) {
        return requires(X& x) { x.template emplace<const CopyOnlyMember100>("x"); };
      };
      static_assert(!can_emplace_const(std::type_identity<V>{}));
      constexpr auto can_emplace_int_ref = []<class X>(std::type_identity<X>) {
        return requires(X& x) { x.template emplace<int&>(0); };
      };
      static_assert(
          !can_emplace_int_ref(std::type_identity<rfl::Variant<int, double>>{}));
    }
    EXPECT_EQ(CopyOnlyMember100::live, 0);

    struct OuterOverrideRow108 {
      OuterWrappedDefault108 x = OuterDefaultOverrideTag108{999};
    };
    const auto s_outer = rfl::json::to_schema<OuterOverrideRow108>();
    EXPECT_NE(s_outer.find(R"("type":"string")"), std::string::npos) << s_outer;
    EXPECT_EQ(s_outer.find("999"), std::string::npos) << s_outer;

    const auto span_schema_ast = rfl::schema::make<std::span<const char>>();
    EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::String>(
        span_schema_ast.root_.variant_));
  }

  // SIMP-115: (1) Reflector<Description<DefaultVal<Opaque>>> and
  // (2) Reflector<DefaultVal<Opaque>> must stop in can_emit_default without
  // falling through to non-aggregate Opaque; (3) true raw-pointer field
  // DefaultVal<int>* under AllowRawPtrs must compile cleanly while preserving
  // sibling DefaultVal<int> default emission!
  {
    struct ReflDefaultRow115 {
      DirectReflDefault115 d;
      OuterReflDescDefault115 o;
    };
    const auto s_refl = rfl::json::to_schema<ReflDefaultRow115>();
    EXPECT_NE(s_refl.find(R"(OpaqueReflDefault115_":{"type":"string"})"),
              std::string::npos)
        << s_refl;
    EXPECT_NE(s_refl.find("refl_outer"), std::string::npos) << s_refl;
    EXPECT_NE(s_refl.find(R"(_":{"type":"string"})"), std::string::npos)
        << s_refl;
    EXPECT_EQ(s_refl.find(R"("default")"), std::string::npos) << s_refl;

    struct RawPtrDefaultRow115 {
      rfl::DefaultVal<int> a = 7;
      rfl::DefaultVal<int>* p = nullptr;
    };
    const auto s_ptr =
        rfl::json::to_schema<RawPtrDefaultRow115, rfl::AllowRawPtrs>();
    EXPECT_NE(s_ptr.find(R"("default":7)"), std::string::npos) << s_ptr;
    EXPECT_NE(s_ptr.find(R"("p":)"), std::string::npos) << s_ptr;
  }
}

}  // namespace test_codec_free_schema

#endif  // REFLECTCPP_TEST_NO_JSON
