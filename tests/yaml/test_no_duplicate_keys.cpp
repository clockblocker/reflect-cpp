#include <gtest/gtest.h>

#include <map>
#include <rfl.hpp>
#include <rfl/yaml.hpp>
#include <string>

namespace test_yaml_no_duplicate_keys {

struct Config {
  std::string host;
  int port;
};

struct ConvOnce {
  using ReflectionType = int;
  static inline int calls = 0;
  int v = 0;
  explicit ConvOnce(int x) : v(x) { ++calls; }
  int reflection() const { return v; }
};

struct StrictRec {
  ConvOnce a{0};
  int b = 0;
};

struct ExtraRec {
  int a = 0;
  rfl::ExtraFields<int> extra;
};

TEST(yaml, test_no_duplicate_keys_valid_and_duplicate) {
  const std::string ok_yaml = "host: localhost\nport: 8080\n";
  const auto ok = rfl::yaml::read<Config, rfl::NoDuplicateKeys>(ok_yaml);
  ASSERT_TRUE(ok.has_value()) << ok.error().what();
  EXPECT_EQ(ok->host, "localhost");
  EXPECT_EQ(ok->port, 8080);

  // Verify yaml-cpp behavior on duplicate YAML mapping keys:
  const std::string dup_yaml = "host: first\nhost: second\nport: 8080\n";
  const auto dup = rfl::yaml::read<Config, rfl::NoDuplicateKeys>(dup_yaml);
  ASSERT_FALSE(dup.has_value())
      << "Expected duplicate YAML key to fail; got host=" << dup->host;
  EXPECT_NE(dup.error().what().find("Duplicate"), std::string::npos)
      << dup.error().what();
}

TEST(yaml, test_no_duplicate_keys_delegation_map_extra_and_fail_fast) {
  // RecordReader handles declared, unknown, and ExtraFields duplicates via a
  // single owner while calling converters once and honoring FailFast.
  ConvOnce::calls = 0;
  const auto dup_decl = rfl::yaml::read<StrictRec, rfl::NoDuplicateKeys>(
      std::string("a: 1\na: 2\nb: 3\n"));
  ASSERT_FALSE(dup_decl.has_value());
  EXPECT_NE(dup_decl.error().what().find("Duplicate key 'a'"),
            std::string::npos);
  EXPECT_EQ(ConvOnce::calls, 1);

  const auto dup_unk = rfl::yaml::read<StrictRec, rfl::NoDuplicateKeys>(
      std::string("a: 1\nb: 2\nunk: 1\nunk: 2\n"));
  ASSERT_FALSE(dup_unk.has_value());
  EXPECT_NE(dup_unk.error().what().find("Duplicate key 'unk'"),
            std::string::npos);

  const auto dup_extra = rfl::yaml::read<ExtraRec, rfl::NoDuplicateKeys>(
      std::string("a: 1\nex: 1\nex: 2\n"));
  ASSERT_FALSE(dup_extra.has_value());
  EXPECT_NE(dup_extra.error().what().find("Duplicate key 'ex'"),
            std::string::npos);

  const auto fail_fast =
      rfl::yaml::read<StrictRec, rfl::NoDuplicateKeys, rfl::FailFast>(
          std::string("a: bad\na: 1\nb: 2\n"));
  ASSERT_FALSE(fail_fast.has_value());
  EXPECT_EQ(fail_fast.error().details().size(), 1U);

  // MapReader does not declare handles_duplicate_keys: yaml::Reader retains its
  // own duplicate-key enforcement for maps.
  const auto dup_map =
      rfl::yaml::read<std::map<std::string, int>, rfl::NoDuplicateKeys>(
          std::string("k: 1\nk: 2\n"));
  ASSERT_FALSE(dup_map.has_value());
  EXPECT_NE(dup_map.error().what().find("Duplicate key 'k'"),
            std::string::npos);

  // Non-scalar YAML mapping keys continue to fail cleanly under NoDuplicateKeys.
  const auto non_scalar = rfl::yaml::read<StrictRec, rfl::NoDuplicateKeys>(
      std::string("[1, 2]: 3\n"));
  ASSERT_FALSE(non_scalar.has_value());
  EXPECT_NE(non_scalar.error().what().find("scalar"), std::string::npos);
}

}  // namespace test_yaml_no_duplicate_keys
