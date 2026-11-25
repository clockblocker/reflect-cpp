#include <gtest/gtest.h>
#include <yaml-cpp/yaml.h>

#include <optional>
#include <rfl.hpp>
#include <rfl/yaml.hpp>
#include <string>
#include <vector>

namespace test_yaml_recursive_alias {

using Path = std::vector<rfl::ErrorDetail::PathSegment>;

struct Endpoint {
  std::string host;
  int port;
};

struct Cluster {
  Endpoint defaults;
  Endpoint primary;
  Endpoint secondary;
};

struct TreeNode {
  std::string name;
  std::optional<rfl::Box<TreeNode>> child;
};

TEST(yaml, test_non_recursive_alias_allowed) {
  const std::string yaml_str =
      "defaults: &def\n"
      "  host: localhost\n"
      "  port: 8080\n"
      "primary: *def\n"
      "secondary: *def\n";

  const auto result = rfl::yaml::read<Cluster>(yaml_str);
  ASSERT_TRUE(result) << result.error().what();
  EXPECT_EQ(result->primary.host, "localhost");
  EXPECT_EQ(result->primary.port, 8080);
  EXPECT_EQ(result->secondary.host, "localhost");
  EXPECT_EQ(result->secondary.port, 8080);
}

TEST(yaml, test_recursive_mapping_alias_rejected) {
  const std::string yaml_str =
      "&self\n"
      "name: loop\n"
      "child: *self\n";

  const auto result = rfl::yaml::read<TreeNode>(yaml_str);
  ASSERT_FALSE(result);
  const auto details = result.error().details();
  ASSERT_EQ(details.size(), 1) << result.error().what();
  EXPECT_EQ(details[0].path, (Path{"child"}));
  EXPECT_EQ(details[0].message, "Recursive YAML alias detected.");
}

TEST(yaml, test_recursive_sequence_alias_rejected) {
  const std::string yaml_str =
      "&seq\n"
      "- *seq\n";

  const auto result = rfl::yaml::read<rfl::Generic>(yaml_str);
  ASSERT_FALSE(result);
}

TEST(yaml, test_mutual_recursive_alias_rejected) {
  const std::string yaml_str =
      "&a\n"
      "name: a\n"
      "child: &b\n"
      "  name: b\n"
      "  child: *a\n";

  const auto result = rfl::yaml::read<TreeNode>(yaml_str);
  ASSERT_FALSE(result);
  const auto details = result.error().details();
  ASSERT_EQ(details.size(), 1) << result.error().what();
  EXPECT_EQ(details[0].path, (Path{"child", "child"}));
  EXPECT_EQ(details[0].message, "Recursive YAML alias detected.");
}

TEST(yaml, test_literal_mark_pos_bounds) {
  // Programmatic YAML::Node has a null Mark (pos == -1).
  YAML::Node programmatic("hello\n\n");
  programmatic.SetTag("!");
  ASSERT_EQ(programmatic.Tag(), "!");
  ASSERT_EQ(programmatic.Mark().pos, -1);

  const auto prog_empty =
      rfl::yaml::read<std::string>(rfl::yaml::InputVarType(programmatic), "");
  ASSERT_TRUE(prog_empty) << prog_empty.error().what();
  EXPECT_EQ(*prog_empty, "hello\n\n");

  const auto prog_pipe =
      rfl::yaml::read<std::string>(rfl::yaml::InputVarType(programmatic), "|");
  ASSERT_TRUE(prog_pipe) << prog_pipe.error().what();
  EXPECT_EQ(*prog_pipe, "hello\n\n");

  // Parsed literal block node with Mark::pos beyond the provided yaml_str.
  const YAML::Node parsed =
      YAML::Load("padding: 123456789\nvalue: |\n  hello\n");
  const YAML::Node literal = parsed["value"];
  ASSERT_EQ(literal.Tag(), "!");
  const std::string short_yaml = "short";
  ASSERT_GE(literal.Mark().pos, static_cast<int>(short_yaml.size()));

  const auto out_of_range = rfl::yaml::read<std::string>(
      rfl::yaml::InputVarType(literal), short_yaml);
  ASSERT_TRUE(out_of_range) << out_of_range.error().what();
  EXPECT_EQ(*out_of_range, "hello\n");
}

}  // namespace test_yaml_recursive_alias
