#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/msgpack.hpp>
#include <rfl/msgpack/transcode.hpp>
#include <string>
#include <vector>

namespace test_msgpack_transcode_interop {

struct Record {
  std::string name;
  std::int64_t neg_min;
  std::uint64_t pos_max;
  double ratio;
  bool active;
  std::vector<int> scores;
};

struct RawEnvelope {
  std::string kind;
  rfl::json::Raw payload;
};

TEST(MsgPackInterop, TypedMsgpackWriteToTranscodeToJsonRead) {
  const Record src{
      .name = "alpha-café",
      .neg_min = std::numeric_limits<std::int64_t>::min(),
      .pos_max = std::numeric_limits<std::uint64_t>::max(),
      .ratio = 12.25,
      .active = true,
      .scores = {-1, 0, 42, 65536},
  };

  const auto mp_bytes = rfl::msgpack::write(src);
  const auto json_str = rfl::msgpack::native::to_json_string(
      std::span<const std::byte>(reinterpret_cast<const std::byte*>(mp_bytes.data()),
                                 mp_bytes.size()));
  ASSERT_TRUE(json_str.has_value()) << json_str.error().what();

  const auto decoded = rfl::json::read<Record>(*json_str);
  ASSERT_TRUE(decoded.has_value()) << decoded.error().what();
  EXPECT_EQ(decoded->name, src.name);
  EXPECT_EQ(decoded->neg_min, src.neg_min);
  EXPECT_EQ(decoded->pos_max, src.pos_max);
  EXPECT_EQ(decoded->ratio, src.ratio);
  EXPECT_EQ(decoded->active, src.active);
  EXPECT_EQ(decoded->scores, src.scores);
}

TEST(MsgPackInterop, TypedJsonWriteToTranscodeToMsgpackRead) {
  const Record src{
      .name = "beta-\"quoted\"\\ok",
      .neg_min = -9223372036854775807LL,
      .pos_max = 18446744073709551615ULL,
      .ratio = -42.5,
      .active = false,
      .scores = {1, 2, 3},
  };

  const auto json_str = rfl::json::write(src);
  const auto mp_bytes = rfl::msgpack::native::from_json_to_bytes(json_str);
  ASSERT_TRUE(mp_bytes.has_value()) << mp_bytes.error().what();

  const auto decoded = rfl::msgpack::read<Record>(
      reinterpret_cast<const char*>(mp_bytes->data()), mp_bytes->size());
  ASSERT_TRUE(decoded.has_value()) << decoded.error().what();
  EXPECT_EQ(decoded->name, src.name);
  EXPECT_EQ(decoded->neg_min, src.neg_min);
  EXPECT_EQ(decoded->pos_max, src.pos_max);
  EXPECT_EQ(decoded->ratio, src.ratio);
  EXPECT_EQ(decoded->active, src.active);
  EXPECT_EQ(decoded->scores, src.scores);
}

TEST(MsgPackInterop, RawFieldRoundTripsThroughMsgpackWith64BitFidelity) {
  const RawEnvelope env{
      .kind = "telemetry",
      .payload = rfl::json::Raw::from_string(
                     R"({"u64":18446744073709551615,"i64":-9223372036854775808,"arr":[1,true,false,null,"café",{"nested":2.5}]})")
                     .value(),
  };

  const auto mp_bytes = rfl::msgpack::write(env);
  const auto round_tripped = rfl::msgpack::read<RawEnvelope>(mp_bytes);
  ASSERT_TRUE(round_tripped.has_value()) << round_tripped.error().what();
  EXPECT_EQ(round_tripped->kind, "telemetry");
  EXPECT_EQ(
      round_tripped->payload.str(),
      R"({"u64":18446744073709551615,"i64":-9223372036854775808,"arr":[1,true,false,null,"café",{"nested":2.5}]})");
}

TEST(MsgPackInterop, RawRejectsMsgpackBinExtNonStringKeyAndNan) {
  // 1. BIN value (`0xc4 0x02 0xaa 0xbb`)
  {
    const char bin_payload[] = {'\xc4', '\x02', '\xaa', '\xbb'};
    const auto res = rfl::msgpack::read<rfl::json::Raw>(bin_payload, sizeof(bin_payload));
    EXPECT_FALSE(res.has_value());
  }
  // 2. EXT value (`fixext1`: `0xd4 0x05 0x01`)
  {
    const char ext_payload[] = {'\xd4', '\x05', '\x01'};
    const auto res = rfl::msgpack::read<rfl::json::Raw>(ext_payload, sizeof(ext_payload));
    EXPECT_FALSE(res.has_value());
  }
  // 3. Non-string map key (`fixmap(1) { 1: "x" }`: `0x81 0x01 0xa1 'x'`)
  {
    const char int_key_map[] = {'\x81', '\x01', '\xa1', 'x'};
    const auto res = rfl::msgpack::read<rfl::json::Raw>(int_key_map, sizeof(int_key_map));
    EXPECT_FALSE(res.has_value());
  }
  // 4. NaN float64 (`0xcb 0x7f 0xf8 0 0 0 0 0 0`)
  {
    const char nan_payload[] = {'\xcb', '\x7f', '\xf8', '\x00', '\x00',
                                '\x00', '\x00', '\x00', '\x00'};
    const auto res = rfl::msgpack::read<rfl::json::Raw>(nan_payload, sizeof(nan_payload));
    EXPECT_FALSE(res.has_value());
  }
  // 5. Invalid UTF-8 map key (`fixmap(1) { "\xff": 1 }`: `0x81 0xa1 0xff 0x01`)
  //    Must return clean rfl::Error on both root and nested Raw (B-P0-2/SIMP-89).
  {
    const char bad_key_map[] = {'\x81', '\xa1', '\xff', '\x01'};
    const auto res =
        rfl::msgpack::read<rfl::json::Raw>(bad_key_map, sizeof(bad_key_map));
    EXPECT_FALSE(res.has_value());
  }
  {
    // fixmap(2) { "kind": "x", "payload": { "\xff": 1 } }
    const char nested_bad_key[] = {
        '\x82', '\xa4', 'k', 'i', 'n', 'd', '\xa1', 'x',
        '\xa7', 'p', 'a', 'y', 'l', 'o', 'a', 'd',
        '\x81', '\xa1', '\xff', '\x01'};
    const auto res = rfl::msgpack::read<RawEnvelope>(nested_bad_key,
                                                     sizeof(nested_bad_key));
    EXPECT_FALSE(res.has_value());
  }
}

}  // namespace test_msgpack_transcode_interop
