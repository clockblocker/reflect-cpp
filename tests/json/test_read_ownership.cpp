#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <rfl/json.hpp>
#include <set>
namespace ownership_test {
struct Adopt {
  using ReflectionType = int*;
  static inline int calls = 0;
  explicit Adopt(int* p) : owned(p) { ++calls; }
  std::unique_ptr<int> owned;
};
TEST(ownership, conversion_cannot_take_provisional_allocations) {
  struct Envelope {
    Adopt body;
    int tail;
  };
  Adopt::calls = 0;
  auto bad = rfl::json::read<Envelope, rfl::AllowRawPtrs>(
      R"({"body":1,"tail":false})");
  ASSERT_FALSE(bad);
  EXPECT_EQ(Adopt::calls, 0);
  EXPECT_NE(bad.error().what().find("AllowRawPtrs"), std::string::npos);
}
TEST(ownership, discarded_allocations) {
  using Strings = std::set<std::string_view>;
  auto s =
      rfl::json::read<Strings, rfl::AllowRawPtrs>(R"(["abc","abc","xyz"])");
  ASSERT_TRUE(s);
  ASSERT_EQ(s->size(), 2u);
  EXPECT_EQ(*s->begin(), "abc");
  for (auto view : *s) delete[] view.data();
  using Map = std::map<int, std::string_view>;
  auto m = rfl::json::read<Map, rfl::AllowRawPtrs>(R"({"1":"abc","+1":"xyz"})");
  ASSERT_TRUE(m);
  ASSERT_EQ(m->size(), 1u);
  EXPECT_EQ(m->at(1), "abc");
  delete[] m->at(1).data();
}
}  // namespace ownership_test
