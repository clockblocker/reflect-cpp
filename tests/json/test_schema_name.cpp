#include <gtest/gtest.h>

#include <rfl/SchemaName.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace test_schema_name {
struct Node {
  int value;
  std::vector<Node> children;
};
struct Tree {
  Node left;
  Node right;
};
struct Duplicate {
  bool flag;
};
struct Collision {
  Node left;
  Duplicate right;
};
struct Invalid {
  int id;
};
struct NestedInvalid {
  Invalid value;
};
struct Empty {
  int id;
};
struct Named {
  int id;
};
struct DefaultName {
  int id;
};
struct Mixed {
  Named left;
  DefaultName right;
};
}  // namespace test_schema_name

template <>
struct rfl::SchemaName<test_schema_name::Node> {
  static constexpr std::string_view value = "PublicNode";
};
template <>
struct rfl::SchemaName<test_schema_name::Tree> {
  static std::string value() { return "Tree.v1"; }
};
template <>
struct rfl::SchemaName<test_schema_name::Duplicate> {
  static constexpr auto value = "PublicNode";
};
template <>
struct rfl::SchemaName<test_schema_name::Invalid> {
  static constexpr auto value = "bad/path";
};
template <>
struct rfl::SchemaName<test_schema_name::Empty> {
  static constexpr std::string_view value = "";
};
template <>
struct rfl::SchemaName<test_schema_name::Named> {
  static constexpr auto value = "test_schema_name__DefaultName";
};

namespace test_schema_name {
TEST(json, schema_name_recursive_and_repeated) {
  const auto json = rfl::json::to_schema<Tree>();
  EXPECT_NE(json.find(R"("$ref":"#/$defs/Tree.v1")"), std::string::npos);
  EXPECT_NE(json.find(R"("Tree.v1":{)"), std::string::npos);
  EXPECT_NE(json.find(R"("PublicNode":{)"), std::string::npos);
  EXPECT_EQ(json.find("test_schema_name"), std::string::npos);
  EXPECT_EQ(json.find(R"(\u0000)"), std::string::npos);
  std::size_t refs = 0;
  for (auto pos = json.find("#/$defs/PublicNode"); pos != std::string::npos;
       pos = json.find("#/$defs/PublicNode", pos + 1))
    ++refs;
  EXPECT_EQ(refs, 3u);
  EXPECT_EQ(rfl::json::write(Node{7, {}}), R"({"value":7,"children":[]})");
}

TEST(json, schema_name_tagged_and_empty) {
  using Tagged = rfl::TaggedUnion<"kind", Node>;
  const auto json = rfl::json::to_schema<Tagged>();
  EXPECT_NE(json.find("#/$defs/PublicNode__tagged"), std::string::npos);
  EXPECT_NE(json.find(R"("PublicNode__tagged":{)"), std::string::npos);
  EXPECT_NE(json.find(R"("PublicNode":{)"), std::string::npos);
  EXPECT_NE(rfl::json::to_schema<Empty>().find("test_schema_name__Empty"),
            std::string::npos);
}

#if RFL_HAS_EXCEPTIONS
TEST(json, schema_name_rejects_collisions_and_invalid_paths) {
  EXPECT_THROW(rfl::json::to_schema<Collision>(), std::invalid_argument);
  EXPECT_THROW(rfl::json::to_schema<Mixed>(), std::invalid_argument);
  EXPECT_THROW(rfl::json::to_schema<Invalid>(), std::invalid_argument);
  EXPECT_THROW(rfl::json::to_schema<NestedInvalid>(), std::invalid_argument);
}
#endif
}  // namespace test_schema_name
