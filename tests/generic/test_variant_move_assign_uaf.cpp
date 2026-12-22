#include <gtest/gtest.h>

#include <memory>
#include <rfl/Variant.hpp>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace test_variant_move_assign_uaf {

using CopyableVar = rfl::Variant<int, std::string>;
using MoveOnlyVar = rfl::Variant<int, std::unique_ptr<int>>;

static_assert(std::is_copy_constructible_v<CopyableVar>);
static_assert(std::is_copy_assignable_v<CopyableVar>);
static_assert(std::is_move_constructible_v<CopyableVar>);
static_assert(std::is_move_assignable_v<CopyableVar>);

static_assert(!std::is_copy_constructible_v<MoveOnlyVar>);
static_assert(!std::is_copy_assignable_v<MoveOnlyVar>);
static_assert(std::is_move_constructible_v<MoveOnlyVar>);
static_assert(std::is_move_assignable_v<MoveOnlyVar>);

struct HeapNode;
using RecursiveVar = rfl::Variant<std::string, std::unique_ptr<HeapNode>>;

struct HeapNode {
  std::string payload;
  RecursiveVar child;
};

TEST(generic, variant_move_assign_from_heap_subobject_type_no_uaf) {
  const std::string long_str(128, 'x');
  RecursiveVar v = std::make_unique<HeapNode>(
      HeapNode{.payload = long_str, .child = std::string("inner")});

  // Assign a subobject owned on the heap by v's current alternative.
  // Before the fix, destroy_if_necessary() freed the HeapNode before
  // move_from_type() moved from payload (heap use-after-free).
  auto& node = *rfl::get<std::unique_ptr<HeapNode>>(v);
  v = std::move(node.payload);

  ASSERT_TRUE(rfl::holds_alternative<std::string>(v));
  EXPECT_EQ(rfl::get<std::string>(v), long_str);
}

TEST(generic, variant_move_assign_from_heap_nested_variant_no_uaf) {
  const std::string deep_str(128, 'z');
  RecursiveVar v = std::make_unique<HeapNode>(
      HeapNode{.payload = "outer", .child = deep_str});

  // Assign a nested Variant owned on the heap by v's current alternative.
  // Before the fix, operator=(Variant&&) destroyed v's active HeapNode before
  // moving from _other (heap use-after-free).
  auto& node = *rfl::get<std::unique_ptr<HeapNode>>(v);
  v = std::move(node.child);

  ASSERT_TRUE(rfl::holds_alternative<std::string>(v));
  EXPECT_EQ(rfl::get<std::string>(v), deep_str);
}

TEST(generic, variant_move_assign_self_alternative_in_place_no_uaf) {
  const std::string long_str(128, 'a');
  CopyableVar v = long_str;

  // Assign from the active alternative stored inside v's own buffer.
  v = std::move(rfl::get<std::string>(v));
  ASSERT_TRUE(rfl::holds_alternative<std::string>(v));
  EXPECT_EQ(rfl::get<std::string>(v), long_str);
}

TEST(generic, variant_move_only_alternative_ops) {
  MoveOnlyVar v = std::make_unique<int>(42);
  ASSERT_TRUE(rfl::holds_alternative<std::unique_ptr<int>>(v));
  EXPECT_EQ(*rfl::get<std::unique_ptr<int>>(v), 42);

  MoveOnlyVar v2 = std::move(v);
  ASSERT_TRUE(rfl::holds_alternative<std::unique_ptr<int>>(v2));
  EXPECT_EQ(*rfl::get<std::unique_ptr<int>>(v2), 42);

  v2 = 7;
  ASSERT_TRUE(rfl::holds_alternative<int>(v2));
  EXPECT_EQ(rfl::get<int>(v2), 7);

  v2 = std::make_unique<int>(99);
  ASSERT_TRUE(rfl::holds_alternative<std::unique_ptr<int>>(v2));
  EXPECT_EQ(*rfl::get<std::unique_ptr<int>>(v2), 99);
}

}  // namespace test_variant_move_assign_uaf
