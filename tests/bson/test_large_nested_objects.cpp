#include <gtest/gtest.h>

#include <memory>
#include <rfl.hpp>
#include <rfl/bson.hpp>
#include <string>
#include <vector>

namespace test_large_nested_objects {

struct InnerDetails {
  int code;
  double score;
};

struct ItemRecord {
  int id;
  std::string label;
  InnerDetails details;
};

struct WideContainer {
  std::string title;
  std::vector<ItemRecord> items;
};

struct DeepNode {
  int depth;
  std::vector<std::unique_ptr<DeepNode>> children;
};

static std::unique_ptr<DeepNode> make_deep_tree(const int _depth) {
  auto node = std::make_unique<DeepNode>();
  node->depth = _depth;
  if (_depth > 0) {
    node->children.push_back(make_deep_tree(_depth - 1));
    if (_depth % 5 == 0) {
      node->children.push_back(std::make_unique<DeepNode>(DeepNode{0, {}}));
    }
  }
  return node;
}

TEST(bson, test_wide_10k_nested_objects_roundtrip) {
  WideContainer input;
  input.title = "wide_10k";
  input.items.reserve(10000);
  for (int i = 0; i < 10000; ++i) {
    input.items.push_back(ItemRecord{
        .id = i,
        .label = "item_" + std::to_string(i % 100),
        .details = InnerDetails{i * 2, static_cast<double>(i) * 0.5},
    });
  }

  const auto bytes = rfl::bson::write(input);
  const auto res = rfl::bson::read<WideContainer>(bytes);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res.value().title, "wide_10k");
  ASSERT_EQ(res.value().items.size(), 10000U);
  for (int i : {0, 1, 500, 4999, 9998, 9999}) {
    EXPECT_EQ(res.value().items[static_cast<size_t>(i)].id, i);
    EXPECT_EQ(res.value().items[static_cast<size_t>(i)].label,
              "item_" + std::to_string(i % 100));
    EXPECT_EQ(res.value().items[static_cast<size_t>(i)].details.code, i * 2);
    EXPECT_DOUBLE_EQ(res.value().items[static_cast<size_t>(i)].details.score,
                     static_cast<double>(i) * 0.5);
  }
}

TEST(bson, test_deeply_nested_objects_in_arrays) {
  const auto root = make_deep_tree(20);
  const auto bytes = rfl::bson::write(*root);
  const auto res = rfl::bson::read<DeepNode>(bytes);
  ASSERT_TRUE(res.has_value()) << res.error().what();

  const DeepNode* cur = &res.value();
  for (int d = 20; d >= 0; --d) {
    ASSERT_NE(cur, nullptr);
    EXPECT_EQ(cur->depth, d);
    if (d > 0) {
      ASSERT_GE(cur->children.size(), 1U);
      if (d % 5 == 0) {
        ASSERT_EQ(cur->children.size(), 2U);
        ASSERT_NE(cur->children[1], nullptr);
        EXPECT_EQ(cur->children[1]->depth, 0);
      }
      cur = cur->children[0].get();
    } else {
      EXPECT_TRUE(cur->children.empty());
    }
  }
}

}  // namespace test_large_nested_objects
