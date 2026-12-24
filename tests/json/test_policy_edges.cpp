#include <gtest/gtest.h>

#include <map>
#include <rfl/from_generic.hpp>
#include <rfl/generic/Writer.hpp>
#include <rfl/json.hpp>
#include <rfl/json/document.hpp>
#include <rfl/parsing/TypedMapReader.hpp>
namespace policy_edges {
struct Once {
  using ReflectionType = int;
  static inline int calls = 0;
  explicit Once(int) { ++calls; }
};
TEST(edges, normalized_duplicate_skips_value) {
  using Map = std::map<int, Once>;
  Once::calls = 0;
  auto m = rfl::json::read<Map>(R"({"1":1,"+1":2})");
  ASSERT_TRUE(m);
  EXPECT_EQ(Once::calls, 1);
  using R = rfl::generic::Reader;
  R reader;
  Map typed;
  rfl::parsing::TypedMapReader<R, rfl::generic::Writer, Map, rfl::Processors<>>
      read{&reader, &typed};
  const rfl::Generic key(1), value(1), bad(false);
  Once::calls = 0;
  ASSERT_FALSE(read.read({&key}, {&value}));
  EXPECT_FALSE(read.read({&key}, {&value}));
  EXPECT_FALSE(read.read({&key}, {&bad}));
  EXPECT_EQ(Once::calls, 1);
}
TEST(edges, exact_integer_to_double) {
  constexpr auto bytes = "9007199254740993";
  EXPECT_FALSE(rfl::json::read<double>(bytes));
  auto doc = rfl::json::parse_document(bytes);
  ASSERT_TRUE(doc);
  EXPECT_FALSE(rfl::json::read_document<double>(*doc));
  EXPECT_FALSE(
      rfl::from_generic<double>(rfl::Generic(std::int64_t{9007199254740993})));
  EXPECT_EQ(rfl::json::read<double>("9007199254740994").value(),
            9007199254740994.);
  EXPECT_EQ(rfl::json::read<double>("9007199254740993.0").value(),
            9007199254740992.);
}
TEST(edges, excess_positional_value_preserves_previous_errors) {
  struct Pair {
    int a;
    int b;
  };
  auto bad = rfl::json::read<Pair, rfl::NoFieldNames>("[false,false,3,4]");
  ASSERT_FALSE(bad);
  const auto& d = bad.error().details();
  ASSERT_EQ(d.size(), 3u);
  for (size_t i = 0; i < d.size(); ++i)
    EXPECT_EQ(d[i].path.at(0), rfl::ErrorDetail::PathSegment{i});
  auto first = rfl::json::read<Pair, rfl::NoFieldNames, rfl::FailFast>(
      "[false,false,3]");
  ASSERT_FALSE(first);
  ASSERT_EQ(first.error().details().size(), 1u);
  EXPECT_EQ(first.error().details()[0].path.at(0),
            rfl::ErrorDetail::PathSegment{size_t{0}});
}
}  // namespace policy_edges
