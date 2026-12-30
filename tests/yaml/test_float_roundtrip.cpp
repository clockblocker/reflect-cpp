#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <locale>
#include <rfl/yaml.hpp>

namespace test_yaml_float_roundtrip {

TEST(yaml, float_roundtrip) {
  using Limits = std::numeric_limits<double>;
  for (const double value :
       {1e-7, 0.1 + 0.2, 1.23456789, -0.0, Limits::denorm_min(),
        (Limits::min)(), (Limits::max)(), Limits::infinity()}) {
    const auto text = rfl::yaml::write(value);
    const auto decoded = rfl::yaml::read<double>(text);
    ASSERT_TRUE(decoded) << text;
    EXPECT_EQ(*decoded, value) << text;
    EXPECT_EQ(std::signbit(*decoded), std::signbit(value));
    EXPECT_LT(text.size(), 32u);
  }
  EXPECT_EQ(rfl::yaml::write(1.5), "1.500000");
  EXPECT_EQ(rfl::yaml::write(1e-7), "1.0e-07");
  EXPECT_EQ(rfl::yaml::write(Limits::quiet_NaN()), ".nan");
  EXPECT_EQ(rfl::yaml::write(-Limits::infinity()), "-.inf");
}

struct CommaDecimal : std::numpunct<char> {
  char do_decimal_point() const override { return ','; }
};

TEST(yaml, float_ignores_stream_locale) {
  const auto saved = std::locale::global(
      std::locale(std::locale::classic(), new CommaDecimal));
  const auto text = rfl::yaml::write(1.25);
  const auto output = rfl::yaml::read<double>(text);
  std::locale::global(saved);
  EXPECT_EQ(text, "1.250000");
  ASSERT_TRUE(output);
  EXPECT_EQ(*output, 1.25);
}

}  // namespace test_yaml_float_roundtrip
