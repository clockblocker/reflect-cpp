#include <gtest/gtest.h>

#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_bool_equal_to_schema {

using MustBeTrue = rfl::Validator<bool, rfl::EqualTo<true>>;
using MustBeFalse = rfl::Validator<bool, rfl::EqualTo<false>>;
using MustNotBeTrue = rfl::Validator<bool, rfl::NotEqualTo<true>>;
using MustNotBeFalse = rfl::Validator<bool, rfl::NotEqualTo<false>>;

struct ConfirmAction {
  rfl::Description<"Must be true to confirm.", MustBeTrue> confirm;
  MustBeFalse dry_run;
  MustNotBeTrue disabled;
  std::optional<MustNotBeFalse> acknowledged;
  rfl::Validator<int, rfl::EqualTo<42>> answer;
  rfl::Validator<int, rfl::NotEqualTo<0>> nonzero;
};

TEST(json, test_bool_equal_to_runtime) {
  const auto ok = rfl::json::read<ConfirmAction>(
      R"({"confirm":true,"dry_run":false,"disabled":false,"acknowledged":true,"answer":42,"nonzero":7})");
  ASSERT_TRUE(ok.has_value());
  EXPECT_TRUE(ok->confirm.value().value());
  EXPECT_FALSE(ok->dry_run.value());
  EXPECT_FALSE(ok->disabled.value());
  ASSERT_TRUE(ok->acknowledged.has_value());
  EXPECT_TRUE(ok->acknowledged->value());

  const auto bad_true = rfl::json::read<ConfirmAction>(
      R"({"confirm":false,"dry_run":false,"disabled":false,"answer":42,"nonzero":7})");
  ASSERT_FALSE(bad_true.has_value());
  EXPECT_NE(bad_true.error().what().find("equal to true, but got false"),
            std::string::npos);

  const auto bad_neq = rfl::json::read<ConfirmAction>(
      R"({"confirm":true,"dry_run":false,"disabled":true,"answer":42,"nonzero":7})");
  ASSERT_FALSE(bad_neq.has_value());
  EXPECT_NE(bad_neq.error().what().find("not to be equal to true, but got true"),
            std::string::npos);
}

TEST(json, test_bool_equal_to_schema) {
  const auto schema = rfl::json::to_schema<ConfirmAction>();
  EXPECT_NE(
      schema.find(
          R"("confirm":{"type":"boolean","description":"Must be true to confirm.","const":true})"),
      std::string::npos);
  EXPECT_NE(schema.find(R"("dry_run":{"type":"boolean","const":false})"),
            std::string::npos);
  EXPECT_NE(schema.find(R"("disabled":{"type":"boolean","const":false})"),
            std::string::npos);
  EXPECT_NE(
      schema.find(
          R"("acknowledged":{"anyOf":[{"type":"boolean","const":true},{"type":"null"}]})"),
      std::string::npos);
  // Numeric EqualTo / NotEqualTo remain unchanged.
  EXPECT_NE(
      schema.find(
          R"("answer":{"allOf":[{"maximum":42,"type":"integer"},{"minimum":42,"type":"integer"}]})"),
      std::string::npos);
  EXPECT_NE(
      schema.find(
          R"("nonzero":{"anyOf":[{"exclusiveMaximum":0,"type":"integer"},{"exclusiveMinimum":0,"type":"integer"}]})"),
      std::string::npos);
}

}  // namespace test_bool_equal_to_schema
