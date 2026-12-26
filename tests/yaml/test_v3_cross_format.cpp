#include <gtest/gtest.h>

#include <cstdio>
#include <optional>
#include <rfl.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/ExtraFields.hpp>
#include <rfl/Rename.hpp>
#include <rfl/Skip.hpp>
#include <rfl/yaml.hpp>
#include <string>
#include <vector>

namespace v3_yaml_cross_test {

struct TrackedValidator {
  static inline int calls = 0;
  static rfl::Result<int> validate(int v) {
    ++calls;
    if (v < 0) return rfl::error("negative");
    return v + 10;
  }
};
using CheckedId = rfl::Validator<int, TrackedValidator>;

struct YamlCounted {
  using ReflectionType = std::optional<int>;
  static inline int calls = 0;
  int v = 0;
  YamlCounted() = default;
  explicit YamlCounted(int x) : v(x) {}
  explicit YamlCounted(std::optional<int> x) : v(x.value_or(0)) {}
  ReflectionType reflection() const {
    ++calls;
    if (v == 0) return std::nullopt;
    return v;
  }
};

struct ChildDefaults {
  static inline int inits = 0;
  rfl::DefaultVal<int> quota = (++inits, 7);
  std::optional<int> score = 17;
};

struct CrossRecord {
  rfl::Rename<"wire-id", CheckedId> id;
  std::optional<int> opt;
  ChildDefaults child;
  rfl::SkipSerialization<int> secret;
  YamlCounted present;
  YamlCounted omitted;
  int tail;
};

struct WideYaml32 {
  int f00, f01, f02, f03, f04, f05, f06, f07;
  int f08, f09, f10, f11, f12, f13, f14, f15;
  int f16, f17, f18, f19, f20, f21, f22, f23;
  int f24, f25, f26, f27, f28, f29, f30, f31;
};

TEST(yaml, v3_d3_cross_format_shared_executor_and_fail_fast) {
  // 1. Reordered YAML read hits shared RecordReader + NameIndex
  TrackedValidator::calls = 0;
  ChildDefaults::inits = 0;
  const std::string doc =
      "tail: 9\n"
      "wire-id: 5\n"
      "wire-id: -99\n"  // duplicate declared key ignored (first wins)
      "child:\n"
      "  score: null\n"
      "secret: 3\n"
      "present: 12\n"
      "omitted: null\n";
  auto ok = rfl::yaml::read<CrossRecord>(doc);
  ASSERT_TRUE(ok);
  EXPECT_EQ(TrackedValidator::calls, 1);
  EXPECT_EQ(ChildDefaults::inits, 1);
  EXPECT_EQ(ok->id().get(), 15);
  EXPECT_EQ(ok->child.quota.get(), 7);
  EXPECT_FALSE(ok->child.score.has_value());
  EXPECT_FALSE(ok->opt.has_value());
  EXPECT_EQ(ok->tail, 9);

  // 2. FailFast stops early in yaml::Reader::read_object before invoking later validators
  TrackedValidator::calls = 0;
  const std::string bad_ff =
      "tail: not_an_int\n"
      "wire-id: 5\n";
  auto ff = rfl::yaml::read<CrossRecord, rfl::FailFast>(bad_ff);
  ASSERT_FALSE(ff);
  EXPECT_EQ(TrackedValidator::calls, 0);

  // 3. Shared write execution omits empty optional, SkipSerialization, and
  //    empty YamlCounted with exactly one .reflection() call per field!
  YamlCounted::calls = 0;
  CrossRecord out{
      .id = CheckedId(5),
      .opt = std::nullopt,
      .child = {.quota = 7, .score = std::nullopt},
      .secret = 42,
      .present = YamlCounted(12),
      .omitted = YamlCounted(0),
      .tail = 9,
  };
  const auto yaml_str = rfl::yaml::write(out);
  EXPECT_EQ(YamlCounted::calls, 2);
  EXPECT_EQ(yaml_str.find("secret"), std::string::npos);
  EXPECT_EQ(yaml_str.find("omitted"), std::string::npos);
  EXPECT_NE(yaml_str.find("wire-id"), std::string::npos);
  EXPECT_NE(yaml_str.find("present"), std::string::npos);

  // 4. Named SkipSerialization is also omitted under NoOptionals on YAML
  YamlCounted::calls = 0;
  const auto yaml_no_opt = rfl::yaml::write<rfl::NoOptionals>(out);
  EXPECT_EQ(yaml_no_opt.find("secret"), std::string::npos);
  EXPECT_NE(yaml_no_opt.find("opt:"), std::string::npos);

  // 5. Reordered 32-field YAML record exercises shared NameIndex via yaml::Reader
  std::string wide_doc;
  for (int i = 31; i >= 0; --i) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "f%02d: %d\n", i, i * 3);
    wide_doc += buf;
  }
  auto wide = rfl::yaml::read<WideYaml32>(wide_doc);
  ASSERT_TRUE(wide);
  EXPECT_EQ(wide->f00, 0);
  EXPECT_EQ(wide->f15, 45);
  EXPECT_EQ(wide->f31, 93);

  // 6. Commented<std::optional<int>> preserves YAML comment on present value
  //    and omits empty value cleanly!
  struct CommentedOpt {
    rfl::Commented<std::optional<int>> present;
    rfl::Commented<std::optional<int>> empty;
  };
  CommentedOpt co{
      .present = rfl::Commented<std::optional<int>>(42, "keep me"),
      .empty = rfl::Commented<std::optional<int>>(std::nullopt, "omitted"),
  };
  const auto co_yaml = rfl::yaml::write(co);
  EXPECT_NE(co_yaml.find("keep me"), std::string::npos);
  EXPECT_NE(co_yaml.find("42"), std::string::npos);
  EXPECT_EQ(co_yaml.find("empty"), std::string::npos);
}

}  // namespace v3_yaml_cross_test
