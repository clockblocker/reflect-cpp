#include <gtest/gtest.h>

#include <optional>
#include <rfl.hpp>
#include <rfl/capnproto.hpp>
#include <string>
#include <variant>
#include <vector>

namespace test_large_union {

struct Alt0 {
  int value;
};
struct Alt1 {
  int value;
};
struct Alt2 {
  std::string text;
};
struct Alt3 {
  double ratio;
};
struct Alt4 {
  bool flag;
};
struct Alt5 {
  int a;
  int b;
};
struct Alt6 {
  std::vector<int> nums;
};
struct Alt7 {
  std::optional<std::string> maybe_text;
};
struct Alt8 {
  int value;
};
struct Alt9 {
  int value;
};
struct Alt10 {
  int value;
};
struct Alt11 {
  int value;
};
struct Alt12 {
  int value;
};
struct Alt13 {
  int value;
};
struct Alt14 {
  std::string label;
  int code;
};
struct Alt15 {
  std::string tail;
  double score;
};

using BigVariant =
    std::variant<Alt0, Alt1, Alt2, Alt3, Alt4, Alt5, Alt6, Alt7, Alt8, Alt9,
                 Alt10, Alt11, Alt12, Alt13, Alt14, Alt15>;

using BigTaggedUnion =
    rfl::TaggedUnion<"kind", Alt0, Alt1, Alt2, Alt3, Alt4, Alt5, Alt6, Alt7,
                     Alt8, Alt9, Alt10, Alt11, Alt12, Alt13, Alt14, Alt15>;

struct StructWithSiblingsAndUnion {
  std::string before_str;
  int before_int;
  BigVariant payload;
  double after_double;
  std::string after_str;
};

struct VectorOfUnions {
  std::string tag;
  std::vector<BigVariant> items;
  int count;
};

struct TaggedUnionHolder {
  int prefix;
  BigTaggedUnion item;
  int suffix;
};

static std::vector<BigVariant> make_all_alternatives() {
  return {
      Alt0{10},
      Alt1{11},
      Alt2{"alt2"},
      Alt3{3.5},
      Alt4{true},
      Alt5{50, 51},
      Alt6{{1, 2, 3}},
      Alt7{std::string("present")},
      Alt8{18},
      Alt9{19},
      Alt10{20},
      Alt11{21},
      Alt12{22},
      Alt13{23},
      Alt14{"fourteen", 14},
      Alt15{"fifteen", 15.25},
  };
}

TEST(capnproto, test_large_union_with_siblings) {
  const auto alternatives = make_all_alternatives();
  for (size_t i = 0; i < alternatives.size(); ++i) {
    const StructWithSiblingsAndUnion input{
        .before_str = "before_" + std::to_string(i),
        .before_int = static_cast<int>(i) * 10,
        .payload = alternatives[i],
        .after_double = static_cast<double>(i) + 0.5,
        .after_str = "after_" + std::to_string(i),
    };
    const auto bytes = rfl::capnproto::write(input);
    const auto res = rfl::capnproto::read<StructWithSiblingsAndUnion>(bytes);
    ASSERT_TRUE(res.has_value()) << "Index " << i << ": " << res.error().what();
    EXPECT_EQ(res.value().before_str, input.before_str);
    EXPECT_EQ(res.value().before_int, input.before_int);
    EXPECT_EQ(res.value().payload.index(), i);
    EXPECT_DOUBLE_EQ(res.value().after_double, input.after_double);
    EXPECT_EQ(res.value().after_str, input.after_str);
    EXPECT_EQ(rfl::capnproto::write(res.value()), bytes);
  }

  // Also test nested union (optional = nullopt) inside variant alternative 7.
  const StructWithSiblingsAndUnion with_nullopt{
      .before_str = "b",
      .before_int = 7,
      .payload = Alt7{std::nullopt},
      .after_double = 7.5,
      .after_str = "a",
  };
  const auto bytes = rfl::capnproto::write(with_nullopt);
  const auto res = rfl::capnproto::read<StructWithSiblingsAndUnion>(bytes);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  ASSERT_EQ(res.value().payload.index(), 7U);
  EXPECT_FALSE(std::get<Alt7>(res.value().payload).maybe_text.has_value());
}

TEST(capnproto, test_large_union_in_vector) {
  const VectorOfUnions input{
      .tag = "all16",
      .items = make_all_alternatives(),
      .count = 16,
  };
  const auto bytes = rfl::capnproto::write(input);
  const auto res = rfl::capnproto::read<VectorOfUnions>(bytes);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res.value().tag, input.tag);
  EXPECT_EQ(res.value().count, input.count);
  ASSERT_EQ(res.value().items.size(), 16U);
  for (size_t i = 0; i < 16; ++i) {
    EXPECT_EQ(res.value().items[i].index(), i);
  }
  EXPECT_EQ(std::get<Alt0>(res.value().items[0]).value, 10);
  EXPECT_EQ(std::get<Alt15>(res.value().items[15]).tail, "fifteen");
  EXPECT_DOUBLE_EQ(std::get<Alt15>(res.value().items[15]).score, 15.25);
}

TEST(capnproto, test_large_tagged_union) {
  const TaggedUnionHolder input{
      .prefix = 123,
      .item = Alt15{"last", 99.5},
      .suffix = 456,
  };
  const auto bytes = rfl::capnproto::write(input);
  const auto res = rfl::capnproto::read<TaggedUnionHolder>(bytes);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res.value().prefix, 123);
  EXPECT_EQ(res.value().suffix, 456);
  EXPECT_EQ(rfl::capnproto::write(res.value()), bytes);
}

}  // namespace test_large_union
