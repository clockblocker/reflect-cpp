#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <rfl/yaml.hpp>

#include "../float_locale.hpp"

namespace float_edges {

TEST_F(FloatLocale, YamlRoundTripsDecimal) {
  const auto text = rfl::yaml::write(1.25);
  const auto result = rfl::yaml::read<double>(text);
  ASSERT_TRUE(result) << text << " -> " << result.error().what();
  EXPECT_EQ(*result, 1.25) << text;
}

TEST(FloatPrecision, YamlPreservesSubnormal) {
  const double value = std::numeric_limits<double>::denorm_min();
  if (std::fpclassify(value) != FP_SUBNORMAL) GTEST_SKIP();
  const auto text = rfl::yaml::write(value);
  const auto result = rfl::yaml::read<double>(text);
  ASSERT_TRUE(result) << text << " -> " << result.error().what();
  EXPECT_EQ(*result, value) << text;
}

// Optional output-size policy. A long fixed-point string can still round-trip.
TEST(FloatOutput, YamlKeepsLargeValuesCompact) {
  const auto text = rfl::yaml::write(1e300);
  const auto result = rfl::yaml::read<double>(text);
  ASSERT_TRUE(result) << result.error().what();
  ASSERT_EQ(*result, 1e300);
  EXPECT_LT(text.size(), 32u);
}

}  // namespace float_edges
