#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <rfl/AnyOf.hpp>
#include <rfl/Bytestring.hpp>
#include <rfl/Description.hpp>
#include <rfl/OneOf.hpp>
#include <rfl/Pattern.hpp>
#include <rfl/Size.hpp>
#include <rfl/Validator.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/effect.hpp>
#include <rfl/rpc/effect_typescript.hpp>
#include <string>
#include <vector>

namespace test_effect_validators {
using Level = rfl::Validator<std::uint32_t, rfl::Minimum<1>, rfl::Maximum<100>>;
struct Request {
  rfl::Description<"Inclusive level.", Level> level;
  std::optional<rfl::Validator<std::vector<Level>, rfl::Size<rfl::Minimum<1>>>>
      items;
};

TEST(effect, validators_default_and_opt_out) {
  const auto source = rfl::effect::to_typescript<Request>();
  ASSERT_TRUE(source) << source.error().what();
  EXPECT_NE(
      source->find(
          "Schema.isGreaterThanOrEqualTo(1), Schema.isLessThanOrEqualTo(100)"),
      std::string::npos);
  EXPECT_NE(source->find("Schema.optionalKey(Schema.NullOr(Schema.Array("),
            std::string::npos);
  EXPECT_NE(source->find("value.length >= 1"), std::string::npos);
  EXPECT_NE(source->find("Inclusive level."), std::string::npos);
  const auto shape = rfl::effect::to_typescript<Request>({.validators = false});
  ASSERT_TRUE(shape);
  EXPECT_EQ(shape->find("Schema.isGreaterThanOrEqualTo"), std::string::npos);
  EXPECT_EQ(shape->find("value.length"), std::string::npos);
  EXPECT_NE(shape->find("Schema.isUint32()"), std::string::npos);
}

TEST(effect, rpc_validation_is_opt_in) {
  using Call =
      rfl::rpc::Procedure<"Update", Request, Level, rfl::rpc::InvalidParams>;
  const auto plain = rfl::rpc::effect::to_typescript<Call>();
  ASSERT_TRUE(plain);
  EXPECT_EQ(plain->find("Schema.isGreaterThanOrEqualTo"), std::string::npos);
  EXPECT_EQ(plain->find("value.length"), std::string::npos);
  const auto checked = rfl::rpc::effect::to_typescript<Call>(
      {.msgpack = true, .validators = true});
  ASSERT_TRUE(checked) << checked.error().what();
  EXPECT_NE(checked->find("Schema.isGreaterThanOrEqualTo(1)"),
            std::string::npos);
  EXPECT_NE(checked->find("value.length >= 1"), std::string::npos);
  EXPECT_NE(checked->find("makeMsgPackSerialization"), std::string::npos);
}

struct Alternatives {
  rfl::Validator<int, rfl::OneOf<rfl::Minimum<1>, rfl::Maximum<2>>> exact;
  rfl::Validator<
      int, rfl::AnyOf<rfl::EqualTo<0>, rfl::AllOf<rfl::ExclusiveMinimum<3>,
                                                  rfl::ExclusiveMaximum<9>>>>
      mixed;
  rfl::Validator<std::string, rfl::Size<rfl::NotEqualTo<2>>> text;
  rfl::Pattern<"red|blue", "color"> color;
};
TEST(effect, compound_validators) {
  const auto ts = rfl::effect::to_typescript<Alternatives>();
  ASSERT_TRUE(ts) << ts.error().what();
  EXPECT_NE(ts->find("filter((ok) => ok).length === 1"), std::string::npos);
  EXPECT_NE(ts->find("value === 0 || (value > 3 && value < 9)"),
            std::string::npos);
  EXPECT_NE(ts->find("TextEncoder().encode(value).length !== 2"),
            std::string::npos);
  EXPECT_NE(ts->find("^(?:red|blue)$"), std::string::npos);
}

struct Blob {
  rfl::Validator<rfl::Bytestring, rfl::Size<rfl::Maximum<16>>> bytes;
};
TEST(effect, binary_validation_preserves_wire_type) {
  const auto ts = rfl::effect::to_typescript<Blob>();
  ASSERT_TRUE(ts) << ts.error().what();
  EXPECT_NE(ts->find("Schema.Uint8Array.check("), std::string::npos);
  EXPECT_NE(ts->find("value.length <= 16"), std::string::npos);
}

struct Unsafe {
  rfl::Validator<std::uint64_t, rfl::Maximum<9007199254740993ULL>> count;
};
struct NativeOnly {
  rfl::Pattern<"(?i)abc", "ignore case"> code;
};
TEST(effect, unsupported_checks_are_errors) {
  const auto unsafe = rfl::effect::to_typescript<Unsafe>();
  ASSERT_FALSE(unsafe);
  EXPECT_NE(unsafe.error().what().find("count:"), std::string::npos);
  const auto pattern = rfl::effect::to_typescript<NativeOnly>();
  ASSERT_FALSE(pattern);
  EXPECT_NE(pattern.error().what().find("code:"), std::string::npos);
  EXPECT_TRUE(rfl::effect::to_typescript<NativeOnly>({.validators = false}));
}
}  // namespace test_effect_validators
