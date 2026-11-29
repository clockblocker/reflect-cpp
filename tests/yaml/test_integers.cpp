#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <rfl/yaml.hpp>
#include <string_view>
#include <vector>

namespace test_yaml_integers {

using namespace std::string_view_literals;

template <class T>
struct Holder {
  T value;
};

template <class T>
void expect_round_trip(const T _val) {
  const auto yaml = rfl::yaml::write(Holder<T>{.value = _val});
  const auto parsed = rfl::yaml::read<Holder<T>>(yaml);
  ASSERT_TRUE(parsed.has_value())
      << "yaml='" << yaml << "' error='" << parsed.error().what() << "'";
  EXPECT_EQ(parsed->value, _val);
}

TEST(yaml, test_negative_to_unsigned_rejected) {
  EXPECT_FALSE(rfl::yaml::read<Holder<uint8_t>>("value: -1\n"sv).has_value());
  EXPECT_FALSE(rfl::yaml::read<Holder<uint16_t>>("value: -1\n"sv).has_value());
  EXPECT_FALSE(rfl::yaml::read<Holder<uint32_t>>("value: -1\n"sv).has_value());
  EXPECT_FALSE(rfl::yaml::read<Holder<uint64_t>>("value: -1\n"sv).has_value());
  EXPECT_FALSE(
      rfl::yaml::read<Holder<uint64_t>>("value: \"-1\"\n"sv).has_value());
  EXPECT_FALSE(
      rfl::yaml::read<Holder<uint64_t>>("value: \" -1\"\n"sv).has_value());
  EXPECT_FALSE(rfl::yaml::read<Holder<uint32_t>>("value: -0\n"sv).has_value());
  EXPECT_FALSE(
      rfl::yaml::read<Holder<uint32_t>>("value: -0x0\n"sv).has_value());
  EXPECT_FALSE(
      rfl::yaml::read<Holder<uint32_t>>("value: -0x1\n"sv).has_value());
}

TEST(yaml, test_non_scalar_and_char_integers) {
  // Non-scalar nodes must fail cleanly for both signed and unsigned targets.
  EXPECT_FALSE(rfl::yaml::read<Holder<uint32_t>>("value: [1]\n"sv).has_value());
  EXPECT_FALSE(
      rfl::yaml::read<Holder<uint32_t>>("value: {a: 1}\n"sv).has_value());
  EXPECT_FALSE(rfl::yaml::read<Holder<uint32_t>>("value: null\n"sv).has_value());
  EXPECT_FALSE(rfl::yaml::read<Holder<int32_t>>("value: [1]\n"sv).has_value());
  EXPECT_FALSE(
      rfl::yaml::read<Holder<int32_t>>("value: {a: 1}\n"sv).has_value());
  EXPECT_FALSE(rfl::yaml::read<Holder<int32_t>>("value: null\n"sv).has_value());

  // Leading '+' remains accepted for both unsigned and signed scalars.
  const auto plus_u32 = rfl::yaml::read<Holder<uint32_t>>("value: +42\n"sv);
  ASSERT_TRUE(plus_u32.has_value());
  EXPECT_EQ(plus_u32->value, 42U);
  const auto plus_i32 = rfl::yaml::read<Holder<int32_t>>("value: +42\n"sv);
  ASSERT_TRUE(plus_i32.has_value());
  EXPECT_EQ(plus_i32->value, 42);

  // signed char / unsigned char / char bounds.
  EXPECT_FALSE(
      rfl::yaml::read<Holder<signed char>>("value: -129\n"sv).has_value());
  EXPECT_FALSE(
      rfl::yaml::read<Holder<signed char>>("value: 128\n"sv).has_value());
  const auto sc = rfl::yaml::read<Holder<signed char>>("value: -128\n"sv);
  ASSERT_TRUE(sc.has_value());
  EXPECT_EQ(sc->value, static_cast<signed char>(-128));

  EXPECT_FALSE(
      rfl::yaml::read<Holder<unsigned char>>("value: -1\n"sv).has_value());
  EXPECT_FALSE(
      rfl::yaml::read<Holder<unsigned char>>("value: 256\n"sv).has_value());
  const auto uc = rfl::yaml::read<Holder<unsigned char>>("value: 255\n"sv);
  ASSERT_TRUE(uc.has_value());
  EXPECT_EQ(uc->value, static_cast<unsigned char>(255));

  const auto ch = rfl::yaml::read<Holder<char>>("value: 65\n"sv);
  ASSERT_TRUE(ch.has_value());
  EXPECT_EQ(ch->value, static_cast<char>(65));
}

TEST(yaml, test_integer_round_trip) {
  expect_round_trip<int8_t>(std::numeric_limits<int8_t>::min());
  expect_round_trip<int8_t>(std::numeric_limits<int8_t>::max());
  expect_round_trip<uint8_t>(0);
  expect_round_trip<uint8_t>(std::numeric_limits<uint8_t>::max());
  expect_round_trip<int16_t>(std::numeric_limits<int16_t>::min());
  expect_round_trip<int16_t>(std::numeric_limits<int16_t>::max());
  expect_round_trip<uint16_t>(std::numeric_limits<uint16_t>::max());
  expect_round_trip<int32_t>(std::numeric_limits<int32_t>::min());
  expect_round_trip<int32_t>(std::numeric_limits<int32_t>::max());
  expect_round_trip<uint32_t>(std::numeric_limits<uint32_t>::max());
  expect_round_trip<int64_t>(std::numeric_limits<int64_t>::min());
  expect_round_trip<int64_t>(std::numeric_limits<int64_t>::max());
  expect_round_trip<uint64_t>(0);
  expect_round_trip<uint64_t>(9223372036854775808ULL);
  expect_round_trip<uint64_t>(std::numeric_limits<uint64_t>::max());

  // Sequence elements exercise Writer::insert_value(const T&).
  const std::vector<uint64_t> seq{0ULL, 9223372036854775808ULL,
                                  std::numeric_limits<uint64_t>::max()};
  const auto seq_yaml = rfl::yaml::write(seq);
  const auto seq_parsed = rfl::yaml::read<std::vector<uint64_t>>(seq_yaml);
  ASSERT_TRUE(seq_parsed.has_value())
      << "yaml='" << seq_yaml << "' error='" << seq_parsed.error().what()
      << "'";
  EXPECT_EQ(*seq_parsed, seq);
}

TEST(yaml, test_narrow_integer_bounds) {
  // int8_t [-128, 127]
  EXPECT_FALSE(rfl::yaml::read<Holder<int8_t>>("value: -129\n"sv).has_value());
  EXPECT_FALSE(rfl::yaml::read<Holder<int8_t>>("value: 128\n"sv).has_value());
  const auto min_i8 = rfl::yaml::read<Holder<int8_t>>("value: -128\n"sv);
  ASSERT_TRUE(min_i8.has_value());
  EXPECT_EQ(min_i8->value, std::numeric_limits<int8_t>::min());
  const auto max_i8 = rfl::yaml::read<Holder<int8_t>>("value: 127\n"sv);
  ASSERT_TRUE(max_i8.has_value());
  EXPECT_EQ(max_i8->value, std::numeric_limits<int8_t>::max());

  // uint8_t [0, 255]
  EXPECT_FALSE(rfl::yaml::read<Holder<uint8_t>>("value: 256\n"sv).has_value());
  EXPECT_FALSE(
      rfl::yaml::read<Holder<uint8_t>>("value: 0x100\n"sv).has_value());
  const auto max_u8 = rfl::yaml::read<Holder<uint8_t>>("value: 255\n"sv);
  ASSERT_TRUE(max_u8.has_value());
  EXPECT_EQ(max_u8->value, std::numeric_limits<uint8_t>::max());

  // int16_t [-32768, 32767]
  EXPECT_FALSE(
      rfl::yaml::read<Holder<int16_t>>("value: -32769\n"sv).has_value());
  EXPECT_FALSE(
      rfl::yaml::read<Holder<int16_t>>("value: 32768\n"sv).has_value());
  const auto min_i16 = rfl::yaml::read<Holder<int16_t>>("value: -32768\n"sv);
  ASSERT_TRUE(min_i16.has_value());
  EXPECT_EQ(min_i16->value, std::numeric_limits<int16_t>::min());
  const auto max_i16 = rfl::yaml::read<Holder<int16_t>>("value: 32767\n"sv);
  ASSERT_TRUE(max_i16.has_value());
  EXPECT_EQ(max_i16->value, std::numeric_limits<int16_t>::max());

  // uint16_t [0, 65535]
  EXPECT_FALSE(
      rfl::yaml::read<Holder<uint16_t>>("value: 65536\n"sv).has_value());
  const auto max_u16 = rfl::yaml::read<Holder<uint16_t>>("value: 65535\n"sv);
  ASSERT_TRUE(max_u16.has_value());
  EXPECT_EQ(max_u16->value, std::numeric_limits<uint16_t>::max());

  // int32_t [-2147483648, 2147483647]
  EXPECT_FALSE(
      rfl::yaml::read<Holder<int32_t>>("value: -2147483649\n"sv).has_value());
  EXPECT_FALSE(
      rfl::yaml::read<Holder<int32_t>>("value: 2147483648\n"sv).has_value());
  const auto min_i32 =
      rfl::yaml::read<Holder<int32_t>>("value: -2147483648\n"sv);
  ASSERT_TRUE(min_i32.has_value());
  EXPECT_EQ(min_i32->value, std::numeric_limits<int32_t>::min());
  const auto max_i32 =
      rfl::yaml::read<Holder<int32_t>>("value: 2147483647\n"sv);
  ASSERT_TRUE(max_i32.has_value());
  EXPECT_EQ(max_i32->value, std::numeric_limits<int32_t>::max());

  // uint32_t [0, 4294967295]
  EXPECT_FALSE(
      rfl::yaml::read<Holder<uint32_t>>("value: 4294967296\n"sv).has_value());
  const auto max_u32 =
      rfl::yaml::read<Holder<uint32_t>>("value: 4294967295\n"sv);
  ASSERT_TRUE(max_u32.has_value());
  EXPECT_EQ(max_u32->value, std::numeric_limits<uint32_t>::max());
}

TEST(yaml, test_64bit_integer_bounds_and_literals) {
  // uint64_t values above INT64_MAX must succeed.
  const auto above_i64 =
      rfl::yaml::read<Holder<uint64_t>>("value: 9223372036854775808\n"sv);
  ASSERT_TRUE(above_i64.has_value());
  EXPECT_EQ(above_i64->value, 9223372036854775808ULL);

  const auto max_u64 =
      rfl::yaml::read<Holder<uint64_t>>("value: 18446744073709551615\n"sv);
  ASSERT_TRUE(max_u64.has_value());
  EXPECT_EQ(max_u64->value, std::numeric_limits<uint64_t>::max());

  // Overflow past UINT64_MAX must fail.
  EXPECT_FALSE(
      rfl::yaml::read<Holder<uint64_t>>("value: 18446744073709551616\n"sv)
          .has_value());

  // int64_t boundary values and overflow/underflow.
  const auto max_i64 =
      rfl::yaml::read<Holder<int64_t>>("value: 9223372036854775807\n"sv);
  ASSERT_TRUE(max_i64.has_value());
  EXPECT_EQ(max_i64->value, std::numeric_limits<int64_t>::max());

  const auto min_i64 =
      rfl::yaml::read<Holder<int64_t>>("value: -9223372036854775808\n"sv);
  ASSERT_TRUE(min_i64.has_value());
  EXPECT_EQ(min_i64->value, std::numeric_limits<int64_t>::min());

  EXPECT_FALSE(
      rfl::yaml::read<Holder<int64_t>>("value: 9223372036854775808\n"sv)
          .has_value());
  EXPECT_FALSE(
      rfl::yaml::read<Holder<int64_t>>("value: -9223372036854775809\n"sv)
          .has_value());

  // Hex, octal, and bool remain intact.
  const auto hex_u8 = rfl::yaml::read<Holder<uint8_t>>("value: 0xff\n"sv);
  ASSERT_TRUE(hex_u8.has_value());
  EXPECT_EQ(hex_u8->value, 255);

  const auto oct_u16 = rfl::yaml::read<Holder<uint16_t>>("value: 0755\n"sv);
  ASSERT_TRUE(oct_u16.has_value());
  EXPECT_EQ(oct_u16->value, 493);

  const auto bool_val = rfl::yaml::read<Holder<bool>>("value: true\n"sv);
  ASSERT_TRUE(bool_val.has_value());
  EXPECT_TRUE(bool_val->value);
}

}  // namespace test_yaml_integers
