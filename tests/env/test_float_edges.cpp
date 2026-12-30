#include <gtest/gtest.h>

#include <cmath>
#include <iomanip>
#include <limits>
#include <rfl/env.hpp>

#include "../float_locale.hpp"
#include "write_and_read.hpp"

namespace float_edges {

template <class T>
struct Settings {
  T rate;
};

TEST_F(FloatLocale, EnvRoundTripsDecimal) {
  const test_env::ScopedEnvironment scope;
  rfl::env::write(Settings<double>{1.25});
  const auto result = rfl::env::read<Settings<double>>();
  ASSERT_TRUE(result) << result.error().what();
  EXPECT_EQ(result->rate, 1.25);
}

TEST(FloatPrecision, EnvPreservesSubnormal) {
  const float value = std::numeric_limits<float>::denorm_min();
  if (std::fpclassify(value) != FP_SUBNORMAL) GTEST_SKIP();
  const test_env::ScopedEnvironment scope;
  rfl::env::write(Settings<float>{value});
  const auto result = rfl::env::read<Settings<float>>();
  ASSERT_TRUE(result) << result.error().what();
  EXPECT_EQ(result->rate, value) << "Expected the smallest positive float";
}

TEST(FloatPrecision, EnvKeepsLongDouble) {
  constexpr auto expected = 1.0000000000000001L;
  if (expected == 1.0L) GTEST_SKIP() << "Requires extended precision";
  const test_env::ScopedEnvironment scope;
  test_env::portable_setenv("RATE", "1.0000000000000001");
  const auto result = rfl::env::read<Settings<long double>>();
  ASSERT_TRUE(result) << result.error().what();
  EXPECT_EQ(result->rate, expected)
      << std::setprecision(std::numeric_limits<long double>::max_digits10)
      << "Read " << result->rate << " instead of " << expected;
}

}  // namespace float_edges
