#include <gtest/gtest.h>
#include <yaml-cpp/yaml.h>

#include <cmath>
#include <concepts>
#include <cstdint>
#include <optional>
#include <rfl.hpp>
#include <rfl/yaml.hpp>
#include <string>
#include <variant>
#include <vector>

namespace test_r2_165_yaml_reader {

static_assert(
    requires(const rfl::yaml::Reader& r,
             const rfl::yaml::Reader::InputVarType& v) {
      { r.token_kind_mask(v) } -> std::convertible_to<std::uint8_t>;
    },
    "yaml::Reader must provide token_kind_mask for UntaggedVariantReader");

struct MyStruct {
  int a = 0;
  std::string b;
};

using RflUntagged = rfl::Variant<int, std::string, MyStruct, std::vector<int>>;
using StdUntagged =
    std::variant<bool, double, std::string, MyStruct, std::vector<int>>;

struct UntaggedHolder {
  RflUntagged v_int;
  RflUntagged v_str;
  RflUntagged v_struct;
  RflUntagged v_seq;
  RflUntagged v_null;
  RflUntagged v_quoted_null;
  RflUntagged v_tilde;
  RflUntagged v_quoted_tilde;
  RflUntagged v_empty_str;
};

struct NullOrderStrFirst {
  rfl::Variant<std::string, std::optional<int>> value;
};

struct NullOrderOptFirst {
  rfl::Variant<std::optional<int>, std::string> value;
};

TEST(yaml, r2_165_token_kind_mask_all_node_types) {
  using TM = rfl::parsing::detail::TokMask;
  const rfl::yaml::Reader reader("");

  const YAML::Node null_node = YAML::Load("null");
  const YAML::Node tilde_node = YAML::Load("~");
  const YAML::Node scalar_node = YAML::Load("hello");
  const YAML::Node quoted_null_node = YAML::Load("\"null\"");
  const YAML::Node seq_node = YAML::Load("[1, 2, 3]");
  const YAML::Node map_node = YAML::Load("a: 1");
  const YAML::Node undef_node(YAML::NodeType::Undefined);

  EXPECT_EQ(reader.token_kind_mask(rfl::yaml::Reader::InputVarType(null_node)),
            static_cast<std::uint8_t>(TM::kNull | TM::kString));
  EXPECT_EQ(reader.token_kind_mask(rfl::yaml::Reader::InputVarType(tilde_node)),
            static_cast<std::uint8_t>(TM::kNull | TM::kString));
  EXPECT_EQ(
      reader.token_kind_mask(rfl::yaml::Reader::InputVarType(scalar_node)),
      static_cast<std::uint8_t>(TM::kBool | TM::kInt | TM::kFloat |
                                TM::kString));
  EXPECT_EQ(
      reader.token_kind_mask(rfl::yaml::Reader::InputVarType(quoted_null_node)),
      static_cast<std::uint8_t>(TM::kBool | TM::kInt | TM::kFloat |
                                TM::kString));
  EXPECT_EQ(reader.token_kind_mask(rfl::yaml::Reader::InputVarType(seq_node)),
            TM::kArray);
  EXPECT_EQ(reader.token_kind_mask(rfl::yaml::Reader::InputVarType(map_node)),
            TM::kObject);
  EXPECT_EQ(reader.token_kind_mask(rfl::yaml::Reader::InputVarType(undef_node)),
            TM::kNull);

  // Non-scalar basic conversions must return rfl::Error cleanly.
  EXPECT_FALSE(reader.to_basic_type<std::string>(map_node).has_value());
  EXPECT_FALSE(reader.to_basic_type<std::string>(seq_node).has_value());
  EXPECT_FALSE(reader.to_basic_type<std::string>(undef_node).has_value());
  EXPECT_FALSE(reader.to_basic_type<bool>(map_node).has_value());
  EXPECT_FALSE(reader.to_basic_type<double>(seq_node).has_value());
  EXPECT_FALSE(reader.to_basic_type<int>(null_node).has_value());
  EXPECT_FALSE(reader.to_basic_type<uint32_t>(null_node).has_value());
  EXPECT_FALSE(reader.to_array(undef_node).has_value());
  EXPECT_FALSE(reader.to_object(undef_node).has_value());

  // Existing YAML null-to-string parity must be preserved.
  const auto null_as_str = reader.to_basic_type<std::string>(null_node);
  ASSERT_TRUE(null_as_str.has_value());
  EXPECT_EQ(*null_as_str, "null");
}

TEST(yaml, r2_165_generic_nested_maps_sequences_scalars_and_nulls) {
  const std::string doc =
      "flag_true: true\n"
      "flag_yes: yes\n"
      "count: 42\n"
      "ratio: 3.5\n"
      "not_num: .nan\n"
      "text: hello\n"
      "quoted_null: \"null\"\n"
      "quoted_tilde: \"~\"\n"
      "empty_str: \"\"\n"
      "missing_null: null\n"
      "missing_tilde: ~\n"
      "missing_empty:\n"
      "items:\n"
      "  - a: 1\n"
      "    b: first\n"
      "  - a: 2\n"
      "    b: second\n";

  const auto res = rfl::yaml::read<rfl::Generic>(doc);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  const auto obj_res = res->to_object();
  ASSERT_TRUE(obj_res.has_value());
  const auto& obj = *obj_res;

  EXPECT_EQ(obj.get("flag_true").value().to_bool().value(), true);
  EXPECT_EQ(obj.get("flag_yes").value().to_bool().value(), true);
  EXPECT_EQ(obj.get("count").value().to_int64().value(), 42);
  EXPECT_DOUBLE_EQ(obj.get("ratio").value().to_double().value(), 3.5);
  EXPECT_TRUE(std::isnan(obj.get("not_num").value().to_double().value()));
  EXPECT_EQ(obj.get("text").value().to_string().value(), "hello");
  EXPECT_EQ(obj.get("quoted_null").value().to_string().value(), "null");
  EXPECT_EQ(obj.get("quoted_tilde").value().to_string().value(), "~");
  EXPECT_EQ(obj.get("empty_str").value().to_string().value(), "");
  EXPECT_TRUE(obj.get("missing_null").value().is_null());
  EXPECT_TRUE(obj.get("missing_tilde").value().is_null());
  EXPECT_TRUE(obj.get("missing_empty").value().is_null());

  const auto items = obj.get("items").value().to_array().value();
  ASSERT_EQ(items.size(), 2U);
  EXPECT_EQ(items[0].to_object().value().get("a").value().to_int64().value(), 1);
  EXPECT_EQ(items[1].to_object().value().get("b").value().to_string().value(),
            "second");
}

TEST(yaml, r2_165_untagged_rfl_and_std_variant_parity) {
  const std::string doc =
      "v_int: 123\n"
      "v_str: hello\n"
      "v_struct:\n"
      "  a: 7\n"
      "  b: nested\n"
      "v_seq: [10, 20, 30]\n"
      "v_null: null\n"
      "v_quoted_null: \"null\"\n"
      "v_tilde: ~\n"
      "v_quoted_tilde: \"~\"\n"
      "v_empty_str: \"\"\n";

  const auto res = rfl::yaml::read<UntaggedHolder>(doc);
  ASSERT_TRUE(res.has_value()) << res.error().what();

  ASSERT_TRUE(rfl::holds_alternative<int>(res->v_int));
  EXPECT_EQ(rfl::get<int>(res->v_int), 123);

  ASSERT_TRUE(rfl::holds_alternative<std::string>(res->v_str));
  EXPECT_EQ(rfl::get<std::string>(res->v_str), "hello");

  ASSERT_TRUE(rfl::holds_alternative<MyStruct>(res->v_struct));
  EXPECT_EQ(rfl::get<MyStruct>(res->v_struct).a, 7);
  EXPECT_EQ(rfl::get<MyStruct>(res->v_struct).b, "nested");

  ASSERT_TRUE(rfl::holds_alternative<std::vector<int>>(res->v_seq));
  EXPECT_EQ(rfl::get<std::vector<int>>(res->v_seq),
            (std::vector<int>{10, 20, 30}));

  ASSERT_TRUE(rfl::holds_alternative<std::string>(res->v_null));
  EXPECT_EQ(rfl::get<std::string>(res->v_null), "null");

  ASSERT_TRUE(rfl::holds_alternative<std::string>(res->v_quoted_null));
  EXPECT_EQ(rfl::get<std::string>(res->v_quoted_null), "null");

  ASSERT_TRUE(rfl::holds_alternative<std::string>(res->v_tilde));
  EXPECT_EQ(rfl::get<std::string>(res->v_tilde), "null");

  ASSERT_TRUE(rfl::holds_alternative<std::string>(res->v_quoted_tilde));
  EXPECT_EQ(rfl::get<std::string>(res->v_quoted_tilde), "~");

  ASSERT_TRUE(rfl::holds_alternative<std::string>(res->v_empty_str));
  EXPECT_EQ(rfl::get<std::string>(res->v_empty_str), "");

  // std::variant with bool/double/string/struct/vector alternatives
  const auto std_map =
      rfl::yaml::read<StdUntagged>(std::string_view("a: 9\nb: ok\n"));
  ASSERT_TRUE(std_map.has_value()) << std_map.error().what();
  ASSERT_TRUE(std::holds_alternative<MyStruct>(*std_map));
  EXPECT_EQ(std::get<MyStruct>(*std_map).a, 9);

  const auto std_seq =
      rfl::yaml::read<StdUntagged>(std::string_view("[4, 5]\n"));
  ASSERT_TRUE(std_seq.has_value()) << std_seq.error().what();
  ASSERT_TRUE(std::holds_alternative<std::vector<int>>(*std_seq));
  EXPECT_EQ(std::get<std::vector<int>>(*std_seq), (std::vector<int>{4, 5}));

  // First-success ordering parity for null vs quoted "null"
  const auto str_first_null =
      rfl::yaml::read<NullOrderStrFirst>(std::string_view("value: null\n"));
  ASSERT_TRUE(str_first_null.has_value()) << str_first_null.error().what();
  ASSERT_TRUE(rfl::holds_alternative<std::string>(str_first_null->value));
  EXPECT_EQ(rfl::get<std::string>(str_first_null->value), "null");

  const auto opt_first_null =
      rfl::yaml::read<NullOrderOptFirst>(std::string_view("value: null\n"));
  ASSERT_TRUE(opt_first_null.has_value()) << opt_first_null.error().what();
  ASSERT_TRUE(
      rfl::holds_alternative<std::optional<int>>(opt_first_null->value));
  EXPECT_FALSE(rfl::get<std::optional<int>>(opt_first_null->value).has_value());

  const auto opt_first_quoted =
      rfl::yaml::read<NullOrderOptFirst>(std::string_view("value: \"null\"\n"));
  ASSERT_TRUE(opt_first_quoted.has_value()) << opt_first_quoted.error().what();
  ASSERT_TRUE(rfl::holds_alternative<std::string>(opt_first_quoted->value));
  EXPECT_EQ(rfl::get<std::string>(opt_first_quoted->value), "null");
}

}  // namespace test_r2_165_yaml_reader
