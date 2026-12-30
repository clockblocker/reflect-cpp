#include <gtest/gtest.h>

#include <cmath>
#include <iomanip>
#include <limits>
#include <rfl/xml.hpp>
#include <string>

#include "../float_locale.hpp"

namespace float_edges {

struct Measurement {
  double threshold;
};

TEST_F(FloatLocale, XmlReadsWholeExponent) {
  // A partial parse of the mantissa silently changes 1e-7 to 1.
  const auto result = rfl::xml::read<Measurement>(
      "<Measurement><threshold>1.0e-07</threshold></Measurement>");
  ASSERT_TRUE(result) << result.error().what();
  EXPECT_EQ(result->threshold, 1e-7);
}

TEST_F(FloatLocale, XmlWritesDecimalPoint) {
  const auto text = rfl::xml::write(Measurement{1.25});
  EXPECT_NE(text.find("1.25"), std::string::npos) << text;
}

TEST(FloatPrecision, XmlReadsSubnormal) {
  using Limits = std::numeric_limits<double>;
  if (Limits::digits != 53 || Limits::min_exponent != -1021 ||
      std::fpclassify(Limits::denorm_min()) != FP_SUBNORMAL) {
    GTEST_SKIP() << "Requires binary64 subnormals";
  }
  const auto result = rfl::xml::read<Measurement>(
      "<Measurement><threshold>5.0e-324</threshold></Measurement>");
  ASSERT_TRUE(result) << result.error().what();
  EXPECT_EQ(result->threshold, Limits::denorm_min());
}

TEST(FloatPrecision, XmlKeepsLongDouble) {
  struct Precise {
    long double rate;
  };
  // The nearest double is exactly 1. Extended precision retains the increment.
  constexpr auto expected = 1.0000000000000001L;
  if (expected == 1.0L) GTEST_SKIP() << "Requires extended precision";
  const auto result = rfl::xml::read<Precise>(
      "<Precise><rate>1.0000000000000001</rate></Precise>");
  ASSERT_TRUE(result) << result.error().what();
  EXPECT_EQ(result->rate, expected)
      << std::setprecision(std::numeric_limits<long double>::max_digits10)
      << "Read " << result->rate << " instead of " << expected;
}

}  // namespace float_edges
