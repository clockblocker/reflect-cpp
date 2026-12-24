#include <gtest/gtest.h>

#include <rfl/from_generic.hpp>
#include <rfl/json.hpp>
#include <rfl/to_generic.hpp>

namespace binding_test {
struct Pair {
  int x;
  int y;
};
struct Reverse {
  template <class T>
  static auto process(auto&& view) {
    return rfl::make_named_tuple(rfl::make_field<"y">(rfl::get<1>(view)),
                                 rfl::make_field<"x">(rfl::get<0>(view)));
  }
};
struct Flat {
  int id = 42;
  rfl::Flatten<Pair> pair;
};
}  // namespace binding_test
template <>
inline constexpr bool rfl::wire::skip_input<binding_test::Flat, "id"> = true;
namespace binding_test {
TEST(binding, processed_order_is_not_declaration_order) {
  Pair a{4, 9};
  auto bytes = rfl::json::write<Reverse>(a);
  EXPECT_EQ(bytes, R"({"y":9,"x":4})");
  auto b = rfl::json::read<Pair, Reverse>(bytes);
  ASSERT_TRUE(b);
  EXPECT_EQ(b->x, 4);
  EXPECT_EQ(b->y, 9);
  auto c = rfl::json::read<Pair, Reverse, rfl::NoFieldNames>("[9,4]");
  ASSERT_TRUE(c);
  EXPECT_EQ(c->x, 4);
  EXPECT_EQ(c->y, 9);
}
TEST(binding, flatten_preserves_skipped_initializer) {
  constexpr auto bytes = R"({"id":99,"x":3,"y":1})";
  auto a = rfl::json::read<Flat>(bytes);
  ASSERT_TRUE(a);
  EXPECT_EQ(a->id, 42);
  EXPECT_EQ(a->pair.get().x, 3);
  auto b = rfl::from_generic<Flat>(rfl::to_generic(Flat{99, Pair{3, 1}}));
  ASSERT_TRUE(b);
  EXPECT_EQ(b->id, 42);
  EXPECT_FALSE(rfl::json::read<Flat>(R"({"id":99,"x":3})"));
}
}  // namespace binding_test
