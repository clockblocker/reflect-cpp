#include <gtest/gtest.h>

#include <array>
#include <bitset>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/msgpack/Raw.hpp>
#include <rfl/msgpack/native.hpp>
#include <rfl/msgpack/transcode.hpp>
#include <rfl/rpc.hpp>
#include <rfl/rpc/effect.hpp>
#include <rfl/rpc/effect_msgpack.hpp>
#include <rfl/rpc/jsonrpc.hpp>
#include <rfl/rpc/msgpack.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace test_rpc_msgpack {

namespace mp = rfl::msgpack::native;

std::vector<std::byte> bytes_of(std::initializer_list<std::uint8_t> _vals) {
  std::vector<std::byte> out;
  out.reserve(_vals.size());
  for (const auto v : _vals) {
    out.push_back(static_cast<std::byte>(v));
  }
  return out;
}

struct ScalarPayload {
  bool flag = false;
  std::int64_t neg_small = 0;
  std::int64_t neg_i8 = 0;
  std::int64_t neg_i16 = 0;
  std::int64_t neg_i32 = 0;
  std::int64_t neg_i64 = 0;
  std::uint64_t small_u = 0;
  std::uint64_t record_range_u = 0;
  std::uint64_t u8_val = 0;
  std::uint64_t u16_val = 0;
  std::uint64_t u32_val = 0;
  std::uint64_t u64_max = 0;
  float f32 = 0.0f;
  double f64 = 0.0;
  std::string utf8_text{};
  std::string long_text{};
  rfl::Bytestring binary_blob{};
  std::optional<int> opt_present = std::nullopt;
  std::optional<int> opt_absent = std::nullopt;
  rfl::DefaultVal<int> def_retries = 3;
};

struct NonEmptyRawMap {
  static rfl::Result<rfl::msgpack::Raw> validate(
      const rfl::msgpack::Raw& _raw) {
    if (!_raw.is_map() || _raw.is_empty_map()) {
      return rfl::error("Expected non-empty MessagePack map");
    }
    return _raw;
  }
};

struct RawHolder {
  rfl::Present<std::optional<rfl::Validator<rfl::msgpack::Raw, NonEmptyRawMap>>>
      settings = std::nullopt;
};

struct FileSpec {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> input_file;
};

struct CopyConfig {
  rfl::Validator<int, rfl::Minimum<0>, rfl::Maximum<10>> max_retries;
};

struct CopyBatchRequest {
  std::vector<FileSpec> files;
  std::optional<CopyConfig> copy_config = std::nullopt;
};

struct CopyBatchSuccess {
  int copied_count = 0;
};

struct PermissionDenied {
  std::string message{};
};

struct CountRequest {
  rfl::Validator<int, rfl::Minimum<1>, rfl::Maximum<100>> upto;
};

struct CountChunk {
  int value = 0;
};

struct AsyncAddRequest {
  int left_val = 0;
  int right_val = 0;
};

struct AsyncAddSuccess {
  int total_val = 0;
};

using CopyBatch =
    rfl::rpc::Procedure<"CopyBatch", CopyBatchRequest, CopyBatchSuccess,
                        rfl::rpc::InvalidParams, PermissionDenied>;
using Ping = rfl::rpc::Procedure<"Ping", rfl::Nothing, rfl::Nothing>;
using CountStream =
    rfl::rpc::StreamProcedure<"CountStream", CountRequest, CountChunk,
                              rfl::rpc::InvalidParams>;
using AsyncAdd =
    rfl::rpc::Procedure<"AsyncAdd", AsyncAddRequest, AsyncAddSuccess,
                        rfl::rpc::InvalidParams>;

using DemoApi = rfl::rpc::Group<CopyBatch, Ping, CountStream, AsyncAdd>;

template <class RouterT>
RouterT make_shared_router(
    std::vector<rfl::rpc::RequestId>* _acks = nullptr,
    std::vector<rfl::rpc::RequestId>* _interrupts = nullptr,
    int* _eof_count = nullptr,
    std::vector<rfl::rpc::Context>* _seen_contexts = nullptr) {
  RouterT router;
  if (_acks) {
    router.on_ack([_acks](const rfl::rpc::RequestId& _id) {
      _acks->push_back(_id);
    });
  }
  if (_interrupts) {
    router.on_interrupt([_interrupts](const rfl::rpc::RequestId& _id) {
      _interrupts->push_back(_id);
    });
  }
  if (_eof_count) {
    router.on_eof([_eof_count]() { ++(*_eof_count); });
  }
  router
      .template add<CopyBatch>(
          [_seen_contexts](const rfl::rpc::Context& _ctx,
                           const CopyBatchRequest& _req)
              -> CopyBatch::OutcomeType {
            if (_seen_contexts) _seen_contexts->push_back(_ctx);
            auto issues = RouterT::template field_issues<CopyBatchRequest>();
            if (_req.files.empty()) {
              issues.template add<"files">("Must provide at least one file.");
            }
            for (std::size_t i = 0; i < _req.files.size(); ++i) {
              const auto& name = _req.files[i].input_file.value();
              if (name == "secret.txt") {
                return PermissionDenied{.message = "Access denied"};
              }
              if (name == "boom.txt") {
                return rfl::rpc::die("disk exploded");
              }
              if (name == "forbidden.txt") {
                issues.template at<"files">(i)
                    .template add<"input_file">("File is forbidden.");
              }
            }
            if (_req.copy_config.has_value() &&
                _req.copy_config->max_retries.value() == 7) {
              issues.template at<"copy_config">()
                  .template add<"max_retries">("7 retries is reserved.");
            }
            if (!issues.empty()) {
              return std::move(issues).to_invalid_params();
            }
            return CopyBatchSuccess{
                .copied_count = static_cast<int>(_req.files.size())};
          })
      .template add<Ping>([]() -> rfl::Nothing { return rfl::Nothing{}; })
      .template add_stream<CountStream>(
          [](const CountRequest& _req, auto& _sink) {
            for (int i = 1; i <= _req.upto.value(); ++i) {
              _sink.send(CountChunk{.value = i});
            }
          })
      .template add_async<AsyncAdd>(
          [](const AsyncAddRequest& _req, auto _respond) {
            _respond(AsyncAddSuccess{
                .total_val = _req.left_val + _req.right_val});
          });
  return router;
}

TEST(MsgPackNativeTest, RoundTripsAllScalarsBinaryAndOptions) {
  ScalarPayload in{};
  in.flag = true;
  in.neg_small = -17;
  in.neg_i8 = -100;
  in.neg_i16 = -20000;
  in.neg_i32 = -1000000;
  in.neg_i64 = std::numeric_limits<std::int64_t>::min();
  in.small_u = 42;
  in.record_range_u = 77;
  in.u8_val = 200;
  in.u16_val = 50000;
  in.u32_val = 3000000000ULL;
  in.u64_max = std::numeric_limits<std::uint64_t>::max();
  in.f32 = 3.25f;
  in.f64 = -12345.6789;
  in.utf8_text = "λ.txt / 猫.txt";
  in.long_text = std::string(320, 'x');
  in.binary_blob = rfl::Bytestring{std::byte{0x00}, std::byte{0xff},
                                   std::byte{0x72}, std::byte{0xc1}};
  in.opt_present = 99;
  in.opt_absent = std::nullopt;
  in.def_retries = 8;

  for (const bool use_records : {false, true}) {
    const mp::WriteOptions wopts{.msgpackr_records = use_records};
    const auto encoded = mp::write<rfl::SnakeCaseToCamelCase>(in, wopts);
    ASSERT_FALSE(encoded.empty());
    if (use_records) {
      EXPECT_EQ(std::to_integer<std::uint8_t>(encoded[0]), 0xd4U);
      EXPECT_EQ(std::to_integer<std::uint8_t>(encoded[1]), 0x72U);
      EXPECT_EQ(std::to_integer<std::uint8_t>(encoded[2]), 0x40U);
    }

    const auto decoded =
        mp::read<ScalarPayload, rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>(
            encoded);
    ASSERT_TRUE(decoded.has_value()) << decoded.error().what();
    EXPECT_EQ(decoded->flag, in.flag);
    EXPECT_EQ(decoded->neg_small, in.neg_small);
    EXPECT_EQ(decoded->neg_i8, in.neg_i8);
    EXPECT_EQ(decoded->neg_i16, in.neg_i16);
    EXPECT_EQ(decoded->neg_i32, in.neg_i32);
    EXPECT_EQ(decoded->neg_i64, in.neg_i64);
    EXPECT_EQ(decoded->small_u, in.small_u);
    EXPECT_EQ(decoded->record_range_u, in.record_range_u);
    EXPECT_EQ(decoded->u8_val, in.u8_val);
    EXPECT_EQ(decoded->u16_val, in.u16_val);
    EXPECT_EQ(decoded->u32_val, in.u32_val);
    EXPECT_EQ(decoded->u64_max, in.u64_max);
    EXPECT_FLOAT_EQ(decoded->f32, in.f32);
    EXPECT_DOUBLE_EQ(decoded->f64, in.f64);
    EXPECT_EQ(decoded->utf8_text, in.utf8_text);
    EXPECT_EQ(decoded->long_text, in.long_text);
    EXPECT_EQ(decoded->binary_blob, in.binary_blob);
    EXPECT_EQ(decoded->opt_present, 99);
    EXPECT_FALSE(decoded->opt_absent.has_value());
    EXPECT_EQ(decoded->def_retries.value(), 8);
  }
}

TEST(MsgPackNativeTest, RecordModeAvoidsBareFixints64To127) {
  struct Numbers {
    int a = 64;
    int b = 65;
    int c = 127;
  };
  const auto encoded =
      mp::write(Numbers{}, mp::WriteOptions{.msgpackr_records = true});
  // Last 6 bytes must be 0xcc 0x40 0xcc 0x41 0xcc 0x7f (not bare 0x40/0x41/0x7f).
  ASSERT_GE(encoded.size(), 6U);
  const std::size_t n = encoded.size();
  EXPECT_EQ(std::to_integer<std::uint8_t>(encoded[n - 6]), 0xccU);
  EXPECT_EQ(std::to_integer<std::uint8_t>(encoded[n - 5]), 64U);
  EXPECT_EQ(std::to_integer<std::uint8_t>(encoded[n - 4]), 0xccU);
  EXPECT_EQ(std::to_integer<std::uint8_t>(encoded[n - 3]), 65U);
  EXPECT_EQ(std::to_integer<std::uint8_t>(encoded[n - 2]), 0xccU);
  EXPECT_EQ(std::to_integer<std::uint8_t>(encoded[n - 1]), 127U);

  const auto decoded = mp::read<Numbers>(encoded);
  ASSERT_TRUE(decoded.has_value()) << decoded.error().what();
  EXPECT_EQ(decoded->a, 64);
  EXPECT_EQ(decoded->b, 65);
  EXPECT_EQ(decoded->c, 127);
}

TEST(MsgPackNativeTest, RawBidirectionalNormalizationAndGenericBoundaries) {
  rfl::Generic::Object obj;
  obj["key"] = std::string("val");
  obj["num"] = std::int64_t{70};
  const rfl::Generic g(obj);

  // 1. Record-encoded Raw written in standard-map mode MUST normalize to
  // standard MessagePack maps so standard-only readers accept it.
  const auto rec_raw =
      rfl::msgpack::Raw::from_generic(g, mp::WriteOptions{.msgpackr_records = true});
  ASSERT_TRUE(rec_raw.has_value());
  EXPECT_TRUE(rec_raw->is_record_encoded());
  EXPECT_TRUE(rec_raw->is_map());

  const auto std_out =
      mp::write(*rec_raw, mp::WriteOptions{.msgpackr_records = false});
  mp::ReadOptions std_only{};
  std_only.allow_msgpackr_records = false;
  const auto std_decoded = mp::read<rfl::Generic>(std_out, std_only);
  ASSERT_TRUE(std_decoded.has_value()) << std_decoded.error().what();
  EXPECT_EQ(std_decoded->to_object().value().at("key").to_string().value(), "val");
  EXPECT_EQ(std_decoded->to_object().value().at("num").to_int().value(), 70);

  // 2. Standard-map Raw written in record mode MUST normalize to msgpackr records.
  const auto std_raw =
      rfl::msgpack::Raw::from_generic(g, mp::WriteOptions{.msgpackr_records = false});
  ASSERT_TRUE(std_raw.has_value());
  EXPECT_FALSE(std_raw->is_record_encoded());

  const auto rec_out =
      mp::write(*std_raw, mp::WriteOptions{.msgpackr_records = true});
  ASSERT_GE(rec_out.size(), 3U);
  EXPECT_EQ(std::to_integer<std::uint8_t>(rec_out[0]), 0xd4U);
  EXPECT_EQ(std::to_integer<std::uint8_t>(rec_out[1]), 0x72U);
  EXPECT_EQ(std::to_integer<std::uint8_t>(rec_out[2]), 0x40U);

  // 3. Unrepresentable values fail explicitly in to_generic() while preserved in Raw.
  const auto u64_bytes = mp::write(std::numeric_limits<std::uint64_t>::max());
  const auto u64_raw = rfl::msgpack::Raw::from_bytes(u64_bytes);
  ASSERT_TRUE(u64_raw.has_value());
  EXPECT_FALSE(u64_raw->to_generic().has_value());
  EXPECT_EQ(mp::read<std::uint64_t>(u64_raw->bytes()).value(),
            std::numeric_limits<std::uint64_t>::max());

  const auto bin_bytes =
      mp::write(rfl::Bytestring{std::byte{0xde}, std::byte{0xad}});
  const auto bin_raw = rfl::msgpack::Raw::from_bytes(bin_bytes);
  ASSERT_TRUE(bin_raw.has_value());
  EXPECT_FALSE(bin_raw->to_generic().has_value());
  EXPECT_EQ(mp::read<rfl::Bytestring>(bin_raw->bytes()).value().size(), 2U);

  // 4. Validator<msgpack::Raw, C> inside Present<optional<...>> compiles & runs.
  struct Wrapper {
    rfl::msgpack::Raw raw;
  };
  const auto map_bytes = mp::write(Wrapper{.raw = *std_raw});
  const auto holder_bytes = mp::write(
      RawHolder{.settings = rfl::Validator<rfl::msgpack::Raw, NonEmptyRawMap>(
                    *std_raw)});
  const auto parsed_holder = mp::read<RawHolder>(holder_bytes);
  ASSERT_TRUE(parsed_holder.has_value()) << parsed_holder.error().what();
  ASSERT_TRUE(parsed_holder->settings.value().has_value());
  EXPECT_TRUE(parsed_holder->settings.value()->value().is_map());
  (void)map_bytes;
}

TEST(MsgPackNativeTest, JsonCompatiblePresetRejectsNonJsonValuesRecursively) {
  struct KnownOnly {
    int ok = 0;
  };
  const auto strict = mp::ReadOptions::json_compatible();

  // Map with unknown field holding invalid UTF-8: {"ok": 1, "u": "\xff\xfe"}
  const auto bad_utf8 = bytes_of({0x82, 0xa2, 'o', 'k', 0x01, 0xa1, 'u', 0xa2,
                                  0xff, 0xfe});
  EXPECT_TRUE(mp::read<KnownOnly>(bad_utf8).has_value());
  EXPECT_FALSE(mp::read<KnownOnly>(bad_utf8, strict).has_value());
  const auto bad_utf8_raw = rfl::msgpack::Raw::from_bytes(bad_utf8);
  ASSERT_TRUE(bad_utf8_raw.has_value());
  EXPECT_TRUE(bad_utf8_raw->to_generic().has_value());
  EXPECT_FALSE(bad_utf8_raw->to_generic(strict).has_value());

  // Map with unknown field holding NaN float64
  const auto bad_nan = bytes_of({0x82, 0xa2, 'o', 'k', 0x01, 0xa1, 'f', 0xcb,
                                 0x7f, 0xf8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
  EXPECT_TRUE(mp::read<KnownOnly>(bad_nan).has_value());
  EXPECT_FALSE(mp::read<KnownOnly>(bad_nan, strict).has_value());

  // Map with unknown field holding bin8
  const auto bad_bin = bytes_of({0x82, 0xa2, 'o', 'k', 0x01, 0xa1, 'b', 0xc4,
                                 0x01, 0xaa});
  EXPECT_TRUE(mp::read<KnownOnly>(bad_bin).has_value());
  EXPECT_FALSE(mp::read<KnownOnly>(bad_bin, strict).has_value());

  // Map with unknown field holding fixext1
  const auto bad_ext = bytes_of({0x82, 0xa2, 'o', 'k', 0x01, 0xa1, 'e', 0xd4,
                                 0x05, 0x01});
  EXPECT_TRUE(mp::read<KnownOnly>(bad_ext).has_value());
  EXPECT_FALSE(mp::read<KnownOnly>(bad_ext, strict).has_value());

  // Map with unknown sub-object containing non-string map key {1: 2}
  const auto bad_key = bytes_of({0x82, 0xa2, 'o', 'k', 0x01, 0xa1, 'm', 0x81,
                                 0x01, 0x02});
  EXPECT_TRUE(mp::read<KnownOnly>(bad_key).has_value());
  EXPECT_FALSE(mp::read<KnownOnly>(bad_key, strict).has_value());

  // Valid UTF-8 + finite double + integer-for-double coercion accepted strictly.
  struct NumericCheck {
    double scale = 0.0;
    std::string label{};
  };
  const auto int_for_double = bytes_of({0x82, 0xa5, 's', 'c', 'a', 'l', 'e',
                                        0x02, 0xa5, 'l', 'a', 'b', 'e', 'l',
                                        0xa3, 0xe7, 0x8c, 0xab});  // "猫"
  const auto parsed_num = mp::read<NumericCheck>(int_for_double, strict);
  ASSERT_TRUE(parsed_num.has_value()) << parsed_num.error().what();
  EXPECT_DOUBLE_EQ(parsed_num->scale, 2.0);
  EXPECT_EQ(parsed_num->label, "猫");
}

TEST(MsgPackNativeTest, UndefinedExtTreatedAsOmittedProperty) {
  struct OptStruct {
    std::string name{};
    std::optional<int> count = std::nullopt;
    rfl::DefaultVal<int> retries = 5;
  };
  // {"name": "a", "count": undefined(d4 00 00), "retries": undefined(d4 00 00)}
  const auto wire = bytes_of({
      0x83, 0xa4, 'n', 'a', 'm', 'e', 0xa1, 'a',
      0xa5, 'c', 'o', 'u', 'n', 't', 0xd4, 0x00, 0x00,
      0xa7, 'r', 'e', 't', 'r', 'i', 'e', 's', 0xd4, 0x00, 0x00,
  });
  const auto parsed = mp::read<OptStruct, rfl::NoExtraFields>(wire);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->name, "a");
  EXPECT_FALSE(parsed->count.has_value());
  EXPECT_EQ(parsed->retries.value(), 5);
}

TEST(MsgPackNativeTest, RejectsMalformedDepthAndOversizedLengths) {
  // Reserved 0xc1
  EXPECT_FALSE(mp::read<int>(bytes_of({0xc1})).has_value());
  EXPECT_EQ(mp::scan_frame(bytes_of({0xc1})).status,
            mp::FrameScanResult::Status::Malformed);

  // Trailing bytes
  EXPECT_FALSE(mp::read<int>(bytes_of({0x01, 0x02})).has_value());

  // Negative integer to unsigned type matches JSON out-of-range error wording.
  const auto neg_to_u32 = mp::read<std::uint32_t>(mp::write(-1));
  ASSERT_FALSE(neg_to_u32.has_value());
  EXPECT_NE(neg_to_u32.error().what().find("out of range"), std::string::npos);

  const auto u64_to_i32 =
      mp::read<std::int32_t>(mp::write(std::numeric_limits<std::uint64_t>::max()));
  ASSERT_FALSE(u64_to_i32.has_value());
  EXPECT_NE(u64_to_i32.error().what().find("out of range"), std::string::npos);

  // Oversized array32 length (0xffffffff) in 5 bytes must NOT OOM
  const auto huge_arr = bytes_of({0xdd, 0xff, 0xff, 0xff, 0xff});
  EXPECT_EQ(mp::scan_frame(huge_arr).status,
            mp::FrameScanResult::Status::Incomplete);
  EXPECT_FALSE(mp::read<std::vector<int>>(huge_arr).has_value());

  // Excessive nesting depth: 10 nested single-element arrays with max_depth=4
  std::vector<std::byte> deep(10, std::byte{0x91});
  deep.push_back(std::byte{0x01});
  mp::ReadOptions shallow{};
  shallow.max_depth = 4;
  EXPECT_EQ(mp::scan_frame(deep, shallow).status,
            mp::FrameScanResult::Status::Malformed);
  EXPECT_FALSE(rfl::msgpack::Raw::from_bytes(deep, shallow).has_value());
}

TEST(MsgPackNativeTest, OptInOpaqueRawTranscodePreserves64BitIntegersLosslessly) {
  // Nested opaque payload containing BOTH UINT64_MAX and INT64_MIN plus
  // UTF-8, escaped characters, floats, bools, null, and arrays.
  const auto src_json = rfl::json::Raw::from_string(
      R"({"nested":{"maxU64":18446744073709551615,"minI64":-9223372036854775808,"mid":70,"flt":-12.5,"ok":true,"nil":null,"txt":"λ\"猫\n","arr":[18446744073709551615,-9223372036854775808]}})");
  ASSERT_TRUE(src_json.has_value()) << src_json.error().what();

  // JSON Raw -> MsgPack Raw -> JSON Raw (lossless 64-bit round-trip)
  const auto mp_raw = mp::from_json_raw(*src_json);
  ASSERT_TRUE(mp_raw.has_value()) << mp_raw.error().what();
  EXPECT_TRUE(mp_raw->is_map());

  struct NestedCheck {
    std::uint64_t maxU64 = 0;
    std::int64_t minI64 = 0;
    int mid = 0;
    double flt = 0.0;
    bool ok = false;
    std::optional<int> nil = 1;
    std::string txt{};
    rfl::msgpack::Raw arr{};
  };
  struct OuterCheck {
    NestedCheck nested{};
  };
  const auto typed = mp::read<OuterCheck>(mp_raw->bytes());
  ASSERT_TRUE(typed.has_value()) << typed.error().what();
  EXPECT_EQ(typed->nested.maxU64, std::numeric_limits<std::uint64_t>::max());
  EXPECT_EQ(typed->nested.minI64, std::numeric_limits<std::int64_t>::min());
  EXPECT_EQ(typed->nested.mid, 70);
  EXPECT_DOUBLE_EQ(typed->nested.flt, -12.5);
  EXPECT_TRUE(typed->nested.ok);
  EXPECT_FALSE(typed->nested.nil.has_value());
  EXPECT_EQ(typed->nested.txt, "λ\"猫\n");

  const auto back_json = mp::to_json_raw(*mp_raw);
  ASSERT_TRUE(back_json.has_value()) << back_json.error().what();
  EXPECT_EQ(back_json->str(), src_json->str());

  // Record-mode from_json_raw + explicit depth limit rejection
  const auto rec_mp =
      mp::from_json_raw(*src_json, mp::WriteOptions{.msgpackr_records = true});
  ASSERT_TRUE(rec_mp.has_value()) << rec_mp.error().what();
  EXPECT_TRUE(rec_mp->is_record_encoded());
  // Default to_json_raw enforces ReadOptions::json_compatible() (rejects records).
  EXPECT_FALSE(mp::to_json_raw(*rec_mp).has_value());
  // Explicit allow_msgpackr_records allows decoding into JSON cleanly.
  mp::ReadOptions allow_rec = mp::ReadOptions::json_compatible();
  allow_rec.allow_msgpackr_records = true;
  const auto rec_back_json = mp::to_json_raw(*rec_mp, allow_rec);
  ASSERT_TRUE(rec_back_json.has_value()) << rec_back_json.error().what();
  EXPECT_EQ(rec_back_json->str(), src_json->str());

  // Depth limit in from_json_raw
  const auto deep_json = rfl::json::Raw::from_string("[[[[[1]]]]]");
  ASSERT_TRUE(deep_json.has_value());
  EXPECT_FALSE(mp::from_json_raw(*deep_json, {}, /*_max_depth=*/3).has_value());
  EXPECT_TRUE(mp::from_json_raw(*deep_json, {}, /*_max_depth=*/6).has_value());

  // to_json_raw rejects bin, ext, invalid UTF-8, non-finite float, non-string keys
  const auto bin_raw = rfl::msgpack::Raw::from_trusted_bytes(
      bytes_of({0xc4, 0x01, 0xaa}));
  EXPECT_FALSE(mp::to_json_raw(bin_raw).has_value());
  EXPECT_FALSE(mp::to_json_raw(bin_raw, mp::ReadOptions{}).has_value());

  const auto nan_raw = rfl::msgpack::Raw::from_trusted_bytes(
      bytes_of({0xcb, 0x7f, 0xf8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}));
  EXPECT_FALSE(mp::to_json_raw(nan_raw).has_value());
  EXPECT_FALSE(mp::to_json_raw(nan_raw, mp::ReadOptions{}).has_value());

  const auto bad_utf8_raw = rfl::msgpack::Raw::from_trusted_bytes(
      bytes_of({0xa2, 0xff, 0xfe}));
  EXPECT_FALSE(mp::to_json_raw(bad_utf8_raw).has_value());
  EXPECT_FALSE(mp::to_json_raw(bad_utf8_raw, mp::ReadOptions{}).has_value());

  const auto bad_utf8_key_raw = rfl::msgpack::Raw::from_trusted_bytes(
      bytes_of({0x81, 0xa2, 0xff, 0xfe, 0x01}));
  EXPECT_FALSE(mp::to_json_raw(bad_utf8_key_raw).has_value());
  EXPECT_FALSE(mp::to_json_raw(bad_utf8_key_raw, mp::ReadOptions{}).has_value());

  // msgpackr undefined (0xd4 0x00 0x00): rejected under default json_compatible,
  // omitted in maps / null in arrays when allow_msgpackr_undefined is opted in.
  const auto undef_map_raw = rfl::msgpack::Raw::from_trusted_bytes(
      bytes_of({0x82, 0xa1, 'a', 0x01, 0xa1, 'b', 0xd4, 0x00, 0x00}));
  EXPECT_FALSE(mp::to_json_raw(undef_map_raw).has_value());
  mp::ReadOptions allow_undef = mp::ReadOptions::json_compatible();
  allow_undef.allow_msgpackr_undefined = true;
  const auto undef_map_json = mp::to_json_raw(undef_map_raw, allow_undef);
  ASSERT_TRUE(undef_map_json.has_value()) << undef_map_json.error().what();
  EXPECT_EQ(undef_map_json->str(), R"({"a":1})");

  const auto undef_arr_raw = rfl::msgpack::Raw::from_trusted_bytes(
      bytes_of({0x92, 0x01, 0xd4, 0x00, 0x00}));
  EXPECT_FALSE(mp::to_json_raw(undef_arr_raw).has_value());
  const auto undef_arr_json = mp::to_json_raw(undef_arr_raw, allow_undef);
  ASSERT_TRUE(undef_arr_json.has_value()) << undef_arr_json.error().what();
  EXPECT_EQ(undef_arr_json->str(), R"([1,null])");

  const auto int_key_raw = rfl::msgpack::Raw::from_trusted_bytes(
      bytes_of({0x81, 0x01, 0x02}));
  EXPECT_FALSE(mp::to_json_raw(int_key_raw).has_value());
  EXPECT_FALSE(mp::to_json_raw(int_key_raw, mp::ReadOptions{}).has_value());

  // Non-string map key paired with msgpackr undefined (0x81 0x01 0xd4 0x00 0x00)
  // must still be rejected even under relaxed ReadOptions{} or allow_undef.
  const auto int_key_undef_raw = rfl::msgpack::Raw::from_trusted_bytes(
      bytes_of({0x81, 0x01, 0xd4, 0x00, 0x00}));
  EXPECT_FALSE(mp::to_json_raw(int_key_undef_raw).has_value());
  EXPECT_FALSE(
      mp::to_json_raw(int_key_undef_raw, mp::ReadOptions{}).has_value());
  EXPECT_FALSE(mp::to_json_raw(int_key_undef_raw, allow_undef).has_value());
  mp::ReadOptions relaxed_undef{};
  relaxed_undef.allow_msgpackr_undefined = true;
  EXPECT_FALSE(mp::to_json_raw(int_key_undef_raw, relaxed_undef).has_value());
}

TEST(RpcReplaceableFormatTest, SharedRouterWorksForBothJsonAndMsgPack) {
  using JsonRouter =
      rfl::rpc::Router<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>;
  using BinRouter =
      rfl::rpc::MsgPackRouter<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>;

  const auto json_router = make_shared_router<JsonRouter>();
  const auto bin_router = make_shared_router<BinRouter>();

  EXPECT_TRUE(json_router.has_all<DemoApi>());
  EXPECT_TRUE(bin_router.has_all<DemoApi>());

  // 1. Existing JSON & JSON-RPC paths remain untouched.
  const auto jrpc_reply = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":1,"method":"CopyBatch","params":{"files":[{"inputFile":"a.txt"}]}})",
      json_router);
  ASSERT_TRUE(jrpc_reply.has_value());
  EXPECT_NE(jrpc_reply->find(R"("copiedCount":1)"), std::string::npos);

  const auto eff_json_reply = rfl::rpc::effect::json::handle_frame(
      R"({"_tag":"Request","id":"7","tag":"CopyBatch","payload":{"files":[{"inputFile":"secret.txt"}]},"headers":[]})",
      json_router);
  ASSERT_TRUE(eff_json_reply.has_value());
  EXPECT_NE(eff_json_reply->find(R"("_tag":"PermissionDenied")"),
            std::string::npos);

  // 2. Identical contract over MsgPackRouter without JSON round-trip.
  const auto req_bytes = rfl::rpc::effect::msgpack::encode_request<
      rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>(
      rfl::rpc::RequestId(1), "CopyBatch",
      CopyBatchRequest{
          .files = {FileSpec{.input_file = "λ.txt"},
                    FileSpec{.input_file = "猫.txt"}},
      });
  const auto bin_reply =
      rfl::rpc::effect::msgpack::handle_frame(req_bytes, bin_router);
  ASSERT_TRUE(bin_reply.has_value());
  const auto decoded_env = mp::read<rfl::Generic>(*bin_reply);
  ASSERT_TRUE(decoded_env.has_value()) << decoded_env.error().what();
  const auto obj = decoded_env->to_object().value();
  EXPECT_EQ(obj.at("_tag").to_string().value(), "Exit");
  EXPECT_EQ(obj.at("requestId").to_int().value(), 1);
  const auto exit_obj = obj.at("exit").to_object().value();
  EXPECT_EQ(exit_obj.at("_tag").to_string().value(), "Success");
  EXPECT_EQ(exit_obj.at("value").to_object().value().at("copiedCount").to_int().value(),
            2);
}

TEST(EffectMsgPackStreamTest, StandardMapsFragmentedAndCoalesced) {
  std::vector<rfl::rpc::RequestId> acks;
  std::vector<rfl::rpc::RequestId> interrupts;
  int eof_count = 0;
  std::vector<rfl::rpc::Context> seen_ctxs;
  const auto router = make_shared_router<
      rfl::rpc::MsgPackRouter<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>>(
      &acks, &interrupts, &eof_count, &seen_ctxs);

  // Build coalesced stream: CopyBatch ok, Ping, PermissionDenied,
  // InvalidParams (forbidden.txt), validator error (""), die (boom.txt),
  // CountStream (upto 3), Ack(5), Interrupt(9), Eof, Ping procedure (null).
  std::vector<std::byte> stream;
  auto append = [&](const std::vector<std::byte>& _f) {
    stream.insert(stream.end(), _f.begin(), _f.end());
  };

  append(rfl::rpc::effect::msgpack::encode_request<rfl::SnakeCaseToCamelCase>(
      rfl::rpc::RequestId(12), "CopyBatch",
      CopyBatchRequest{.files = {FileSpec{.input_file = "λ.txt"},
                                 FileSpec{.input_file = "猫.txt"}}}));
  append(rfl::rpc::effect::msgpack::encode_ping());
  append(rfl::rpc::effect::msgpack::encode_request<rfl::SnakeCaseToCamelCase>(
      rfl::rpc::RequestId("1"), "CopyBatch",
      CopyBatchRequest{.files = {FileSpec{.input_file = "secret.txt"}}}));
  append(rfl::rpc::effect::msgpack::encode_request<rfl::SnakeCaseToCamelCase>(
      rfl::rpc::RequestId("2"), "CopyBatch",
      CopyBatchRequest{.files = {FileSpec{.input_file = "ok.txt"},
                                 FileSpec{.input_file = "forbidden.txt"}}}));
  // Raw invalid input (empty string fails validator on files[1].inputFile)
  {
    rfl::Generic::Object bad_req;
    bad_req["_tag"] = std::string("Request");
    bad_req["id"] = std::string("3");
    bad_req["tag"] = std::string("CopyBatch");
    rfl::Generic::Object payload;
    rfl::Generic::Array files;
    rfl::Generic::Object f0;
    f0["inputFile"] = std::string("ok.txt");
    rfl::Generic::Object f1;
    f1["inputFile"] = std::string("");
    files.emplace_back(f0);
    files.emplace_back(f1);
    payload["files"] = files;
    bad_req["payload"] = payload;
    bad_req["headers"] = rfl::Generic::Array{};
    append(mp::write(rfl::Generic(bad_req)));
  }
  append(rfl::rpc::effect::msgpack::encode_request<rfl::SnakeCaseToCamelCase>(
      rfl::rpc::RequestId("4"), "CopyBatch",
      CopyBatchRequest{.files = {FileSpec{.input_file = "boom.txt"}}}));
  append(rfl::rpc::effect::msgpack::encode_request<rfl::SnakeCaseToCamelCase>(
      rfl::rpc::RequestId(5), "CountStream", CountRequest{.upto = 3}));
  append(rfl::rpc::effect::msgpack::encode_ack(rfl::rpc::RequestId(5)));
  append(rfl::rpc::effect::msgpack::encode_interrupt(rfl::rpc::RequestId("9")));
  append(rfl::rpc::effect::msgpack::encode_eof());
  append(rfl::rpc::effect::msgpack::encode_request<rfl::SnakeCaseToCamelCase>(
      rfl::rpc::RequestId(6), "Ping", rfl::Nothing{}));

  // Feed 1 byte at a time!
  rfl::rpc::effect::msgpack::StreamDecoder decoder;
  std::vector<std::vector<std::byte>> replies;
  std::size_t total_frames = 0;
  for (std::size_t i = 0; i < stream.size(); ++i) {
    const auto res = decoder.feed_and_dispatch(
        std::span<const std::byte>(&stream[i], 1U), router,
        [&](const auto& _frame) { replies.push_back(_frame); });
    ASSERT_TRUE(res.has_value()) << res.error().what();
    total_frames += *res;
  }
  EXPECT_EQ(total_frames, 11U);
  EXPECT_EQ(decoder.buffered_size(), 0U);
  EXPECT_FALSE(decoder.detected_records());

  // Control callbacks preserved numeric vs string IDs losslessly.
  ASSERT_EQ(acks.size(), 1U);
  EXPECT_EQ(acks[0], rfl::rpc::RequestId(5));
  ASSERT_EQ(interrupts.size(), 1U);
  EXPECT_EQ(interrupts[0], rfl::rpc::RequestId("9"));
  EXPECT_EQ(eof_count, 1);

  // Expected reply sequence:
  // 0: Exit(12, Success {copiedCount:2})
  // 1: Pong
  // 2: Exit("1", Failure [Fail PermissionDenied])
  // 3: Exit("2", Failure [Fail InvalidParams files[1].inputFile])
  // 4: Exit("3", Failure [Fail InvalidParams validator])
  // 5: Exit("4", Failure [Die "disk exploded"])
  // 6,7,8: Chunk(5, [{value:1}]), Chunk(5, [{value:2}]), Chunk(5, [{value:3}])
  // 9: Exit(5, Success null)
  // 10: Exit(6, Success null)
  ASSERT_EQ(replies.size(), 11U);

  auto as_obj = [](const std::vector<std::byte>& _b) {
    return mp::read<rfl::Generic>(_b).value().to_object().value();
  };

  EXPECT_EQ(as_obj(replies[0]).at("requestId").to_int().value(), 12);
  EXPECT_EQ(as_obj(replies[1]).at("_tag").to_string().value(), "Pong");

  const auto r2 = as_obj(replies[2]);
  EXPECT_EQ(r2.at("requestId").to_string().value(), "1");
  const auto r2_cause =
      r2.at("exit").to_object().value().at("cause").to_array().value();
  EXPECT_EQ(r2_cause[0].to_object().value().at("error").to_object().value().at("_tag").to_string().value(),
            "PermissionDenied");

  const auto r3 = as_obj(replies[3]);
  const auto r3_err = r3.at("exit").to_object().value().at("cause").to_array().value()[0]
                          .to_object().value().at("error").to_object().value();
  EXPECT_EQ(r3_err.at("_tag").to_string().value(), "InvalidParams");
  const auto r3_path =
      r3_err.at("issues").to_array().value()[0].to_object().value().at("path").to_array().value();
  ASSERT_EQ(r3_path.size(), 3U);
  EXPECT_EQ(r3_path[0].to_string().value(), "files");
  EXPECT_EQ(r3_path[1].to_int().value(), 1);
  EXPECT_EQ(r3_path[2].to_string().value(), "inputFile");

  const auto r4_err = as_obj(replies[4]).at("exit").to_object().value().at("cause").to_array().value()[0]
                          .to_object().value().at("error").to_object().value();
  EXPECT_EQ(r4_err.at("_tag").to_string().value(), "InvalidParams");

  const auto r5_cause =
      as_obj(replies[5]).at("exit").to_object().value().at("cause").to_array().value()[0].to_object().value();
  EXPECT_EQ(r5_cause.at("_tag").to_string().value(), "Die");
  EXPECT_EQ(r5_cause.at("defect").to_object().value().at("message").to_string().value(),
            "disk exploded");

  EXPECT_EQ(as_obj(replies[6]).at("_tag").to_string().value(), "Chunk");
  EXPECT_EQ(as_obj(replies[6]).at("values").to_array().value()[0].to_object().value().at("value").to_int().value(),
            1);
  EXPECT_EQ(as_obj(replies[8]).at("values").to_array().value()[0].to_object().value().at("value").to_int().value(),
            3);
  EXPECT_EQ(as_obj(replies[9]).at("_tag").to_string().value(), "Exit");
  EXPECT_EQ(as_obj(replies[10]).at("requestId").to_int().value(), 6);
}

TEST(EffectMsgPackStreamTest, MsgpackrRecordsAutoModeWithRepeatedRecordRefs) {
  std::vector<rfl::rpc::Context> seen_ctxs;
  const auto router = make_shared_router<
      rfl::rpc::MsgPackRouter<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>>(
      nullptr, nullptr, nullptr, &seen_ctxs);

  // Authentic msgpackr record frame with repeated record ref 0x42 (captured shape
  // from effect@4.0.0-beta.60 layerMsgPack):
  // {"_tag":"Request","id":"12","tag":"CopyBatch",
  //  "payload":{"files":[{"inputFile":"λ.txt"},{"inputFile":"猫.txt"}]},
  //  "headers":[["x-req","abc"]],"traceId":"t1","spanId":"s1","sampled":true}
  const auto frame = bytes_of({
      0xd4, 0x72, 0x40, 0x98,
      0xa4, '_', 't', 'a', 'g',
      0xa2, 'i', 'd',
      0xa3, 't', 'a', 'g',
      0xa7, 'p', 'a', 'y', 'l', 'o', 'a', 'd',
      0xa7, 't', 'r', 'a', 'c', 'e', 'I', 'd',
      0xa6, 's', 'p', 'a', 'n', 'I', 'd',
      0xa7, 's', 'a', 'm', 'p', 'l', 'e', 'd',
      0xa7, 'h', 'e', 'a', 'd', 'e', 'r', 's',
      // values:
      0xa7, 'R', 'e', 'q', 'u', 'e', 's', 't',
      0xa2, '1', '2',
      0xa9, 'C', 'o', 'p', 'y', 'B', 'a', 't', 'c', 'h',
      // payload record 0x41 {"files": [record 0x42, ref 0x42]}
      0xd4, 0x72, 0x41, 0x91, 0xa5, 'f', 'i', 'l', 'e', 's',
      0x92,
      0xd4, 0x72, 0x42, 0x91, 0xa9, 'i', 'n', 'p', 'u', 't', 'F', 'i', 'l', 'e',
      0xa6, 0xce, 0xbb, '.', 't', 'x', 't',
      0x42,
      0xa7, 0xe7, 0x8c, 0xab, '.', 't', 'x', 't',
      // traceId, spanId, sampled, headers
      0xa2, 't', '1',
      0xa2, 's', '1',
      0xc3,
      0x91, 0x92, 0xa5, 'x', '-', 'r', 'e', 'q', 0xa3, 'a', 'b', 'c',
  });

  rfl::rpc::effect::msgpack::StreamDecoder decoder;
  std::vector<std::vector<std::byte>> replies;
  // Fragment 1 byte at a time across record definition + repeated 0x42 ref.
  for (std::size_t i = 0; i < frame.size(); ++i) {
    const auto r = decoder.feed_and_dispatch(
        std::span<const std::byte>(&frame[i], 1U), router,
        [&](const auto& _out) { replies.push_back(_out); });
    ASSERT_TRUE(r.has_value()) << r.error().what();
  }
  EXPECT_TRUE(decoder.detected_records());
  ASSERT_EQ(seen_ctxs.size(), 1U);
  ASSERT_TRUE(seen_ctxs[0].trace.has_value());
  EXPECT_EQ(seen_ctxs[0].trace->trace_id, "t1");
  EXPECT_EQ(seen_ctxs[0].trace->span_id, "s1");
  EXPECT_EQ(seen_ctxs[0].trace->sampled, true);
  ASSERT_EQ(seen_ctxs[0].headers.size(), 1U);
  EXPECT_EQ(seen_ctxs[0].headers[0].first, "x-req");
  EXPECT_EQ(seen_ctxs[0].headers[0].second, "abc");

  // Reply MUST be record-encoded (starts with 0xd4 0x72 0x40) so default
  // msgpackr (mapsAsObjects: false) decodes it as plain JS objects.
  ASSERT_EQ(replies.size(), 1U);
  ASSERT_GE(replies[0].size(), 3U);
  EXPECT_EQ(std::to_integer<std::uint8_t>(replies[0][0]), 0xd4U);
  EXPECT_EQ(std::to_integer<std::uint8_t>(replies[0][1]), 0x72U);
  EXPECT_EQ(std::to_integer<std::uint8_t>(replies[0][2]), 0x40U);

  const auto decoded = mp::read<rfl::Generic>(replies[0]);
  ASSERT_TRUE(decoded.has_value()) << decoded.error().what();
  const auto obj = decoded->to_object().value();
  EXPECT_EQ(obj.at("_tag").to_string().value(), "Exit");
  EXPECT_EQ(obj.at("requestId").to_string().value(), "12");
  EXPECT_EQ(obj.at("exit")
                .to_object()
                .value()
                .at("value")
                .to_object()
                .value()
                .at("copiedCount")
                .to_int()
                .value(),
            2);
}

TEST(EffectMsgPackStreamTest, AsyncBatchMalformedAndOversizedGuards) {
  const auto router = make_shared_router<
      rfl::rpc::MsgPackRouter<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>>();

  // Async handler dispatch
  const auto req = rfl::rpc::effect::msgpack::encode_request<
      rfl::SnakeCaseToCamelCase>(rfl::rpc::RequestId(70), "AsyncAdd",
                                 AsyncAddRequest{.left_val = 40,
                                                 .right_val = 30});
  std::vector<std::vector<std::byte>> async_out;
  bool done = false;
  rfl::rpc::effect::msgpack::handle_frame_async(
      req, router, [&](std::vector<std::byte> _f) { async_out.push_back(std::move(_f)); },
      [&]() { done = true; });
  EXPECT_TRUE(done);
  ASSERT_EQ(async_out.size(), 1U);
  const auto decoded = mp::read<rfl::Generic>(async_out[0]).value().to_object().value();
  EXPECT_EQ(decoded.at("requestId").to_int().value(), 70);
  EXPECT_EQ(decoded.at("exit")
                .to_object()
                .value()
                .at("value")
                .to_object()
                .value()
                .at("totalVal")
                .to_int()
                .value(),
            70);

  // Coalesced 2N-byte chunk of two N-byte complete frames succeeds when
  // max_buffer_size == N (each frame and retained pending bytes fit <= N).
  const auto ping = rfl::rpc::effect::msgpack::encode_ping();
  const std::size_t kPingSize = ping.size();
  std::vector<std::byte> two_pings;
  two_pings.insert(two_pings.end(), ping.begin(), ping.end());
  two_pings.insert(two_pings.end(), ping.begin(), ping.end());
  rfl::rpc::effect::msgpack::StreamDecoder exact_decoder(
      rfl::rpc::effect::msgpack::StreamOptions{.max_buffer_size = kPingSize});
  std::vector<std::vector<std::byte>> two_replies;
  const auto two_res = exact_decoder.feed_and_dispatch(
      two_pings, router,
      [&](const auto& _f) { two_replies.push_back(_f); });
  ASSERT_TRUE(two_res.has_value()) << two_res.error().what();
  EXPECT_EQ(*two_res, 2U);
  EXPECT_EQ(two_replies.size(), 2U);
  EXPECT_EQ(exact_decoder.buffered_size(), 0U);

  // Split partial prefix buffered, followed by rest of frame 1 + full frame 2
  // (total chunk > max_buffer_size == kPingSize) also succeeds incrementally.
  two_replies.clear();
  ASSERT_GT(kPingSize, 4U);
  const auto p1 = exact_decoder.feed_and_dispatch(
      std::span<const std::byte>(two_pings.data(), 4U), router,
      [&](const auto& _f) { two_replies.push_back(_f); });
  ASSERT_TRUE(p1.has_value());
  EXPECT_EQ(*p1, 0U);
  EXPECT_EQ(exact_decoder.buffered_size(), 4U);
  const auto p2 = exact_decoder.feed_and_dispatch(
      std::span<const std::byte>(two_pings.data() + 4U, two_pings.size() - 4U),
      router, [&](const auto& _f) { two_replies.push_back(_f); });
  ASSERT_TRUE(p2.has_value()) << p2.error().what();
  EXPECT_EQ(*p2, 2U);
  EXPECT_EQ(two_replies.size(), 2U);
  EXPECT_EQ(exact_decoder.buffered_size(), 0U);

  // Single frame strictly larger than max_buffer_size is still rejected.
  rfl::rpc::effect::msgpack::StreamDecoder tiny_decoder(
      rfl::rpc::effect::msgpack::StreamOptions{.max_buffer_size = kPingSize - 1U});
  EXPECT_FALSE(tiny_decoder.feed_and_dispatch(ping, router, [](const auto&) {})
                   .has_value());
  EXPECT_EQ(tiny_decoder.buffered_size(), 0U);

  // Oversized single complete frame rejected and cleared cleanly
  rfl::rpc::effect::msgpack::StreamDecoder small_decoder(
      rfl::rpc::effect::msgpack::StreamOptions{.max_buffer_size = 16U});
  const auto big_frame = mp::write(std::string(32, 'a'));
  const auto over = small_decoder.feed_and_dispatch(
      big_frame, router, [](const auto&) {});
  EXPECT_FALSE(over.has_value());
  EXPECT_EQ(small_decoder.buffered_size(), 0U);

  // Oversized incomplete frame fed byte-by-byte rejected once pending > 16
  const auto truncated_big =
      std::span<const std::byte>(big_frame.data(), 20U);
  bool rejected_partial = false;
  for (std::size_t i = 0; i < truncated_big.size(); ++i) {
    const auto r = small_decoder.feed_and_dispatch(
        std::span<const std::byte>(&truncated_big[i], 1U), router,
        [](const auto&) {});
    if (!r.has_value()) {
      rejected_partial = true;
      break;
    }
  }
  EXPECT_TRUE(rejected_partial);
  EXPECT_EQ(small_decoder.buffered_size(), 0U);

  // Malformed reserved byte 0xc1 rejected and cleared cleanly
  const auto bad = small_decoder.feed_and_dispatch(
      bytes_of({0xc1}), router, [](const auto&) {});
  EXPECT_FALSE(bad.has_value());
  EXPECT_EQ(small_decoder.buffered_size(), 0U);

  // Decoder recovers cleanly for subsequent valid frames
  std::vector<std::vector<std::byte>> recovered;
  const auto ok = small_decoder.feed_and_dispatch(
      rfl::rpc::effect::msgpack::encode_ping(), router,
      [&](const auto& _f) { recovered.push_back(_f); });
  ASSERT_TRUE(ok.has_value());
  EXPECT_EQ(*ok, 1U);
  ASSERT_EQ(recovered.size(), 1U);
  EXPECT_EQ(mp::read<rfl::Generic>(recovered[0])
                .value()
                .to_object()
                .value()
                .at("_tag")
                .to_string()
                .value(),
            "Pong");
}

}  // namespace test_rpc_msgpack
