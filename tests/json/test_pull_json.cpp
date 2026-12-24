#include <gtest/gtest.h>
#include <rfl/json.hpp>

namespace {
struct Row {
  rfl::Rename<"ID", int> id;
  std::optional<int> count;
  std::vector<std::string> labels;
};

TEST(pull_json, direct_public_round_trip) {
  auto x = rfl::json::read<Row>(R"({"labels":["abc","hi\u0021"],"ID":2})");
  ASSERT_TRUE(x);
  EXPECT_EQ(x->id(), 2);
  EXPECT_EQ(rfl::json::write(*x), R"({"ID":2,"labels":["abc","hi!"]})");
  EXPECT_FALSE(rfl::json::read<Row>(R"({"labels":[1,],"ID":2})"));
}
}  // namespace
