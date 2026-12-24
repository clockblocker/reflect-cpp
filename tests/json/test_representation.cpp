#include <gtest/gtest.h>

#include <rfl/json.hpp>
namespace representation_test {
struct Nullable {
  static inline int calls = 0;
};
struct Custom {};
struct Data {
  Nullable field;
};
}  // namespace representation_test
template <>
struct rfl::Reflector<representation_test::Nullable> {
  using ReflType = std::optional<int>;
  static ReflType from(const representation_test::Nullable&) {
    ++representation_test::Nullable::calls;
    return {};
  }
  static representation_test::Nullable to(const ReflType&) { return {}; }
};
template <>
struct rfl::Reflector<representation_test::Custom> {
  using ReflType = int;
  static int from(const representation_test::Custom&) { return 9; }
};
namespace rfl::parsing {
template <class R, class W, class P>
struct Parser<R, W, representation_test::Custom, P> {
  static void write(const W& w, const representation_test::Custom&,
                    const auto& parent) {
    Parser<R, W, int, P>::write(w, 4, parent);
  }
};
}  // namespace rfl::parsing
namespace representation_test {
TEST(representation, required_nullable_round_trip) {
  Nullable::calls = 0;
  auto bytes = rfl::json::write(Data{});
  EXPECT_EQ(bytes, R"({"field":null})");
  EXPECT_EQ(Nullable::calls, 1);
  EXPECT_TRUE(rfl::json::read<Data>(bytes));
  EXPECT_FALSE(rfl::json::read<Data>("{}"));
  static_assert(rfl::wire::Record<Data>::Field<0>::required);
  static_assert(rfl::wire::Record<Data>::Field<0>::nullable);
  auto schema = rfl::json::to_schema<Data>();
  EXPECT_NE(schema.find(R"("required":["field"])"), schema.npos);
  EXPECT_NE(schema.find(R"("type":"null")"), schema.npos);
  EXPECT_EQ(Nullable::calls, 1);
}
TEST(representation, explicit_parser_precedence) {
  struct Row {
    Custom field;
  };
  EXPECT_EQ(rfl::json::write(Custom{}), "4");
  EXPECT_EQ(rfl::json::write(Row{}), R"({"field":4})");
}
}  // namespace representation_test
