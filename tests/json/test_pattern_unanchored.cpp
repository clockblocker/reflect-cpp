#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_pattern_unanchored {

using NonBlank = rfl::Pattern<R"(\S)", "NonBlank">;
using ContainsDigits = rfl::Pattern<R"([0-9]{2,})", "ContainsDigits">;

struct BackendRequest {
  NonBlank backend;
  ContainsDigits tag;
  rfl::Email email;
  rfl::AlphaNumeric code;
};

TEST(json, test_pattern_unanchored_matches_json_schema) {
  // Unanchored patterns match substrings, aligning with JSON Schema `pattern`.
  const auto ok = rfl::json::read<BackendRequest>(
      R"({"backend":"llamacpp","tag":"v42-rc","email":"dev@example.com","code":"ABC123"})");
  ASSERT_TRUE(ok.has_value());
  EXPECT_EQ(ok->backend.value(), "llamacpp");
  EXPECT_EQ(ok->tag.value(), "v42-rc");

  // Single non-whitespace character inside spaces also matches `\S`.
  const auto spaced = rfl::json::read<BackendRequest>(
      R"({"backend":"  x  ","tag":"release99","email":"a@b.co","code":"ok"})");
  ASSERT_TRUE(spaced.has_value());

  // Whitespace-only or empty string still fails `\S`.
  EXPECT_FALSE(
      rfl::json::read<BackendRequest>(
          R"({"backend":"   ","tag":"v42","email":"dev@example.com","code":"ABC"})")
          .has_value());
  EXPECT_FALSE(
      rfl::json::read<BackendRequest>(
          R"({"backend":"","tag":"v42","email":"dev@example.com","code":"ABC"})")
          .has_value());

  // Missing >=2 consecutive digits fails `[0-9]{2,}`.
  EXPECT_FALSE(
      rfl::json::read<BackendRequest>(
          R"({"backend":"llamacpp","tag":"v1-rc2","email":"dev@example.com","code":"ABC"})")
          .has_value());

  // Explicitly anchored patterns (rfl::Email, rfl::AlphaNumeric) remain full-string.
  EXPECT_FALSE(
      rfl::json::read<BackendRequest>(
          R"({"backend":"llamacpp","tag":"v42","email":"prefix dev@example.com suffix","code":"ABC"})")
          .has_value());
  EXPECT_FALSE(
      rfl::json::read<BackendRequest>(
          R"({"backend":"llamacpp","tag":"v42","email":"dev@example.com","code":"ABC-123"})")
          .has_value());

  // Emitted JSON Schema preserves the exact unanchored pattern string.
  const auto schema = rfl::json::to_schema<BackendRequest>();
  EXPECT_NE(schema.find(R"("pattern":"\\S")"), std::string::npos);
  EXPECT_NE(schema.find(R"("pattern":"[0-9]{2,}")"), std::string::npos);
}

}  // namespace test_pattern_unanchored
