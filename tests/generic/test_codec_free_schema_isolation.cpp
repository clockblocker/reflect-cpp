#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

// Pure codec-free schema discovery: MUST pull ZERO parser, Reader, Writer, or
// JSON/YAML/XML codec headers and MUST compile under `-DREFLECTCPP_JSON=OFF`.
#include <rfl/DefaultVal.hpp>
#include <rfl/Description.hpp>
#include <rfl/NoExtraFields.hpp>
#include <rfl/SchemaOverride.hpp>
#include <rfl/Skip.hpp>
#include <rfl/schema/make.hpp>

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
    defined(RFL_JSON_WRITER_HPP_) ||                \
    defined(RFL_JSON_SCANNER_HPP_)
#error "rfl/schema/make.hpp pulled a parser or codec header!"
#endif

namespace test_codec_free_schema_isolation {

struct IsolatedDto {
  rfl::Description<"Server host", std::string> host;
  rfl::DefaultVal<int> port = 8080;
  std::optional<std::string> tag;
  rfl::DefaultVal<std::vector<rfl::SkipSerialization<std::string>>> secret =
      std::vector<rfl::SkipSerialization<std::string>>{
          rfl::SkipSerialization<std::string>("top-secret")};
};

TEST(codec_free_schema_isolation, builds_schema_without_parsers_or_json) {
  const auto def = rfl::schema::make<IsolatedDto, rfl::NoExtraFields>();
  EXPECT_FALSE(def.definitions_.empty());
  const auto it = def.definitions_.find(
      "test_codec_free_schema_isolation__IsolatedDto");
  ASSERT_NE(it, def.definitions_.end());
  const auto* obj =
      rfl::get_if<rfl::parsing::schema::Type::Object>(&it->second.variant_);
  ASSERT_NE(obj, nullptr);
  const auto secret_field = obj->types_.get("secret");
  ASSERT_TRUE(secret_field.has_value());
  const auto* def_val =
      rfl::get_if<rfl::parsing::schema::Type::DefaultVal>(&secret_field->variant_);
  ASSERT_NE(def_val, nullptr);
  ASSERT_TRUE(def_val->default_value_.has_value());
  const auto arr = def_val->default_value_->to_array();
  ASSERT_TRUE(arr.has_value());
  ASSERT_EQ(arr->size(), 1U);
  // F-01 / SIMP-68(1): SkipSerialization inside vector default emits null,
  // NEVER the secret string.
  EXPECT_TRUE((*arr)[0].is_null());
}

}  // namespace test_codec_free_schema_isolation
