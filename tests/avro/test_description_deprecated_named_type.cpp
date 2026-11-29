#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/avro.hpp>
#include <rfl/avro/to_schema.hpp>
#include <string>

#include "write_and_read.hpp"

namespace test_avro_description_deprecated_named_type {

struct DescribedRetries {
  using Inner = rfl::NamedTuple<rfl::Field<"retries", int>>;
  using ReflectionType = rfl::Description<"Nested retry settings", Inner>;

  DescribedRetries() = default;
  DescribedRetries(const ReflectionType& _value)
      : retries(rfl::get<"retries">(_value.value())) {}

  ReflectionType reflection() const {
    return ReflectionType(Inner(rfl::make_field<"retries">(retries)));
  }

  int retries = 3;
};

struct DeprecatedRetries {
  using Inner = rfl::NamedTuple<rfl::Field<"retries", int>>;
  using ReflectionType =
      rfl::Deprecated<"Use DescribedRetries", "Legacy retry settings", Inner>;

  DeprecatedRetries() = default;
  DeprecatedRetries(const ReflectionType& _value)
      : retries(rfl::get<"retries">(_value.value())) {}

  ReflectionType reflection() const {
    return ReflectionType(Inner(rfl::make_field<"retries">(retries)));
  }

  int retries = 1;
};

struct OuterConfig {
  std::string name;
  DescribedRetries primary;
  DescribedRetries secondary;
  DeprecatedRetries fallback;
};

TEST(avro, test_description_and_deprecated_named_type) {
  const auto schema = rfl::avro::to_schema<OuterConfig>();
  EXPECT_NE(schema.str().find(R"("DescribedRetries")"), std::string::npos);
  EXPECT_NE(schema.str().find(R"("DeprecatedRetries")"), std::string::npos);
  EXPECT_EQ(schema.str().find(R"("unnamed_)"), std::string::npos);

  const auto cfg = OuterConfig{
      .name = "svc",
      .primary = DescribedRetries(DescribedRetries::ReflectionType(
          DescribedRetries::Inner(rfl::make_field<"retries">(5)))),
      .secondary = DescribedRetries(DescribedRetries::ReflectionType(
          DescribedRetries::Inner(rfl::make_field<"retries">(2)))),
      .fallback = DeprecatedRetries(DeprecatedRetries::ReflectionType(
          DeprecatedRetries::Inner(rfl::make_field<"retries">(1))))};
  write_and_read(cfg);
}

}  // namespace test_avro_description_deprecated_named_type
