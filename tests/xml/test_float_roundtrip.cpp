#include <gtest/gtest.h>

#include <clocale>
#include <limits>
#include <rfl/xml.hpp>
#include <string>

namespace test_xml_float_roundtrip {

struct Measurement {
  rfl::Attribute<double> scale;
  double value;
  float weight;
};

TEST(xml, float_roundtrip) {
  const Measurement input{1e-7, std::numeric_limits<double>::denorm_min(),
                          1.2345678f};
  const auto text = rfl::xml::write(input);
  const auto output = rfl::xml::read<Measurement>(text);
  ASSERT_TRUE(output) << text;
  EXPECT_EQ(output->scale.get(), input.scale.get());
  EXPECT_EQ(output->value, input.value);
  EXPECT_EQ(output->weight, input.weight);
}

TEST(xml, float_with_surrounding_whitespace) {
  const auto output = rfl::xml::read<Measurement>(
      "<Measurement scale='1.0'><value> +1.25 </value>"
      "<weight>0.5</weight></Measurement>");
  ASSERT_TRUE(output);
  EXPECT_EQ(output->value, 1.25);
}

TEST(xml, float_ignores_numeric_locale) {
  const std::string saved = std::setlocale(LC_NUMERIC, nullptr);
  if (!std::setlocale(LC_NUMERIC, "en_DK.UTF-8") &&
      !std::setlocale(LC_NUMERIC, "de_DE.UTF-8") &&
      !std::setlocale(LC_NUMERIC, "German_Germany.1252")) {
    GTEST_SKIP() << "No comma-decimal locale installed";
  }
  const Measurement input{1.25, 1.23456789, 0.125f};
  const auto text = rfl::xml::write(input);
  const auto output = rfl::xml::read<Measurement>(text);
  std::setlocale(LC_NUMERIC, saved.c_str());
  EXPECT_NE(text.find("1.250000"), std::string::npos);
  ASSERT_TRUE(output) << text;
  EXPECT_EQ(output->value, input.value);
  EXPECT_EQ(output->weight, input.weight);
}

}  // namespace test_xml_float_roundtrip
