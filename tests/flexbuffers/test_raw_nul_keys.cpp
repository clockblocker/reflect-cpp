#include <gtest/gtest.h>

#include <rfl/Generic.hpp>
#include <rfl/flexbuf.hpp>
#include <rfl/json.hpp>
#include <stdexcept>
#include <string>

namespace test_flexbuf_raw_nul_keys {

TEST(flexbuf, raw_rejects_embedded_nul_keys_and_preserves_valid_keys) {
  // Single, colliding, nested object, and array-nested embedded NUL keys must
  // raise std::runtime_error instead of silently truncating at '\0'.
  for (const char* bad_json : {
           R"({"a\u0000b":2})",
           R"({"a":1,"a\u0000b":2})",
           R"({"outer":{"a":1,"a\u0000b":2}})",
           R"({"arr":[{"a\u0000b":2}]})",
       }) {
    const auto raw = rfl::json::Raw::from_string(bad_json).value();
    EXPECT_THROW((void)rfl::flexbuf::write(raw), std::runtime_error)
        << "Expected FlexBuffers rejection for: " << bad_json;
  }

  // Ordinary keys, empty keys, and non-NUL escapes succeed cleanly.
  {
    const auto raw =
        rfl::json::Raw::from_string(
            R"({"alpha":1,"beta":{"gamma":2},"":3,"esc\nkey":4})")
            .value();
    const auto buf = rfl::flexbuf::write(raw);
    const auto g = rfl::flexbuf::read<rfl::Generic>(buf);
    ASSERT_TRUE(g.has_value()) << g.error().what();
    const auto obj = g->to_object().value();
    EXPECT_EQ(obj.size(), 4U);
    EXPECT_EQ(obj.get("alpha").value().to_int().value(), 1);
    EXPECT_EQ(obj.get("").value().to_int().value(), 3);
    EXPECT_EQ(obj.get("esc\nkey").value().to_int().value(), 4);
  }

  // Literal "\\u0000" text decodes to literal "\u0000" (no NUL byte) and must
  // succeed intact.
  {
    const auto raw = rfl::json::Raw::from_string(R"({"a\\u0000b":2})").value();
    const auto buf = rfl::flexbuf::write(raw);
    const auto g = rfl::flexbuf::read<rfl::Generic>(buf);
    ASSERT_TRUE(g.has_value()) << g.error().what();
    const auto obj = g->to_object().value();
    EXPECT_EQ(obj.size(), 1U);
    EXPECT_EQ(obj.get("a\\u0000b").value().to_int().value(), 2);
  }
}

}  // namespace test_flexbuf_raw_nul_keys
