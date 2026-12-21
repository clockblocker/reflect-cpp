#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/json.hpp>

namespace test_empty_named_tuple {

struct EmptyStruct {};

TEST(generic, write_empty_named_tuple_and_struct_generic) {
  const rfl::NamedTuple<> empty_tup{};
  const auto gen_tup_obj = rfl::to_generic(empty_tup);
  const auto tup_obj = gen_tup_obj.to_object();
  ASSERT_TRUE(tup_obj.has_value()) << tup_obj.error().what();
  EXPECT_TRUE(tup_obj->empty());

  const auto gen_tup_arr = rfl::to_generic<rfl::NoFieldNames>(empty_tup);
  const auto tup_arr = gen_tup_arr.to_array();
  ASSERT_TRUE(tup_arr.has_value()) << tup_arr.error().what();
  EXPECT_TRUE(tup_arr->empty());

  const EmptyStruct empty_struct{};
  const auto gen_struct_obj = rfl::to_generic(empty_struct);
  const auto struct_obj = gen_struct_obj.to_object();
  ASSERT_TRUE(struct_obj.has_value()) << struct_obj.error().what();
  EXPECT_TRUE(struct_obj->empty());

  const auto gen_struct_arr = rfl::to_generic<rfl::NoFieldNames>(empty_struct);
  const auto struct_arr = gen_struct_arr.to_array();
  ASSERT_TRUE(struct_arr.has_value()) << struct_arr.error().what();
  EXPECT_TRUE(struct_arr->empty());
}

TEST(generic, write_empty_named_tuple_and_struct_json) {
  const rfl::NamedTuple<> empty_tup{};
  EXPECT_EQ(rfl::json::write(empty_tup), "{}");
  EXPECT_EQ(rfl::json::write<rfl::NoFieldNames>(empty_tup), "[]");

  const EmptyStruct empty_struct{};
  EXPECT_EQ(rfl::json::write(empty_struct), "{}");
  EXPECT_EQ(rfl::json::write<rfl::NoFieldNames>(empty_struct), "[]");
}

}  // namespace test_empty_named_tuple
