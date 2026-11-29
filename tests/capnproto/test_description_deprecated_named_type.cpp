#include <gtest/gtest.h>

#include <map>
#include <rfl.hpp>
#include <rfl/capnproto.hpp>
#include <rfl/capnproto/to_schema.hpp>
#include <string>

#include "write_and_read.hpp"

namespace test_capnproto_description_deprecated_named_type {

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

struct DescribedColor {
  using Inner = rfl::Literal<"red", "green", "blue">;
  using ReflectionType = rfl::Description<"Primary color", Inner>;

  DescribedColor() = default;
  DescribedColor(const ReflectionType& _value) : value_(_value.value()) {}

  ReflectionType reflection() const { return ReflectionType(value_); }

 private:
  Inner value_ = Inner::make<"red">();
};

struct DeprecatedColor {
  using Inner = rfl::Literal<"cyan", "magenta">;
  using ReflectionType =
      rfl::Deprecated<"Use DescribedColor", "Legacy color", Inner>;

  DeprecatedColor() = default;
  DeprecatedColor(const ReflectionType& _value) : value_(_value.value()) {}

  ReflectionType reflection() const { return ReflectionType(value_); }

 private:
  Inner value_ = Inner::make<"cyan">();
};

struct OuterConfig {
  std::string name;
  DescribedRetries retries;
  std::map<std::string, DescribedColor> colors;
  std::map<std::string, DeprecatedColor> legacy_colors;
};

TEST(capnproto, test_description_and_deprecated_named_type) {
  const auto schema = rfl::capnproto::to_schema<OuterConfig>();
  EXPECT_NE(schema.str().find("DescribedRetries"), std::string::npos);
  EXPECT_NE(schema.str().find("ScalarMap"), std::string::npos);

  const auto cfg = OuterConfig{
      .name = "svc",
      .retries = DescribedRetries(DescribedRetries::ReflectionType(
          DescribedRetries::Inner(rfl::make_field<"retries">(5)))),
      .colors = {{"primary",
                  DescribedColor(DescribedColor::ReflectionType(
                      DescribedColor::Inner::make<"blue">()))}},
      .legacy_colors = {{"old",
                         DeprecatedColor(DeprecatedColor::ReflectionType(
                             DeprecatedColor::Inner::make<"magenta">()))}}};
  write_and_read(cfg);
}

}  // namespace test_capnproto_description_deprecated_named_type
