#include <gtest/gtest.h>

#include <bit>
#include <cerrno>
#include <cfloat>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <rfl.hpp>
#include <rfl/Validator.hpp>
#include <rfl/json.hpp>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace test_numeric_ieee754_edges {

template <class FloatT>
bool reference_parse_fp(const std::string_view sv, FloatT& out) noexcept {
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L && \
    !defined(__APPLE__)
  FloatT v = FloatT{0};
  const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), v);
  if (ec == std::errc{} && ptr == sv.data() + sv.size() && std::isfinite(v)) {
    out = v;
    return true;
  }
  return false;
#else
  const std::string tmp(sv);
  errno = 0;
  char* endp = nullptr;
  FloatT v = FloatT{0};
  if constexpr (std::is_same_v<FloatT, float>) {
    v = std::strtof(tmp.c_str(), &endp);
  } else {
    v = std::strtod(tmp.c_str(), &endp);
  }
  const int err = errno;
  if (endp == tmp.c_str() + tmp.size() && std::isfinite(v) &&
      (err == 0 || (err == ERANGE && v != FloatT{0}))) {
    out = v;
    return true;
  }
  return false;
#endif
}

struct DoublePairObj {
  double lon;
  double lat;
};

struct FloatPairObj {
  float x;
  float y;
};

struct Int64Obj {
  std::int64_t a;
  std::int64_t b;
};

struct UInt64Obj {
  std::uint64_t a;
  std::uint64_t b;
};

struct HookCounter {
  static inline int calls = 0;
  static rfl::Result<int> validate(const int v) {
    ++calls;
    return v;
  }
};

struct HookedWithFloat {
  rfl::Validator<int, HookCounter> id;
  double val;
};

TEST(numeric_ieee754_edges, double_bit_exact_all_paths) {
  const std::vector<std::string> cases = {
      // Exact canada.json long & short decimal shapes
      "-141.00000000000006",
      "-65.613616999999977",
      "43.420273000000009",
      "-65.619720000000029",
      "43.418052999999986",
      "46.4116590000001",
      "-65.55999799999995",
      "-65.625",
      "-62.5",
      "49.75",
      "-123.3125",
      "-65.598343",
      "-123.551941",
      // Signed zeros & zero exponents
      "0.0",
      "-0.0",
      "0.00000000000000000",
      "-0.00000000000000000",
      "0e0",
      "-0e0",
      "0.0e-500",
      "-0.0e-500",
      "0e+500",
      "-0e+500",
      "0." + std::string(250U, '0'),
      "-0." + std::string(250U, '0'),
      // Clinger / 2^53 boundaries & exact halfway ties
      "9007199254740991.0",
      "9007199254740992.0",
      "9007199254740993.0",
      "9007199254740994.0",
      "9007199254740995.0",
      "9007199254740993e0",
      "4503599627370496.5",
      "4503599627370497.5",
      "-4503599627370496.5",
      "-4503599627370497.5",
      "9007199254740992.5",
      "9007199254740993.5",
      "2251799813685248.25",
      "2251799813685248.75",
      // Eisel-Lemire exponent boundaries & DBL_MAX / DBL_MIN / subnormals
      "1.2345678901234567e-22",
      "1.2345678901234567e+22",
      "1.2345678901234567e-23",
      "1.2345678901234567e+23",
      "1.2345678901234567e-307",
      "1.2345678901234567e+307",
      "1.7976931348623157e308",
      "1.7976931348623158e308",
      "-1.7976931348623157e308",
      "2.2250738585072014e-308",
      "2.2250738585072013e-308",
      "2.2250738585072011e-308",
      "2.2250738585072009e-308",
      "4.9406564584124654e-324",
      "2.4703282292062328e-324",
      "-2.4703282292062328e-324",
      // Long >19-digit mantissas, leading/trailing zeros, huge digit runs
      "-141.000000000000000006",
      "-141.000000000000060000000000",
      "1234567890123456789000000.0",
      "1234567890123456789000001.0",
      "0.0000000000000000000012345678901234567",
      "0." + std::string(300U, '0') + "1",
      "0." + std::string(310U, '0') + "1",
      "1.0000000000000000000000000000000001",
      "9999999999999999999e-19",
      "1000000000000000001e-18",
  };

  for (const std::string& s : cases) {
    double ref = 0.0;
    ASSERT_TRUE(reference_parse_fp<double>(s, ref)) << "ref parse failed: " << s;
    const std::uint64_t ref_bits = std::bit_cast<std::uint64_t>(ref);

    // 1. Root double
    auto r_root = rfl::json::read<double>(s);
    ASSERT_TRUE(r_root) << "root failed for " << s;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(*r_root), ref_bits) << "root: " << s;

    // 2. Vector<double>
    const std::string vec_json = "[" + s + "," + s + "]";
    auto r_vec = rfl::json::read<std::vector<double>>(vec_json);
    ASSERT_TRUE(r_vec) << "vec failed for " << s;
    ASSERT_EQ(r_vec->size(), 2U);
    EXPECT_EQ(std::bit_cast<std::uint64_t>((*r_vec)[0]), ref_bits)
        << "vec[0]: " << s;
    EXPECT_EQ(std::bit_cast<std::uint64_t>((*r_vec)[1]), ref_bits)
        << "vec[1]: " << s;

    // 3. Canada tuple shape: vector<tuple<double, double>>
    const std::string tup_json = "[[" + s + "," + s + "]]";
    auto r_tup =
        rfl::json::read<std::vector<std::tuple<double, double>>>(tup_json);
    ASSERT_TRUE(r_tup) << "tuple failed for " << s;
    ASSERT_EQ(r_tup->size(), 1U);
    EXPECT_EQ(std::bit_cast<std::uint64_t>(std::get<0>((*r_tup)[0])), ref_bits)
        << "tup[0]: " << s;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(std::get<1>((*r_tup)[0])), ref_bits)
        << "tup[1]: " << s;

    // 4. Struct fields (ObjectCursor::try_consume_float_into path)
    const std::string obj_json =
        std::string(R"({"lon":)") + s + R"(,"lat":)" + s + "}";
    auto r_obj = rfl::json::read<DoublePairObj>(obj_json);
    ASSERT_TRUE(r_obj) << "obj failed for " << s;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(r_obj->lon), ref_bits)
        << "obj.lon: " << s;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(r_obj->lat), ref_bits)
        << "obj.lat: " << s;

    // 5. Comments-enabled cursor path
    const std::string cmt_json = "/*c*/[" + s + "]";
    auto r_cmt = rfl::json::read<std::vector<double>>(
        cmt_json, rfl::json::allow_comments);
    ASSERT_TRUE(r_cmt) << "comments failed for " << s;
    EXPECT_EQ(std::bit_cast<std::uint64_t>((*r_cmt)[0]), ref_bits)
        << "cmt: " << s;
  }
}

TEST(numeric_ieee754_edges, float_no_double_rounding_all_paths) {
  const std::vector<std::string> cases = {
      "0.0",
      "-0.0",
      "-0.00000000000",
      "-0e0",
      "1.0000000596046448",
      "7.038531e-26",
      "7.006492321624086e-46",
      "-7.006492321624086e-46",
      "16777215.0",
      "16777216.0",
      "16777217.0",
      "16777217.0000000001",
      "3.4028235e38",
      "-3.4028235e38",
      "1.17549435e-38",
      "1.40129846e-45",
      "0.00000000001",
      "-141.00000000000006",
      "0.12345678901234567",
      "1.5e-11",
      "1.5e+11",
      "1.5e-37",
      "1.5e+37",
  };

  for (const std::string& s : cases) {
    float ref = 0.0F;
    ASSERT_TRUE(reference_parse_fp<float>(s, ref)) << "ref parse failed: " << s;
    const std::uint32_t ref_bits = std::bit_cast<std::uint32_t>(ref);

    auto r_root = rfl::json::read<float>(s);
    ASSERT_TRUE(r_root) << "float root failed for " << s;
    EXPECT_EQ(std::bit_cast<std::uint32_t>(*r_root), ref_bits)
        << "float root: " << s;

    auto r_vec = rfl::json::read<std::vector<float>>("[" + s + "]");
    ASSERT_TRUE(r_vec) << "float vec failed for " << s;
    EXPECT_EQ(std::bit_cast<std::uint32_t>((*r_vec)[0]), ref_bits)
        << "float vec: " << s;

    const std::string obj_json =
        std::string(R"({"x":)") + s + R"(,"y":)" + s + "}";
    auto r_obj = rfl::json::read<FloatPairObj>(obj_json);
    ASSERT_TRUE(r_obj) << "float obj failed for " << s;
    EXPECT_EQ(std::bit_cast<std::uint32_t>(r_obj->x), ref_bits)
        << "float obj.x: " << s;
    EXPECT_EQ(std::bit_cast<std::uint32_t>(r_obj->y), ref_bits)
        << "float obj.y: " << s;
  }
}

TEST(numeric_ieee754_edges, overflow_underflow_and_allow_inf_and_nan) {
  // Double overflow & non-zero underflow rejected (even under allow_inf_and_nan)
  for (const char* const bad_d : {
           "1.7976931348623159e308",
           "-1.7976931348623159e308",
           "1e309",
           "-1e500",
           "1e999999999999999",
           "2.4703282292062327e-324",
           "-2.4703282292062327e-324",
           "1e-325",
           "1e-500",
           "1e-999999999999999",
       }) {
    EXPECT_FALSE(rfl::json::read<double>(bad_d)) << bad_d;
    EXPECT_FALSE(
        rfl::json::read<double>(bad_d, rfl::json::allow_inf_and_nan))
        << bad_d;
    const std::string obj_json =
        std::string(R"({"lon":)") + bad_d + R"(,"lat":1.0})";
    EXPECT_FALSE(rfl::json::read<DoublePairObj>(obj_json)) << bad_d;
  }

  // Float overflow & non-zero underflow rejected
  for (const char* const bad_f : {
           "3.4028236e38",
           "-3.4028236e38",
           "1e39",
           "7.006492321624085e-46",
           "1e-50",
       }) {
    EXPECT_FALSE(rfl::json::read<float>(bad_f)) << bad_f;
    const std::string obj_json =
        std::string(R"({"x":)") + bad_f + R"(,"y":1.0})";
    EXPECT_FALSE(rfl::json::read<FloatPairObj>(obj_json)) << bad_f;
  }

  // Non-finite tokens rejected by default, accepted under allow_inf_and_nan
  for (const char* const nf :
       {"NaN", "-NaN", "+NaN", "Infinity", "-Infinity", "+Infinity", "Inf",
        "-Inf", "+Inf"}) {
    EXPECT_FALSE(rfl::json::read<double>(nf)) << nf;
    auto r = rfl::json::read<double>(nf, rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(r) << nf;
    const std::string obj_json =
        std::string(R"({"lon":)") + nf + R"(,"lat":1.0})";
    EXPECT_FALSE(rfl::json::read<DoublePairObj>(obj_json)) << nf;
    auto ro = rfl::json::read<DoublePairObj>(obj_json,
                                             rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(ro) << nf;
  }
}

TEST(numeric_ieee754_edges, integer_to_float_precision_and_neg_zero_contract) {
  // Integer `-0` -> +0.0 across root, vector, and struct fields
  auto d_neg0 = rfl::json::read<double>("-0");
  ASSERT_TRUE(d_neg0);
  EXPECT_EQ(std::bit_cast<std::uint64_t>(*d_neg0), 0ULL);

  auto d_obj_neg0 =
      rfl::json::read<DoublePairObj>(R"({"lon":-0,"lat":-0.0})");
  ASSERT_TRUE(d_obj_neg0);
  EXPECT_EQ(std::bit_cast<std::uint64_t>(d_obj_neg0->lon), 0ULL);
  EXPECT_EQ(std::bit_cast<std::uint64_t>(d_obj_neg0->lat),
            0x8000000000000000ULL);

  // Integer > 2^53 that loses precision MUST fail into double
  EXPECT_FALSE(rfl::json::read<double>("9007199254740993"));
  EXPECT_FALSE(rfl::json::read<std::vector<double>>("[9007199254740993]"));
  EXPECT_FALSE(rfl::json::read<DoublePairObj>(
      R"({"lon":9007199254740993,"lat":1.0})"));

  // Exact powers of 2 > 2^53 (zero precision loss) MUST succeed
  auto d_2p53 = rfl::json::read<DoublePairObj>(
      R"({"lon":9007199254740992,"lat":18014398509481984})");
  ASSERT_TRUE(d_2p53);
  EXPECT_DOUBLE_EQ(d_2p53->lon, 9007199254740992.0);
  EXPECT_DOUBLE_EQ(d_2p53->lat, 18014398509481984.0);

  // Integer > 2^24 that loses precision MUST fail into float
  EXPECT_FALSE(rfl::json::read<float>("16777217"));
  EXPECT_FALSE(
      rfl::json::read<FloatPairObj>(R"({"x":16777217,"y":1.0})"));
  // Exact 2^24 succeeds into float
  auto f_2p24 =
      rfl::json::read<FloatPairObj>(R"({"x":16777216,"y":33554432})");
  ASSERT_TRUE(f_2p24);
  EXPECT_FLOAT_EQ(f_2p24->x, 16777216.0F);
  EXPECT_FLOAT_EQ(f_2p24->y, 33554432.0F);
}

TEST(numeric_ieee754_edges, int64_and_uint64_boundaries_and_swar_lengths) {
  const std::vector<std::pair<std::string, std::int64_t>> i64_cases = {
      {"0", 0},
      {"-0", 0},
      {"1", 1},
      {"-1", -1},
      {"9", 9},
      {"-9", -9},
      {"12345", 12345},
      {"99999999", 99999999},
      {"100000000", 100000000},
      {"342742596", 342742596},
      {"-342742596", -342742596},
      {"1381082400000", 1381082400000LL},
      {"505874924095815681", 505874924095815681LL},
      {"9223372036854775807", (std::numeric_limits<std::int64_t>::max)()},
      {"-9223372036854775808", (std::numeric_limits<std::int64_t>::min)()},
  };
  for (const auto& [s, expected] : i64_cases) {
    auto r = rfl::json::read<std::int64_t>(s);
    ASSERT_TRUE(r) << s;
    EXPECT_EQ(*r, expected) << s;
    auto rv = rfl::json::read<std::vector<std::int64_t>>("[" + s + "]");
    ASSERT_TRUE(rv) << s;
    EXPECT_EQ((*rv)[0], expected) << s;
    auto ro = rfl::json::read<Int64Obj>(
        std::string(R"({"a":)") + s + R"(,"b":)" + s + "}");
    ASSERT_TRUE(ro) << s;
    EXPECT_EQ(ro->a, expected) << s;
    EXPECT_EQ(ro->b, expected) << s;
  }

  EXPECT_FALSE(rfl::json::read<std::int64_t>("9223372036854775808"));
  EXPECT_FALSE(rfl::json::read<std::int64_t>("-9223372036854775809"));
  EXPECT_FALSE(
      rfl::json::read<Int64Obj>(R"({"a":9223372036854775808,"b":0})"));
  EXPECT_FALSE(
      rfl::json::read<Int64Obj>(R"({"a":-9223372036854775809,"b":0})"));

  const std::vector<std::pair<std::string, std::uint64_t>> u64_cases = {
      {"0", 0ULL},
      {"342742596", 342742596ULL},
      {"505874924095815681", 505874924095815681ULL},
      {"9223372036854775808", 9223372036854775808ULL},
      {"9999999999999999999", 9999999999999999999ULL},
      {"18446744073709551615", (std::numeric_limits<std::uint64_t>::max)()},
  };
  for (const auto& [s, expected] : u64_cases) {
    auto r = rfl::json::read<std::uint64_t>(s);
    ASSERT_TRUE(r) << s;
    EXPECT_EQ(*r, expected) << s;
    auto ro = rfl::json::read<UInt64Obj>(
        std::string(R"({"a":)") + s + R"(,"b":)" + s + "}");
    ASSERT_TRUE(ro) << s;
    EXPECT_EQ(ro->a, expected) << s;
    EXPECT_EQ(ro->b, expected) << s;
  }
  EXPECT_FALSE(rfl::json::read<std::uint64_t>("18446744073709551616"));
  EXPECT_FALSE(rfl::json::read<std::uint64_t>("-1"));
  EXPECT_FALSE(
      rfl::json::read<UInt64Obj>(R"({"a":18446744073709551616,"b":0})"));
}

TEST(numeric_ieee754_edges, malformed_numbers_rejected_before_user_hooks) {
  for (const char* const bad :
       {"", "-", "+1.0", ".5", "1.", "01", "01.5", "-01.5", "1e", "1e+",
        "1e-", "1.5e", "0x1p0", "-0x1p0", "1..2", "--1", "1.5abc"}) {
    EXPECT_FALSE(rfl::json::read<double>(bad)) << bad;
    EXPECT_FALSE(rfl::json::read<float>(bad)) << bad;
  }

  // Strict RFC 8259 pre-scan must reject malformed number BEFORE validator hook
  HookCounter::calls = 0;
  EXPECT_FALSE(rfl::json::read<HookedWithFloat>(
      R"({"id":7,"val":01.5})"));
  EXPECT_FALSE(rfl::json::read<HookedWithFloat>(
      R"({"id":7,"val":1.})"));
  EXPECT_FALSE(rfl::json::read<HookedWithFloat>(
      R"({"id":7,"val":+1.5})"));
  EXPECT_EQ(HookCounter::calls, 0);
}

}  // namespace test_numeric_ieee754_edges
