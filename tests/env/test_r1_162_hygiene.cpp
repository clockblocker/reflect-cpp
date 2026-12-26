#include <gtest/gtest.h>

#include <clocale>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/env.hpp>
#include <stdexcept>
#include <string>

#include "write_and_read.hpp"

namespace test_env_r1_162_hygiene {

class ScopedCommaLocale {
 public:
  ScopedCommaLocale() {
    const char* cur = std::setlocale(LC_NUMERIC, nullptr);
    saved_ = cur ? cur : "C";
    static constexpr const char* kCandidates[] = {
        "de_DE.UTF-8", "de_DE.utf8", "de_DE",     "fr_FR.UTF-8",
        "fr_FR.utf8",  "en_DK.utf8", "en_DK.UTF-8"};
    for (const char* loc : kCandidates) {
      if (std::setlocale(LC_NUMERIC, loc) != nullptr) {
        const auto* lc = std::localeconv();
        if (lc != nullptr && lc->decimal_point != nullptr &&
            lc->decimal_point[0] == ',') {
          active_ = true;
          return;
        }
      }
    }
    std::setlocale(LC_NUMERIC, saved_.c_str());
  }

  ~ScopedCommaLocale() { std::setlocale(LC_NUMERIC, saved_.c_str()); }

  bool active() const noexcept { return active_; }

 private:
  std::string saved_;
  bool active_ = false;
};

struct NestedCfg {
  std::string host;
  double timeout;
};

struct OptionalHeavyCfg {
  double rate;
  float ratio;
  std::optional<NestedCfg> db;
  std::optional<NestedCfg> cache;
  std::optional<std::string> opt_a;
  std::optional<std::string> opt_b;
  std::optional<int> opt_c;
};

TEST(env_r1_162, float_parsing_ignores_locale_and_is_empty_prefix_scan) {
  test_env::ScopedEnvironment env_guard;
  ScopedCommaLocale comma_locale;

  // Populate many unrelated long env vars to exercise string_view scanning in
  // env::Reader::is_empty without allocating per env entry.
  for (int i = 0; i < 64; ++i) {
    test_env::portable_setenv(
        "UNRELATED_LONG_ENV_VAR_" + std::to_string(i),
        std::string(128U, static_cast<char>('A' + (i % 26))));
  }
  test_env::portable_setenv("RATE", "+3.14");
  test_env::portable_setenv("RATIO", "-2.5");
  test_env::portable_setenv("DB_HOST", "db.local");
  test_env::portable_setenv("DB_TIMEOUT", "1.5e-2");

  const auto res = rfl::env::read<OptionalHeavyCfg>();
  ASSERT_TRUE(res) << res.error().what();
  EXPECT_DOUBLE_EQ(res->rate, 3.14);
  EXPECT_FLOAT_EQ(res->ratio, -2.5f);
  ASSERT_TRUE(res->db.has_value());
  EXPECT_EQ(res->db->host, "db.local");
  EXPECT_DOUBLE_EQ(res->db->timeout, 1.5e-2);
  EXPECT_FALSE(res->cache.has_value());
  EXPECT_FALSE(res->opt_a.has_value());
  EXPECT_FALSE(res->opt_b.has_value());
  EXPECT_FALSE(res->opt_c.has_value());

  // Verify map reading (non-record read_object path) uses string_view prefix
  // filtering cleanly.
  test_env::portable_setenv("PORTS_HTTP", "80");
  test_env::portable_setenv("PORTS_HTTPS", "443");
  struct MapCfg {
    std::map<std::string, int> ports;
  };
  const auto map_res = rfl::env::read<MapCfg>();
  ASSERT_TRUE(map_res) << map_res.error().what();
  ASSERT_EQ(map_res->ports.size(), 2U);
  EXPECT_EQ(map_res->ports.at("HTTP"), 80);
  EXPECT_EQ(map_res->ports.at("HTTPS"), 443);

  // Invalid / empty float is rejected.
  test_env::portable_setenv("RATE", "3.14bad");
  EXPECT_FALSE(rfl::env::read<OptionalHeavyCfg>());
  test_env::portable_setenv("RATE", "");
  EXPECT_FALSE(rfl::env::read<OptionalHeavyCfg>());
}

}  // namespace test_env_r1_162_hygiene
