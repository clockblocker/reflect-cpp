#include <gtest/gtest.h>

#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

namespace test_schema_name_and_extension {

struct CustomNamedConfig {
  std::string host = "localhost";
  int port = 8080;
};

struct AnnotatedType {
  std::string name;
};

struct InlineToken {
  using ReflectionType = std::string;
  std::string value;
  const std::string& reflection() const { return value; }
};

struct InlineHost {
  InlineToken token;
  std::optional<InlineToken> opt_token;
};

struct FnNamedConfig {
  int v = 0;
};

using AnnotatedPort = rfl::Validator<int, rfl::Minimum<1>, rfl::Maximum<65535>>;

struct WithAnnotatedValidator {
  AnnotatedPort port = 80;
};

}  // namespace test_schema_name_and_extension

namespace rfl {

template <>
struct SchemaName<test_schema_name_and_extension::CustomNamedConfig> {
  static constexpr std::string_view value = "ExportedConfig";
};

template <>
struct SchemaExtension<test_schema_name_and_extension::AnnotatedType> {
  static SchemaAnnotations annotations() {
    SchemaAnnotations ann;
    ann.title = "Annotated Title";
    ann.examples = std::vector<Generic>{Generic("ex1")};
    ann.extensions["x-category"] = Generic("core");
    return ann;
  }
  static Object<Generic> extensions() {
    Object<Generic> ext;
    ext["x-stability"] = Generic("stable");
    return ext;
  }
};

template <>
struct SchemaExtension<test_schema_name_and_extension::InlineToken> {
  static constexpr bool inline_schema = true;
  static SchemaAnnotations annotations() {
    SchemaAnnotations ann;
    ann.title = "Inline Token";
    ann.extensions["x-sensitive"] = Generic(true);
    return ann;
  }
};

template <>
struct SchemaName<test_schema_name_and_extension::FnNamedConfig> {
  static std::string value() { return "DynamicConfig"; }
};

template <>
struct SchemaExtension<test_schema_name_and_extension::AnnotatedPort> {
  static constexpr bool inline_schema = true;
  static SchemaAnnotations annotations() {
    SchemaAnnotations ann;
    ann.title = "TCP Port";
    return ann;
  }
};

}  // namespace rfl

namespace test_schema_name_and_extension {

TEST(json, test_schema_name_override) {
  const auto schema = rfl::json::to_schema<CustomNamedConfig>();
  EXPECT_NE(schema.find(R"("$ref":"#/$defs/ExportedConfig")"),
            std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("ExportedConfig":{"type":"object")"),
            std::string::npos)
      << schema;

  using Tagged = rfl::TaggedUnion<"kind", CustomNamedConfig>;
  const auto tagged_schema = rfl::json::to_schema<Tagged>();
  EXPECT_NE(tagged_schema.find(R"(ExportedConfig__tagged)"), std::string::npos)
      << tagged_schema;

  const auto fn_schema = rfl::json::to_schema<FnNamedConfig>();
  EXPECT_NE(fn_schema.find(R"("$ref":"#/$defs/DynamicConfig")"),
            std::string::npos)
      << fn_schema;
}

TEST(json, test_schema_extension_title_examples_extensions_and_inline) {
  const auto schema = rfl::json::to_schema<AnnotatedType>();
  EXPECT_NE(schema.find(R"("title":"Annotated Title")"), std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("examples":["ex1"])"), std::string::npos) << schema;
  EXPECT_NE(schema.find(R"("x-category":"core")"), std::string::npos) << schema;
  EXPECT_NE(schema.find(R"("x-stability":"stable")"), std::string::npos)
      << schema;

  const auto inline_schema = rfl::json::to_schema<InlineHost>();
  EXPECT_EQ(inline_schema.find("InlineToken"), std::string::npos)
      << inline_schema;
  EXPECT_NE(
      inline_schema.find(
          R"("token":{"type":"string","title":"Inline Token","x-sensitive":true})"),
      std::string::npos)
      << inline_schema;
  EXPECT_NE(inline_schema.find(R"("required":["token"])"), std::string::npos)
      << inline_schema;

  // SchemaExtension with inline_schema = true on a Validator must preserve
  // validation constraints (and apply annotations).
  const auto val_schema = rfl::json::to_schema<WithAnnotatedValidator>();
  EXPECT_NE(val_schema.find(R"("title":"TCP Port")"), std::string::npos)
      << val_schema;
  EXPECT_NE(val_schema.find(R"("minimum":1)"), std::string::npos) << val_schema;
  EXPECT_NE(val_schema.find(R"("maximum":65535)"), std::string::npos)
      << val_schema;
}

}  // namespace test_schema_name_and_extension
