#include <gtest/gtest.h>

#include <map>
#include <rfl.hpp>
#include <rfl/yaml.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace test_yaml_non_scalar_keys {

using namespace std::string_view_literals;
using Path = std::vector<rfl::ErrorDetail::PathSegment>;

struct Config {
  std::string name;
};

struct Outer {
  Config nested;
};

TEST(yaml, test_sequence_key_rejected) {
  const auto res = rfl::yaml::read<Config>(
      "name: ok\n"
      "[1, 2]: foo\n"sv);
  ASSERT_FALSE(res.has_value());
  EXPECT_NE(res.error().what().find("scalar"), std::string::npos);

  const auto complex_seq = rfl::yaml::read<std::map<std::string, std::string>>(
      "? - a\n"
      "  - b\n"
      ": foo\n"sv);
  ASSERT_FALSE(complex_seq.has_value());
  EXPECT_NE(complex_seq.error().what().find("scalar"), std::string::npos);

  const auto strict_res = rfl::yaml::read<Config, rfl::NoExtraFields>(
      "name: ok\n"
      "[1, 2]: foo\n"sv);
  ASSERT_FALSE(strict_res.has_value());
  EXPECT_NE(strict_res.error().what().find("scalar"), std::string::npos);
}

TEST(yaml, test_map_key_rejected) {
  const auto res = rfl::yaml::read<Config>(
      "name: ok\n"
      "{a: 1}: bar\n"sv);
  ASSERT_FALSE(res.has_value());
  EXPECT_NE(res.error().what().find("scalar"), std::string::npos);

  const auto complex_map = rfl::yaml::read<rfl::Generic>(
      "? {a: 1}\n"
      ": bar\n"sv);
  ASSERT_FALSE(complex_map.has_value());
  EXPECT_NE(complex_map.error().what().find("scalar"), std::string::npos);
}

TEST(yaml, test_nested_non_scalar_key_reports_path) {
  const auto res = rfl::yaml::read<Outer>(
      "nested:\n"
      "  name: ok\n"
      "  [1, 2]: bad\n"sv);
  ASSERT_FALSE(res.has_value());
  const auto details = res.error().details();
  ASSERT_EQ(details.size(), 1U) << res.error().what();
  EXPECT_EQ(details[0].path, (Path{"nested"}));
  EXPECT_EQ(details[0].message, "YAML mapping key must be a scalar.");
}

TEST(yaml, test_collection_alias_key_rejected) {
  // Note: YAML requires whitespace before `:` after an alias (`*s :`) so `:`
  // is not scanned as part of the anchor name.
  const auto seq_alias = rfl::yaml::read<rfl::Generic>(
      "seq: &s [1, 2]\n"
      "*s : bad\n"sv);
  ASSERT_FALSE(seq_alias.has_value());
  EXPECT_NE(seq_alias.error().what().find("scalar"), std::string::npos);

  const auto map_alias = rfl::yaml::read<rfl::Generic>(
      "map: &m {a: 1}\n"
      "*m : bad\n"sv);
  ASSERT_FALSE(map_alias.has_value());
  EXPECT_NE(map_alias.error().what().find("scalar"), std::string::npos);

  // Scalar aliases resolve through to scalar keys and remain accepted.
  const auto scalar_alias = rfl::yaml::read<Config>(
      "k: &k name\n"
      "*k : ok\n"sv);
  ASSERT_TRUE(scalar_alias.has_value()) << scalar_alias.error().what();
  EXPECT_EQ(scalar_alias->name, "ok");
}

TEST(yaml, test_scalar_null_and_merge_keys_accepted) {
  const auto null_key =
      rfl::yaml::read<std::map<std::string, std::string>>("null: foo\n"sv);
  ASSERT_TRUE(null_key.has_value()) << null_key.error().what();
  ASSERT_EQ(null_key->count("null"), 1U);
  EXPECT_EQ(null_key->at("null"), "foo");

  const auto tilde_key =
      rfl::yaml::read<std::map<std::string, std::string>>("~: bar\n"sv);
  ASSERT_TRUE(tilde_key.has_value()) << tilde_key.error().what();
  ASSERT_EQ(tilde_key->count("null"), 1U);
  EXPECT_EQ(tilde_key->at("null"), "bar");

  const auto empty_key =
      rfl::yaml::read<std::map<std::string, std::string>>(": val\n"sv);
  ASSERT_TRUE(empty_key.has_value()) << empty_key.error().what();
  ASSERT_EQ(empty_key->count("null"), 1U);
  EXPECT_EQ(empty_key->at("null"), "val");

  // Merge key (`<<`) is a scalar key and must not fail as a non-scalar key.
  const auto merge_key = rfl::yaml::read<Config>(
      "defaults: &def\n"
      "  extra: 1\n"
      "<<: *def\n"
      "name: ok\n"sv);
  ASSERT_TRUE(merge_key.has_value()) << merge_key.error().what();
  EXPECT_EQ(merge_key->name, "ok");
}

}  // namespace test_yaml_non_scalar_keys
