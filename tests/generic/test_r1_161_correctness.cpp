#include <gtest/gtest.h>

#include <cerrno>
#include <clocale>
#include <cmath>
#include <map>
#include <rfl.hpp>
#include <rfl/generic/read.hpp>
#include <rfl/internal/parse_float_c_locale.hpp>
#include <rfl/json.hpp>
#include <string>
#include <string_view>

namespace test_r1_161_correctness {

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

template <class Fn>
void check_float_parser_contract(Fn&& _parse) {
  double d = 0.0;
  ASSERT_TRUE(_parse(std::string_view("3.14"), d));
  EXPECT_DOUBLE_EQ(d, 3.14);

  ASSERT_TRUE(_parse(std::string_view("-2.5"), d));
  EXPECT_DOUBLE_EQ(d, -2.5);

  ASSERT_TRUE(_parse(std::string_view("1.5e-3"), d));
  EXPECT_DOUBLE_EQ(d, 1.5e-3);

  ASSERT_TRUE(_parse(std::string_view("-0.0"), d));
  EXPECT_EQ(d, 0.0);
  EXPECT_TRUE(std::signbit(d));

  // Valid subnormal must succeed (even though POSIX strtod_l sets ERANGE).
  ASSERT_TRUE(_parse(std::string_view("5e-324"), d));
  EXPECT_GT(d, 0.0);

  // Explicit inf / -inf / nan are accepted.
  ASSERT_TRUE(_parse(std::string_view("inf"), d));
  EXPECT_TRUE(std::isinf(d) && d > 0.0);

  ASSERT_TRUE(_parse(std::string_view("-inf"), d));
  EXPECT_TRUE(std::isinf(d) && d < 0.0);

  ASSERT_TRUE(_parse(std::string_view("nan"), d));
  EXPECT_TRUE(std::isnan(d));

  // Invalid inputs, whitespace, hex floats, comma decimals, overflow/underflow.
  EXPECT_FALSE(_parse(std::string_view(""), d));
  EXPECT_FALSE(_parse(std::string_view("   "), d));
  EXPECT_FALSE(_parse(std::string_view(" 3.14"), d));
  EXPECT_FALSE(_parse(std::string_view("3.14 "), d));
  EXPECT_FALSE(_parse(std::string_view("3.14abc"), d));
  EXPECT_FALSE(_parse(std::string_view("3,14"), d));
  EXPECT_FALSE(_parse(std::string_view("0x1.8p1"), d));
  EXPECT_FALSE(_parse(std::string_view("1e500"), d));
  EXPECT_FALSE(_parse(std::string_view("1e-500"), d));
  EXPECT_FALSE(_parse(std::string_view("3.14\0x", 6), d));
}

TEST(generic_r1_161, parse_float_c_locale_and_strto_contract) {
  auto run_checks = []() {
    errno = EINVAL;
    check_float_parser_contract([](std::string_view sv, double& out) {
      return rfl::internal::parse_float_c_locale<double>(sv, out);
    });
    EXPECT_EQ(errno, EINVAL);

    check_float_parser_contract([](std::string_view sv, double& out) {
      return rfl::internal::parse_float_strto_c_locale<double>(sv, out);
    });
    EXPECT_EQ(errno, EINVAL);

    // Leading '+' is accepted by parse_float_c_locale (and double-sign rejected).
    double pos = 0.0;
    ASSERT_TRUE(rfl::internal::parse_float_c_locale<double>("+3.25", pos));
    EXPECT_DOUBLE_EQ(pos, 3.25);
    EXPECT_FALSE(rfl::internal::parse_float_c_locale<double>("++3.25", pos));
    EXPECT_FALSE(rfl::internal::parse_float_c_locale<double>("+-3.25", pos));
    EXPECT_FALSE(rfl::internal::parse_float_c_locale<double>("+", pos));

    float f = 0.0f;
    ASSERT_TRUE(rfl::internal::parse_float_c_locale<float>("1.25", f));
    EXPECT_FLOAT_EQ(f, 1.25f);
    ASSERT_TRUE(rfl::internal::parse_float_strto_c_locale<float>("1.25", f));
    EXPECT_FLOAT_EQ(f, 1.25f);

    long double ld = 0.0L;
    ASSERT_TRUE(rfl::internal::parse_float_c_locale<long double>("2.75", ld));
    EXPECT_DOUBLE_EQ(static_cast<double>(ld), 2.75);
    ASSERT_TRUE(
        rfl::internal::parse_float_strto_c_locale<long double>("2.75", ld));
    EXPECT_DOUBLE_EQ(static_cast<double>(ld), 2.75);
  };

  // Run unconditionally under default C locale.
  run_checks();

  // Also run under a comma-decimal LC_NUMERIC locale when available.
  ScopedCommaLocale comma_locale;
  if (comma_locale.active()) {
    run_checks();
  }
}

TEST(generic_r1_161, map_reader_float_keys_ignore_locale) {
  ScopedCommaLocale comma_locale;

  rfl::Generic::Object obj;
  obj["3.14"] = rfl::Generic(1);
  obj["-2.5"] = rfl::Generic(2);
  obj["+1.25"] = rfl::Generic(3);
  const rfl::Generic g(std::move(obj));

  const auto res =
      rfl::generic::read<std::map<double, int>, rfl::StringifyMapKeys>(g);
  ASSERT_TRUE(res) << res.error().what();
  ASSERT_EQ(res->size(), 3U);
  EXPECT_EQ(res->at(3.14), 1);
  EXPECT_EQ(res->at(-2.5), 2);
  EXPECT_EQ(res->at(1.25), 3);

  const auto json_res =
      rfl::json::read<std::map<float, int>, rfl::StringifyMapKeys>(
          R"({"3.5":10,"-0.25":20})");
  ASSERT_TRUE(json_res) << json_res.error().what();
  ASSERT_EQ(json_res->size(), 2U);
  EXPECT_EQ(json_res->at(3.5f), 10);
  EXPECT_EQ(json_res->at(-0.25f), 20);

  const auto bad_comma =
      rfl::json::read<std::map<double, int>, rfl::StringifyMapKeys>(
          R"({"3,14":1})");
  EXPECT_FALSE(bad_comma);

  if (!comma_locale.active()) {
    GTEST_SKIP() << "No comma-decimal locale installed; verified under C locale";
  }
}

}  // namespace test_r1_161_correctness
