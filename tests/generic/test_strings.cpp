#include <gtest/gtest.h>

#include <cstddef>
#include <rfl/internal/strings/strings.hpp>
#include <string>
#include <vector>

namespace test_strings {

using rfl::internal::strings::join;
using rfl::internal::strings::replace_all;
using rfl::internal::strings::split;

TEST(strings, replace_all_basic_and_edge_cases) {
  EXPECT_EQ(replace_all("a-b-c", "-", "::"), "a::b::c");

  // Overlapping patterns match left-to-right without rescanning replacement text.
  EXPECT_EQ(replace_all("aaa", "aa", "b"), "ba");
  EXPECT_EQ(replace_all("aaaa", "aa", "b"), "bb");
  EXPECT_EQ(replace_all("aaaa", "aa", "aaa"), "aaaaaa");
  EXPECT_EQ(replace_all("ab", "a", "aa"), "aab");

  // Expanding and shrinking replacements, including deletion.
  EXPECT_EQ(replace_all("line1\nline2\n", "\n", "\n    "),
            "line1\n    line2\n    ");
  EXPECT_EQ(replace_all("foo---bar---", "---", "-"), "foo-bar-");
  EXPECT_EQ(replace_all("ababa", "a", ""), "bb");
  EXPECT_EQ(replace_all("aaa", "a", ""), "");

  // Boundary matches, no match, equal pattern/replacement, and empty input.
  EXPECT_EQ(replace_all("xaxbx", "x", "Y"), "YaYbY");
  EXPECT_EQ(replace_all("abc", "abc", "def"), "def");
  EXPECT_EQ(replace_all("hello", "xyz", "123"), "hello");
  EXPECT_EQ(replace_all("hello", "l", "l"), "hello");
  EXPECT_EQ(replace_all("", "a", "b"), "");

  // Empty needle must return the input unchanged instead of looping forever.
  EXPECT_EQ(replace_all("hello", "", "x"), "hello");
  EXPECT_EQ(replace_all("hello", "", ""), "hello");
  EXPECT_EQ(replace_all("", "", "x"), "");
}

TEST(strings, replace_all_large_scale) {
  constexpr std::size_t kCount = 50000;
  std::string input;
  input.reserve(kCount * 4);
  std::string expected;
  expected.reserve(kCount * 8);
  for (std::size_t i = 0; i < kCount; ++i) {
    input += "err\n";
    expected += "err\n    ";
  }

  const auto actual = replace_all(input, "\n", "\n    ");
  EXPECT_EQ(actual, expected);
}

TEST(strings, split_basic_and_edge_cases) {
  using Vec = std::vector<std::string>;

  EXPECT_EQ(split("a,b,c", ","), (Vec{"a", "b", "c"}));
  EXPECT_EQ(split("a::b::c", "::"), (Vec{"a", "b", "c"}));
  EXPECT_EQ(split("a:::b", "::"), (Vec{"a", ":b"}));
  EXPECT_EQ(split("abc", ","), (Vec{"abc"}));

  // Empty input and leading/trailing/consecutive delimiters preserve exact
  // segment boundaries.
  EXPECT_EQ(split("", ","), (Vec{""}));
  EXPECT_EQ(split(",a", ","), (Vec{"", "a"}));
  EXPECT_EQ(split("a,", ","), (Vec{"a", ""}));
  EXPECT_EQ(split("a,,b", ","), (Vec{"a", "", "b"}));
  EXPECT_EQ(split(",", ","), (Vec{"", ""}));

  // Empty delimiter must return a single-element vector instead of looping
  // forever.
  EXPECT_EQ(split("abc", ""), (Vec{"abc"}));
  EXPECT_EQ(split("", ""), (Vec{""}));
}

TEST(strings, split_large_scale) {
  constexpr std::size_t kCount = 50000;
  std::string input;
  input.reserve(kCount * 6);
  for (std::size_t i = 0; i < kCount; ++i) {
    if (i > 0) {
      input.push_back(',');
    }
    input += "tok99";
  }

  const auto parts = split(input, ",");
  ASSERT_EQ(parts.size(), kCount);
  EXPECT_EQ(parts.front(), "tok99");
  EXPECT_EQ(parts.back(), "tok99");
  EXPECT_EQ(join(",", parts), input);
}

TEST(strings, join_basic_and_edge_cases) {
  EXPECT_EQ(join(",", {}), "");
  EXPECT_EQ(join(",", {"only"}), "only");
  EXPECT_EQ(join(", ", {"a", "b", "c"}), "a, b, c");
  EXPECT_EQ(join("", {"a", "b", "c"}), "abc");
  EXPECT_EQ(join(",", {"", "", ""}), ",,");
  EXPECT_EQ(join(",", split("a,,b,", ",")), "a,,b,");
}

}  // namespace test_strings
