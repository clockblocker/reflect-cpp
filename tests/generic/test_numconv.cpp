#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <rfl/internal/numconv.hpp>
#include <string>
#include <string_view>

namespace test_numconv {

namespace nc = rfl::internal::numconv;

std::string fmt_u64(const std::uint64_t v) {
  char buf[32];
  char* end = nc::write_u64_fast(buf, v);
  return std::string(buf, end);
}

std::string fmt_i64(const std::int64_t v) {
  char buf[32];
  char* end = nc::write_i64_fast(buf, v);
  return std::string(buf, end);
}

std::string fmt_f64(const double v) {
  char buf[64];
  char* end = nc::write_f64_raw(buf, v);
  if (!end) return "<nonfinite>";
  return std::string(buf, end);
}

template <class IntT>
bool parse_int_exact(const std::string_view s, IntT& out) {
  const char* p = nc::read_int_direct<IntT>(s.data(), s.data() + s.size(), out);
  return p == s.data() + s.size();
}

TEST(generic, numconv_write_u64_and_i64_boundaries) {
  const std::uint64_t uvals[] = {0ULL,
                                 1ULL,
                                 9ULL,
                                 10ULL,
                                 99ULL,
                                 100ULL,
                                 999ULL,
                                 1000ULL,
                                 9999ULL,
                                 10000ULL,
                                 99999ULL,
                                 100000ULL,
                                 999999ULL,
                                 1000000ULL,
                                 9999999ULL,
                                 10000000ULL,
                                 99999999ULL,
                                 100000000ULL,
                                 999999999ULL,
                                 4294967295ULL,
                                 9999999999999999ULL,
                                 10000000000000000ULL,
                                 99999999999999999ULL,
                                 100000000000000000ULL,
                                 999999999999999999ULL,
                                 1000000000000000000ULL,
                                 9223372036854775807ULL,
                                 18446744073709551614ULL,
                                 18446744073709551615ULL};
  for (const auto v : uvals) {
    EXPECT_EQ(fmt_u64(v), std::to_string(v));
  }

  const std::int64_t ivals[] = {std::numeric_limits<std::int64_t>::min(),
                                std::numeric_limits<std::int64_t>::min() + 1,
                                -1000000000000000000LL,
                                -999999999LL,
                                -100000000LL,
                                -10000LL,
                                -100LL,
                                -10LL,
                                -1LL,
                                0LL,
                                1LL,
                                10LL,
                                100LL,
                                10000LL,
                                100000000LL,
                                std::numeric_limits<std::int64_t>::max()};
  for (const auto v : ivals) {
    EXPECT_EQ(fmt_i64(v), std::to_string(v));
  }
}

TEST(generic, numconv_read_int_direct_swar_and_edge_cases) {
  std::uint64_t u64 = 0;
  EXPECT_TRUE(parse_int_exact("0", u64));
  EXPECT_EQ(u64, 0ULL);
  EXPECT_TRUE(parse_int_exact("12345678", u64));
  EXPECT_EQ(u64, 12345678ULL);
  EXPECT_TRUE(parse_int_exact("123456789", u64));
  EXPECT_EQ(u64, 123456789ULL);
  EXPECT_TRUE(parse_int_exact("12345678901234567", u64));
  EXPECT_EQ(u64, 12345678901234567ULL);
  EXPECT_TRUE(parse_int_exact("18446744073709551615", u64));
  EXPECT_EQ(u64, std::numeric_limits<std::uint64_t>::max());
  // Overflow & invalid syntax
  EXPECT_FALSE(parse_int_exact("18446744073709551616", u64));
  EXPECT_FALSE(parse_int_exact("184467440737095516150", u64));
  EXPECT_FALSE(parse_int_exact("-0", u64));
  EXPECT_FALSE(parse_int_exact("00", u64));
  EXPECT_FALSE(parse_int_exact("01", u64));
  EXPECT_FALSE(parse_int_exact("12.3", u64));
  EXPECT_FALSE(parse_int_exact("1e3", u64));
  EXPECT_FALSE(parse_int_exact("", u64));

  std::int64_t i64 = 0;
  EXPECT_TRUE(parse_int_exact("-0", i64));
  EXPECT_EQ(i64, 0LL);
  EXPECT_TRUE(parse_int_exact("9223372036854775807", i64));
  EXPECT_EQ(i64, std::numeric_limits<std::int64_t>::max());
  EXPECT_TRUE(parse_int_exact("-9223372036854775808", i64));
  EXPECT_EQ(i64, std::numeric_limits<std::int64_t>::min());
  EXPECT_FALSE(parse_int_exact("9223372036854775808", i64));
  EXPECT_FALSE(parse_int_exact("-9223372036854775809", i64));
  EXPECT_FALSE(parse_int_exact("92233720368547758070", i64));
  EXPECT_FALSE(parse_int_exact("-01", i64));
  EXPECT_FALSE(parse_int_exact("-", i64));

  // Trailing delimiter with >= 8 remaining bytes (exercises SWAR
  // !is_8_digits_swar)
  const std::string_view padded = "12345,             ";
  std::int32_t i32 = 0;
  const char* p = nc::read_int_direct<std::int32_t>(
      padded.data(), padded.data() + padded.size(), i32);
  ASSERT_NE(p, nullptr);
  EXPECT_EQ(*p, ',');
  EXPECT_EQ(i32, 12345);

  // Narrow & 32-bit exact bounds
  EXPECT_TRUE(parse_int_exact("2147483647", i32));
  EXPECT_EQ(i32, std::numeric_limits<std::int32_t>::max());
  EXPECT_TRUE(parse_int_exact("-2147483648", i32));
  EXPECT_EQ(i32, std::numeric_limits<std::int32_t>::min());
  EXPECT_FALSE(parse_int_exact("2147483648", i32));
  EXPECT_FALSE(parse_int_exact("-2147483649", i32));
  EXPECT_FALSE(parse_int_exact("10000000000", i32));

  std::uint32_t u32 = 0;
  EXPECT_TRUE(parse_int_exact("4294967295", u32));
  EXPECT_EQ(u32, std::numeric_limits<std::uint32_t>::max());
  EXPECT_FALSE(parse_int_exact("4294967296", u32));

  std::int8_t i8 = 0;
  EXPECT_TRUE(parse_int_exact("-128", i8));
  EXPECT_EQ(i8, -128);
  EXPECT_TRUE(parse_int_exact("127", i8));
  EXPECT_EQ(i8, 127);
  EXPECT_FALSE(parse_int_exact("-129", i8));
  EXPECT_FALSE(parse_int_exact("128", i8));

  std::uint8_t u8 = 0;
  EXPECT_TRUE(parse_int_exact("255", u8));
  EXPECT_EQ(u8, 255u);
  EXPECT_FALSE(parse_int_exact("256", u8));
}

TEST(generic, numconv_schubfach_and_eisel_lemire_roundtrip) {
  EXPECT_EQ(fmt_f64(0.0), "0.0");
  EXPECT_EQ(fmt_f64(-0.0), "-0.0");
  EXPECT_EQ(fmt_f64(42.0), "42.0");
  EXPECT_EQ(fmt_f64(std::numeric_limits<double>::quiet_NaN()), "<nonfinite>");
  EXPECT_EQ(fmt_f64(std::numeric_limits<double>::infinity()), "<nonfinite>");
  EXPECT_EQ(fmt_f64(-std::numeric_limits<double>::infinity()), "<nonfinite>");
  EXPECT_EQ(fmt_f64(1e-6), "0.000001");
  EXPECT_EQ(fmt_f64(1e-7), "1e-7");
  EXPECT_EQ(fmt_f64(1e20), "100000000000000000000.0");
  EXPECT_EQ(fmt_f64(1e21), "1e21");

  const double special[] = {
      0.0,
      -0.0,
      1.0,
      -1.0,
      0.1,
      0.2,
      0.3,
      -73.98542812345678,
      1.0 / 3.0,
      3.141592653589793,
      9007199254740991.0,
      9007199254740992.0,
      std::ldexp(1.0, -10),
      std::ldexp(1.0, 60),
      std::numeric_limits<double>::min(),
      std::numeric_limits<double>::max(),
      std::numeric_limits<double>::lowest(),
      std::numeric_limits<double>::denorm_min(),
      std::bit_cast<double>(std::uint64_t{0x000FFFFFFFFFFFFFULL}),
      1.7976931348623157e+308,
      2.2250738585072014e-308,
      2.2250738585072009e-308,
      5e-324,
      1e-308,
      1e+308};

  for (const double v : special) {
    char buf[64];
    char* end = nc::write_f64_hot(buf, v);
    ASSERT_NE(end, nullptr);
    double back = 0.0;
    bool oor = false;
    const char* p = nc::scan_f64_hot(buf, end, back, &oor);
    ASSERT_EQ(p, end) << "formatted=" << std::string_view(buf, end - buf);
    EXPECT_FALSE(oor);
    EXPECT_EQ(std::bit_cast<std::uint64_t>(back),
              std::bit_cast<std::uint64_t>(v))
        << "formatted=" << std::string_view(buf, end - buf);
  }

  // Deterministic bit-pattern round-trip fuzz (4096 finite doubles)
  std::uint64_t rng = 0x9E3779B97F4A7C15ULL;
  for (int i = 0; i < 4096; ++i) {
    rng ^= rng >> 12;
    rng ^= rng << 25;
    rng ^= rng >> 27;
    std::uint64_t bits = rng * 0x2545F4914F6CDD1DULL;
    if (((bits >> 52) & 0x7FFU) == 0x7FFU) bits &= ~(std::uint64_t{1} << 52);
    const double v = std::bit_cast<double>(bits);
    char buf[64];
    char* end = nc::write_f64_raw(buf, v);
    ASSERT_NE(end, nullptr);
    double back = 0.0;
    bool oor = false;
    const char* p = nc::scan_f64_fast(buf, end, back, &oor);
    ASSERT_EQ(p, end);
    EXPECT_FALSE(oor);
    EXPECT_EQ(std::bit_cast<std::uint64_t>(back), bits);
  }
}

TEST(generic, numconv_scan_f64_out_of_range_and_syntax) {
  double out = 0.0;
  bool oor = false;

  const std::string_view overflow = "1e400";
  EXPECT_EQ(nc::scan_f64_fast(overflow.data(),
                              overflow.data() + overflow.size(), out, &oor),
            nullptr);
  EXPECT_TRUE(oor);

  oor = false;
  const std::string_view underflow = "1e-400";
  EXPECT_EQ(nc::scan_f64_fast(underflow.data(),
                              underflow.data() + underflow.size(), out, &oor),
            nullptr);
  EXPECT_TRUE(oor);

  for (const std::string_view bad :
       {"", "-", "01", "1.", "1e", "1e+", ".5", "abc"}) {
    oor = false;
    EXPECT_EQ(nc::scan_f64_fast(bad.data(), bad.data() + bad.size(), out, &oor),
              nullptr)
        << "bad=" << bad;
    EXPECT_FALSE(oor) << "bad=" << bad;
  }

  // Exact Eisel-Lemire midpoint tie-break (2^-53 + 2^-54
  // = 1.66533453693773481063544750213623046875e-16)
  const std::string_view mid = "9007199254740993.0";
  oor = false;
  const char* p =
      nc::scan_f64_fast(mid.data(), mid.data() + mid.size(), out, &oor);
  ASSERT_EQ(p, mid.data() + mid.size());
  EXPECT_FALSE(oor);
  EXPECT_EQ(out, 9007199254740992.0);

  // W3C-1 & W3C-3: >=128-char subnormal and exact decimals (exercising
  // scan_double_from_chars spill and gradual underflow handling).
  {
    const std::string long_sub = "0." + std::string(310, '0') + "1";
    oor = false;
    const char* p1 = nc::scan_f64_fast(
        long_sub.data(), long_sub.data() + long_sub.size(), out, &oor);
    ASSERT_EQ(p1, long_sub.data() + long_sub.size());
    EXPECT_FALSE(oor);
    EXPECT_EQ(std::bit_cast<std::uint64_t>(out),
              std::bit_cast<std::uint64_t>(1e-311));
  }
  {
    const std::string long_exact = "1." + std::string(200, '0') + "5";
    oor = false;
    const char* p2 = nc::scan_double_from_chars(
        long_exact.data(), long_exact.data() + long_exact.size(), out, &oor);
    ASSERT_EQ(p2, long_exact.data() + long_exact.size());
    EXPECT_FALSE(oor);
    EXPECT_EQ(out, 1.0);
  }
  {
    const std::string_view sub_min = "5e-324";
    oor = false;
    const char* p3 = nc::scan_double_from_chars(
        sub_min.data(), sub_min.data() + sub_min.size(), out, &oor);
    ASSERT_EQ(p3, sub_min.data() + sub_min.size());
    EXPECT_FALSE(oor);
    EXPECT_EQ(std::bit_cast<std::uint64_t>(out),
              std::bit_cast<std::uint64_t>(
                  std::numeric_limits<double>::denorm_min()));
  }
}

}  // namespace test_numconv
