#include <gtest/gtest.h>

#include <rfl/Generic.hpp>
#include <rfl/bson.hpp>
#include <rfl/json.hpp>
#include <exception>
#include <string>

namespace test_bson_raw_nul_keys {

TEST(bson, raw_rejects_embedded_nul_keys_at_raw_boundary_and_preserves_valid) {
  for (const char* bad_json : {
           R"({"a\u0000b":2})",
           R"({"a":1,"a\u0000b":2})",
           R"({"outer":{"a\u0000b":2}})",
           R"({"a\u0000b":null})",
           R"({"a\u0000b":{"x":1}})",
           R"({"a\u0000b":[1,2]})",
       }) {
    const auto raw = rfl::json::Raw::from_string(bad_json).value();
    bool threw_raw_guard = false;
    try {
      (void)rfl::bson::write(raw);
    } catch (const std::exception& e) {
      threw_raw_guard =
          std::string(e.what()).find("embedded NUL") != std::string::npos;
    }
    EXPECT_TRUE(threw_raw_guard)
        << "Expected Raw-boundary embedded NUL rejection for: " << bad_json;
  }

  // Ordinary keys and literal "\\u0000" text succeed cleanly on BSON.
  {
    const auto raw =
        rfl::json::Raw::from_string(
            R"({"alpha":1,"a\\u0000b":2,"nested":{"ok":3}})")
            .value();
    const auto buf = rfl::bson::write(raw);
    const auto g = rfl::bson::read<rfl::Generic>(buf);
    ASSERT_TRUE(g.has_value()) << g.error().what();
    const auto obj = g->to_object().value();
    EXPECT_EQ(obj.get("alpha").value().to_int().value(), 1);
    EXPECT_EQ(obj.get("a\\u0000b").value().to_int().value(), 2);
  }
}

}  // namespace test_bson_raw_nul_keys
