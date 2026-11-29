#include <gtest/gtest.h>

#include <cstdint>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_integer_bounds_schema {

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

struct CharacterFields {
  char c;
  char16_t c16;
  char32_t c32;
  int8_t s8;
  uint8_t u8;
};

TEST(json, test_schema_integer_bounds_processor) {
  // Without IntegerBounds, plain integers have no minimum/maximum.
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
  // Validated integer combines width bounds and validator via allOf.
  EXPECT_NE(
      bounded.find(
          R"("port":{"allOf":[{"type":"integer","minimum":0,"maximum":65535},{"minimum":1,"type":"integer"}]})"),
      std::string::npos)
      << bounded;
}

TEST(json, test_schema_integer_bounds_excludes_char_types) {
  static_assert(!rfl::parsing::is_bounded_integer_v<bool>);
  static_assert(!rfl::parsing::is_bounded_integer_v<char>);
  static_assert(!rfl::parsing::is_bounded_integer_v<const char>);
  static_assert(!rfl::parsing::is_bounded_integer_v<wchar_t>);
  static_assert(!rfl::parsing::is_bounded_integer_v<char8_t>);
  static_assert(!rfl::parsing::is_bounded_integer_v<char16_t>);
  static_assert(!rfl::parsing::is_bounded_integer_v<char32_t>);
  static_assert(rfl::parsing::is_bounded_integer_v<int8_t>);
  static_assert(rfl::parsing::is_bounded_integer_v<uint8_t>);
  static_assert(rfl::parsing::is_bounded_integer_v<signed char>);
  static_assert(rfl::parsing::is_bounded_integer_v<unsigned char>);

  const auto schema =
      rfl::json::to_schema<CharacterFields, rfl::IntegerBounds>();
  // Character types have platform-dependent signedness (e.g. char on x86_64 vs
  // ARM64), so IntegerBounds must not emit minimum/maximum for them.
  EXPECT_NE(schema.find(R"("c":{"type":"integer"})"), std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("c16":{"type":"integer"})"), std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("c32":{"type":"integer"})"), std::string::npos)
      << schema;
  EXPECT_NE(
      schema.find(R"("s8":{"type":"integer","minimum":-128,"maximum":127})"),
      std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("u8":{"type":"integer","minimum":0,"maximum":255})"),
            std::string::npos)
      << schema;

  struct AnnotatedPort {
    rfl::DefaultVal<rfl::Description<"Listen port", std::uint16_t>> port = 8080;
  };
  const auto annotated =
      rfl::json::to_schema<AnnotatedPort, rfl::IntegerBounds>();
  EXPECT_NE(annotated.find(R"("description":"Listen port")"), std::string::npos)
      << annotated;
  EXPECT_NE(annotated.find(R"("default":8080)"), std::string::npos)
      << annotated;
  EXPECT_NE(annotated.find(R"("minimum":0,"maximum":65535)"), std::string::npos)
      << annotated;
}

}  // namespace test_integer_bounds_schema
