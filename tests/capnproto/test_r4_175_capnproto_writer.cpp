#include <gtest/gtest.h>

#include <cstddef>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/capnproto.hpp>
#include <string>
#include <variant>
#include <vector>

namespace test_r4_175_capnproto_writer {

struct LeafObj {
  int id;
  std::string label;
};

struct CapnProtoWriterPayload {
  std::string text;
  std::vector<std::string> texts;
  std::map<std::string, int> empty_map;
  std::map<std::string, int> scalar_map;
  std::map<std::string, std::string> string_map;
  std::map<std::string, std::vector<int>> array_map;
  std::map<std::string, std::map<std::string, int>> nested_map;
  std::map<std::string, LeafObj> object_map;
  std::map<std::string, std::optional<int>> opt_map;
  std::map<std::string, std::variant<int, std::string>> union_map;
  std::variant<int, std::string> top_union;
};

TEST(r4_175_capnproto_writer, cached_entries_map_variants_and_text_reader) {
  const CapnProtoWriterPayload input{
      .text = "long_string_value_avoiding_sso_for_text_reader_check",
      .texts = {"", "alpha", "beta_long_string_avoiding_sso_12345678"},
      .empty_map = {},
      .scalar_map = {{"", 0},
                     {"short_key", 1},
                     {"very_long_map_key_exceeding_sso_threshold_12345", 2}},
      .string_map = {{"k1", "v1"}, {"k2_long_key_exceeding_sso", ""}},
      .array_map = {{"arr1", {1, 2, 3}}, {"arr2", {}}},
      .nested_map = {{"outer", {{"inner_a", 10}, {"inner_b", 20}}},
                     {"outer_empty", {}}},
      .object_map = {{"obj1", LeafObj{7, "leaf_label"}}},
      .opt_map = {{"some", 42}, {"none", std::nullopt}},
      .union_map = {{"u_int", 99},
                    {"u_str", std::string("union_string_payload")}},
      .top_union = std::string("top_union_text_payload"),
  };

  const auto bytes = rfl::capnproto::write(input);
  const auto decoded = rfl::capnproto::read<CapnProtoWriterPayload>(bytes);
  ASSERT_TRUE(decoded) << decoded.error().what();
  EXPECT_EQ(decoded->text, input.text);
  EXPECT_EQ(decoded->texts, input.texts);
  EXPECT_TRUE(decoded->empty_map.empty());
  EXPECT_EQ(decoded->scalar_map, input.scalar_map);
  EXPECT_EQ(decoded->string_map, input.string_map);
  EXPECT_EQ(decoded->array_map, input.array_map);
  EXPECT_EQ(decoded->nested_map, input.nested_map);
  ASSERT_EQ(decoded->object_map.size(), 1U);
  EXPECT_EQ(decoded->object_map.at("obj1").id, 7);
  EXPECT_EQ(decoded->object_map.at("obj1").label, "leaf_label");
  ASSERT_TRUE(decoded->opt_map.at("some").has_value());
  EXPECT_EQ(*decoded->opt_map.at("some"), 42);
  EXPECT_FALSE(decoded->opt_map.at("none").has_value());
  ASSERT_TRUE(std::holds_alternative<int>(decoded->union_map.at("u_int")));
  EXPECT_EQ(std::get<int>(decoded->union_map.at("u_int")), 99);
  ASSERT_TRUE(
      std::holds_alternative<std::string>(decoded->union_map.at("u_str")));
  EXPECT_EQ(std::get<std::string>(decoded->union_map.at("u_str")),
            "union_string_payload");
  ASSERT_TRUE(std::holds_alternative<std::string>(decoded->top_union));
  EXPECT_EQ(std::get<std::string>(decoded->top_union),
            "top_union_text_payload");
}

}  // namespace test_r4_175_capnproto_writer
