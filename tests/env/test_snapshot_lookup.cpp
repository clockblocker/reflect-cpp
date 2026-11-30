#include <gtest/gtest.h>

#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/env.hpp>
#include <string>
#include <vector>

#include "write_and_read.hpp"

namespace test_snapshot_lookup {

struct InnerFoo {
  std::string val;
  std::optional<std::string> baz;
};

struct PrefixCollisionConfig {
  std::optional<InnerFoo> foo;
  std::optional<std::string> foobar;
  std::optional<std::string> foo_bar;
  std::optional<std::string> foo_bar_baz;
  std::optional<std::string> conn;
  std::map<std::string, std::string> cfg;
};

struct FlatCollisionConfig {
  std::string foo;
  std::string foobar;
  std::string foo_bar;
  std::string foo_bar_baz;
};

TEST(env, snapshot_prefix_collisions) {
  const auto scoped_environment = test_env::ScopedEnvironment();

  // Case 1: FOOBAR sits lexicographically between "FOO" and "FOO_".
  // Having only FOOBAR must NOT cause optional nested struct `foo` to appear.
  test_env::portable_setenv("FOOBAR", "only_foobar");
  test_env::portable_setenv("CFG", "direct_cfg_not_in_map");
  test_env::portable_setenv("CFGX", "unrelated_prefix_not_in_map");
  test_env::portable_setenv("CFG_", "empty_subkey");
  test_env::portable_setenv("CFG_alpha", "1");
  test_env::portable_setenv("CFG_beta", "2");
  test_env::portable_setenv("CONN", "host=db;port=5432");

  const auto res1 = rfl::env::read<PrefixCollisionConfig>();
  ASSERT_TRUE(res1.has_value()) << res1.error().what();
  EXPECT_FALSE(res1->foo.has_value());
  ASSERT_TRUE(res1->foobar.has_value());
  EXPECT_EQ(*res1->foobar, "only_foobar");
  EXPECT_FALSE(res1->foo_bar.has_value());
  EXPECT_FALSE(res1->foo_bar_baz.has_value());
  ASSERT_TRUE(res1->conn.has_value());
  EXPECT_EQ(*res1->conn, "host=db;port=5432");
  EXPECT_EQ(res1->cfg.size(), 3u);
  EXPECT_EQ(res1->cfg.at(""), "empty_subkey");
  EXPECT_EQ(res1->cfg.at("alpha"), "1");
  EXPECT_EQ(res1->cfg.at("beta"), "2");

  // Case 2: Both FOOBAR and FOO_VAL / FOO_BAR / FOO_BAR_BAZ coexist.
  // lower_bound("FOO") lands on "FOOBAR" (< "FOO_"), so prefix detection must
  // still find "FOO_VAL".
  test_env::portable_setenv("FOO_VAL", "nested_val");
  test_env::portable_setenv("FOO_BAZ", "nested_baz");
  test_env::portable_setenv("FOO_BAR", "flat_bar");
  test_env::portable_setenv("FOO_BAR_BAZ", "flat_bar_baz");

  const auto res2 = rfl::env::read<PrefixCollisionConfig>();
  ASSERT_TRUE(res2.has_value()) << res2.error().what();
  ASSERT_TRUE(res2->foo.has_value());
  EXPECT_EQ(res2->foo->val, "nested_val");
  ASSERT_TRUE(res2->foo->baz.has_value());
  EXPECT_EQ(*res2->foo->baz, "nested_baz");
  ASSERT_TRUE(res2->foobar.has_value());
  EXPECT_EQ(*res2->foobar, "only_foobar");
  ASSERT_TRUE(res2->foo_bar.has_value());
  EXPECT_EQ(*res2->foo_bar, "flat_bar");
  ASSERT_TRUE(res2->foo_bar_baz.has_value());
  EXPECT_EQ(*res2->foo_bar_baz, "flat_bar_baz");

  // Case 3: Direct scalar FOO coexisting with FOOBAR, FOO_BAR, FOO_BAR_BAZ.
  test_env::portable_setenv("FOO", "direct_foo");
  const auto res3 = rfl::env::read<FlatCollisionConfig>();
  ASSERT_TRUE(res3.has_value()) << res3.error().what();
  EXPECT_EQ(res3->foo, "direct_foo");
  EXPECT_EQ(res3->foobar, "only_foobar");
  EXPECT_EQ(res3->foo_bar, "flat_bar");
  EXPECT_EQ(res3->foo_bar_baz, "flat_bar_baz");
}

struct EmptyAndOptionalConfig {
  std::optional<std::string> empty_str;
  std::optional<bool> empty_flag;
  std::optional<int> missing_int;
  std::optional<InnerFoo> missing_nested;
  std::optional<std::vector<int>> missing_vec;
};

TEST(env, snapshot_empty_and_optional_values) {
  const auto scoped_environment = test_env::ScopedEnvironment();

  test_env::portable_setenv("EMPTY_STR", "");
  test_env::portable_setenv("EMPTY_FLAG", "");

  const auto res = rfl::env::read<EmptyAndOptionalConfig>();
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_FALSE(res->missing_int.has_value());
  EXPECT_FALSE(res->missing_nested.has_value());
  EXPECT_FALSE(res->missing_vec.has_value());

#ifdef _WIN32
  // Windows CRT removes environment variables assigned an empty string.
  EXPECT_FALSE(res->empty_str.has_value());
  EXPECT_FALSE(res->empty_flag.has_value());
#else
  ASSERT_TRUE(res->empty_str.has_value());
  EXPECT_EQ(*res->empty_str, "");
  ASSERT_TRUE(res->empty_flag.has_value());
  EXPECT_TRUE(*res->empty_flag);
#endif
}

struct MutableEnvConfig {
  std::string host;
  int port;
  std::optional<std::string> opt;
  std::vector<std::string> tags;
};

TEST(env, snapshot_fresh_per_read) {
  const auto scoped_environment = test_env::ScopedEnvironment();

  test_env::portable_setenv("HOST", "alpha");
  test_env::portable_setenv("PORT", "8080");
  test_env::portable_setenv("OPT", "initial");
  test_env::portable_setenv("TAGS_0", "a");
  test_env::portable_setenv("TAGS_1", "b");

  const auto first = rfl::env::read<MutableEnvConfig>();
  ASSERT_TRUE(first.has_value()) << first.error().what();
  EXPECT_EQ(first->host, "alpha");
  EXPECT_EQ(first->port, 8080);
  ASSERT_TRUE(first->opt.has_value());
  EXPECT_EQ(*first->opt, "initial");
  EXPECT_EQ(first->tags, (std::vector<std::string>{"a", "b"}));

  // Mutate environment between consecutive reads: snapshot must NOT be stale.
  test_env::portable_setenv("HOST", "beta");
  test_env::portable_setenv("PORT", "9090");
  test_env::portable_unsetenv("OPT");
  test_env::portable_setenv("TAGS_2", "c");

  const auto second = rfl::env::read<MutableEnvConfig>();
  ASSERT_TRUE(second.has_value()) << second.error().what();
  EXPECT_EQ(second->host, "beta");
  EXPECT_EQ(second->port, 9090);
  EXPECT_FALSE(second->opt.has_value());
  EXPECT_EQ(second->tags, (std::vector<std::string>{"a", "b", "c"}));

  // Verify each Reader instance captures its own point-in-time snapshot.
  const rfl::env::Reader reader_before;
  test_env::portable_setenv("HOST", "gamma");
  const rfl::env::Reader reader_after;

  const auto val_before = reader_before.to_basic_type<std::string>(
      rfl::env::InputEnvVarType{"HOST"});
  const auto val_after = reader_after.to_basic_type<std::string>(
      rfl::env::InputEnvVarType{"HOST"});
  ASSERT_TRUE(val_before.has_value()) << val_before.error().what();
  ASSERT_TRUE(val_after.has_value()) << val_after.error().what();
  EXPECT_EQ(*val_before, "beta");
  EXPECT_EQ(*val_after, "gamma");
}

struct ScaleItem {
  std::string name;
  int id;
  double weight;
  bool enabled;
  std::optional<std::string> note;
};

struct ScaleConfig {
  std::string service;
  std::vector<ScaleItem> items;
  std::map<std::string, std::string> labels;
};

TEST(env, snapshot_scale_many_env_vars) {
  const auto scoped_environment = test_env::ScopedEnvironment();

  constexpr int kNumItems = 60;
  constexpr int kNumLabels = 60;
  constexpr int kNumNoise = 120;

  // Populate 120 unrelated vars + 240 item vars + 60 label vars (> 400 vars).
  for (int i = 0; i < kNumNoise; ++i) {
    test_env::portable_setenv("NOISE_VAR_" + std::to_string(i),
                              "noise_" + std::to_string(i));
  }
  test_env::portable_setenv("SERVICE", "scale-test");

  for (int i = 0; i < kNumItems; ++i) {
    const auto prefix = "ITEMS_" + std::to_string(i) + "_";
    test_env::portable_setenv(prefix + "NAME", "item_" + std::to_string(i));
    test_env::portable_setenv(prefix + "ID", std::to_string(i * 10));
    test_env::portable_setenv(prefix + "WEIGHT", std::to_string(i) + ".5");
    test_env::portable_setenv(prefix + "ENABLED",
                              (i % 2 == 0) ? "true" : "false");
    if (i % 3 == 0) {
      test_env::portable_setenv(prefix + "NOTE", "note_" + std::to_string(i));
    }
  }

  for (int i = 0; i < kNumLabels; ++i) {
    test_env::portable_setenv("LABELS_key_" + std::to_string(i),
                              "val_" + std::to_string(i));
  }

  const auto res = rfl::env::read<ScaleConfig>();
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res->service, "scale-test");
  ASSERT_EQ(res->items.size(), static_cast<std::size_t>(kNumItems));
  for (int i = 0; i < kNumItems; ++i) {
    const auto& item = res->items[static_cast<std::size_t>(i)];
    EXPECT_EQ(item.name, "item_" + std::to_string(i));
    EXPECT_EQ(item.id, i * 10);
    EXPECT_DOUBLE_EQ(item.weight, static_cast<double>(i) + 0.5);
    EXPECT_EQ(item.enabled, (i % 2 == 0));
    if (i % 3 == 0) {
      ASSERT_TRUE(item.note.has_value());
      EXPECT_EQ(*item.note, "note_" + std::to_string(i));
    } else {
      EXPECT_FALSE(item.note.has_value());
    }
  }

  ASSERT_EQ(res->labels.size(), static_cast<std::size_t>(kNumLabels));
  for (int i = 0; i < kNumLabels; ++i) {
    const auto key = "key_" + std::to_string(i);
    const auto it = res->labels.find(key);
    ASSERT_NE(it, res->labels.end()) << "Missing label key: " << key;
    EXPECT_EQ(it->second, "val_" + std::to_string(i));
  }
}

}  // namespace test_snapshot_lookup
