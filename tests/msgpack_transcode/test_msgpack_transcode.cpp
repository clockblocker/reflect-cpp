#include <rfl/msgpack/transcode.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace test_msgpack_transcode {

namespace mp = rfl::msgpack::native;

std::vector<std::byte> bytes_of(const std::initializer_list<unsigned int> _xs) {
  std::vector<std::byte> out;
  out.reserve(_xs.size());
  for (const unsigned int x : _xs) {
    out.push_back(static_cast<std::byte>(x & 0xffU));
  }
  return out;
}

template <class T>
void expect_err(const rfl::Result<T>& _res, const char* _ctx) {
  EXPECT_FALSE(_res.has_value()) << "Expected failure for: " << _ctx;
  if (!_res.has_value()) {
    EXPECT_FALSE(_res.error().what().empty())
        << "Expected non-empty error diagnostic for: " << _ctx;
  }
}

TEST(MsgPackTranscodeTest, ScalarsNumericBoundariesAndRoundTrip) {
  const std::string edge_json =
      R"({"u64":18446744073709551615,"i64max":9223372036854775807,)"
      R"("i64min":-9223372036854775808,"i32min":-2147483648,)"
      R"("i32prev":-2147483649,"i16min":-32768,"i16prev":-32769,)"
      R"("i8min":-128,"i8prev":-129,"n33":-33,"n32":-32,"n1":-1,)"
      R"("z":0,"p63":63,"p64":64,"p127":127,"u8lo":128,"u8hi":255,)"
      R"("u16lo":256,"u16hi":65535,"u32lo":65536,"u32hi":4294967295,)"
      R"("u64lo":4294967296,)"
      R"("f0":0.0,"fn0":-0.0,"f1":1.0,"f1920":1920.0,"fneg":-42.0,)"
      R"("ffrac":12.25,"t":true,"f":false,"n":null,)"
      R"("empty_s":"","empty_a":[],"empty_o":{},)"
      R"("esc":"a\"b\\c\bd\fe\nf\rg\th\u0000\u001F",)"
      R"("utf8":"héllo 世界 🚀","k\"\\n":"v"})";

  const auto enc_str = mp::from_json_to_string(edge_json);
  ASSERT_TRUE(enc_str.has_value()) << enc_str.error().what();
  const auto dec_str = mp::to_json_string(*enc_str);
  ASSERT_TRUE(dec_str.has_value()) << dec_str.error().what();
  EXPECT_EQ(*dec_str, edge_json);

  // Byte-vector and span overloads match string overloads byte-for-byte.
  const auto enc_bytes = mp::from_json_to_bytes(edge_json);
  ASSERT_TRUE(enc_bytes.has_value()) << enc_bytes.error().what();
  ASSERT_EQ(enc_bytes->size(), enc_str->size());
  EXPECT_EQ(std::memcmp(enc_bytes->data(), enc_str->data(), enc_str->size()), 0);
  const auto dec_span =
      mp::to_json_string(std::span<const std::byte>(*enc_bytes));
  ASSERT_TRUE(dec_span.has_value()) << dec_span.error().what();
  EXPECT_EQ(*dec_span, edge_json);

  // Canonical shortest wire encodings on key boundaries.
  EXPECT_EQ(*mp::from_json_to_bytes("0"), bytes_of({0x00}));
  EXPECT_EQ(*mp::from_json_to_bytes("-0"), bytes_of({0x00}));
  EXPECT_EQ(*mp::from_json_to_bytes("127"), bytes_of({0x7f}));
  EXPECT_EQ(*mp::from_json_to_bytes("128"), bytes_of({0xcc, 0x80}));
  EXPECT_EQ(*mp::from_json_to_bytes("255"), bytes_of({0xcc, 0xff}));
  EXPECT_EQ(*mp::from_json_to_bytes("256"), bytes_of({0xcd, 0x01, 0x00}));
  EXPECT_EQ(*mp::from_json_to_bytes("-1"), bytes_of({0xff}));
  EXPECT_EQ(*mp::from_json_to_bytes("-32"), bytes_of({0xe0}));
  EXPECT_EQ(*mp::from_json_to_bytes("-33"), bytes_of({0xd0, 0xdf}));
  EXPECT_EQ(*mp::from_json_to_bytes("-128"), bytes_of({0xd0, 0x80}));
  EXPECT_EQ(*mp::from_json_to_bytes("-129"), bytes_of({0xd1, 0xff, 0x7f}));
  EXPECT_EQ(*mp::from_json_to_bytes("-9223372036854775808"),
            bytes_of({0xd3, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}));
  EXPECT_EQ(*mp::from_json_to_bytes("18446744073709551615"),
            bytes_of({0xcf, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}));

  // Integer > UINT64_MAX widens to IEEE-754 float64.
  const auto above_u64 = mp::from_json_to_bytes("18446744073709551616");
  ASSERT_TRUE(above_u64.has_value()) << above_u64.error().what();
  ASSERT_EQ(above_u64->size(), 9U);
  EXPECT_EQ((*above_u64)[0], std::byte{0xcb});

  // Non-canonical MessagePack integer encodings decode cleanly.
  EXPECT_EQ(*mp::to_json_string(bytes_of(
                {0xcf, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00})),
            "0");
  EXPECT_EQ(*mp::to_json_string(bytes_of(
                {0xd3, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff})),
            "-1");
  EXPECT_EQ(*mp::to_json_string(bytes_of({0xd0, 0x05})), "5");
  EXPECT_EQ(*mp::to_json_string(bytes_of({0xcd, 0x00, 0x2a})), "42");

  // float32 preserves `.0` on integral floats and sign on -0.0.
  EXPECT_EQ(*mp::to_json_string(bytes_of({0xca, 0x3f, 0x80, 0x00, 0x00})),
            "1.0");
  EXPECT_EQ(*mp::to_json_string(bytes_of({0xca, 0x00, 0x00, 0x00, 0x00})),
            "0.0");
  EXPECT_EQ(*mp::to_json_string(bytes_of({0xca, 0x80, 0x00, 0x00, 0x00})),
            "-0.0");
  EXPECT_EQ(*mp::to_json_string(bytes_of({0xca, 0xc2, 0x28, 0x00, 0x00})),
            "-42.0");
}

TEST(MsgPackTranscodeTest, LargeContainersStringSizesAndBufferSpill) {
  // >15 array items, >15 map entries, >255 B strings, and >4 KiB total output
  // to exercise large buffer growth in both directions.
  std::string big_json = "{\"items\":[";
  for (int i = 0; i < 64; ++i) {
    if (i > 0) big_json += ",";
    big_json += "{\"idx\":" + std::to_string(i) + ",\"blob\":\"" +
                std::string(300, static_cast<char>('a' + (i % 26))) + "\"}";
  }
  big_json += "],\"wide\":{";
  for (int i = 0; i < 32; ++i) {
    if (i > 0) big_json += ",";
    big_json += "\"k" + std::to_string(i) + "\":" + std::to_string(i * 1000);
  }
  big_json += "}}";

  const auto big_mp = mp::from_json_to_string(big_json);
  ASSERT_TRUE(big_mp.has_value()) << big_mp.error().what();
  const auto big_rt = mp::to_json_string(*big_mp);
  ASSERT_TRUE(big_rt.has_value()) << big_rt.error().what();
  EXPECT_EQ(*big_rt, big_json);

  // str32 (65536 bytes): verifies 0xdb encode and decode.
  const std::string huge_str = "\"" + std::string(65536, 'x') + "\"";
  const auto huge_mp = mp::from_json_to_bytes(huge_str);
  ASSERT_TRUE(huge_mp.has_value()) << huge_mp.error().what();
  ASSERT_EQ(huge_mp->size(), 5U + 65536U);
  EXPECT_EQ((*huge_mp)[0], std::byte{0xdb});
  const auto huge_rt = mp::to_json_string(std::span<const std::byte>(*huge_mp));
  ASSERT_TRUE(huge_rt.has_value()) << huge_rt.error().what();
  EXPECT_EQ(*huge_rt, huge_str);

  // array32 and map32 wire headers with valid small element counts.
  const auto arr32 = bytes_of({0xdd, 0x00, 0x00, 0x00, 0x02, 0x01, 0x02});
  EXPECT_EQ(*mp::to_json_string(arr32), "[1,2]");

  const auto map32 =
      bytes_of({0xdf, 0x00, 0x00, 0x00, 0x01, 0xa1, 'k', 0x2a});
  EXPECT_EQ(*mp::to_json_string(map32), R"({"k":42})");

  // Long string (>32 bytes ASCII prefix followed by multi-byte UTF-8) exercises
  // the 8-byte SWAR ASCII prefix scan + UTF-8 tail validator.
  const std::string swar_json =
      "\"" + std::string(40, 'a') + "héllo🚀" + std::string(16, 'z') + "\"";
  const auto swar_mp = mp::from_json_to_string(swar_json);
  ASSERT_TRUE(swar_mp.has_value()) << swar_mp.error().what();
  const auto swar_rt = mp::to_json_string(*swar_mp);
  ASSERT_TRUE(swar_rt.has_value()) << swar_rt.error().what();
  EXPECT_EQ(*swar_rt, swar_json);
}

TEST(MsgPackTranscodeTest, NonFiniteFloatsRejected) {
  // float32 +Inf, -Inf, qNaN, sNaN
  expect_err(mp::to_json_string(bytes_of({0xca, 0x7f, 0x80, 0x00, 0x00})),
             "float32 +Inf");
  expect_err(mp::to_json_string(bytes_of({0xca, 0xff, 0x80, 0x00, 0x00})),
             "float32 -Inf");
  expect_err(mp::to_json_string(bytes_of({0xca, 0x7f, 0xc0, 0x00, 0x00})),
             "float32 qNaN");
  expect_err(mp::to_json_string(bytes_of({0xca, 0x7f, 0x80, 0x00, 0x01})),
             "float32 sNaN");

  // float64 +Inf, -Inf, qNaN, -qNaN
  expect_err(mp::to_json_string(bytes_of(
                 {0xcb, 0x7f, 0xf0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00})),
             "float64 +Inf");
  expect_err(mp::to_json_string(bytes_of(
                 {0xcb, 0xff, 0xf0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00})),
             "float64 -Inf");
  expect_err(mp::to_json_string(bytes_of(
                 {0xcb, 0x7f, 0xf8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00})),
             "float64 qNaN");
  expect_err(mp::to_json_string(bytes_of(
                 {0xcb, 0xff, 0xf8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00})),
             "float64 -qNaN");

  // JSON non-finite / overflow numbers
  expect_err(mp::from_json_to_string("1e400"), "JSON 1e400");
  expect_err(mp::from_json_to_string("-1e400"), "JSON -1e400");
  expect_err(mp::from_json_to_string("NaN"), "JSON NaN");
  expect_err(mp::from_json_to_string("Infinity"), "JSON Infinity");
}

TEST(MsgPackTranscodeTest, DepthLimitsAndDosNesting) {
  // Exact array depth boundary: 128 passes, 129 fails in both directions.
  std::string d128_mp(128, '\x91');
  d128_mp.push_back('\x01');
  EXPECT_TRUE(mp::to_json_string(d128_mp, 128).has_value());

  std::string d129_mp(129, '\x91');
  d129_mp.push_back('\x01');
  expect_err(mp::to_json_string(d129_mp, 128), "MP array depth 129 > 128");

  const std::string d128_j =
      std::string(128, '[') + "1" + std::string(128, ']');
  const std::string d129_j =
      std::string(129, '[') + "1" + std::string(129, ']');
  EXPECT_TRUE(mp::from_json_to_string(d128_j, 128).has_value());
  expect_err(mp::from_json_to_string(d129_j, 128),
             "JSON array depth 129 > 128");

  // Exact object depth boundary: 16 passes, 17 fails in both directions.
  auto make_nested_obj_json = [](const int _n) {
    std::string s;
    for (int i = 0; i < _n; ++i) s += R"({"a":)";
    s += "1";
    for (int i = 0; i < _n; ++i) s += "}";
    return s;
  };
  const auto obj16_mp = mp::from_json_to_string(make_nested_obj_json(16), 16);
  ASSERT_TRUE(obj16_mp.has_value()) << obj16_mp.error().what();
  EXPECT_TRUE(mp::to_json_string(*obj16_mp, 16).has_value());
  expect_err(mp::to_json_string(*obj16_mp, 15), "MP object depth 16 > 15");
  expect_err(mp::from_json_to_string(make_nested_obj_json(17), 16),
             "JSON object depth 17 > 16");

  // Clamping: <= 0 clamps to 1, > 1024 clamps to 1024.
  EXPECT_TRUE(mp::from_json_to_string("[1]", 0).has_value());
  expect_err(mp::from_json_to_string("[[1]]", 0), "clamped depth 1 JSON");
  EXPECT_TRUE(mp::to_json_string(bytes_of({0x91, 0x01}), -5).has_value());
  expect_err(mp::to_json_string(bytes_of({0x91, 0x91, 0x01}), -5),
             "clamped depth 1 MP");

  // DoS deep nesting (4096 levels): cleanly rejected without stack overflow.
  std::string dos_mp(4096, '\x91');
  dos_mp.push_back('\x01');
  expect_err(mp::to_json_string(dos_mp), "DoS 4096 MP arrays");
  expect_err(mp::to_json_string(dos_mp, 10000),
             "DoS 4096 MP arrays clamped to 1024");

  const std::string dos_j =
      std::string(4096, '[') + "1" + std::string(4096, ']');
  expect_err(mp::from_json_to_string(dos_j), "DoS 4096 JSON arrays");
  expect_err(mp::from_json_to_bytes(dos_j, 10000),
             "DoS 4096 JSON arrays clamped to 1024");
}

TEST(MsgPackTranscodeTest, Utf8AndNonStringMapKeysRejected) {
  // Invalid UTF-8 in MessagePack string values:
  expect_err(mp::to_json_string(bytes_of({0xa2, 0xff, 0xfe})), "0xff 0xfe");
  expect_err(mp::to_json_string(bytes_of({0xa3, 0xed, 0xa0, 0x80})),
             "UTF-8 surrogate U+D800");
  expect_err(mp::to_json_string(bytes_of({0xa3, 0xed, 0xbf, 0xbf})),
             "UTF-8 surrogate U+DFFF");
  expect_err(mp::to_json_string(bytes_of({0xa2, 0xc0, 0xaf})),
             "overlong 2-byte '/'");
  expect_err(mp::to_json_string(bytes_of({0xa3, 0xe0, 0x80, 0xaf})),
             "overlong 3-byte '/'");
  expect_err(mp::to_json_string(bytes_of({0xa4, 0xf0, 0x80, 0x80, 0xaf})),
             "overlong 4-byte '/'");
  expect_err(mp::to_json_string(bytes_of({0xa4, 0xf4, 0x90, 0x80, 0x80})),
             "codepoint > U+10FFFF");
  expect_err(mp::to_json_string(bytes_of({0xa2, 0xe2, 0x82})),
             "truncated 3-byte UTF-8");
  expect_err(mp::to_json_string(bytes_of({0xa3, 0xf0, 0x9f, 0x9a})),
             "truncated 4-byte UTF-8");

  // Invalid UTF-8 after >8 clean ASCII bytes (SWAR loop exit path).
  std::vector<std::byte> swar_bad = {std::byte{0xaa}};
  for (int i = 0; i < 8; ++i) swar_bad.push_back(std::byte{'a'});
  swar_bad.push_back(std::byte{0xff});
  swar_bad.push_back(std::byte{0xfe});
  expect_err(mp::to_json_string(swar_bad), "SWAR invalid UTF-8 tail");

  // Invalid UTF-8 in MessagePack map keys (fixstr and str8).
  expect_err(mp::to_json_string(bytes_of({0x81, 0xa2, 0xff, 0xfe, 0x01})),
             "invalid UTF-8 fixstr map key");
  expect_err(
      mp::to_json_string(bytes_of({0x81, 0xd9, 0x02, 0xc0, 0xaf, 0x01})),
      "invalid UTF-8 str8 map key");

  // Non-string map keys (int, nil, bool, array, map).
  expect_err(mp::to_json_string(bytes_of({0x81, 0x01, 0x02})), "int map key");
  expect_err(mp::to_json_string(bytes_of({0x81, 0xff, 0x02})),
             "neg fixint map key");
  expect_err(mp::to_json_string(bytes_of({0x81, 0xc0, 0x02})), "nil map key");
  expect_err(mp::to_json_string(bytes_of({0x81, 0xc3, 0x02})), "bool map key");
  expect_err(mp::to_json_string(bytes_of({0x81, 0x90, 0x02})), "array map key");
  expect_err(mp::to_json_string(bytes_of({0x81, 0x80, 0x02})), "map map key");

  // Invalid UTF-8 / lone surrogate in JSON inputs.
  expect_err(mp::from_json_to_string(R"("\uD800")"), "JSON lone surrogate");
  expect_err(mp::from_json_to_string(std::string("\"\xff\"", 3)),
             "JSON raw invalid UTF-8");
  expect_err(mp::from_json_to_string(std::string("{\"\xff\":1}", 7)),
             "JSON raw invalid UTF-8 key");
}

TEST(MsgPackTranscodeTest, MalformedTruncatedAndDisallowedFramesRejected) {
  // Empty, trailing, reserved 0xc1.
  expect_err(mp::to_json_string(std::string_view("")), "empty MP");
  expect_err(mp::to_json_string(bytes_of({0x01, 0x02})), "trailing byte");
  expect_err(mp::to_json_string(bytes_of({0x80, 0x00})),
             "trailing byte after map");
  expect_err(mp::to_json_string(bytes_of({0xc1})), "reserved 0xc1");

  // All bin and ext types rejected by default.
  expect_err(mp::to_json_string(bytes_of({0xc4, 0x01, 0xaa})), "bin8");
  expect_err(mp::to_json_string(bytes_of({0xc5, 0x00, 0x01, 0xaa})), "bin16");
  expect_err(mp::to_json_string(bytes_of({0xc6, 0x00, 0x00, 0x00, 0x01, 0xaa})),
             "bin32");
  expect_err(mp::to_json_string(bytes_of({0xc7, 0x01, 0x01, 0xaa})), "ext8");
  expect_err(mp::to_json_string(bytes_of({0xc8, 0x00, 0x01, 0x01, 0xaa})),
             "ext16");
  expect_err(
      mp::to_json_string(bytes_of({0xc9, 0x00, 0x00, 0x00, 0x01, 0x01, 0xaa})),
      "ext32");
  expect_err(mp::to_json_string(bytes_of({0xd4, 0x01, 0x00})), "fixext1");
  expect_err(mp::to_json_string(bytes_of({0xd5, 0x01, 0x00, 0x00})), "fixext2");
  expect_err(mp::to_json_string(bytes_of({0xd6, 0x01, 0, 0, 0, 0})), "fixext4");
  expect_err(mp::to_json_string(bytes_of({0xd7, 0x01, 0, 0, 0, 0, 0, 0, 0, 0})),
             "fixext8");
  expect_err(mp::to_json_string(bytes_of({0xd8, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                          0, 0, 0, 0, 0, 0, 0})),
             "fixext16");

  // Truncated numeric headers.
  expect_err(mp::to_json_string(bytes_of({0xca, 0x3f, 0x80, 0x00})),
             "trunc float32");
  expect_err(
      mp::to_json_string(bytes_of({0xcb, 0x3f, 0xf0, 0, 0, 0, 0, 0})),
      "trunc float64");
  expect_err(mp::to_json_string(bytes_of({0xcc})), "trunc uint8");
  expect_err(mp::to_json_string(bytes_of({0xcd, 0x01})), "trunc uint16");
  expect_err(mp::to_json_string(bytes_of({0xce, 0x01, 0x02, 0x03})),
             "trunc uint32");
  expect_err(mp::to_json_string(bytes_of({0xcf, 1, 2, 3, 4, 5, 6, 7})),
             "trunc uint64");
  expect_err(mp::to_json_string(bytes_of({0xd0})), "trunc int8");
  expect_err(mp::to_json_string(bytes_of({0xd1, 0x80})), "trunc int16");
  expect_err(mp::to_json_string(bytes_of({0xd2, 0x80, 0, 0})), "trunc int32");
  expect_err(mp::to_json_string(bytes_of({0xd3, 0x80, 0, 0, 0, 0, 0, 0})),
             "trunc int64");

  // Truncated strings and containers (including OOM huge counts).
  expect_err(mp::to_json_string(bytes_of({0xa5, 'a', 'b', 'c', 'd'})),
             "trunc fixstr");
  expect_err(mp::to_json_string(bytes_of({0xd9})), "trunc str8 len");
  expect_err(mp::to_json_string(bytes_of({0xd9, 0x05, 'a', 'b'})),
             "trunc str8 body");
  expect_err(mp::to_json_string(bytes_of({0xda, 0x00})), "trunc str16 len");
  expect_err(mp::to_json_string(bytes_of({0xda, 0x00, 0x05, 'a', 'b'})),
             "trunc str16 body");
  expect_err(mp::to_json_string(bytes_of({0xdb, 0x00, 0x00})),
             "trunc str32 len");
  expect_err(
      mp::to_json_string(bytes_of({0xdb, 0x00, 0x00, 0x00, 0x05, 'a'})),
      "trunc str32 body");
  expect_err(mp::to_json_string(bytes_of({0x92, 0x01})), "trunc fixarray");
  expect_err(mp::to_json_string(bytes_of({0xdc, 0x00})), "trunc array16 len");
  expect_err(mp::to_json_string(bytes_of({0xdd, 0x00, 0x00})),
             "trunc array32 len");
  expect_err(mp::to_json_string(bytes_of({0xdd, 0xff, 0xff, 0xff, 0xff})),
             "OOM array32");
  expect_err(mp::to_json_string(bytes_of({0x81})), "trunc fixmap");
  expect_err(mp::to_json_string(bytes_of({0x81, 0xa1, 'a'})),
             "trunc fixmap val");
  expect_err(mp::to_json_string(bytes_of({0x81, 0xd9})),
             "trunc map key str8 len");
  expect_err(mp::to_json_string(bytes_of({0x81, 0xda, 0x00})),
             "trunc map key str16 len");
  expect_err(mp::to_json_string(bytes_of({0x81, 0xdb, 0x00, 0x00})),
             "trunc map key str32 len");
  expect_err(mp::to_json_string(bytes_of({0xde, 0x00})), "trunc map16 len");
  expect_err(mp::to_json_string(bytes_of({0xdf, 0x00, 0x00})),
             "trunc map32 len");
  expect_err(mp::to_json_string(bytes_of({0xdf, 0xff, 0xff, 0xff, 0xff})),
             "OOM map32");

  // Malformed JSON inputs.
  expect_err(mp::from_json_to_string(""), "empty JSON");
  expect_err(mp::from_json_to_string("   "), "whitespace JSON");
  expect_err(mp::from_json_to_string("1 2"), "trailing JSON token");
  expect_err(mp::from_json_to_string("{"), "unterminated JSON obj");
  expect_err(mp::from_json_to_string("[1,]"), "trailing JSON comma");
  expect_err(mp::from_json_to_string("{1:2}"), "non-string JSON key");
}

TEST(MsgPackTranscodeTest, MsgpackrRecordsAndUndefined) {
  // 1. msgpackr record write + 0x40..0x7f fixint collision avoidance.
  const std::string rec_json = R"({"a":64,"b":127,"c":{"d":65,"e":"ok"}})";
  const auto rec_mp = mp::from_json_to_string(
      rec_json, mp::TranscodeWriteOptions{.msgpackr_records = true});
  ASSERT_TRUE(rec_mp.has_value()) << rec_mp.error().what();
  ASSERT_GE(rec_mp->size(), 3U);
  EXPECT_EQ(static_cast<unsigned char>((*rec_mp)[0]), 0xd4U);
  EXPECT_EQ(static_cast<unsigned char>((*rec_mp)[1]), 0x72U);
  EXPECT_EQ(static_cast<unsigned char>((*rec_mp)[2]), 0x40U);

  // Strict default rejects msgpackr records.
  expect_err(mp::to_json_string(*rec_mp), "default rejects msgpackr record");

  // Opt-in decodes nested records losslessly (including inner redefining id 0).
  const auto rec_rt = mp::to_json_string(
      *rec_mp, mp::TranscodeReadOptions{.allow_msgpackr_records = true});
  ASSERT_TRUE(rec_rt.has_value()) << rec_rt.error().what();
  EXPECT_EQ(*rec_rt, rec_json);

  // 2. Repeated record references (`0x40`) + untouched fixint (`0x41` == 65).
  const auto reused_rec = bytes_of({
      0x93,                    // array(3)
      0xd4, 0x72, 0x40,        // record def id=0
      0x92, 0xa1, 'x', 0xa1, 'y',
      0x01, 0x02,              // {"x":1,"y":2}
      0x40, 0x03, 0x04,        // ref id=0 -> {"x":3,"y":4}
      0x41,                    // undefined id=1 -> positive fixint 65
  });
  const auto reused_json = mp::to_json_string(
      reused_rec, mp::TranscodeReadOptions{.allow_msgpackr_records = true});
  ASSERT_TRUE(reused_json.has_value()) << reused_json.error().what();
  EXPECT_EQ(*reused_json, R"([{"x":1,"y":2},{"x":3,"y":4},65])");

  // 3. Extended msgpackr record definition (`0xd5 0x72 <id> <hi>`) + reference.
  const auto ext_rec = bytes_of({
      0x92,
      0xd5, 0x72, 0x40, 0x01,  // extended record id=0, hi=1
      0x91, 0xa1, 'k',
      0x0a,                    // {"k":10}
      0x40, 0x01, 0x14,        // extended ref id=0, hi=1 -> {"k":20}
  });
  const auto ext_json = mp::to_json_string(
      ext_rec, mp::TranscodeReadOptions{.allow_msgpackr_records = true});
  ASSERT_TRUE(ext_json.has_value()) << ext_json.error().what();
  EXPECT_EQ(*ext_json, R"([{"k":10},{"k":20}])");

  // Empty record (0 keys).
  const auto empty_rec = bytes_of({0xd4, 0x72, 0x40, 0x90});
  EXPECT_EQ(*mp::to_json_string(
                empty_rec,
                mp::TranscodeReadOptions{.allow_msgpackr_records = true}),
            "{}");

  // Many nested record definitions growing `key_pool` across vector
  // reallocations (ASan safety check for index-based key lookup).
  std::string nested_recs = "{\"outer\":";
  for (int i = 0; i < 20; ++i) {
    nested_recs += "{\"k" + std::to_string(i) + "\":";
  }
  nested_recs += "7";
  for (int i = 0; i < 20; ++i) {
    nested_recs += ",\"tail" + std::to_string(i) + "\":" + std::to_string(i) +
                   "}";
  }
  nested_recs += ",\"after\":99}";
  const auto nested_mp = mp::from_json_to_string(
      nested_recs, mp::TranscodeWriteOptions{.msgpackr_records = true});
  ASSERT_TRUE(nested_mp.has_value()) << nested_mp.error().what();
  const auto nested_rt = mp::to_json_string(
      *nested_mp, mp::TranscodeReadOptions{.allow_msgpackr_records = true});
  ASSERT_TRUE(nested_rt.has_value()) << nested_rt.error().what();
  EXPECT_EQ(*nested_rt, nested_recs);

  // Malformed msgpackr record frames.
  const mp::TranscodeReadOptions rec_opts{.allow_msgpackr_records = true};
  expect_err(mp::to_json_string(bytes_of({0xd4, 0x72}), rec_opts),
             "trunc fixext1 record");
  expect_err(mp::to_json_string(bytes_of({0xd5, 0x72, 0x40}), rec_opts),
             "trunc fixext2 record");
  expect_err(mp::to_json_string(bytes_of({0xd4, 0x72, 0x40, 0x01}), rec_opts),
             "non-array record keys");
  expect_err(
      mp::to_json_string(bytes_of({0xd4, 0x72, 0x40, 0x91, 0x01, 0x02}),
                         rec_opts),
      "non-string record key");
  expect_err(
      mp::to_json_string(
          bytes_of({0xd4, 0x72, 0x40, 0x91, 0xa2, 0xff, 0xfe, 0x01}), rec_opts),
      "invalid UTF-8 record key");
  expect_err(mp::to_json_string(
                 bytes_of({0xd4, 0x72, 0x40, 0xdd, 0xff, 0xff, 0xff, 0xff}),
                 rec_opts),
             "OOM record key count");
  expect_err(
      mp::to_json_string(bytes_of({0xd4, 0x72, 0x40, 0x92, 0xa1, 'a', 0xa1, 'b',
                                   0x01}),
                         rec_opts),
      "trunc record values");
  expect_err(
      mp::to_json_string(bytes_of({0x92, 0xd5, 0x72, 0x40, 0x01, 0x91, 0xa1,
                                   'k', 0x01, 0x40}),
                         rec_opts),
      "trunc extended record ref");
  expect_err(
      mp::to_json_string(bytes_of({0x92, 0xd5, 0x72, 0x40, 0x01, 0x91, 0xa1,
                                   'k', 0x01, 0x40, 0x02, 0x01}),
                         rec_opts),
      "unknown extended record ref");

  // Recursive self-referencing record hits max_depth cleanly.
  std::vector<std::byte> rec_dos = bytes_of({0xd4, 0x72, 0x40, 0x91, 0xa1, 'a'});
  for (int i = 0; i < 200; ++i) rec_dos.push_back(std::byte{0x40});
  rec_dos.push_back(std::byte{0x01});
  expect_err(mp::to_json_string(rec_dos, rec_opts),
             "recursive record depth overflow");

  // 4. msgpackr undefined (0xd4 0x00 0x00).
  const auto undef_root = bytes_of({0xd4, 0x00, 0x00});
  const auto undef_arr = bytes_of({0x93, 0x01, 0xd4, 0x00, 0x00, 0x02});
  const auto undef_map_tail =
      bytes_of({0x82, 0xa1, 'a', 0x01, 0xa1, 'b', 0xd4, 0x00, 0x00});
  const auto undef_map_head =
      bytes_of({0x82, 0xa1, 'a', 0xd4, 0x00, 0x00, 0xa1, 'b', 0x02});
  const auto undef_map_only =
      bytes_of({0x81, 0xa1, 'a', 0xd4, 0x00, 0x00});

  expect_err(mp::to_json_string(undef_root), "default rejects root undefined");
  expect_err(mp::to_json_string(undef_arr), "default rejects array undefined");
  expect_err(mp::to_json_string(undef_map_tail),
             "default rejects map undefined");

  const mp::TranscodeReadOptions undef_opts{.allow_msgpackr_undefined = true};
  EXPECT_EQ(*mp::to_json_string(undef_root, undef_opts), "null");
  EXPECT_EQ(*mp::to_json_string(undef_arr, undef_opts), "[1,null,2]");
  EXPECT_EQ(*mp::to_json_string(undef_map_tail, undef_opts), R"({"a":1})");
  EXPECT_EQ(*mp::to_json_string(undef_map_head, undef_opts), R"({"b":2})");
  EXPECT_EQ(*mp::to_json_string(undef_map_only, undef_opts), "{}");

  // msgpackr record + undefined combined: omits undefined record fields.
  const auto undef_rec = bytes_of({
      0xd4, 0x72, 0x40,
      0x93, 0xa1, 'a', 0xa1, 'b', 0xa1, 'c',
      0xd4, 0x00, 0x00,
      0x2a,
      0xd4, 0x00, 0x00,
  });
  const mp::TranscodeReadOptions both_opts{
      .allow_msgpackr_records = true,
      .allow_msgpackr_undefined = true,
  };
  EXPECT_EQ(*mp::to_json_string(undef_rec, both_opts), R"({"b":42})");

  // Non-string or invalid-UTF-8 map key paired with undefined MUST still fail!
  expect_err(
      mp::to_json_string(bytes_of({0x81, 0x01, 0xd4, 0x00, 0x00}), undef_opts),
      "int key + undefined");
  expect_err(
      mp::to_json_string(bytes_of({0x81, 0xa2, 0xff, 0xfe, 0xd4, 0x00, 0x00}),
                         undef_opts),
      "invalid UTF-8 key + undefined");

  // Unrelated extensions still fail even when both msgpackr options are true.
  expect_err(mp::to_json_string(bytes_of({0xd4, 0x00, 0x01}), both_opts),
             "fixext1 type 0 data 1");
  expect_err(mp::to_json_string(bytes_of({0xd4, 0x01, 0x00}), both_opts),
             "fixext1 type 1");
  expect_err(mp::to_json_string(bytes_of({0xd5, 0x01, 0x00, 0x00}), both_opts),
             "fixext2 non-record");
  expect_err(mp::to_json_string(bytes_of({0x81, 0xa1, 'a', 0xd4, 0x00}),
                                both_opts),
             "truncated fixext1 inside map");
}

TEST(MsgPackTranscodeTest, CleanStrFastPathAndEscStrRoundtrip) {
  const std::string input =
      "{\"empty\":\"\",\"short\":\"obs_v5\","
      "\"long\":\"abcdefghijklmnopqrstuvwxyz0123456789_clean_str8\","
      "\"utf8\":\"caf\xC3\xA9-\xF0\x9F\x9A\x80\","
      "\"esc\":\"line1\\n\\\"quoted\\\"\\u0041\\uD83D\\uDE00\","
      "\"arr\":[\"a\",\"b\\tc\",\"\"]}";
  const std::string expected =
      "{\"empty\":\"\",\"short\":\"obs_v5\","
      "\"long\":\"abcdefghijklmnopqrstuvwxyz0123456789_clean_str8\","
      "\"utf8\":\"caf\xC3\xA9-\xF0\x9F\x9A\x80\","
      "\"esc\":\"line1\\n\\\"quoted\\\"A\xF0\x9F\x98\x80\","
      "\"arr\":[\"a\",\"b\\tc\",\"\"]}";
  const auto mp_bytes = mp::from_json_to_string(input);
  ASSERT_TRUE(mp_bytes.has_value()) << mp_bytes.error().what();
  const auto rt = mp::to_json_string(*mp_bytes);
  ASSERT_TRUE(rt.has_value()) << rt.error().what();
  EXPECT_EQ(*rt, expected);

  // Root-level CleanStr & EscStr >= 64 B (SIMD root-string paths, SIMP-197(3)).
  const std::string root_clean = "\"" + std::string(96U, 'q') + "\"";
  const auto mp_rc = mp::from_json_to_string(root_clean);
  ASSERT_TRUE(mp_rc.has_value()) << mp_rc.error().what();
  const auto rt_rc = mp::to_json_string(*mp_rc);
  ASSERT_TRUE(rt_rc.has_value()) << rt_rc.error().what();
  EXPECT_EQ(*rt_rc, root_clean);

  // Escapes landing directly on byte 63 and byte 64 boundaries.
  for (const std::size_t prefix : {62U, 63U, 64U}) {
    const std::string root_esc =
        "\"" + std::string(prefix, 'x') + "\\n" + std::string(20U, 'y') + "\"";
    const auto mp_re = mp::from_json_to_string(root_esc);
    ASSERT_TRUE(mp_re.has_value()) << mp_re.error().what();
    const auto rt_re = mp::to_json_string(*mp_re);
    ASSERT_TRUE(rt_re.has_value()) << rt_re.error().what();
    EXPECT_EQ(*rt_re, root_esc) << "prefix=" << prefix;
  }
}

TEST(MsgPackTranscodeTest, SinglePassUtf8ValidationAcrossAllSlots) {
  // Invalid UTF-8 in array element string.
  expect_err(mp::to_json_string(bytes_of({0x92, 0xa2, 'o', 'k', 0xa2, 0xff,
                                          0xfe})),
             "invalid UTF-8 array string");

  // Invalid UTF-8 in map value string with valid key.
  expect_err(mp::to_json_string(
                 bytes_of({0x81, 0xa1, 'k', 0xa3, 0xed, 0xa0, 0x80})),
             "invalid UTF-8 map value surrogate");

  // Invalid UTF-8 in map key paired with null, empty array, and empty map.
  expect_err(mp::to_json_string(bytes_of({0x81, 0xa2, 0xff, 0xfe, 0xc0})),
             "invalid UTF-8 key + null");
  expect_err(mp::to_json_string(bytes_of({0x81, 0xa2, 0xc0, 0xaf, 0x90})),
             "invalid UTF-8 key + empty array");
  expect_err(mp::to_json_string(bytes_of({0x81, 0xa2, 0xc0, 0xaf, 0x80})),
             "invalid UTF-8 key + empty map");

  // Invalid UTF-8 in msgpackr record key even when all field values are
  // msgpackr undefined (never emitted to json::Writer).
  const mp::TranscodeReadOptions both_opts{
      .allow_msgpackr_records = true,
      .allow_msgpackr_undefined = true,
  };
  expect_err(
      mp::to_json_string(bytes_of({0xd4, 0x72, 0x40, 0x91, 0xa2, 0xff, 0xfe,
                                   0xd4, 0x00, 0x00}),
                         both_opts),
      "invalid UTF-8 record key + undefined");

  // Long valid ASCII + multi-byte UTF-8 + escaped JSON strings round-trip
  // identically through single-pass Writer validation.
  const std::string long_payload =
      "{\"key_" + std::string(48U, 'k') + "\":\"" + std::string(80U, 'a') +
      "caf\xC3\xA9-\xF0\x9F\x9A\x80\\n\\\"end\\\"\"}";
  const auto mp_long = mp::from_json_to_string(long_payload);
  ASSERT_TRUE(mp_long.has_value()) << mp_long.error().what();
  const auto rt_long = mp::to_json_string(*mp_long);
  ASSERT_TRUE(rt_long.has_value()) << rt_long.error().what();
  EXPECT_EQ(*rt_long, long_payload);
}

}  // namespace test_msgpack_transcode
