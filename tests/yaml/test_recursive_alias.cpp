#include <gtest/gtest.h>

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

TEST(yaml, test_deeply_nested_document_allowed) {
  constexpr int kDepth = 250;
  std::string yaml_str;
  for (int i = 0; i < kDepth; ++i) {
    const std::string indent(static_cast<size_t>(i * 2), ' ');
    yaml_str += indent + "name: n" + std::to_string(i) + "\n";
    if (i + 1 < kDepth) {
      yaml_str += indent + "child:\n";
    }
  }

  const auto result = rfl::yaml::read<TreeNode>(yaml_str);
  ASSERT_TRUE(result.has_value()) << result.error().what();

  const TreeNode* cur = &(*result);
  for (int i = 0; i < kDepth; ++i) {
    EXPECT_EQ(cur->name, "n" + std::to_string(i));
    if (i + 1 < kDepth) {
      ASSERT_TRUE(cur->child.has_value()) << "Missing child at depth " << i;
      cur = cur->child->get();
    } else {
      EXPECT_FALSE(cur->child.has_value());
    }
  }
}

TEST(yaml, test_synthetic_cyclic_mapping_rejected) {
  YAML::Node root(YAML::NodeType::Map);
  ASSERT_EQ(root.Mark().pos, -1);
  root["name"] = "synthetic";
  root["child"] = root;

  const auto result =
      rfl::yaml::read<TreeNode>(rfl::yaml::InputVarType(root), "");
  ASSERT_FALSE(result.has_value());
  const auto details = result.error().details();
  ASSERT_EQ(details.size(), 1) << result.error().what();
  EXPECT_EQ(details[0].path, (Path{"child"}));
  EXPECT_EQ(details[0].message, "Recursive YAML alias detected.");
}

TEST(yaml, test_synthetic_cyclic_sequence_rejected) {
  YAML::Node seq(YAML::NodeType::Sequence);
  ASSERT_EQ(seq.Mark().pos, -1);
  seq.push_back(seq);

  const auto result =
      rfl::yaml::read<rfl::Generic>(rfl::yaml::InputVarType(seq), "");
  ASSERT_FALSE(result.has_value());
}

TEST(yaml, test_synthetic_non_cyclic_dag_allowed) {
  YAML::Node shared(YAML::NodeType::Map);
  ASSERT_EQ(shared.Mark().pos, -1);
  shared["host"] = "127.0.0.1";
  shared["port"] = 9090;

  YAML::Node cluster(YAML::NodeType::Map);
  cluster["defaults"] = shared;
  cluster["primary"] = shared;
  cluster["secondary"] = shared;

  const auto result =
      rfl::yaml::read<Cluster>(rfl::yaml::InputVarType(cluster), "");
  ASSERT_TRUE(result.has_value()) << result.error().what();
  EXPECT_EQ(result->defaults.host, "127.0.0.1");
  EXPECT_EQ(result->primary.port, 9090);
  EXPECT_EQ(result->secondary.port, 9090);
}

TEST(yaml, test_colliding_mark_pos_grafted_nodes) {
  // Two separately parsed roots both have Mark().pos == 0.
  YAML::Node outer = YAML::Load("name: outer\n");
  YAML::Node inner = YAML::Load("name: inner\n");
  ASSERT_EQ(outer.Mark().pos, 0);
  ASSERT_EQ(inner.Mark().pos, 0);
  outer["child"] = inner;

  // Non-cyclic graft must succeed despite identical Mark().pos.
  const auto ok =
      rfl::yaml::read<TreeNode>(rfl::yaml::InputVarType(outer), "");
  ASSERT_TRUE(ok.has_value()) << ok.error().what();
  EXPECT_EQ(ok->name, "outer");
  ASSERT_TRUE(ok->child.has_value());
  EXPECT_EQ((*ok->child)->name, "inner");

  // Cycle targeting overflow entry (inner -> inner) must be rejected.
  inner["child"] = inner;
  const auto self_cycle =
      rfl::yaml::read<TreeNode>(rfl::yaml::InputVarType(outer), "");
  ASSERT_FALSE(self_cycle.has_value());
  const auto self_details = self_cycle.error().details();
  ASSERT_EQ(self_details.size(), 1) << self_cycle.error().what();
  EXPECT_EQ(self_details[0].path, (Path{"child", "child"}));
  EXPECT_EQ(self_details[0].message, "Recursive YAML alias detected.");

  // Cycle targeting primary slot entry (inner -> outer) must be rejected.
  YAML::Node outer2 = YAML::Load("name: outer2\n");
  YAML::Node inner2 = YAML::Load("name: inner2\n");
  ASSERT_EQ(outer2.Mark().pos, 0);
  ASSERT_EQ(inner2.Mark().pos, 0);
  outer2["child"] = inner2;
  inner2["child"] = outer2;

  const auto back_cycle =
      rfl::yaml::read<TreeNode>(rfl::yaml::InputVarType(outer2), "");
  ASSERT_FALSE(back_cycle.has_value());
  const auto back_details = back_cycle.error().details();
  ASSERT_EQ(back_details.size(), 1) << back_cycle.error().what();
  EXPECT_EQ(back_details[0].path, (Path{"child", "child"}));
  EXPECT_EQ(back_details[0].message, "Recursive YAML alias detected.");

  // Subsequent valid read at Mark().pos == 0 succeeds (no stale active state).
  const auto clean = rfl::yaml::read<TreeNode>(std::string("name: clean\n"));
  ASSERT_TRUE(clean.has_value()) << clean.error().what();
  EXPECT_EQ(clean->name, "clean");
}

TEST(yaml, test_undefined_node_guard_safe) {
  const YAML::Node root = YAML::Load("name: ok\n");
  const YAML::Node missing = root["missing"];
  ASSERT_FALSE(missing.IsDefined());
  const rfl::yaml::Reader::ActiveNodeGuard guard(missing);
  EXPECT_FALSE(guard.is_cycle());
}

}  // namespace test_yaml_recursive_alias
