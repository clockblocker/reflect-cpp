#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <rfl/json.hpp>
#if defined(REFLECTCPP_TEST_YYJSON_DOCUMENT)
#include <rfl/json/document.hpp>
#endif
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
struct Checked {
  struct ReflectionType {
    int* data;
    int tail;
  };
  explicit Checked(ReflectionType) { ADD_FAILURE() << "unexpected conversion"; }
};
TEST(ownership, failed_representation_keeps_field_error) {
  constexpr auto input = R"({"data":1,"tail":false})";
  auto check = [](const auto& result) {
    ASSERT_FALSE(result);
    const auto& details = result.error().details();
    ASSERT_EQ(details.size(), 1u);
    ASSERT_EQ(details[0].path.size(), 1u);
    EXPECT_EQ(details[0].path[0], rfl::ErrorDetail::PathSegment{"tail"});
  };
  check(rfl::json::read<Checked, rfl::AllowRawPtrs>(input));
#if defined(REFLECTCPP_TEST_YYJSON_DOCUMENT)
  auto doc = rfl::json::parse_document(input);
  ASSERT_TRUE(doc);
  check(rfl::json::read_document<Checked, rfl::AllowRawPtrs>(*doc));
#endif
  auto g = rfl::json::read<rfl::Generic>(input);
  ASSERT_TRUE(g);
  check(rfl::from_generic<Checked, rfl::AllowRawPtrs>(*g));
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
