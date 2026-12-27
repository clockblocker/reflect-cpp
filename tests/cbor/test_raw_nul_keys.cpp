#include <gtest/gtest.h>

#include <rfl/Generic.hpp>
#include <rfl/cbor.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_cbor_raw_nul_keys {

TEST(cbor, raw_preserves_embedded_nul_keys_verbatim) {
  const auto raw =
      rfl::json::Raw::from_string(
          R"({"a":1,"a\u0000b":2,"nested":{"x\u0000y":3}})")
          .value();
  const auto buf = rfl::cbor::write(raw);
  const auto g = rfl::cbor::read<rfl::Generic>(buf);
  ASSERT_TRUE(g.has_value()) << g.error().what();
  EXPECT_EQ(rfl::json::write(*g),
            R"({"a":1,"a\u0000b":2,"nested":{"x\u0000y":3}})");
}

}  // namespace test_cbor_raw_nul_keys
