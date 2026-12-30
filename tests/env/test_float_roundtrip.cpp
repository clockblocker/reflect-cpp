#include <gtest/gtest.h>

#include <limits>
#include <rfl/env.hpp>

#include "write_and_read.hpp"

namespace test_env_float_roundtrip {

struct Settings {
  double threshold;
  float weight;
  long double precise;
};

TEST(env, float_roundtrip) {
  const test_env::ScopedEnvironment scope;
  const Settings input{1e-7, std::numeric_limits<float>::denorm_min(),
                       1.0L + std::numeric_limits<long double>::epsilon()};
  rfl::env::write(input);
  EXPECT_STREQ(std::getenv("THRESHOLD"), "1.0e-07");
  const auto output = rfl::env::read<Settings>();
  ASSERT_TRUE(output);
  EXPECT_EQ(output->threshold, input.threshold);
  EXPECT_EQ(output->weight, input.weight);
  EXPECT_EQ(output->precise, input.precise);
}

}  // namespace test_env_float_roundtrip
