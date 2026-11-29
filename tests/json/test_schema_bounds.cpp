#include <gtest/gtest.h>

#include <cstdint>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <tuple>

namespace test_schema_bounds {

struct BoundedIntegers {
  int8_t i8;
  uint8_t u8;
  int16_t i16;
  uint16_t u16;
  int32_t i32;
  uint32_t u32;
  int64_t i64;
  uint64_t u64;
  rfl::Validator<uint16_t, rfl::Minimum<1>> port;
};

struct WithTuple {
  std::tuple<int, std::string> pair;
};

TEST(json, test_schema_integer_bounds) {
  const auto plain = rfl::json::to_schema<BoundedIntegers>();
  EXPECT_NE(plain.find(R"("u8":{"type":"integer"})"), std::string::npos)
      << plain;

  const auto bounded =
      rfl::json::to_schema<BoundedIntegers, rfl::IntegerBounds>();
  EXPECT_NE(
      bounded.find(R"("i8":{"type":"integer","minimum":-128,"maximum":127})"),
      std::string::npos)
      << bounded;
  EXPECT_NE(bounded.find(R"("u8":{"type":"integer","minimum":0,"maximum":255})"),
            std::string::npos)
      << bounded;
  EXPECT_NE(bounded.find(
                R"("i16":{"type":"integer","minimum":-32768,"maximum":32767})"),
            std::string::npos)
      << bounded;
  EXPECT_NE(
      bounded.find(R"("u16":{"type":"integer","minimum":0,"maximum":65535})"),
      std::string::npos)
      << bounded;
  EXPECT_NE(
      bounded.find(
          R"("i32":{"type":"integer","minimum":-2147483648,"maximum":2147483647})"),
      std::string::npos)
      << bounded;
  EXPECT_NE(
      bounded.find(
          R"("u32":{"type":"integer","minimum":0,"maximum":4294967295})"),
      std::string::npos)
      << bounded;
  EXPECT_NE(
      bounded.find(
          R"("i64":{"type":"integer","minimum":-9223372036854775808,"maximum":9223372036854775807})"),
      std::string::npos)
      << bounded;
  EXPECT_NE(
      bounded.find(
          R"("u64":{"type":"integer","minimum":0,"maximum":18446744073709551615})"),
      std::string::npos)
      << bounded;
  EXPECT_NE(
      bounded.find(
          R"("port":{"allOf":[{"type":"integer","minimum":0,"maximum":65535},{"minimum":1,"type":"integer"}]})"),
      std::string::npos)
      << bounded;
}

TEST(json, test_schema_tuple_bounds_and_nested_processors) {
  const auto plain = rfl::json::to_schema<WithTuple>();
  EXPECT_EQ(plain.find("minItems"), std::string::npos) << plain;

  using Bounds = rfl::Processors<rfl::IntegerBounds, rfl::TupleBounds>;
  const auto schema = rfl::json::to_schema<WithTuple, Bounds>();
  EXPECT_NE(schema.find(R"("minItems":2,"maxItems":2)"), std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("minimum":-2147483648,"maximum":2147483647)"),
            std::string::npos)
      << schema;
}

}  // namespace test_schema_bounds
