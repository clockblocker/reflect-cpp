#include <gtest/gtest.h>

#include <array>
#include <bitset>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <tuple>
#include <unordered_map>
#include <variant>
#include <rfl.hpp>
#include <rfl/WireMetadata.hpp>
#include <rfl/json.hpp>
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

  // Negative integer to unsigned type matches JSON unsigned type-cast wording
  // (OBS status 401), while positive uint overflow retains out-of-range (402).
  const auto neg_to_u32 = mp::read<std::uint32_t>(mp::write(-1));
  ASSERT_FALSE(neg_to_u32.has_value());
  EXPECT_EQ(neg_to_u32.error().what(), "Could not cast to uint.");

  const auto pos_overflow_u32 =
      mp::read<std::uint32_t>(mp::write(std::uint64_t{4294967296ULL}));
  ASSERT_FALSE(pos_overflow_u32.has_value());
  EXPECT_NE(pos_overflow_u32.error().what().find("out of range"),
            std::string::npos);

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

// ---------------------------------------------------------------------------
// Comprehensive Layer-A Direct Table Engine Coverage
// ---------------------------------------------------------------------------

struct CustomOpaqueLeaf {
  std::variant<rfl::msgpack::Raw, rfl::Generic> payload =
      rfl::msgpack::Raw{};
};

struct MetaDto {
  int renamed_num = 0;
  int def_num = 77;
  std::string skipped_read = "keep_me";
  std::string skipped_write = "secret";
};

struct ReflectedPoint {
  int x = 0;
  int y = 0;
  bool operator==(const ReflectedPoint&) const = default;
};

struct ReflectionTypeBox {
  using ReflectionType = std::string;
  std::string inner{};
  const std::string& reflection() const { return inner; }
  static rfl::Result<ReflectionTypeBox> from_reflection(std::string _s) {
    if (_s.empty()) return rfl::error("empty reflection");
    return ReflectionTypeBox{std::move(_s)};
  }
};

}  // namespace test_rpc_msgpack

namespace rfl {

template <>
struct Metadata<test_rpc_msgpack::MetaDto> {
  static constexpr std::array<rfl::FieldMeta, 4> fields = {{
      {.name = "renamed_num", .rename = "renamedNum"},
      {.name = "def_num", .default_if_missing = true},
      {.name = "skipped_read", .skip_read = true},
      {.name = "skipped_write", .skip_write = true},
  }};
};

template <>
struct Reflector<test_rpc_msgpack::ReflectedPoint> {
  struct ReflType {
    int px = 0;
    int py = 0;
  };
  static ReflType from(const test_rpc_msgpack::ReflectedPoint& _p) {
    return ReflType{.px = _p.x, .py = _p.y};
  }
  static test_rpc_msgpack::ReflectedPoint to(const ReflType& _r) {
    return test_rpc_msgpack::ReflectedPoint{.x = _r.px, .y = _r.py};
  }
};

}  // namespace rfl

namespace rfl::parsing {

template <class ProcessorsType>
struct Parser<msgpack::native::Reader, msgpack::native::Writer,
              test_rpc_msgpack::CustomOpaqueLeaf, ProcessorsType> {
  using Leaf = test_rpc_msgpack::CustomOpaqueLeaf;
  using InputVarType = typename msgpack::native::Reader::InputVarType;

  static Result<Leaf> read(const msgpack::native::Reader& _r,
                           const InputVarType& _var) noexcept {
    auto res = Parser<msgpack::native::Reader, msgpack::native::Writer,
                      msgpack::Raw, ProcessorsType>::read(_r, _var);
    if (!res) return error(std::move(res).error());
    return Leaf{std::move(*res)};
  }

  template <class P>
  static void write(const msgpack::native::Writer& _w, const Leaf& _v,
                    const P& _parent) {
    if (const auto* r = std::get_if<msgpack::Raw>(&_v.payload)) {
      Parser<msgpack::native::Reader, msgpack::native::Writer, msgpack::Raw,
             ProcessorsType>::write(_w, *r, _parent);
    } else {
      Parser<msgpack::native::Reader, msgpack::native::Writer, Generic,
             ProcessorsType>::write(_w, std::get<Generic>(_v.payload), _parent);
    }
  }

  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::Any{}};
  }
};

}  // namespace rfl::parsing

namespace test_rpc_msgpack {

TEST(MsgPackDirectTableTest, AllTypesContainersHeapSpillAndStringApis) {
  struct Everything {
    std::int8_t i8 = -12;
    std::int16_t i16 = -3200;
    std::int32_t i32 = -123456;
    std::int64_t i64 = -9000000000000LL;
    std::uint8_t u8 = 201;
    std::uint16_t u16 = 60000;
    std::uint32_t u32 = 3500000000U;
    std::uint64_t u64 = 18000000000000000000ULL;
    long long ll_alias = -7777777777LL;
    float f32 = 1.5f;
    double f64 = -42.125;
    bool b = true;
    std::string str = "hello λ";
    rfl::Bytestring bytes{std::byte{0x01}, std::byte{0x02}, std::byte{0xff}};
    rfl::Vectorstring vstr{'a', 'b', 'c'};
    std::vector<std::uint8_t> u8_arr{10, 20, 30};
    std::vector<bool> bvec{true, false, true, true};
    std::vector<std::int32_t> i32vec{-1, 0, 100000};
    std::vector<std::int64_t> i64vec{-5000000000LL, 70};
    std::vector<std::uint32_t> u32vec{0U, 64U, 4000000000U};
    std::vector<std::uint64_t> u64vec{1ULL, 1000000000000ULL};
    std::vector<float> f32vec{0.25f, -3.5f};
    std::vector<double> f64vec{0.0, 0.5, -1.25};
    std::vector<std::string> svec{"one", "two", "three"};
    std::vector<std::vector<double>> meters{{0.1, 0.2, 0.3}, {0.4, 0.5, 0.6}};
    std::deque<int> deq{7, 8};
    std::list<std::string> lst{"x", "y"};
    std::set<int> st{1, 2, 3};
    std::array<int, 3> arr{11, 22, 33};
    std::tuple<int, std::string, double> tup{9, "tup", 2.5};
    std::pair<std::string, int> pr{"pk", 42};
    std::map<std::string, int> mp_map{{"a", 1}, {"b", 2}};
    std::unordered_map<std::string, double> umap{{"pi", 3.14}};
    rfl::Object<int> obj{};
    std::optional<std::int32_t> opt_i32 = 55;
    std::optional<std::string> opt_str_none = std::nullopt;
    rfl::Omittable<int> omit_val = 88;
    rfl::Omittable<int> omit_none = rfl::omitted;
    rfl::Omittable<std::optional<int>> omit_nullable_nil = std::nullopt;
    rfl::Present<std::optional<int>> present_null = std::nullopt;
    rfl::Present<std::optional<int>> present_val = 19;
    std::unique_ptr<int> uptr = std::make_unique<int>(101);
    std::shared_ptr<std::string> sptr = std::make_shared<std::string>("sp");
    rfl::Box<int> box = rfl::Box<int>::make(202);
    rfl::Ref<std::string> ref = rfl::Ref<std::string>::make("rf");
    std::bitset<12> bits{0b101011001010ULL};
    rfl::Nothing nothing{};
    std::string big_payload = std::string(6000, 'Z');  // > 4 KiB stack spill
  };

  Everything in{};
  in.obj["k1"] = 10;
  in.obj["k2"] = 20;

  for (const bool use_records : {false, true}) {
    const mp::WriteOptions wopts{.msgpackr_records = use_records};
    const auto vec_bytes = mp::write(in, wopts);
    const auto str_bytes = mp::write_string(in, wopts);
    ASSERT_EQ(vec_bytes.size(), str_bytes.size());
    EXPECT_EQ(std::memcmp(vec_bytes.data(), str_bytes.data(), vec_bytes.size()),
              0);

    std::string appended_str = "HDR";
    mp::write_into(in, appended_str, wopts);
    ASSERT_EQ(appended_str.size(), 3U + str_bytes.size());
    EXPECT_EQ(appended_str.substr(0, 3), "HDR");
    EXPECT_EQ(appended_str.substr(3), str_bytes);

    // Ensure std::vector<uint8_t> encoded as an array (NOT MessagePack bin)
    const auto u8_wire = mp::write(std::vector<std::uint8_t>{10, 20, 30});
    ASSERT_EQ(u8_wire.size(), 4U);
    EXPECT_EQ(std::to_integer<std::uint8_t>(u8_wire[0]), 0x93U);

    const auto dec = mp::read<Everything, rfl::NoExtraFields>(str_bytes);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->i8, in.i8);
    EXPECT_EQ(dec->i16, in.i16);
    EXPECT_EQ(dec->i32, in.i32);
    EXPECT_EQ(dec->i64, in.i64);
    EXPECT_EQ(dec->u8, in.u8);
    EXPECT_EQ(dec->u16, in.u16);
    EXPECT_EQ(dec->u32, in.u32);
    EXPECT_EQ(dec->u64, in.u64);
    EXPECT_EQ(dec->ll_alias, in.ll_alias);
    EXPECT_FLOAT_EQ(dec->f32, in.f32);
    EXPECT_DOUBLE_EQ(dec->f64, in.f64);
    EXPECT_EQ(dec->b, in.b);
    EXPECT_EQ(dec->str, in.str);
    EXPECT_EQ(dec->bytes, in.bytes);
    EXPECT_EQ(dec->vstr, in.vstr);
    EXPECT_EQ(dec->u8_arr, in.u8_arr);
    EXPECT_EQ(dec->bvec, in.bvec);
    EXPECT_EQ(dec->i32vec, in.i32vec);
    EXPECT_EQ(dec->i64vec, in.i64vec);
    EXPECT_EQ(dec->u32vec, in.u32vec);
    EXPECT_EQ(dec->u64vec, in.u64vec);
    EXPECT_EQ(dec->f32vec, in.f32vec);
    EXPECT_EQ(dec->f64vec, in.f64vec);
    EXPECT_EQ(dec->svec, in.svec);
    EXPECT_EQ(dec->meters, in.meters);
    EXPECT_EQ(dec->deq, in.deq);
    EXPECT_EQ(dec->lst, in.lst);
    EXPECT_EQ(dec->st, in.st);
    EXPECT_EQ(dec->arr, in.arr);
    EXPECT_EQ(dec->tup, in.tup);
    EXPECT_EQ(dec->pr, in.pr);
    EXPECT_EQ(dec->mp_map, in.mp_map);
    EXPECT_EQ(dec->umap, in.umap);
    EXPECT_EQ(dec->obj.at("k1"), 10);
    EXPECT_EQ(dec->obj.at("k2"), 20);
    EXPECT_EQ(dec->opt_i32, 55);
    EXPECT_FALSE(dec->opt_str_none.has_value());
    EXPECT_EQ(dec->omit_val.value(), 88);
    EXPECT_FALSE(dec->omit_none.has_value());
    ASSERT_TRUE(dec->omit_nullable_nil.has_value());
    EXPECT_FALSE(dec->omit_nullable_nil.value().has_value());
    EXPECT_FALSE(dec->present_null.value().has_value());
    EXPECT_EQ(dec->present_val.value(), 19);
    ASSERT_TRUE(dec->uptr != nullptr);
    EXPECT_EQ(*dec->uptr, 101);
    ASSERT_TRUE(dec->sptr != nullptr);
    EXPECT_EQ(*dec->sptr, "sp");
    EXPECT_EQ(*dec->box, 202);
    EXPECT_EQ(*dec->ref, "rf");
    EXPECT_EQ(dec->bits, in.bits);
    EXPECT_EQ(dec->big_payload, in.big_payload);
    // Omittable<int> must reject explicit nil (unlike std::optional<int>)
    struct OmitStrict {
      rfl::Omittable<int> x = rfl::omitted;
    };
    const auto explicit_nil = bytes_of({0x81, 0xa1, 'x', 0xc0});
    EXPECT_FALSE(mp::read<OmitStrict>(explicit_nil).has_value());
    const auto empty_map = bytes_of({0x80});
    const auto omit_ok = mp::read<OmitStrict>(empty_map);
    ASSERT_TRUE(omit_ok.has_value());
    EXPECT_FALSE(omit_ok->x.has_value());
  }
}

TEST(MsgPackDirectTableTest, MetadataFlattenExtraFieldsSlotsAndMultiErrors) {
  // 1. Out-of-band rfl::Metadata (rename, default_if_missing, skip_read, skip_write)
  {
    MetaDto in{.renamed_num = 12,
               .def_num = 99,
               .skipped_read = "ignored",
               .skipped_write = "do_not_emit"};
    const auto wire = mp::write(in);
    const auto gen = mp::read<rfl::Generic>(wire).value().to_object().value();
    EXPECT_EQ(gen.at("renamedNum").to_int().value(), 12);
    EXPECT_EQ(gen.at("def_num").to_int().value(), 99);
    EXPECT_FALSE(gen.get("skipped_write").has_value());

    // Decode with def_num omitted, skipped_read supplied, and skipped_write present
    const auto partial_missing_sw =
        bytes_of({0x82, 0xaa, 'r', 'e', 'n', 'a', 'm', 'e', 'd', 'N', 'u', 'm',
                  0x05, 0xac, 's', 'k', 'i', 'p', 'p', 'e', 'd', '_', 'r', 'e',
                  'a', 'd', 0xa3, 'b', 'a', 'd'});
    EXPECT_FALSE((mp::read<MetaDto, rfl::NoExtraFields>(partial_missing_sw)
                      .has_value()));

    const auto partial = bytes_of(
        {0x83, 0xaa, 'r', 'e', 'n', 'a', 'm', 'e', 'd', 'N', 'u', 'm', 0x05,
         0xac, 's', 'k', 'i', 'p', 'p', 'e', 'd', '_', 'r', 'e', 'a', 'd', 0xa3,
         'b', 'a', 'd', 0xad, 's', 'k', 'i', 'p', 'p', 'e', 'd', '_', 'w', 'r',
         'i', 't', 'e', 0xa2, 'o', 'k'});
    const auto dec = mp::read<MetaDto, rfl::NoExtraFields>(partial);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->renamed_num, 5);
    EXPECT_EQ(dec->def_num, 77);
    EXPECT_EQ(dec->skipped_read, "keep_me");
    EXPECT_EQ(dec->skipped_write, "ok");
  }

  // 2. Flatten + non-default-constructible Validator + const field + ExtraFields
  //    (exercises DirectFlatSlots slots_mode=true end-to-end!)
  {
    struct BasePart {
      rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> title;
      long long raw_ll;
    };
    struct DerivedSlots {
      rfl::Flatten<BasePart> base;
      const int pinned;
      std::optional<int> opt_num;
      rfl::ExtraFields<rfl::Generic> extras;
    };

    rfl::ExtraFields<rfl::Generic> ex;
    ex["dynA"] = std::int64_t{70};
    ex["dynB"] = std::string("extra");
    DerivedSlots in{.base = BasePart{.title = "ok", .raw_ll = -9999999999LL},
                    .pinned = 42,
                    .opt_num = std::nullopt,
                    .extras = ex};
    for (const bool use_records : {false, true}) {
      const auto wire =
          mp::write(in, mp::WriteOptions{.msgpackr_records = use_records});
      const auto dec = mp::read<DerivedSlots>(wire);
      ASSERT_TRUE(dec.has_value()) << dec.error().what();
      EXPECT_EQ(dec->base.value().title.value(), "ok");
      EXPECT_EQ(dec->base.value().raw_ll, -9999999999LL);
      EXPECT_EQ(dec->pinned, 42);
      EXPECT_FALSE(dec->opt_num.has_value());
      EXPECT_EQ(dec->extras.at("dynA").to_int().value(), 70);
      EXPECT_EQ(dec->extras.at("dynB").to_string().value(), "extra");
    }
  }

  // 3. Unseen optional field with non-empty default initializer resets unless
  //    DefaultIfMissing is active; wide struct (>=5 fields) exercises hash table
  //    on out-of-order wire keys + multi-error reporting & FailFast.
  {
    struct WideDto {
      int f0 = 0;
      int f1 = 0;
      int f2 = 0;
      int f3 = 0;
      int f4 = 0;
      int f5 = 0;
      std::optional<int> opt_with_init = 123;
    };
    // Supply keys out-of-order and omit opt_with_init
    rfl::Generic::Object m;
    m["f5"] = std::int64_t{5};
    m["f2"] = std::int64_t{2};
    m["f0"] = std::int64_t{0};
    m["f4"] = std::int64_t{4};
    m["f1"] = std::int64_t{1};
    m["f3"] = std::int64_t{3};
    const auto wire = mp::write(rfl::Generic(m));

    const auto dec = mp::read<WideDto>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->f0, 0);
    EXPECT_EQ(dec->f3, 3);
    EXPECT_EQ(dec->f5, 5);
    EXPECT_FALSE(dec->opt_with_init.has_value());

    const auto dec_dim = mp::read<WideDto, rfl::DefaultIfMissing>(wire);
    ASSERT_TRUE(dec_dim.has_value()) << dec_dim.error().what();
    EXPECT_EQ(dec_dim->opt_with_init, 123);

    // Multi-error: wrong type on f1, unused key "bogus", missing f4 & f5
    rfl::Generic::Object bad;
    bad["f0"] = std::int64_t{0};
    bad["f1"] = std::string("oops");
    bad["f2"] = std::int64_t{2};
    bad["f3"] = std::int64_t{3};
    bad["bogus"] = std::int64_t{99};
    const auto bad_wire = mp::write(rfl::Generic(bad));

    const auto multi = mp::read<WideDto, rfl::NoExtraFields>(bad_wire);
    ASSERT_FALSE(multi.has_value());
    EXPECT_GE(multi.error().details().size(), 4U);
    EXPECT_NE(multi.error().what().find("f1"), std::string::npos);
    EXPECT_NE(multi.error().what().find("bogus"), std::string::npos);
    EXPECT_NE(multi.error().what().find("Field named 'f4' not found"),
              std::string::npos);

    const auto fast =
        mp::read<WideDto, rfl::NoExtraFields, rfl::FailFast>(bad_wire);
    ASSERT_FALSE(fast.has_value());
    EXPECT_EQ(fast.error().details().size(), 1U);

    // Duplicate keys on typed structs use first-wins semantics (matching
    // ViewReader & DirectJsonReader) while still enforcing ReadOptions on the
    // ignored duplicate value.
    struct DupStruct {
      std::string name{};
    };
    const auto dup_wire = bytes_of({
        0x82, 0xa4, 'n', 'a', 'm', 'e', 0xa5, 'f', 'i', 'r', 's', 't',
        0xa4, 'n', 'a', 'm', 'e', 0xa6, 's', 'e', 'c', 'o', 'n', 'd',
    });
    const auto dup_dec =
        mp::read<DupStruct, rfl::NoExtraFields>(dup_wire,
                                                mp::ReadOptions::json_compatible());
    ASSERT_TRUE(dup_dec.has_value()) << dup_dec.error().what();
    EXPECT_EQ(dup_dec->name, "first");

    const auto dup_bad_utf8 = bytes_of({
        0x82, 0xa4, 'n', 'a', 'm', 'e', 0xa5, 'f', 'i', 'r', 's', 't',
        0xa4, 'n', 'a', 'm', 'e', 0xa2, 0xff, 0xfe,
    });
    EXPECT_FALSE(
        mp::read<DupStruct>(dup_bad_utf8, mp::ReadOptions::json_compatible())
            .has_value());
  }
}

TEST(MsgPackDirectTableTest, EnumsLiteralsVariantsTaggedUnionsAndCustomLeaf) {
  enum class Color { Red = 1, Green = 2, Blue = 3 };
  struct AltA {
    int a = 0;
  };
  struct AltEmpty {};
  struct AltOwns {
    rfl::Literal<"Owns"> kind{};
    std::string label{};
  };
  using MyTU = rfl::TaggedUnion<"kind", AltA, AltEmpty, AltOwns>;

  struct ComplexDto {
    Color color = Color::Green;
    rfl::Literal<"alpha", "beta"> lit = rfl::Literal<"alpha", "beta">::make<"beta">();
    std::variant<int, std::string> std_var = std::string("hello");
    rfl::Variant<int, std::string> rfl_var = 77;
    MyTU tu = AltA{.a = 9};
    ReflectedPoint pt{.x = 3, .y = 4};
    ReflectionTypeBox rbox{.inner = "boxed"};
    CustomOpaqueLeaf leaf{};
  };

  ComplexDto in{};
  rfl::Generic::Object leaf_obj;
  leaf_obj["nested"] = std::int64_t{65};
  in.leaf.payload = rfl::Generic(leaf_obj);

  for (const bool use_records : {false, true}) {
    const auto wire = mp::write(
        in, mp::WriteOptions{.msgpackr_records = use_records});
    const auto dec =
        mp::read<ComplexDto, rfl::EnumNamesOnly, rfl::NoExtraFields>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->color, Color::Green);
    EXPECT_EQ(dec->lit.name(), "beta");
    EXPECT_EQ(std::get<std::string>(dec->std_var), "hello");
    EXPECT_EQ(rfl::get<int>(dec->rfl_var), 77);
    ASSERT_TRUE(rfl::holds_alternative<AltA>(dec->tu.variant()));
    EXPECT_EQ(rfl::get<AltA>(dec->tu.variant()).a, 9);
    EXPECT_EQ(dec->pt, (ReflectedPoint{.x = 3, .y = 4}));
    EXPECT_EQ(dec->rbox.inner, "boxed");
    ASSERT_TRUE(std::holds_alternative<rfl::msgpack::Raw>(dec->leaf.payload));
    EXPECT_EQ(std::get<rfl::msgpack::Raw>(dec->leaf.payload)
                  .to_generic()
                  .value()
                  .to_object()
                  .value()
                  .at("nested")
                  .to_int()
                  .value(),
              65);
  }

  // Empty TaggedUnion alt + Owns-discriminator alt + DefaultTag
  {
    const auto empty_wire = mp::write(MyTU(AltEmpty{}));
    const auto empty_dec = mp::read<MyTU, rfl::NoExtraFields>(empty_wire);
    ASSERT_TRUE(empty_dec.has_value()) << empty_dec.error().what();
    EXPECT_TRUE(rfl::holds_alternative<AltEmpty>(empty_dec->variant()));

    const auto owns_wire = mp::write(MyTU(AltOwns{.label = "hi"}));
    const auto owns_dec = mp::read<MyTU, rfl::NoExtraFields>(owns_wire);
    ASSERT_TRUE(owns_dec.has_value()) << owns_dec.error().what();
    ASSERT_TRUE(rfl::holds_alternative<AltOwns>(owns_dec->variant()));
    EXPECT_EQ(rfl::get<AltOwns>(owns_dec->variant()).label, "hi");

    // Missing discriminator with DefaultTag<"kind", "AltEmpty">
    const auto no_disc = bytes_of({0x80});
    const auto def_dec =
        mp::read<MyTU, rfl::DefaultTag<"kind", "AltEmpty">, rfl::NoExtraFields>(
            no_disc);
    ASSERT_TRUE(def_dec.has_value()) << def_dec.error().what();
    EXPECT_TRUE(rfl::holds_alternative<AltEmpty>(def_dec->variant()));
  }

  // UnderlyingEnums + EnumNamesOnly rejection
  {
    const auto uwire = mp::write<rfl::UnderlyingEnums>(Color::Blue);
    const auto udec = mp::read<Color, rfl::UnderlyingEnums>(uwire);
    ASSERT_TRUE(udec.has_value());
    EXPECT_EQ(*udec, Color::Blue);

    const auto numeric_str = mp::write(std::string("2"));
    EXPECT_TRUE(mp::read<Color>(numeric_str).has_value());
    EXPECT_FALSE((mp::read<Color, rfl::EnumNamesOnly>(numeric_str).has_value()));
  }
}

TEST(MsgPackDirectTableTest, RawSsoBoundariesAndMaterialization) {
  // Default ctor -> 1-byte nil (0xc0) inline
  rfl::msgpack::Raw r0;
  EXPECT_TRUE(r0.is_nil());
  EXPECT_EQ(r0.size(), 1U);
  EXPECT_EQ(r0.bytes().size(), 1U);

  // Empty span -> 1-byte nil (0xc0)
  auto r_empty = rfl::msgpack::Raw::from_trusted_bytes(
      std::span<const std::byte>{}, false);
  EXPECT_TRUE(r_empty.is_nil());
  EXPECT_EQ(r_empty.size(), 1U);

  // 32-byte payload (exact SSO boundary: fixstr of 31 chars = 1 + 31 = 32 B)
  const std::string s31(31, 'a');
  const auto wire32 = mp::write(s31);
  ASSERT_EQ(wire32.size(), 32U);
  auto r32 = rfl::msgpack::Raw::from_trusted_bytes(
      std::span<const std::byte>(wire32.data(), wire32.size()), false);
  EXPECT_EQ(r32.size(), 32U);
  EXPECT_EQ(r32.bytes().size(), 32U);

  // 33-byte payload (str8 of 32 chars = 2 + 32 = 34 B -> heap)
  const std::string s32(32, 'b');
  const auto wire34 = mp::write(s32);
  ASSERT_EQ(wire34.size(), 34U);
  auto r34 = rfl::msgpack::Raw::from_trusted_bytes(
      std::span<const std::byte>(wire34.data(), wire34.size()), false);
  EXPECT_EQ(r34.size(), 34U);

  // Copy & move across inline <-> heap transitions
  rfl::msgpack::Raw copy_inline(r32);
  EXPECT_EQ(copy_inline, r32);
  rfl::msgpack::Raw copy_heap(r34);
  EXPECT_EQ(copy_heap, r34);

  copy_inline = r34;  // inline -> heap copy assign
  EXPECT_EQ(copy_inline, r34);
  copy_inline = r32;  // heap -> inline copy assign
  EXPECT_EQ(copy_inline, r32);

  rfl::msgpack::Raw moved_heap(std::move(copy_heap));
  EXPECT_EQ(moved_heap, r34);
  EXPECT_TRUE(copy_heap.is_nil());

  copy_inline = std::move(moved_heap);  // inline -> heap move assign
  EXPECT_EQ(copy_inline, r34);
  EXPECT_TRUE(moved_heap.is_nil());

  rfl::msgpack::Raw moved_inline(std::move(r32));
  EXPECT_EQ(moved_inline.size(), 32U);
  copy_inline = std::move(moved_inline);  // heap -> inline move assign
  EXPECT_EQ(copy_inline.size(), 32U);

  // assign_trusted_bytes inline <-> heap <-> empty
  copy_inline.assign_trusted_bytes(wire34, false);
  EXPECT_EQ(copy_inline, r34);
  copy_inline.assign_trusted_bytes(wire32, false);
  EXPECT_EQ(copy_inline.size(), 32U);
  copy_inline.assign_trusted_bytes({}, false);
  EXPECT_TRUE(copy_inline.is_nil());

  // Race-free const .vec() returns an owning copy without mutating inline
  // storage or invalidating previously borrowed bytes() spans.
  const auto r_const = rfl::msgpack::Raw::from_trusted_bytes(
      std::span<const std::byte>(wire32.data(), wire32.size()), false);
  const auto borrowed_before = r_const.bytes();
  const auto vec_copy = r_const.vec();
  const auto borrowed_after = r_const.bytes();
  EXPECT_EQ(vec_copy, wire32);
  EXPECT_EQ(borrowed_before.data(), borrowed_after.data());
  EXPECT_EQ(borrowed_after.size(), 32U);
  EXPECT_EQ(std::memcmp(borrowed_before.data(), wire32.data(), 32U), 0);

  // Self-assignment and nested-subspan aliasing into inline_buf_ and heap_.
  // 1) Inline self-assign + inline overlapping nested subspan.
  const std::string inner_inline = "nested_inline_value";
  const auto outer_inline_wire = mp::write(std::vector<std::string>{inner_inline});
  ASSERT_LE(outer_inline_wire.size(), rfl::msgpack::Raw::kInlineCap);
  auto self_inline = rfl::msgpack::Raw::from_trusted_bytes(
      std::span<const std::byte>(outer_inline_wire.data(),
                                 outer_inline_wire.size()),
      false);
  self_inline.assign_trusted_bytes(self_inline.bytes(), false);
  EXPECT_EQ(self_inline.vec(), outer_inline_wire);
  // First byte is fixarray(1) (0x91); subspan(1) is the nested fixstr value.
  const auto expected_inner_inline = mp::write(inner_inline);
  self_inline.assign_trusted_bytes(self_inline.bytes().subspan(1U), false);
  EXPECT_EQ(self_inline.vec(), expected_inner_inline);

  // 2) Heap self-assign + heap overlapping nested subspan (> kInlineCap)
  //    + heap -> inline shrinking nested subspan (<= kInlineCap).
  const std::string inner_heap(40U, 'h');
  const auto outer_heap_wire = mp::write(std::vector<std::string>{inner_heap});
  ASSERT_GT(outer_heap_wire.size(), rfl::msgpack::Raw::kInlineCap);
  auto self_heap = rfl::msgpack::Raw::from_trusted_bytes(outer_heap_wire, false);
  self_heap.assign_trusted_bytes(self_heap.bytes(), false);
  EXPECT_EQ(self_heap.vec(), outer_heap_wire);
  const auto expected_inner_heap = mp::write(inner_heap);
  ASSERT_GT(expected_inner_heap.size(), rfl::msgpack::Raw::kInlineCap);
  self_heap.assign_trusted_bytes(self_heap.bytes().subspan(1U), false);
  EXPECT_EQ(self_heap.vec(), expected_inner_heap);

  // Heap -> inline nested subspan (outer > 32B, inner <= 32B).
  const auto mixed_wire = mp::write(
      std::vector<std::string>{std::string(36U, 'p'), std::string("tiny")});
  ASSERT_GT(mixed_wire.size(), rfl::msgpack::Raw::kInlineCap);
  const auto expected_tiny = mp::write(std::string("tiny"));
  ASSERT_LE(expected_tiny.size(), rfl::msgpack::Raw::kInlineCap);
  auto heap_to_inline = rfl::msgpack::Raw::from_trusted_bytes(mixed_wire, false);
  heap_to_inline.assign_trusted_bytes(
      heap_to_inline.bytes().subspan(mixed_wire.size() - expected_tiny.size()),
      false);
  EXPECT_EQ(heap_to_inline.vec(), expected_tiny);
}

TEST(MsgPackDirectTableTest, OmittableAndPresentFastTagsAndVecArrays) {
  struct FastTagRecord {
    rfl::Omittable<bool> ob;
    rfl::Omittable<std::int32_t> oi32;
    rfl::Omittable<std::int64_t> oi64;
    rfl::Omittable<std::uint32_t> ou32;
    rfl::Omittable<std::uint64_t> ou64;
    rfl::Omittable<double> of64;
    rfl::Omittable<std::string> ostr;
    rfl::Omittable<rfl::msgpack::Raw> oraw;
    rfl::Present<std::optional<bool>> pb;
    rfl::Present<std::optional<std::int64_t>> pi64;
    rfl::Present<std::optional<std::uint64_t>> pu64;
    rfl::Present<std::optional<std::string>> pstr;
    std::vector<std::array<float, 3>> levels;
    std::vector<std::array<double, 2>> coords;
  };

  FastTagRecord full{
      .ob = true,
      .oi32 = -42,
      .oi64 = -10000000000LL,
      .ou32 = 77U,
      .ou64 = 999999999999ULL,
      .of64 = 3.25,
      .ostr = std::string("hello"),
      .oraw = rfl::msgpack::Raw::from_trusted_bytes(mp::write(12345)),
      .pb = std::optional<bool>(false),
      .pi64 = std::optional<std::int64_t>(-99),
      .pu64 = std::optional<std::uint64_t>(std::nullopt),
      .pstr = std::optional<std::string>("present_val"),
      .levels = {{0.1f, 0.2f, 0.3f}, {0.4f, 0.5f, 0.6f}},
      .coords = {{1.5, -2.5}},
  };

  for (const bool use_records : {false, true}) {
    const mp::WriteOptions wopts{.msgpackr_records = use_records};
    const auto wire = mp::write(full, wopts);
    const auto wire_str = mp::write_string(full, wopts);
    ASSERT_EQ(wire.size(), wire_str.size());
    EXPECT_EQ(std::memcmp(wire.data(), wire_str.data(), wire.size()), 0);

    const auto dec = mp::read<FastTagRecord>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->ob.value(), true);
    EXPECT_EQ(dec->oi32.value(), -42);
    EXPECT_EQ(dec->oi64.value(), -10000000000LL);
    EXPECT_EQ(dec->ou32.value(), 77U);
    EXPECT_EQ(dec->ou64.value(), 999999999999ULL);
    EXPECT_DOUBLE_EQ(dec->of64.value(), 3.25);
    EXPECT_EQ(dec->ostr.value(), "hello");
    EXPECT_EQ(dec->oraw.value(), full.oraw.value());
    EXPECT_EQ(dec->pb.value(), std::optional<bool>(false));
    EXPECT_EQ(dec->pi64.value(), std::optional<std::int64_t>(-99));
    EXPECT_FALSE(dec->pu64.value().has_value());
    EXPECT_EQ(dec->pstr.value(), std::optional<std::string>("present_val"));
    ASSERT_EQ(dec->levels.size(), 2U);
    EXPECT_FLOAT_EQ(dec->levels[0][0], 0.1f);
    EXPECT_FLOAT_EQ(dec->levels[1][2], 0.6f);
    ASSERT_EQ(dec->coords.size(), 1U);
    EXPECT_DOUBLE_EQ(dec->coords[0][1], -2.5);
  }

  // Omitted Omittables + null Presents round-trip
  FastTagRecord sparse{
      .pb = std::nullopt,
      .pi64 = std::nullopt,
      .pu64 = std::nullopt,
      .pstr = std::nullopt,
      .levels = {},
      .coords = {},
  };
  {
    std::string into_str;
    mp::write_into(sparse, into_str);
    const auto dec = mp::read<FastTagRecord>(into_str);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_FALSE(dec->ob.has_value());
    EXPECT_FALSE(dec->oi32.has_value());
    EXPECT_FALSE(dec->ostr.has_value());
    EXPECT_FALSE(dec->oraw.has_value());
    EXPECT_FALSE(dec->pb.value().has_value());
    EXPECT_FALSE(dec->pstr.value().has_value());
  }

  // Strict Omittable<T> rejects explicit nil (`0xc0`) on non-Raw fields
  {
    struct SingleOmit {
      rfl::Omittable<std::string> ostr;
      rfl::Omittable<std::uint64_t> ou64;
      rfl::Omittable<rfl::msgpack::Raw> oraw;
    };
    const auto bad_str = mp::write(
        std::map<std::string, std::optional<int>>{{"ostr", std::nullopt}});
    EXPECT_FALSE(mp::read<SingleOmit>(bad_str).has_value());

    const auto bad_u64 = mp::write(
        std::map<std::string, std::optional<int>>{{"ou64", std::nullopt}});
    EXPECT_FALSE(mp::read<SingleOmit>(bad_u64).has_value());

    // Omittable<Raw> accepts explicit nil as Raw(0xc0)
    const auto ok_raw = mp::write(
        std::map<std::string, std::optional<int>>{{"oraw", std::nullopt}});
    const auto dec_raw = mp::read<SingleOmit>(ok_raw);
    ASSERT_TRUE(dec_raw.has_value()) << dec_raw.error().what();
    ASSERT_TRUE(dec_raw->oraw.has_value());
    EXPECT_TRUE(dec_raw->oraw->is_nil());
  }

  // Missing Present<std::optional<T>> key is rejected
  {
    struct SinglePres {
      rfl::Present<std::optional<std::string>> pstr;
    };
    const auto empty_map = bytes_of({0x80});
    EXPECT_FALSE(mp::read<SinglePres>(empty_map).has_value());
  }
}

// ---------------------------------------------------------------------------
// Pass 4: DirectCodec<T>, Zero-DOM NamedTuple, Enum Canonicalization & Direct
// Slots-Mode Result<T> Construction
// ---------------------------------------------------------------------------

struct DualWireRaw {
  std::variant<rfl::msgpack::Raw, rfl::Generic> payload = rfl::msgpack::Raw();

  DualWireRaw() = default;
  explicit DualWireRaw(rfl::msgpack::Raw _raw) noexcept
      : payload(std::move(_raw)) {}
  explicit DualWireRaw(rfl::Generic _g) : payload(std::move(_g)) {}

  // Deliberately traps if legacy DOM Parser/from_native_msgpack_obj is ever
  // invoked instead of DirectCodec<DualWireRaw>.
  static rfl::Result<DualWireRaw> from_native_msgpack_obj(
      const mp::Reader::InputVarType&) noexcept {
    return rfl::error("Legacy DOM path must not be called for DualWireRaw");
  }

  bool is_raw() const noexcept {
    return std::holds_alternative<rfl::msgpack::Raw>(payload);
  }
  const rfl::msgpack::Raw& raw() const {
    return std::get<rfl::msgpack::Raw>(payload);
  }
};

struct CheckedMapRaw {
  rfl::msgpack::Raw raw = rfl::msgpack::Raw();
};

struct OmittableDirectRaw {
  std::optional<rfl::msgpack::Raw> value = std::nullopt;
};

}  // namespace test_rpc_msgpack

namespace rfl::msgpack::native {

template <>
struct DirectCodec<test_rpc_msgpack::DualWireRaw> {
  static constexpr bool enabled = true;
  static constexpr bool may_contain_enum = false;

  static test_rpc_msgpack::DualWireRaw from_raw(
      rfl::msgpack::Raw&& _raw) noexcept {
    return test_rpc_msgpack::DualWireRaw(std::move(_raw));
  }

  static void write(const test_rpc_msgpack::DualWireRaw& _v,
                    DirectWriter& _out) {
    if (const auto* r = std::get_if<rfl::msgpack::Raw>(&_v.payload)) {
      _out.write_raw(*r);
    } else {
      _out.write_generic(std::get<rfl::Generic>(_v.payload));
    }
  }
};

template <>
struct DirectCodec<test_rpc_msgpack::CheckedMapRaw> {
  static constexpr bool enabled = true;

  static rfl::Result<test_rpc_msgpack::CheckedMapRaw> from_raw(
      rfl::msgpack::Raw&& _raw) noexcept {
    if (!_raw.is_map() || _raw.is_empty_map()) {
      return rfl::error("CheckedMapRaw requires a non-empty MessagePack map");
    }
    return test_rpc_msgpack::CheckedMapRaw{.raw = std::move(_raw)};
  }

  static void write(const test_rpc_msgpack::CheckedMapRaw& _v,
                    DirectWriter& _out) {
    _out.write_raw(_v.raw);
  }
};

template <>
struct DirectCodec<test_rpc_msgpack::OmittableDirectRaw> {
  static constexpr bool enabled = true;

  static test_rpc_msgpack::OmittableDirectRaw from_raw(
      rfl::msgpack::Raw&& _raw) noexcept {
    if (_raw.is_nil()) {
      return test_rpc_msgpack::OmittableDirectRaw{.value = std::nullopt};
    }
    return test_rpc_msgpack::OmittableDirectRaw{.value = std::move(_raw)};
  }

  static void write(const test_rpc_msgpack::OmittableDirectRaw& _v,
                    DirectWriter& _out) {
    if (!_v.value.has_value()) {
      _out.write_nil();
    } else {
      _out.write_raw(*_v.value);
    }
  }

  static bool is_empty(const test_rpc_msgpack::OmittableDirectRaw& _v) noexcept {
    return !_v.value.has_value();
  }
};

}  // namespace rfl::msgpack::native

namespace test_rpc_msgpack {

TEST(MsgPackDirectTableTest, DirectCodecZeroDomRoundTripAndOmission) {
  using NonEmptyStr = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;
  struct WireDto {
    NonEmptyStr input_name;
    DualWireRaw settings;
    std::optional<DualWireRaw> opt_settings = std::nullopt;
    rfl::Omittable<DualWireRaw> omit_settings{};
    rfl::Present<std::optional<CheckedMapRaw>> checked = std::nullopt;
    std::unordered_map<std::string, DualWireRaw> extra_map{};
  };

  static_assert(!mp::internal::mp_type_may_contain_enum<DualWireRaw>());
  static_assert(!mp::internal::mp_type_may_contain_enum<WireDto>());
  static_assert(
      std::is_same_v<
          mp::internal::direct_mp_reader_processors_t<WireDto,
                                                      rfl::EnumNamesOnly>,
          rfl::Processors<>>);

  rfl::Generic::Object obj;
  obj["fps"] = std::int64_t{60};
  obj["label"] = std::string("cam");
  const auto map_raw = rfl::msgpack::Raw::from_generic(rfl::Generic(obj));
  ASSERT_TRUE(map_raw.has_value());

  WireDto in{
      .input_name = NonEmptyStr::from_value("Mic/Aux").value(),
      .settings = DualWireRaw(rfl::Generic(obj)),
      .opt_settings = DualWireRaw(*map_raw),
      .omit_settings = DualWireRaw(*map_raw),
      .checked = CheckedMapRaw{.raw = *map_raw},
      .extra_map = {{"k1", DualWireRaw(*map_raw)}},
  };

  for (const bool use_records : {false, true}) {
    const auto wire =
        mp::write(in, mp::WriteOptions{.msgpackr_records = use_records});
    const auto dec = mp::read<WireDto, rfl::EnumNamesOnly>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->input_name.value(), "Mic/Aux");
    ASSERT_TRUE(dec->settings.is_raw());
    EXPECT_EQ(dec->settings.raw().to_generic().value().to_object().value()
                  .at("fps").to_int().value(),
              60);
    ASSERT_TRUE(dec->opt_settings.has_value());
    EXPECT_TRUE(dec->opt_settings->is_raw());
    ASSERT_TRUE(dec->omit_settings.has_value());
    EXPECT_TRUE(dec->omit_settings->is_raw());
    ASSERT_TRUE(dec->checked.value().has_value());
    EXPECT_TRUE(dec->checked.value()->raw.is_map());
    ASSERT_EQ(dec->extra_map.size(), 1U);
    EXPECT_TRUE(dec->extra_map.at("k1").is_raw());
  }

  // Root DirectCodec read/write (span + pre-parsed DOM node) never hits legacy
  const auto root_wire = mp::write(DualWireRaw(*map_raw));
  const auto root_dec = mp::read<DualWireRaw>(root_wire);
  ASSERT_TRUE(root_dec.has_value()) << root_dec.error().what();
  EXPECT_TRUE(root_dec->is_raw());
  EXPECT_EQ(root_dec->raw(), *map_raw);

  mp::internal::MsgPackDoc doc;
  ASSERT_FALSE(
      mp::internal::parse_doc(root_wire, mp::ReadOptions{}, doc, true)
          .has_value());
  const auto node_dec =
      mp::read<DualWireRaw>(mp::Reader::InputVarType{&doc, doc.root});
  ASSERT_TRUE(node_dec.has_value()) << node_dec.error().what();
  EXPECT_TRUE(node_dec->is_raw());

  // DirectCodec returning rfl::Result<T> propagates validation errors cleanly
  const auto bad_checked = mp::write(std::map<std::string, int>{});
  const auto bad_res = mp::read<CheckedMapRaw>(bad_checked);
  ASSERT_FALSE(bad_res.has_value());
  EXPECT_NE(bad_res.error().what().find("CheckedMapRaw"), std::string::npos);

  // DirectCodec::is_empty omits empty field by default, emits nil with
  // NoOptionals
  struct WithOmittableCodec {
    int id = 1;
    OmittableDirectRaw meta{};
  };
  const auto omitted_wire = mp::write(WithOmittableCodec{.id = 7, .meta = {}});
  const auto omitted_gen = mp::read<rfl::Generic>(omitted_wire);
  ASSERT_TRUE(omitted_gen.has_value());
  EXPECT_EQ(omitted_gen->to_object().value().size(), 1U);

  const auto forced_wire =
      mp::write<rfl::NoOptionals>(WithOmittableCodec{.id = 7, .meta = {}});
  const auto forced_gen = mp::read<rfl::Generic>(forced_wire);
  ASSERT_TRUE(forced_gen.has_value());
  EXPECT_EQ(forced_gen->to_object().value().size(), 2U);

  // DirectWriter + write_json_raw_to streams rfl::json::Raw with zero
  // intermediate Raw buffer (both standard maps and msgpackr records).
  const auto jraw = rfl::json::Raw::from_string(
      R"({"fps":60,"u64":18446744073709551615,"label":"cam"})");
  ASSERT_TRUE(jraw.has_value());
  for (const bool use_records : {false, true}) {
    mp::internal::DirectMsgPackBuf dbuf(use_records);
    mp::DirectWriter dw(dbuf);
    ASSERT_FALSE(mp::write_json_raw_to(*jraw, dw).has_value());
    const auto back_json =
        mp::to_json_raw(rfl::msgpack::Raw::from_trusted_bytes(dbuf.span(),
                                                              use_records),
                        mp::ReadOptions{});
    ASSERT_TRUE(back_json.has_value()) << back_json.error().what();
    EXPECT_NE(back_json->str().find("18446744073709551615"), std::string::npos);
    EXPECT_NE(back_json->str().find("\"cam\""), std::string::npos);
  }
}

TEST(MsgPackDirectTableTest, DirectNamedTupleProjectionsAndEdgeCases) {
  using NonEmptyStr = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;

  struct BaseSceneItem {
    int scene_item_id = 0;
    std::string source_name{};
    bool enabled = false;
    double scale_x = 1.0;
    double scale_y = 1.0;
    std::optional<std::string> blend_mode = std::nullopt;
  };

  using SceneItemPick =
      rfl::Pick<BaseSceneItem, "scene_item_id", "source_name", "enabled">;
  using SceneItemOmit = rfl::Omit<BaseSceneItem, "scale_y">;
  using SceneItemExtended =
      rfl::Extend<SceneItemOmit, rfl::Field<"tag", NonEmptyStr>,
                  rfl::Field<"raw", DualWireRaw>>;
  using SceneItemPartial = rfl::Partial<BaseSceneItem>;

  static_assert(mp::internal::DirectMsgPackWrite<
                rfl::Processors<>>::kIsDirectNamedTuple<SceneItemPick>);
  static_assert(mp::internal::DirectMsgPackRead<
                rfl::Processors<>>::kIsDirectNamedTuple<SceneItemExtended>);
  static_assert(mp::internal::DirectMsgPackRead<
                rfl::Processors<>>::kIsDirectNamedTuple<SceneItemPartial>);

  // Wide NamedTuple (>= 5 fields, exercises open-addressed HashSlot table +
  // Validator + DirectCodec + optional field)
  const auto raw_num = rfl::msgpack::Raw::from_trusted_bytes(mp::write(42));
  SceneItemExtended ext(
      rfl::Field<"scene_item_id", int>(11),
      rfl::Field<"source_name", std::string>("Camera"),
      rfl::Field<"enabled", bool>(true),
      rfl::Field<"scale_x", double>(1.5),
      rfl::Field<"blend_mode", std::optional<std::string>>(std::nullopt),
      rfl::Field<"tag", NonEmptyStr>(NonEmptyStr::from_value("live").value()),
      rfl::Field<"raw", DualWireRaw>(DualWireRaw(raw_num)));

  for (const bool use_records : {false, true}) {
    const auto wire =
        mp::write(ext, mp::WriteOptions{.msgpackr_records = use_records});
    const auto dec = mp::read<SceneItemExtended, rfl::NoExtraFields>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->get<"scene_item_id">(), 11);
    EXPECT_EQ(dec->get<"source_name">(), "Camera");
    EXPECT_TRUE(dec->get<"enabled">());
    EXPECT_DOUBLE_EQ(dec->get<"scale_x">(), 1.5);
    EXPECT_FALSE(dec->get<"blend_mode">().has_value());
    EXPECT_EQ(dec->get<"tag">().value(), "live");
    EXPECT_TRUE(dec->get<"raw">().is_raw());
    EXPECT_EQ(dec->get<"raw">().raw(), raw_num);

    // Trailing byte rejection on root NamedTuple slots path
    auto trailing = wire;
    trailing.push_back(std::byte{0x01});
    EXPECT_FALSE(mp::read<SceneItemExtended>(trailing).has_value());

    // Pre-parsed DOM node read path
    mp::internal::MsgPackDoc doc;
    ASSERT_FALSE(mp::internal::parse_doc(wire, mp::ReadOptions{}, doc, true)
                     .has_value());
    const auto node_dec =
        mp::read<SceneItemExtended>(mp::Reader::InputVarType{&doc, doc.root});
    ASSERT_TRUE(node_dec.has_value()) << node_dec.error().what();
    EXPECT_EQ(node_dec->get<"source_name">(), "Camera");
  }

  // Missing required field & extra field rejection on NamedTuple
  {
    const auto empty_map = bytes_of({0x80});
    EXPECT_FALSE(mp::read<SceneItemPick>(empty_map).has_value());
    const auto partial_ok = mp::read<SceneItemPartial>(empty_map);
    ASSERT_TRUE(partial_ok.has_value()) << partial_ok.error().what();
    EXPECT_FALSE(partial_ok->get<"source_name">().has_value());

    const auto with_extra =
        mp::write(std::map<std::string, int>{{"unexpected", 1}});
    EXPECT_TRUE(mp::read<SceneItemPartial>(with_extra).has_value());
    EXPECT_FALSE(
        (mp::read<SceneItemPartial, rfl::NoExtraFields>(with_extra))
            .has_value());
  }

  // Single-field NamedTuple wrapping another NamedTuple (tests unambiguous
  // placement construction) + empty NamedTuple<>
  {
    using InnerNT = rfl::NamedTuple<rfl::Field<"x", int>>;
    using OuterNT = rfl::NamedTuple<rfl::Field<"inner", InnerNT>>;
    const OuterNT outer(rfl::Field<"inner", InnerNT>(InnerNT(99)));
    const auto wire = mp::write(outer);
    const auto dec = mp::read<OuterNT>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->get<"inner">().get<"x">(), 99);

    const auto empty_nt_wire = mp::write(rfl::NamedTuple<>{});
    EXPECT_TRUE(mp::read<rfl::NamedTuple<>>(empty_nt_wire).has_value());
    const auto non_empty = mp::write(std::map<std::string, int>{{"k", 1}});
    EXPECT_FALSE(
        (mp::read<rfl::NamedTuple<>, rfl::NoExtraFields>(non_empty))
            .has_value());
  }

  // NamedTuple with ExtraFields + DefaultVal
  {
    using FlexNT = rfl::NamedTuple<rfl::Field<"id", int>,
                                   rfl::Field<"retries", rfl::DefaultVal<int>>,
                                   rfl::Field<"extra", rfl::ExtraFields<int>>>;
    const auto wire =
        mp::write(std::map<std::string, int>{{"id", 5}, {"a", 10}, {"b", 20}});
    const auto dec = mp::read<FlexNT>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->get<"id">(), 5);
    EXPECT_EQ(dec->get<"retries">().value(), 0);
    EXPECT_EQ(dec->get<"extra">().at("a"), 10);
    EXPECT_EQ(dec->get<"extra">().at("b"), 20);

    for (const bool use_records : {false, true}) {
      const auto rt = mp::read<FlexNT>(
          mp::write(*dec, mp::WriteOptions{.msgpackr_records = use_records}));
      ASSERT_TRUE(rt.has_value()) << rt.error().what();
      EXPECT_EQ(rt->get<"extra">().size(), 2U);
    }
  }
}

enum class Pass4Mode { Fast, Accurate };

TEST(MsgPackDirectTableTest, EnumCanonicalizationAndSlotsDirectResult) {
  using Mode = Pass4Mode;
  using NonEmptyStr = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;

  struct EnumFreeValidatedDto {
    NonEmptyStr name;
    std::optional<int> priority = std::nullopt;
  };
  struct EnumValidatedDto {
    NonEmptyStr name;
    Mode mode = Mode::Fast;
  };
  struct AllRequiredValidatedDto {
    NonEmptyStr key;
    NonEmptyStr val;
  };
  struct DefaultValStruct {
    rfl::DefaultVal<int> count = 42;
    std::string label{};
  };

  // Enum-free canonicalization strips enum-only processors on both read/write
  static_assert(!mp::internal::mp_type_may_contain_enum<EnumFreeValidatedDto>());
  static_assert(mp::internal::mp_type_may_contain_enum<EnumValidatedDto>());
  static_assert(
      std::is_same_v<mp::internal::direct_mp_reader_processors_t<
                         EnumFreeValidatedDto, rfl::EnumNamesOnly>,
                     rfl::Processors<>>);
  static_assert(
      std::is_same_v<mp::internal::direct_mp_reader_processors_t<
                         EnumValidatedDto, rfl::EnumNamesOnly>,
                     rfl::Processors<rfl::EnumNamesOnly>>);
  static_assert(
      std::is_same_v<mp::internal::direct_mp_writer_processors_t<
                         EnumFreeValidatedDto, rfl::UnderlyingEnums>,
                     rfl::Processors<>>);
  static_assert(
      std::is_same_v<mp::internal::direct_mp_writer_processors_t<
                         EnumValidatedDto, rfl::UnderlyingEnums>,
                     rfl::Processors<rfl::UnderlyingEnums>>);
  static_assert(
      std::is_same_v<
          mp::internal::direct_mp_reader_field_processors_t<
              NonEmptyStr,
              rfl::Processors<rfl::NoExtraFields, rfl::EnumNamesOnly>>,
          rfl::Processors<>>);

  // Slots-mode direct Result<T> construction (with optional field omitted &
  // present, trailing bytes, missing field, validator error, msgpackr records)
  for (const bool use_records : {false, true}) {
    const auto wire = mp::write(
        EnumFreeValidatedDto{
            .name = NonEmptyStr::from_value("alpha").value(),
            .priority = std::nullopt,
        },
        mp::WriteOptions{.msgpackr_records = use_records});
    const auto dec = mp::read<EnumFreeValidatedDto, rfl::EnumNamesOnly>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->name.value(), "alpha");
    EXPECT_FALSE(dec->priority.has_value());

    auto trailing = wire;
    trailing.push_back(std::byte{0x00});
    EXPECT_FALSE(
        (mp::read<EnumFreeValidatedDto, rfl::EnumNamesOnly>(trailing))
            .has_value());
  }

  // Validator rejection on slots-mode direct Result<T>
  const auto empty_name_wire =
      mp::write(std::map<std::string, std::string>{{"name", ""}});
  EXPECT_FALSE(
      (mp::read<EnumFreeValidatedDto, rfl::EnumNamesOnly>(empty_name_wire))
          .has_value());

  // All-required slots-mode struct (_fill_optional = false)
  const auto req_wire = mp::write(AllRequiredValidatedDto{
      .key = NonEmptyStr::from_value("k").value(),
      .val = NonEmptyStr::from_value("v").value(),
  });
  const auto req_dec = mp::read<AllRequiredValidatedDto>(req_wire);
  ASSERT_TRUE(req_dec.has_value()) << req_dec.error().what();
  EXPECT_EQ(req_dec->key.value(), "k");
  EXPECT_EQ(req_dec->val.value(), "v");
  EXPECT_FALSE(mp::read<AllRequiredValidatedDto>(bytes_of({0x80})).has_value());

  // Enum-containing struct MUST keep EnumNamesOnly (reject numeric string)
  const auto bad_enum_num =
      mp::write(std::map<std::string, std::string>{{"name", "x"}, {"mode", "0"}});
  const auto bad_enum_res =
      mp::read<EnumValidatedDto, rfl::EnumNamesOnly>(bad_enum_num);
  ASSERT_FALSE(bad_enum_res.has_value());
  EXPECT_NE(bad_enum_res.error().what().find(
                "Invalid enum value: '0'. Must be one of [Fast, Accurate]."),
            std::string::npos);
  const auto good_enum = mp::write(
      std::map<std::string, std::string>{{"name", "x"}, {"mode", "Accurate"}});
  const auto enum_dec =
      mp::read<EnumValidatedDto, rfl::EnumNamesOnly>(good_enum);
  ASSERT_TRUE(enum_dec.has_value()) << enum_dec.error().what();
  EXPECT_EQ(enum_dec->mode, Mode::Accurate);

  // DefaultVal in-class initializer MUST be preserved (never routed to slots!)
  const auto def_wire =
      mp::write(std::map<std::string, std::string>{{"label", "hi"}});
  const auto def_dec = mp::read<DefaultValStruct>(def_wire);
  ASSERT_TRUE(def_dec.has_value()) << def_dec.error().what();
  EXPECT_EQ(def_dec->count.value(), 42);
  EXPECT_EQ(def_dec->label, "hi");
}

// ---------------------------------------------------------------------------
// Pass 5: Bundled Relative-Offset Plans, ResultBuilderAccess Error Cleanup &
// Zero-Copy In-Place Optional/Omittable/Present Decoding
// ---------------------------------------------------------------------------

struct MoveCountedDirect {
  static inline int move_ctors = 0;
  static inline int live_count = 0;

  rfl::msgpack::Raw raw = rfl::msgpack::Raw();

  MoveCountedDirect() noexcept { ++live_count; }
  explicit MoveCountedDirect(rfl::msgpack::Raw _r) noexcept
      : raw(std::move(_r)) {
    ++live_count;
  }
  MoveCountedDirect(const MoveCountedDirect& _o) : raw(_o.raw) { ++live_count; }
  MoveCountedDirect(MoveCountedDirect&& _o) noexcept : raw(std::move(_o.raw)) {
    ++move_ctors;
    ++live_count;
  }
  MoveCountedDirect& operator=(const MoveCountedDirect&) = default;
  MoveCountedDirect& operator=(MoveCountedDirect&&) noexcept = default;
  ~MoveCountedDirect() noexcept { --live_count; }
};

struct Pass5WrappedId {
  std::string value{};
};

}  // namespace test_rpc_msgpack

namespace rfl::msgpack::native {

template <>
struct DirectCodec<test_rpc_msgpack::MoveCountedDirect> {
  static constexpr bool enabled = true;
  static constexpr bool may_contain_enum = false;

  static rfl::Result<test_rpc_msgpack::MoveCountedDirect> from_raw(
      rfl::msgpack::Raw&& _raw) noexcept {
    if (!_raw.bytes().empty() && (_raw.bytes()[0] == std::byte{0xc2} ||
                                  _raw.bytes()[0] == std::byte{0xc3})) {
      return rfl::error("MoveCountedDirect rejects bool");
    }
    return test_rpc_msgpack::MoveCountedDirect(std::move(_raw));
  }

  static void write(const test_rpc_msgpack::MoveCountedDirect& _v,
                    DirectWriter& _out) {
    _out.write_raw(_v.raw);
  }
};

}  // namespace rfl::msgpack::native

namespace rfl {

template <>
struct Reflector<test_rpc_msgpack::Pass5WrappedId> {
  using ReflType = std::string;
  static test_rpc_msgpack::Pass5WrappedId to(std::string _s) {
    return test_rpc_msgpack::Pass5WrappedId{std::move(_s)};
  }
  static const std::string& from(const test_rpc_msgpack::Pass5WrappedId& _v) {
    return _v.value;
  }
};

}  // namespace rfl

namespace test_rpc_msgpack {

TEST(MsgPackDirectTableTest, Pass5InPlaceRootFailureCleanupAndNestedInPlace) {
  struct NestedInPlaceLeaf {
    std::string text{};
    int code = 0;
  };
  struct TrackedInPlaceRoot {
    NestedInPlaceLeaf leaf{};
    std::optional<MoveCountedDirect> tracked = std::nullopt;
    int count = 0;
    std::string label{};
  };
  static_assert(mp::internal::use_direct_root_struct_in_place<
                TrackedInPlaceRoot, rfl::Processors<>>());

  const auto num_raw = rfl::msgpack::Raw::from_trusted_bytes(mp::write(55));
  MoveCountedDirect::live_count = 0;
  {
    const auto good_wire = mp::write(TrackedInPlaceRoot{
        .leaf = NestedInPlaceLeaf{.text = "ok", .code = 3},
        .tracked = MoveCountedDirect(num_raw),
        .count = 7,
        .label = "root",
    });
    const auto ok_res = mp::read<TrackedInPlaceRoot>(good_wire);
    ASSERT_TRUE(ok_res.has_value()) << ok_res.error().what();
    EXPECT_EQ(MoveCountedDirect::live_count, 1);
    EXPECT_EQ(ok_res->leaf.text, "ok");
    EXPECT_EQ(ok_res->leaf.code, 3);
    ASSERT_TRUE(ok_res->tracked.has_value());
    EXPECT_EQ(ok_res->tracked->raw, num_raw);
    EXPECT_EQ(ok_res->count, 7);

    // Pre-parsed DOM node success
    mp::internal::MsgPackDoc doc;
    ASSERT_FALSE(mp::internal::parse_doc(good_wire, mp::ReadOptions{}, doc, true)
                     .has_value());
    const auto node_ok =
        mp::read<TrackedInPlaceRoot>(mp::Reader::InputVarType{&doc, doc.root});
    ASSERT_TRUE(node_ok.has_value()) << node_ok.error().what();
    EXPECT_EQ(MoveCountedDirect::live_count, 2);
  }
  EXPECT_EQ(MoveCountedDirect::live_count, 0);

  // Failure paths MUST destroy partially-populated T (including `tracked`)
  // BEFORE returning Error (live_count == 0 even while holding Error Result).
  {
    const auto empty_res =
        mp::read<TrackedInPlaceRoot>(std::span<const std::byte>{});
    ASSERT_FALSE(empty_res.has_value());
    EXPECT_EQ(MoveCountedDirect::live_count, 0);

    // Populate `tracked` and `leaf` before failing on missing `label`
    rfl::Generic::Object partial_obj;
    rfl::Generic::Object leaf_obj;
    leaf_obj["text"] = std::string("partial");
    leaf_obj["code"] = std::int64_t{9};
    partial_obj["leaf"] = rfl::Generic(leaf_obj);
    partial_obj["tracked"] = std::int64_t{55};
    partial_obj["count"] = std::int64_t{1};
    const auto missing_wire = mp::write(rfl::Generic(partial_obj));
    const auto missing_res = mp::read<TrackedInPlaceRoot>(missing_wire);
    ASSERT_FALSE(missing_res.has_value());
    EXPECT_EQ(MoveCountedDirect::live_count, 0);
    EXPECT_NE(missing_res.error().what().find("label"), std::string::npos);

    auto trailing_wire = mp::write(TrackedInPlaceRoot{
        .leaf = NestedInPlaceLeaf{.text = "t", .code = 1},
        .tracked = MoveCountedDirect(num_raw),
        .count = 2,
        .label = "z",
    });
    trailing_wire.push_back(std::byte{0x01});
    const auto trailing_res = mp::read<TrackedInPlaceRoot>(trailing_wire);
    ASSERT_FALSE(trailing_res.has_value());
    EXPECT_EQ(MoveCountedDirect::live_count, 0);

    // Pre-parsed DOM node failure after populating `tracked`
    mp::internal::MsgPackDoc bad_doc;
    ASSERT_FALSE(
        mp::internal::parse_doc(missing_wire, mp::ReadOptions{}, bad_doc, true)
            .has_value());
    const auto node_err = mp::read<TrackedInPlaceRoot>(
        mp::Reader::InputVarType{&bad_doc, bad_doc.root});
    ASSERT_FALSE(node_err.has_value());
    EXPECT_EQ(MoveCountedDirect::live_count, 0);
  }
  EXPECT_EQ(MoveCountedDirect::live_count, 0);
}

TEST(MsgPackDirectTableTest, Pass5ZeroCopyOptionalOmittablePresentAndReflector) {
  using NonEmptyStr = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;

  static_assert(!mp::internal::mp_type_may_contain_enum<Pass5WrappedId>());
  static_assert(
      std::is_same_v<mp::internal::direct_mp_reader_processors_t<
                         Pass5WrappedId, rfl::EnumNamesOnly>,
                     rfl::Processors<>>);

  // In-place parent struct with optional/omittable DirectCodec & Validator &
  // 3-state Omittable<std::optional<int>>
  struct InPlaceOptDto {
    std::optional<MoveCountedDirect> opt_raw = std::nullopt;
    rfl::Omittable<MoveCountedDirect> omit_raw{};
    rfl::Present<std::optional<MoveCountedDirect>> pres_raw{};
    std::optional<NonEmptyStr> opt_name = std::nullopt;
    rfl::Omittable<NonEmptyStr> omit_name{};
    rfl::Omittable<std::optional<int>> tri_state{};
  };
  static_assert(mp::internal::use_direct_root_struct_in_place<
                InPlaceOptDto, rfl::Processors<>>());

  // Slots-mode parent struct (non-default-constructible NonEmptyStr field)
  struct SlotsOptDto {
    NonEmptyStr required_key;
    std::optional<MoveCountedDirect> opt_raw = std::nullopt;
    rfl::Omittable<MoveCountedDirect> omit_raw{};
    rfl::Present<std::optional<MoveCountedDirect>> pres_raw{};
    rfl::Present<rfl::Omittable<MoveCountedDirect>> pres_omit{};
    rfl::Omittable<std::optional<int>> tri_state{};
  };
  static_assert(
      mp::internal::use_direct_root_struct_slots<SlotsOptDto,
                                                 rfl::Processors<>>());

  const auto num_raw = rfl::msgpack::Raw::from_trusted_bytes(mp::write(123));

  MoveCountedDirect::live_count = 0;
  int per_field_moves = 0;
  {
    const auto single_wire = mp::write(123);
    mp::internal::MpReadCtx ctx{};
    ctx.start = single_wire.data();
    ctx.p = single_wire.data();
    ctx.end = single_wire.data() + single_wire.size();
    std::optional<MoveCountedDirect> direct_slot;
    MoveCountedDirect::move_ctors = 0;
    ASSERT_TRUE(mp::internal::read_direct_codec_opt(ctx, direct_slot));
    per_field_moves = MoveCountedDirect::move_ctors;
  }
  EXPECT_EQ(MoveCountedDirect::live_count, 0);

  {
    InPlaceOptDto src{
        .opt_raw = MoveCountedDirect(num_raw),
        .omit_raw = MoveCountedDirect(num_raw),
        .pres_raw = MoveCountedDirect(num_raw),
        .opt_name = NonEmptyStr::from_value("alpha").value(),
        .omit_name = NonEmptyStr::from_value("beta").value(),
        .tri_state = std::optional<int>(std::nullopt),
    };
    const auto wire = mp::write(src);

    MoveCountedDirect::move_ctors = 0;
    const auto dec = mp::read<InPlaceOptDto>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    // All 3 wrapper fields (optional, Omittable, Present<optional>) decode
    // straight into their target optional with ZERO intermediate optional move!
    EXPECT_EQ(MoveCountedDirect::move_ctors, 3 * per_field_moves);
    ASSERT_TRUE(dec->opt_raw.has_value());
    EXPECT_EQ(dec->opt_raw->raw, num_raw);
    ASSERT_TRUE(dec->omit_raw.has_value());
    EXPECT_EQ(dec->omit_raw->raw, num_raw);
    ASSERT_TRUE(dec->pres_raw.value().has_value());
    EXPECT_EQ(dec->pres_raw.value()->raw, num_raw);
    ASSERT_TRUE(dec->opt_name.has_value());
    EXPECT_EQ(dec->opt_name->value(), "alpha");
    ASSERT_TRUE(dec->omit_name.has_value());
    EXPECT_EQ(dec->omit_name->value(), "beta");
    // Explicit null preserved in 3-state Omittable<std::optional<int>>
    ASSERT_TRUE(dec->tri_state.has_value());
    EXPECT_FALSE(dec->tri_state->has_value());

    // Failed DirectCodec inside optional/omittable/present cleans up cleanly
    const auto bad_wire = mp::write(std::map<std::string, bool>{
        {"opt_raw", true}, {"omit_raw", false}, {"pres_raw", true}});
    EXPECT_FALSE(mp::read<InPlaceOptDto>(bad_wire).has_value());
  }
  EXPECT_EQ(MoveCountedDirect::live_count, 0);

  // Reflector enum-free round-trip under EnumNamesOnly
  {
    struct ReflDto {
      Pass5WrappedId wrapped{};
    };
    const auto wire = mp::write(ReflDto{.wrapped = Pass5WrappedId{"id-1"}});
    const auto dec = mp::read<ReflDto, rfl::EnumNamesOnly>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->wrapped.value, "id-1");
  }

  // Slots-mode parent: verify optional/omittable/present nil, value, omitted,
  // zero temp-optional moves, and failure rollback
  {
    SlotsOptDto src{
        .required_key = NonEmptyStr::from_value("k").value(),
        .opt_raw = MoveCountedDirect(num_raw),
        .omit_raw = MoveCountedDirect(num_raw),
        .pres_raw = std::nullopt,
        .pres_omit = MoveCountedDirect(num_raw),
        .tri_state = std::optional<int>(std::nullopt),
    };
    const auto wire = mp::write(src);
    MoveCountedDirect::move_ctors = 0;
    const auto dec = mp::read<SlotsOptDto>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    // 3 non-null fields × (per_field_moves + 1 move in slot reconstruction) —
    // ZERO extra move from intermediate std::optional temporaries!
    EXPECT_EQ(MoveCountedDirect::move_ctors, 3 * (per_field_moves + 1));
    EXPECT_EQ(dec->required_key.value(), "k");
    ASSERT_TRUE(dec->opt_raw.has_value());
    EXPECT_EQ(dec->opt_raw->raw, num_raw);
    ASSERT_TRUE(dec->omit_raw.has_value());
    EXPECT_EQ(dec->omit_raw->raw, num_raw);
    EXPECT_FALSE(dec->pres_raw.value().has_value());
    ASSERT_TRUE(dec->pres_omit.value().has_value());
    EXPECT_EQ(dec->pres_omit.value()->raw, num_raw);
    ASSERT_TRUE(dec->tri_state.has_value());
    EXPECT_FALSE(dec->tri_state->has_value());

    // Error rollback on slots-mode DirectCodec inside Present<optional>
    rfl::Generic::Object bad_obj;
    bad_obj["required_key"] = std::string("k");
    bad_obj["pres_raw"] = true;  // rejected by MoveCountedDirect::from_raw
    bad_obj["pres_omit"] = std::int64_t{1};
    const auto bad_wire = mp::write(rfl::Generic(bad_obj));
    EXPECT_FALSE(mp::read<SlotsOptDto>(bad_wire).has_value());
  }
  EXPECT_EQ(MoveCountedDirect::live_count, 0);

  // BundledPlanWithExtra on struct (standard maps + msgpackr records)
  struct ExtraStruct {
    int id = 0;
    rfl::ExtraFields<std::string> extra{};
  };
  ExtraStruct es{.id = 9, .extra = {}};
  es.extra["k1"] = "v1";
  es.extra["k2"] = "v2";
  for (const bool use_records : {false, true}) {
    const auto wire =
        mp::write(es, mp::WriteOptions{.msgpackr_records = use_records});
    const auto dec = mp::read<ExtraStruct>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->id, 9);
    EXPECT_EQ(dec->extra.size(), 2U);
    EXPECT_EQ(dec->extra.at("k1"), "v1");
    EXPECT_EQ(dec->extra.at("k2"), "v2");
  }
}

enum class Pass6SignedEnum : std::int16_t { Neg = -2, Zero = 0, Pos = 5 };
enum class Pass6UnsignedEnum : std::uint8_t { A = 1, B = 2 };

struct Pass6AuthSub {
  std::string challenge{};
  std::string salt{};
};

struct Pass6HelloLike {
  std::string version{};
  std::uint8_t rpc_version = 1;
  rfl::Omittable<Pass6AuthSub> auth{};
  std::optional<Pass6AuthSub> opt_auth{};
};

TEST(MsgPackDirectTableTest, Pass6CompactDescsRawMoveAssignVecElemsAndEnumFallback) {
  static_assert(sizeof(mp::internal::MpReadFieldDesc) == 2U);
  static_assert(sizeof(mp::internal::MpReadPlan) <= 88U);

  // Split trailing empty_fns (kMpWriteHasEmptyFn) on Custom omittable fields
  // in both standard maps and msgpackr record mode.
  {
    for (const bool rec : {false, true}) {
      const mp::WriteOptions wopts{.msgpackr_records = rec};
      const mp::ReadOptions ropts{.allow_msgpackr_records = rec};
      const Pass6HelloLike absent{.version = "5.5", .rpc_version = 1};
      const auto w_abs = mp::write(absent, wopts);
      const auto d_abs = mp::read<Pass6HelloLike>(w_abs, ropts);
      ASSERT_TRUE(d_abs.has_value()) << d_abs.error().what();
      EXPECT_FALSE(d_abs->auth.has_value());
      EXPECT_FALSE(d_abs->opt_auth.has_value());

      const Pass6HelloLike present{
          .version = "5.5",
          .rpc_version = 1,
          .auth = Pass6AuthSub{.challenge = "c1", .salt = "s1"},
          .opt_auth = Pass6AuthSub{.challenge = "c2", .salt = "s2"},
      };
      const auto w_pre = mp::write(present, wopts);
      const auto d_pre = mp::read<Pass6HelloLike>(w_pre, ropts);
      ASSERT_TRUE(d_pre.has_value()) << d_pre.error().what();
      ASSERT_TRUE(d_pre->auth.has_value());
      EXPECT_EQ(d_pre->auth->challenge, "c1");
      EXPECT_EQ(d_pre->auth->salt, "s1");
      ASSERT_TRUE(d_pre->opt_auth.has_value());
      EXPECT_EQ(d_pre->opt_auth->challenge, "c2");
    }
  }

  // Raw heap move-assignment must preserve record_encoded_ == true!
  {
    const auto big_rec = mp::write(
        std::vector<std::string>{std::string(40U, 'r'), std::string(40U, 's')},
        mp::WriteOptions{.msgpackr_records = true});
    ASSERT_GT(big_rec.size(), rfl::msgpack::Raw::kInlineCap);
    auto src = rfl::msgpack::Raw::from_trusted_bytes(big_rec, true);
    ASSERT_TRUE(src.is_record_encoded());
    rfl::msgpack::Raw dst;
    dst = std::move(src);
    EXPECT_TRUE(dst.is_record_encoded());
    EXPECT_EQ(dst.vec(), big_rec);
    EXPECT_TRUE(src.is_nil());
    EXPECT_FALSE(src.is_record_encoded());

    // Inline copy/move assignment round-trip
    const auto tiny = mp::write(42);
    auto inl_src = rfl::msgpack::Raw::from_trusted_bytes(tiny, true);
    rfl::msgpack::Raw inl_copy(inl_src);
    EXPECT_TRUE(inl_copy.is_record_encoded());
    EXPECT_EQ(inl_copy.vec(), tiny);
    rfl::msgpack::Raw inl_moved;
    inl_moved = std::move(inl_src);
    EXPECT_TRUE(inl_moved.is_record_encoded());
    EXPECT_EQ(inl_moved.vec(), tiny);
  }

  // Out-of-range signed & unsigned enum fallback writes exact decimal string
  {
    struct EnumOutOfRangeDto {
      Pass6SignedEnum s = Pass6SignedEnum::Zero;
      Pass6UnsignedEnum u = Pass6UnsignedEnum::A;
    };
    const EnumOutOfRangeDto v{
        .s = static_cast<Pass6SignedEnum>(-77),
        .u = static_cast<Pass6UnsignedEnum>(200),
    };
    const auto wire = mp::write(v);
    const auto gen = mp::read<rfl::Generic>(wire);
    ASSERT_TRUE(gen.has_value()) << gen.error().what();
    const auto obj = gen->to_object().value();
    EXPECT_EQ(obj.at("s").to_string().value(), "-77");
    EXPECT_EQ(obj.at("u").to_string().value(), "200");
  }

  // Out-of-line mp_write_vec_elems / mp_read_vec_in_place + error wrapping +
  // SkipField (SkipDeserialization) with 2-byte MpReadFieldDesc
  {
    struct InPlaceElem {
      int id = 0;
      std::string name{};
    };
    static_assert(rfl::internal::direct::is_default_init_safe<InPlaceElem>());
    struct SkipElem {
      int id = 0;
      std::string name{};
      rfl::SkipDeserialization<int> ignored = 0;
    };
    struct Batch {
      std::vector<InPlaceElem> items{};
      std::array<SkipElem, 2> pair{};
    };
    const Batch in{
        .items = {InPlaceElem{.id = 1, .name = "one"},
                  InPlaceElem{.id = 2, .name = "two"}},
        .pair = {SkipElem{.id = 3, .name = "three", .ignored = 33},
                 SkipElem{.id = 4, .name = "four", .ignored = 44}},
    };
    const auto wire = mp::write(in);
    const auto dec = mp::read<Batch>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    ASSERT_EQ(dec->items.size(), 2U);
    EXPECT_EQ(dec->items[0].id, 1);
    EXPECT_EQ(dec->items[0].name, "one");
    EXPECT_EQ(dec->items[1].id, 2);
    EXPECT_EQ(dec->pair[0].ignored.value(), 0);
    EXPECT_EQ(dec->pair[1].name, "four");
    EXPECT_EQ(dec->pair[1].ignored.value(), 0);

    // Empty vector
    const auto empty_wire = mp::write(Batch{});
    const auto empty_dec = mp::read<Batch>(empty_wire);
    ASSERT_TRUE(empty_dec.has_value()) << empty_dec.error().what();
    EXPECT_TRUE(empty_dec->items.empty());

    // Malformed element at index 1 wraps structured path via mp_wrap_elem_err
    rfl::Generic::Array bad_items;
    {
      rfl::Generic::Object e0;
      e0["id"] = std::int64_t{1};
      e0["name"] = std::string("ok");
      bad_items.push_back(rfl::Generic(e0));
      rfl::Generic::Object e1;
      e1["id"] = std::string("not-an-int");
      e1["name"] = std::string("bad");
      bad_items.push_back(rfl::Generic(e1));
    }
    const auto bad_vec_wire = mp::write(rfl::Generic(bad_items));
    const auto bad_vec = mp::read<std::vector<InPlaceElem>>(bad_vec_wire);
    ASSERT_FALSE(bad_vec.has_value());
    ASSERT_FALSE(bad_vec.error().details().empty());
    ASSERT_GE(bad_vec.error().details()[0].path.size(), 2U);
    EXPECT_EQ(std::get<std::size_t>(bad_vec.error().details()[0].path[0]), 1U);
    EXPECT_EQ(std::get<std::string>(bad_vec.error().details()[0].path[1]), "id");
  }
}

enum class Pass7ContigEnum { Zero = 0, One = 1, Two = 2 };
enum class Pass7LongNameEnum {
  Short = 0,
  VeryLongEnumeratorNameExceedingThirtyOneBytesForStr8Path = 7,
};
enum class Pass7U64Enum : std::uint64_t { Low = 1, High = 99 };
enum class Pass7I64Enum : std::int64_t { Neg = -10, Pos = 10 };

struct Pass7InnerRec {
  int x = 0;
};

struct Pass7DimDto {
  int a = 42;
  int b = 99;
  std::string tag{};
  Pass7InnerRec inner{};
};

struct Pass7DimStrDefaultDto {
  int a = 42;
  std::string b = "default_b";
  Pass7InnerRec inner{};
};

struct Pass7DefaultValDto {
  int a = 0;
  rfl::DefaultVal<int> port = 4455;
  Pass7InnerRec inner{};
};

struct Pass7ExtraDto {
  int a = 0;
  Pass7InnerRec inner{};
  rfl::ExtraFields<rfl::Generic> extra{};
};

using Pass7NonEmptyStr = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;

struct Pass7CreateInputLike {
  std::optional<Pass7NonEmptyStr> sceneName{};
  std::optional<Pass7NonEmptyStr> sceneUuid{};
  Pass7NonEmptyStr inputName;
  Pass7NonEmptyStr inputKind;
  std::optional<rfl::msgpack::Raw> inputSettings{};
  std::optional<bool> sceneItemEnabled{};
};

struct Pass7SlotsWithPtr {
  Pass7NonEmptyStr name;
  std::shared_ptr<int> optPtr;
  std::optional<int> optInt{};
};

TEST(MsgPackDirectTableTest, Pass7EnumTableSlotsFillAndInPlaceDefaultReset) {
  // 1. Out-of-line enum lookup: contiguous, non-contiguous, >31B str8 name,
  //    signed/unsigned numeric fallback bounds, and EnumNamesOnly errors.
  {
    struct EnumBag {
      Pass7ContigEnum c = Pass7ContigEnum::Zero;
      Pass7LongNameEnum l = Pass7LongNameEnum::Short;
      Pass7U64Enum u = Pass7U64Enum::Low;
      Pass7I64Enum i = Pass7I64Enum::Pos;
    };
    const EnumBag in{
        .c = Pass7ContigEnum::Two,
        .l = Pass7LongNameEnum::
            VeryLongEnumeratorNameExceedingThirtyOneBytesForStr8Path,
        .u = Pass7U64Enum::High,
        .i = Pass7I64Enum::Neg,
    };
    const auto wire = mp::write(in);
    const auto dec_strict = mp::read<EnumBag, rfl::EnumNamesOnly>(wire);
    ASSERT_TRUE(dec_strict.has_value()) << dec_strict.error().what();
    EXPECT_EQ(dec_strict->c, Pass7ContigEnum::Two);
    EXPECT_EQ(dec_strict->l,
              Pass7LongNameEnum::
                  VeryLongEnumeratorNameExceedingThirtyOneBytesForStr8Path);
    EXPECT_EQ(dec_strict->u, Pass7U64Enum::High);
    EXPECT_EQ(dec_strict->i, Pass7I64Enum::Neg);

    // Numeric string fallbacks (INT64_MIN, UINT64_MAX, -0)
    rfl::Generic::Object num_obj;
    num_obj["c"] = std::string("-0");
    num_obj["l"] = std::string("7");
    num_obj["u"] = std::string("18446744073709551615");
    num_obj["i"] = std::string("-9223372036854775808");
    const auto num_wire = mp::write(rfl::Generic(num_obj));

    const auto dec_num = mp::read<EnumBag>(num_wire);
    ASSERT_TRUE(dec_num.has_value()) << dec_num.error().what();
    EXPECT_EQ(dec_num->c, Pass7ContigEnum::Zero);
    EXPECT_EQ(dec_num->l,
              Pass7LongNameEnum::
                  VeryLongEnumeratorNameExceedingThirtyOneBytesForStr8Path);
    EXPECT_EQ(static_cast<std::uint64_t>(dec_num->u),
              std::numeric_limits<std::uint64_t>::max());
    EXPECT_EQ(static_cast<std::int64_t>(dec_num->i),
              std::numeric_limits<std::int64_t>::min());

    // EnumNamesOnly rejects numeric string with expected error format
    const auto rej_strict = mp::read<EnumBag, rfl::EnumNamesOnly>(num_wire);
    ASSERT_FALSE(rej_strict.has_value());
    EXPECT_NE(rej_strict.error().what().find("Invalid enum value:"),
              std::string::npos);

    // Reject negative on uint64 enum, overflow, empty, leading '+', non-string
    for (const std::string& bad :
         {std::string(""), std::string("-"), std::string("+1"),
          std::string(" 1"), std::string("1a"), std::string("-1"),
          std::string("18446744073709551616")}) {
      const auto bw = mp::write(bad);
      EXPECT_FALSE(mp::read<Pass7U64Enum>(bw).has_value()) << "bad=" << bad;
    }
    EXPECT_FALSE(
        mp::read<Pass7I64Enum>(mp::write(std::string("-9223372036854775809")))
            .has_value());
    EXPECT_FALSE(
        mp::read<Pass7I64Enum>(mp::write(std::string("9223372036854775808")))
            .has_value());
    // Non-string wire type returns wire error (-2 path), not enum value error
    const auto int_wire = mp::write(42);
    const auto non_str = mp::read<Pass7ContigEnum>(int_wire);
    ASSERT_FALSE(non_str.has_value());
    EXPECT_EQ(non_str.error().what().find("Invalid enum value:"),
              std::string::npos);
  }

  // 2. Unlocked in-place root path for DefaultIfMissing, DefaultVal, and
  //    ExtraFields — including mid-parse msgpackr_records retry reset!
  {
    static_assert(mp::internal::use_direct_root_struct_in_place<
                  Pass7DimDto, rfl::Processors<rfl::DefaultIfMissing>>());
    static_assert(mp::internal::use_direct_root_struct_in_place<
                  Pass7DefaultValDto, rfl::Processors<>>());
    static_assert(mp::internal::use_direct_root_struct_in_place<
                  Pass7ExtraDto, rfl::Processors<>>());
    static_assert(!mp::internal::use_direct_root_struct_in_place<
                  Pass7DimStrDefaultDto,
                  rfl::Processors<rfl::DefaultIfMissing>>());

    // Standard map with omitted fields
    {
      rfl::Generic::Object partial;
      partial["a"] = std::int64_t{99};
      const auto wire = mp::write(rfl::Generic(partial));
      const auto dim = mp::read<Pass7DimDto, rfl::DefaultIfMissing>(wire);
      ASSERT_TRUE(dim.has_value()) << dim.error().what();
      EXPECT_EQ(dim->a, 99);
      EXPECT_EQ(dim->b, 99);
      EXPECT_TRUE(dim->tag.empty());

      const auto dim_str =
          mp::read<Pass7DimStrDefaultDto, rfl::DefaultIfMissing>(wire);
      ASSERT_TRUE(dim_str.has_value()) << dim_str.error().what();
      EXPECT_EQ(dim_str->a, 99);
      EXPECT_EQ(dim_str->b, "default_b");

      rfl::Generic::Object dv_partial;
      dv_partial["a"] = std::int64_t{99};
      rfl::Generic::Object dv_inner;
      dv_inner["x"] = std::int64_t{3};
      dv_partial["inner"] = rfl::Generic(dv_inner);
      const auto dv =
          mp::read<Pass7DefaultValDto>(mp::write(rfl::Generic(dv_partial)));
      ASSERT_TRUE(dv.has_value()) << dv.error().what();
      EXPECT_EQ(dv->a, 99);
      EXPECT_EQ(dv->port.value(), 4455);
      EXPECT_EQ(dv->inner.x, 3);
    }

    // Standard outer map whose nested `inner` field is a msgpackr record so
    // `mp_read_struct_table` writes `a` + `extra["dyn"]` first, THEN hits
    // `ctx.hit_msgpackr_record` on `inner` and triggers
    // `reset_and_retie_in_place_thunk` before retrying on normalized bytes!
    {
      const auto rec_inner = mp::write(
          Pass7InnerRec{.x = 77}, mp::WriteOptions{.msgpackr_records = true});
      const auto raw_inner =
          rfl::msgpack::Raw::from_trusted_bytes(rec_inner, true);
      std::map<std::string, rfl::msgpack::Raw> hybrid;
      hybrid.emplace("a", rfl::msgpack::Raw::from_trusted_bytes(mp::write(5)));
      hybrid.emplace(
          "dyn",
          rfl::msgpack::Raw::from_trusted_bytes(mp::write(std::string("ok"))));
      hybrid.emplace("inner", raw_inner);
      const auto hybrid_wire = mp::write(hybrid);

      const auto ex = mp::read<Pass7ExtraDto>(
          hybrid_wire, mp::ReadOptions{.allow_msgpackr_records = true});
      ASSERT_TRUE(ex.has_value()) << ex.error().what();
      EXPECT_EQ(ex->a, 5);
      EXPECT_EQ(ex->inner.x, 77);
      ASSERT_EQ(ex->extra.size(), 1U);
      EXPECT_EQ(ex->extra.at("dyn").to_string().value(), "ok");

      const auto dim_rec = mp::read<Pass7DimDto, rfl::DefaultIfMissing>(
          hybrid_wire, mp::ReadOptions{.allow_msgpackr_records = true});
      ASSERT_TRUE(dim_rec.has_value()) << dim_rec.error().what();
      EXPECT_EQ(dim_rec->a, 5);
      EXPECT_EQ(dim_rec->b, 99);
      EXPECT_EQ(dim_rec->inner.x, 77);

      const auto dv_rec = mp::read<Pass7DefaultValDto>(
          hybrid_wire, mp::ReadOptions{.allow_msgpackr_records = true});
      ASSERT_TRUE(dv_rec.has_value()) << dv_rec.error().what();
      EXPECT_EQ(dv_rec->a, 5);
      EXPECT_EQ(dv_rec->port.value(), 4455);
      EXPECT_EQ(dv_rec->inner.x, 77);
    }
  }

  // 3. Slots-mode fill_unseen_mp_slots (both skipped and active) +
  //    Validator::emplace_validated_fast + mp_fail_validator_cold
  {
    static_assert(!mp::internal::mp_struct_slots_need_fill<
                  Pass7CreateInputLike, rfl::Processors<rfl::EnumNamesOnly>>());
    static_assert(mp::internal::mp_struct_slots_need_fill<
                  Pass7SlotsWithPtr, rfl::Processors<>>());

    rfl::Generic::Object obj;
    obj["inputName"] = std::string("Mic");
    obj["inputKind"] = std::string("pulse");
    const auto wire = mp::write(rfl::Generic(obj));
    const auto dec = mp::read<Pass7CreateInputLike, rfl::EnumNamesOnly>(wire);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_FALSE(dec->sceneName.has_value());
    EXPECT_FALSE(dec->sceneUuid.has_value());
    EXPECT_EQ(dec->inputName.value(), "Mic");
    EXPECT_EQ(dec->inputKind.value(), "pulse");
    EXPECT_FALSE(dec->inputSettings.has_value());
    EXPECT_FALSE(dec->sceneItemEnabled.has_value());

    // Slots-mode with non-optional-wrapper defaultable field (`shared_ptr`)
    rfl::Generic::Object ptr_obj;
    ptr_obj["name"] = std::string("ok");
    const auto dec_ptr =
        mp::read<Pass7SlotsWithPtr>(mp::write(rfl::Generic(ptr_obj)));
    ASSERT_TRUE(dec_ptr.has_value()) << dec_ptr.error().what();
    EXPECT_EQ(dec_ptr->name.value(), "ok");
    EXPECT_EQ(dec_ptr->optPtr, nullptr);
    EXPECT_FALSE(dec_ptr->optInt.has_value());

    // Invalid empty NonEmptyStr exercises mp_fail_validator_cold + mp_fail_err
    obj["inputName"] = std::string("");
    const auto bad_dec = mp::read<Pass7CreateInputLike, rfl::EnumNamesOnly>(
        mp::write(rfl::Generic(obj)));
    ASSERT_FALSE(bad_dec.has_value());
    EXPECT_FALSE(bad_dec.error().what().empty());
  }
}

using Pass8PosVal = rfl::Validator<double, rfl::Minimum<0.0>>;
using Pass8CropVal = rfl::Validator<int, rfl::Minimum<0>>;

struct Pass8DedupAndUnwrapDto {
  std::optional<Pass7NonEmptyStr> sceneName{};
  std::optional<Pass7NonEmptyStr> sceneUuid{};
  std::optional<Pass8PosVal> width{};
  std::optional<Pass8PosVal> height{};
  std::optional<Pass8CropVal> cropL{};
  std::optional<Pass8CropVal> cropR{};
  std::optional<Pass7ContigEnum> mode{};
  Pass7NonEmptyStr requiredName = Pass7NonEmptyStr("init");
  rfl::DefaultVal<int> port = 4455;
  rfl::Present<std::optional<Pass7NonEmptyStr>> presentTag{};
  rfl::Omittable<Pass7NonEmptyStr> omitTag{};
  std::unique_ptr<Pass7NonEmptyStr> uptrName{};
  std::shared_ptr<Pass8CropVal> sptrCrop{};
  rfl::Rename<"renamedName", Pass7NonEmptyStr> renamed =
      Pass7NonEmptyStr("ren");
};

TEST(MsgPackDirectTableTest, Pass8PackedEnumDedupCustomAndWriteUnwrap) {
  using mp::internal::DirectMpEnumTable;
  using mp::internal::DirectMsgPackRead;
  using mp::internal::DirectMsgPackWrite;
  using mp::internal::kMpWriteAlwaysEmit;
  using mp::internal::kMpWriteNullablePtr;
  using mp::internal::MpFieldKind;
  using mp::internal::MpReadPlan;
  using mp::internal::MpWriteFieldDesc;
  using mp::internal::MpWritePlan;

  // 1. Compact MpReadPlan / MpWritePlan / MpWriteFieldDesc & pure-.rodata packed enum table
  static_assert(sizeof(MpReadPlan) == 24U);
  static_assert(sizeof(MpWritePlan) == 16U);
  static_assert(sizeof(MpWriteFieldDesc) == 8U);
  static_assert(DirectMpEnumTable<Pass7ContigEnum>::kN == 3U);
  static_assert(
      std::is_same_v<decltype(DirectMpEnumTable<Pass7ContigEnum>::kPackedNames),
                     const std::array<std::uint8_t,
                                      DirectMpEnumTable<Pass7ContigEnum>::kPackedSize>>);

  // Verify error formatting unpacks exact enumerator list
  {
    const auto bad = mp::read<Pass7ContigEnum, rfl::EnumNamesOnly>(
        mp::write(std::string("Bogus")));
    ASSERT_FALSE(bad.has_value());
    EXPECT_NE(bad.error().what().find("Must be one of [Zero, One, Two]."),
              std::string::npos)
        << bad.error().what();
  }

  // 2. Deduplicated custom_fns[] in ReadPlanHolder (6 repeated optional
  //    validators + 1 optional enum + 1 required validator + 1 DefaultVal +
  //    Present + Omittable + uptr + sptr + Rename -> far fewer unique fns)
  {
    using InPlaceHolder = DirectMsgPackRead<rfl::Processors<rfl::EnumNamesOnly>>::
        template ReadPlanHolder<Pass8DedupAndUnwrapDto, true>;
    // sceneName/sceneUuid share 1, width/height share 1, cropL/cropR share 1
    static_assert(InPlaceHolder::kFieldLayout.descs[0].custom_idx ==
                  InPlaceHolder::kFieldLayout.descs[1].custom_idx);
    static_assert(InPlaceHolder::kFieldLayout.descs[2].custom_idx ==
                  InPlaceHolder::kFieldLayout.descs[3].custom_idx);
    static_assert(InPlaceHolder::kFieldLayout.descs[4].custom_idx ==
                  InPlaceHolder::kFieldLayout.descs[5].custom_idx);
    static_assert(InPlaceHolder::kFieldLayout.num_custom < 14U);
  }

  // 3. DirectMsgPackWrite wrapper unwrapping + kMpWriteNullablePtr + compact 6B desc
  {
    using WHolder = DirectMsgPackWrite<rfl::Processors<>>::template PlanHolder<
        Pass8DedupAndUnwrapDto>;
    constexpr auto& d = WHolder::kFieldInfo.entries;
    static_assert(WHolder::kFieldInfo.num_custom == 1U);
    // sceneName (optional<NonEmptyStr>) -> String | NullablePtr, built-in (0 custom ops)
    static_assert(d[0].kind == MpFieldKind::String);
    static_assert((d[0].flags & kMpWriteNullablePtr) != 0U);
    // width (optional<PosVal>) -> F64 | NullablePtr
    static_assert(d[2].kind == MpFieldKind::F64);
    static_assert((d[2].flags & kMpWriteNullablePtr) != 0U);
    // cropL (optional<CropVal>) -> I32 | NullablePtr
    static_assert(d[4].kind == MpFieldKind::I32);
    static_assert((d[4].flags & kMpWriteNullablePtr) != 0U);
    // mode (optional<Enum>) -> Custom | NullablePtr, single write_fn only (0 kCustomOps table!)
    static_assert(d[6].kind == MpFieldKind::Custom);
    static_assert((d[6].flags & kMpWriteNullablePtr) != 0U);
    static_assert(WHolder::kUseSingleWriteFn);
    static_assert(WHolder::kSingleWriteFn ==
                  &DirectMsgPackWrite<rfl::Processors<>>::
                      template write_custom_field_fn<Pass7ContigEnum>);
    static_assert(WHolder::custom_arg().single_fn == WHolder::kSingleWriteFn);
    // requiredName (NonEmptyStr) -> String
    static_assert(d[7].kind == MpFieldKind::String);
    static_assert((d[7].flags & kMpWriteNullablePtr) == 0U);
    // port (DefaultVal<int>) -> I32
    static_assert(d[8].kind == MpFieldKind::I32);
    // presentTag (Present<optional<NonEmptyStr>>) -> String | AlwaysEmit | NullablePtr
    static_assert(d[9].kind == MpFieldKind::String);
    static_assert((d[9].flags & kMpWriteAlwaysEmit) != 0U);
    static_assert((d[9].flags & kMpWriteNullablePtr) != 0U);
    // omitTag (Omittable<NonEmptyStr>) -> String | NullablePtr
    static_assert(d[10].kind == MpFieldKind::String);
    static_assert((d[10].flags & kMpWriteNullablePtr) != 0U);
    // uptrName (unique_ptr<NonEmptyStr>) -> String | NullablePtr
    static_assert(d[11].kind == MpFieldKind::String);
    static_assert((d[11].flags & kMpWriteNullablePtr) != 0U);
    // sptrCrop (shared_ptr<CropVal>) -> I32 | NullablePtr
    static_assert(d[12].kind == MpFieldKind::I32);
    static_assert((d[12].flags & kMpWriteNullablePtr) != 0U);
    // renamed (Rename<..., NonEmptyStr>) -> String
    static_assert(d[13].kind == MpFieldKind::String);
  }

  // Round-trip: engaged + sparse, standard + msgpackr_records + NoOptionals
  for (const bool use_records : {false, true}) {
    const mp::WriteOptions wopts{.msgpackr_records = use_records};
    const mp::ReadOptions ropts{.allow_msgpackr_records = true};

    Pass8DedupAndUnwrapDto full;
    full.sceneName = Pass7NonEmptyStr("Main");
    full.sceneUuid = Pass7NonEmptyStr("uuid-1");
    full.width = Pass8PosVal(1920.0);
    full.height = Pass8PosVal(1080.0);
    full.cropL = Pass8CropVal(4);
    full.cropR = Pass8CropVal(8);
    full.mode = Pass7ContigEnum::Two;
    full.requiredName = Pass7NonEmptyStr("Mic");
    full.port = 9001;
    full.presentTag = std::optional<Pass7NonEmptyStr>(Pass7NonEmptyStr("tag"));
    full.omitTag = Pass7NonEmptyStr("om");
    full.uptrName = std::make_unique<Pass7NonEmptyStr>("up");
    full.sptrCrop = std::make_shared<Pass8CropVal>(12);
    full.renamed = Pass7NonEmptyStr("ren2");

    const auto wire_full = mp::write(full, wopts);
    const auto dec_full = mp::read<Pass8DedupAndUnwrapDto, rfl::EnumNamesOnly>(
        wire_full, ropts);
    ASSERT_TRUE(dec_full.has_value()) << dec_full.error().what();
    EXPECT_EQ(dec_full->sceneName->value(), "Main");
    EXPECT_EQ(dec_full->sceneUuid->value(), "uuid-1");
    EXPECT_DOUBLE_EQ(dec_full->width->value(), 1920.0);
    EXPECT_DOUBLE_EQ(dec_full->height->value(), 1080.0);
    EXPECT_EQ(dec_full->cropL->value(), 4);
    EXPECT_EQ(dec_full->cropR->value(), 8);
    EXPECT_EQ(dec_full->mode, Pass7ContigEnum::Two);
    EXPECT_EQ(dec_full->requiredName.value(), "Mic");
    EXPECT_EQ(dec_full->port.value(), 9001);
    ASSERT_TRUE(dec_full->presentTag.value().has_value());
    EXPECT_EQ(dec_full->presentTag.value()->value(), "tag");
    ASSERT_TRUE(dec_full->omitTag.has_value());
    EXPECT_EQ(dec_full->omitTag->value(), "om");
    ASSERT_NE(dec_full->uptrName, nullptr);
    EXPECT_EQ(dec_full->uptrName->value(), "up");
    ASSERT_NE(dec_full->sptrCrop, nullptr);
    EXPECT_EQ(dec_full->sptrCrop->value(), 12);
    EXPECT_EQ(dec_full->renamed.value().value(), "ren2");

    // Sparse (all optionals/pointers empty; presentTag emits explicit nil)
    Pass8DedupAndUnwrapDto sparse;
    sparse.requiredName = Pass7NonEmptyStr("OnlyReq");
    sparse.renamed = Pass7NonEmptyStr("r0");
    const auto wire_sparse = mp::write(sparse, wopts);
    const auto dec_sparse =
        mp::read<Pass8DedupAndUnwrapDto, rfl::EnumNamesOnly>(wire_sparse,
                                                             ropts);
    ASSERT_TRUE(dec_sparse.has_value()) << dec_sparse.error().what();
    EXPECT_FALSE(dec_sparse->sceneName.has_value());
    EXPECT_FALSE(dec_sparse->width.has_value());
    EXPECT_FALSE(dec_sparse->mode.has_value());
    EXPECT_FALSE(dec_sparse->presentTag.value().has_value());
    EXPECT_FALSE(dec_sparse->omitTag.has_value());
    EXPECT_EQ(dec_sparse->uptrName, nullptr);
    EXPECT_EQ(dec_sparse->sptrCrop, nullptr);
    EXPECT_EQ(dec_sparse->requiredName.value(), "OnlyReq");
    EXPECT_EQ(dec_sparse->port.value(), 4455);
    EXPECT_EQ(dec_sparse->renamed.value().value(), "r0");

    // NoOptionals (AddNullFields): empty nullable-ptr fields emit explicit nil
    const auto wire_nulls = mp::write<rfl::NoOptionals>(sparse, wopts);
    const auto gen_nulls = mp::read<rfl::Generic::Object>(wire_nulls, ropts);
    ASSERT_TRUE(gen_nulls.has_value()) << gen_nulls.error().what();
    EXPECT_TRUE(gen_nulls->get("sceneName").value().is_null());
    EXPECT_TRUE(gen_nulls->get("width").value().is_null());
    EXPECT_TRUE(gen_nulls->get("mode").value().is_null());
    EXPECT_TRUE(gen_nulls->get("presentTag").value().is_null());
    EXPECT_TRUE(gen_nulls->get("omitTag").value().is_null());
    EXPECT_TRUE(gen_nulls->get("uptrName").value().is_null());
    EXPECT_TRUE(gen_nulls->get("sptrCrop").value().is_null());
    EXPECT_EQ(gen_nulls->get("requiredName").value().to_string().value(),
              "OnlyReq");
    EXPECT_EQ(gen_nulls->get("port").value().to_int().value(), 4455);
  }
}

struct Pass9WriteDedupDto {
  Pass7ContigEnum primary = Pass7ContigEnum::Zero;
  std::optional<Pass7ContigEnum> secondary;
  std::optional<Pass7ContigEnum> tertiary;
  int count = 0;
  std::string label;
};

struct Pass9ThrowingCtorGuard {
  static inline int fail_on_call = 0;
  static inline int calls = 0;
  int v = 42;
  Pass9ThrowingCtorGuard() {
    ++calls;
    if (fail_on_call > 0 && calls == fail_on_call) {
      throw std::runtime_error("pass9_ctor_boom");
    }
  }
};

struct Pass9ThrowingDefaultDto {
  Pass7NonEmptyStr name{"default_name"};
  rfl::DefaultVal<int> port = 7777;
  Pass9ThrowingCtorGuard guard;
  std::optional<std::string> tag;
};

struct Pass9WideMap16Dto {
  int f0 = 0;
  int f1 = 1;
  int f2 = 2;
  int f3 = 3;
  int f4 = 4;
  int f5 = 5;
  int f6 = 6;
  int f7 = 7;
  int f8 = 8;
  int f9 = 9;
  int f10 = 10;
  int f11 = 11;
  int f12 = 12;
  int f13 = 13;
  int f14 = 14;
  int f15 = 15;
  std::string f16 = "s16";
};

struct Pass9InlineSingleCustomDto {
  int id = 0;
  Pass7ContigEnum primary = Pass7ContigEnum::Zero;
  Pass7ContigEnum secondary = Pass7ContigEnum::One;
  std::string label;
};

struct Pass9Over64FieldsDto {
  int f00 = 0, f01 = 0, f02 = 0, f03 = 0, f04 = 0, f05 = 0, f06 = 0, f07 = 0;
  int f08 = 0, f09 = 0, f10 = 0, f11 = 0, f12 = 0, f13 = 0, f14 = 0, f15 = 0;
  int f16 = 0, f17 = 0, f18 = 0, f19 = 0, f20 = 0, f21 = 0, f22 = 0, f23 = 0;
  int f24 = 0, f25 = 0, f26 = 0, f27 = 0, f28 = 0, f29 = 0, f30 = 0, f31 = 0;
  int f32 = 0, f33 = 0, f34 = 0, f35 = 0, f36 = 0, f37 = 0, f38 = 0, f39 = 0;
  int f40 = 0, f41 = 0, f42 = 0, f43 = 0, f44 = 0, f45 = 0, f46 = 0, f47 = 0;
  int f48 = 0, f49 = 0, f50 = 0, f51 = 0, f52 = 0, f53 = 0, f54 = 0, f55 = 0;
  int f56 = 0, f57 = 0, f58 = 0, f59 = 0, f60 = 0, f61 = 0, f62 = 0, f63 = 0;
  int f64 = 0;
  std::optional<int> f65 = std::nullopt;
};

TEST(MsgPackDirectTableTest, Pass9ZeroStackViewPackedBlobAndInlineReadPlan) {
  namespace mp = rfl::msgpack::native;
  using mp::internal::DirectMsgPackRead;
  using mp::internal::DirectMsgPackWrite;
  using mp::internal::kMpReadPlanDirectResetFn;
  using mp::internal::MpReadPlan;
  using mp::internal::MpWriteFieldDesc;
  using mp::internal::MpWritePlan;

  // 1. Compact zero-offsetof plan structs, bit_cast packed write/read blobs,
  //    single-fn write/read fast paths, pure-.rodata kPlanBlob read plan
  static_assert(sizeof(MpReadPlan) == 24U);
  static_assert(sizeof(MpWritePlan) == 16U);
  static_assert(sizeof(MpWriteFieldDesc) == 8U);
  static_assert(std::has_unique_object_representations_v<MpReadPlan>);
  static_assert(std::has_unique_object_representations_v<MpWritePlan>);
  static_assert(std::has_unique_object_representations_v<MpWriteFieldDesc>);

  using WDedupHolder = DirectMsgPackWrite<rfl::Processors<>>::template PlanHolder<
      Pass9WriteDedupDto>;
  static_assert(WDedupHolder::kFieldInfo.num_custom == 1U);
  static_assert(WDedupHolder::kFieldInfo.entries[0].custom_idx ==
                WDedupHolder::kFieldInfo.entries[1].custom_idx);
  static_assert(WDedupHolder::kFieldInfo.entries[1].custom_idx ==
                WDedupHolder::kFieldInfo.entries[2].custom_idx);
  static_assert(WDedupHolder::kUseSingleWriteFn);
  static_assert(WDedupHolder::kSingleWriteFn ==
                &DirectMsgPackWrite<rfl::Processors<>>::
                    template write_custom_field_fn<Pass7ContigEnum>);
  static_assert(WDedupHolder::custom_arg().single_fn ==
                WDedupHolder::kSingleWriteFn);
  static_assert(WDedupHolder::kPlanBlob.size() ==
                sizeof(MpWritePlan) + 5U * sizeof(MpWriteFieldDesc) +
                    WDedupHolder::kFieldInfo.total_key_bytes);
  static_assert(WDedupHolder::extra_ops_ptr() == nullptr);

  // Pure-.rodata kPlanBlob + single-fn read custom_arg (zero .data.rel.ro)
  using RInlineHolder = DirectMsgPackRead<rfl::Processors<>>::
      template ReadPlanHolder<Pass9InlineSingleCustomDto, false>;
  static_assert(RInlineHolder::kFieldLayout.num_custom == 1U);
  static_assert(RInlineHolder::kUseSingleReadFn);
  static_assert(!RInlineHolder::kHasCustomArr);
  EXPECT_EQ(RInlineHolder::custom_arg().single_fn, RInlineHolder::kSingleReadFn);
  EXPECT_EQ(RInlineHolder::aux_arg().ptr, nullptr);

  // <= 64 fields with optional custom resettable (in-place): direct reset_fn in aux_arg
  using RDirectResetHolder = DirectMsgPackRead<rfl::Processors<>>::
      template ReadPlanHolder<Pass9WriteDedupDto, false>;
  static_assert(RDirectResetHolder::kDirectResetFn);
  static_assert(!RDirectResetHolder::kHasAuxStruct);
  const auto dr_flags = static_cast<std::uint8_t>(RDirectResetHolder::kPlanBlob[20]);
  EXPECT_NE(dr_flags & kMpReadPlanDirectResetFn, 0U);
  EXPECT_EQ(RDirectResetHolder::plan_ref().aux_ops_ptr(dr_flags), nullptr);
  EXPECT_NE(RDirectResetHolder::plan_ref().reset_unseen_fn(dr_flags), nullptr);

  // > 4 fields: inline hash table + descs packed in pure-.rodata kPlanBlob
  using RWideHolder = DirectMsgPackRead<rfl::Processors<>>::
      template ReadPlanHolder<Pass9WideMap16Dto, false>;
  static_assert(!RWideHolder::kHasCustom);
  static_assert(!RWideHolder::kHasAuxStruct);
  EXPECT_EQ(RWideHolder::custom_arg().fns, nullptr);
  EXPECT_EQ(RWideHolder::aux_arg().ptr, nullptr);

  // > 64 fields: hi required/resettable masks live in kAuxOps
  using ROver64Holder = DirectMsgPackRead<rfl::Processors<>>::
      template ReadPlanHolder<Pass9Over64FieldsDto, false>;
  static_assert(ROver64Holder::kHasAuxStruct);
  const auto o64_flags = static_cast<std::uint8_t>(ROver64Holder::kPlanBlob[20]);
  EXPECT_EQ(ROver64Holder::plan_ref().aux_ops_ptr(o64_flags),
            &ROver64Holder::kAuxOps);
  EXPECT_EQ(ROver64Holder::kAuxOps.required_mask_hi, 1ULL);
  EXPECT_EQ(ROver64Holder::kAuxOps.resettable_mask_hi, 2ULL);

  // 2. Round-trip write dedup, inline single-custom, map16 (>15 fields), & >64 fields
  {
    Pass9WriteDedupDto in{Pass7ContigEnum::One, Pass7ContigEnum::Two,
                          std::nullopt, 7, "ok"};
    for (const bool rec : {false, true}) {
      const auto wire = mp::write(in, mp::WriteOptions{.msgpackr_records = rec});
      const auto out = mp::read<Pass9WriteDedupDto>(
          wire, mp::ReadOptions{.allow_msgpackr_records = true});
      ASSERT_TRUE(out.has_value()) << out.error().what();
      EXPECT_EQ(out->primary, Pass7ContigEnum::One);
      EXPECT_EQ(out->secondary, Pass7ContigEnum::Two);
      EXPECT_FALSE(out->tertiary.has_value());
      EXPECT_EQ(out->count, 7);
      EXPECT_EQ(out->label, "ok");
    }

    Pass9InlineSingleCustomDto inl{5, Pass7ContigEnum::Two,
                                   Pass7ContigEnum::Zero, "inl"};
    for (const bool rec : {false, true}) {
      const auto wire =
          mp::write(inl, mp::WriteOptions{.msgpackr_records = rec});
      const auto out = mp::read<Pass9InlineSingleCustomDto>(
          wire, mp::ReadOptions{.allow_msgpackr_records = true});
      ASSERT_TRUE(out.has_value()) << out.error().what();
      EXPECT_EQ(out->id, 5);
      EXPECT_EQ(out->primary, Pass7ContigEnum::Two);
      EXPECT_EQ(out->secondary, Pass7ContigEnum::Zero);
      EXPECT_EQ(out->label, "inl");
    }

    Pass9WideMap16Dto wide;
    wide.f0 = 100;
    wide.f15 = 115;
    wide.f16 = "seventeen";
    for (const bool rec : {false, true}) {
      const auto wire =
          mp::write(wide, mp::WriteOptions{.msgpackr_records = rec});
      const auto out = mp::read<Pass9WideMap16Dto>(
          wire, mp::ReadOptions{.allow_msgpackr_records = true});
      ASSERT_TRUE(out.has_value()) << out.error().what();
      EXPECT_EQ(out->f0, 100);
      EXPECT_EQ(out->f15, 115);
      EXPECT_EQ(out->f16, "seventeen");
    }

    // >64 fields: round-trip + missing required f64 detection + unseen f65 reset
    Pass9Over64FieldsDto over64;
    over64.f00 = 10;
    over64.f63 = 630;
    over64.f64 = 640;
    over64.f65 = 650;
    const auto wire64_full = mp::write(over64);
    const auto dec64_full = mp::read<Pass9Over64FieldsDto>(wire64_full);
    ASSERT_TRUE(dec64_full.has_value()) << dec64_full.error().what();
    EXPECT_EQ(dec64_full->f00, 10);
    EXPECT_EQ(dec64_full->f63, 630);
    EXPECT_EQ(dec64_full->f64, 640);
    EXPECT_EQ(dec64_full->f65, 650);

    over64.f65 = std::nullopt;
    const auto wire64_no65 = mp::write(over64);
    const auto dec64_no65 = mp::read<Pass9Over64FieldsDto>(wire64_no65);
    ASSERT_TRUE(dec64_no65.has_value()) << dec64_no65.error().what();
    EXPECT_EQ(dec64_no65->f64, 640);
    EXPECT_FALSE(dec64_no65->f65.has_value());

    // Drop required f64 -> must fail missing-field check via aux->required_mask_hi
    auto gen64 = mp::read<rfl::Generic::Object>(wire64_no65);
    ASSERT_TRUE(gen64.has_value());
    rfl::Generic::Object pruned;
    for (const auto& [k, v] : *gen64) {
      if (k != "f64") pruned[k] = v;
    }
    const auto miss64 =
        mp::read<Pass9Over64FieldsDto>(mp::write(rfl::Generic(pruned)));
    ASSERT_FALSE(miss64.has_value());
    EXPECT_NE(miss64.error().what().find("f64"), std::string::npos)
        << miss64.error().what();
  }

  // 3. Throwing-default-constructible struct stays off in-place root path
  //    (zero try/catch bloat on ordinary DTOs) and still round-trips cleanly
  static_assert(!std::is_nothrow_default_constructible_v<Pass9ThrowingDefaultDto>);
  static_assert(!mp::internal::use_direct_root_struct_in_place<
                Pass9ThrowingDefaultDto, rfl::Processors<>>());
  {
    Pass9ThrowingCtorGuard::fail_on_call = 0;
    Pass9ThrowingCtorGuard::calls = 0;
    Pass9ThrowingDefaultDto in;
    in.name = Pass7NonEmptyStr("hello");
    in.port = 9090;
    in.guard.v = 99;
    in.tag = "t1";

    for (const bool rec : {false, true}) {
      const auto wire = mp::write(in, mp::WriteOptions{.msgpackr_records = rec});
      const auto out = mp::read<Pass9ThrowingDefaultDto>(
          wire, mp::ReadOptions{.allow_msgpackr_records = true});
      ASSERT_TRUE(out.has_value()) << out.error().what();
      EXPECT_EQ(out->name.value(), "hello");
      EXPECT_EQ(out->port.value(), 9090);
      EXPECT_EQ(out->guard.v, 99);
      EXPECT_EQ(out->tag, "t1");
    }
  }
}

template <std::size_t _kLen>
struct WideKeyFixedDto {
  int value = 0;
  int tail = 0;
};

struct WideKeyCondDto {
  std::string prefix;
  std::optional<int> wide;
  int tail = 0;
};

struct WideKeyAggDto {
  int first = 0;
  int second = 0;
  int tail = 0;
};

struct WideKeyExtraDto {
  int id = 0;
  rfl::ExtraFields<int> extra;
};

template <std::size_t _kLen, char _kCh>
inline constexpr std::array<char, _kLen> kWideKeyChars = []() consteval {
  std::array<char, _kLen> arr{};
  arr.fill(_kCh);
  return arr;
}();

}  // namespace test_rpc_msgpack

namespace rfl {

template <std::size_t _kLen>
struct WireMetadata<test_rpc_msgpack::WideKeyFixedDto<_kLen>> {
  static constexpr FieldWireMeta fields[1] = {
      {.name = "value",
       .rename = std::string_view(
           test_rpc_msgpack::kWideKeyChars<_kLen, 'k'>.data(), _kLen)},
  };
};

template <>
struct WireMetadata<test_rpc_msgpack::WideKeyCondDto> {
  static constexpr FieldWireMeta fields[] = {
      {.name = "wide",
       .rename = std::string_view(
           test_rpc_msgpack::kWideKeyChars<65533U, 'w'>.data(), 65533U)},
  };
};

template <>
struct WireMetadata<test_rpc_msgpack::WideKeyAggDto> {
  static constexpr FieldWireMeta fields[] = {
      {.name = "first",
       .rename = std::string_view(
           test_rpc_msgpack::kWideKeyChars<40000U, 'a'>.data(), 40000U)},
      {.name = "second",
       .rename = std::string_view(
           test_rpc_msgpack::kWideKeyChars<40000U, 'b'>.data(), 40000U)},
  };
};

}  // namespace rfl

namespace test_rpc_msgpack {

TEST(MsgPackDirectTableTest, WideFieldKeysMapAndRecordsParity) {
  namespace mp = rfl::msgpack::native;

  auto make_expected_key = [](const std::size_t _len,
                              const char _ch) -> std::string {
    std::string out;
    if (_len <= 255U) {
      out.push_back(static_cast<char>(0xd9U));
      out.push_back(static_cast<char>(_len & 0xffU));
    } else if (_len <= 65535U) {
      out.push_back(static_cast<char>(0xdaU));
      out.push_back(static_cast<char>((_len >> 8) & 0xffU));
      out.push_back(static_cast<char>(_len & 0xffU));
    } else {
      out.push_back(static_cast<char>(0xdbU));
      out.push_back(static_cast<char>((_len >> 24) & 0xffU));
      out.push_back(static_cast<char>((_len >> 16) & 0xffU));
      out.push_back(static_cast<char>((_len >> 8) & 0xffU));
      out.push_back(static_cast<char>(_len & 0xffU));
    }
    out.append(_len, _ch);
    return out;
  };

  // 1. Fixed-emit structs across uint8_t (252, 253, 255, 256) and uint16_t
  //    (65532, 65533, 65536) boundaries in both map and msgpackr_records modes
  auto check_fixed = [&]<std::size_t _kLen>() {
    using Dto = WideKeyFixedDto<_kLen>;
    using WHolder = mp::internal::DirectMsgPackWrite<
        rfl::Processors<>>::template PlanHolder<Dto>;
    if constexpr (_kLen >= 253U) {
      static_assert(WHolder::kFieldInfo.entries[0].key_size >=
                    mp::internal::kMpWriteWideKeySize);
    } else {
      static_assert(WHolder::kFieldInfo.entries[0].key_size == _kLen + 2U);
    }
    static_assert(WHolder::kFieldInfo.entries[1].key_size == 5U);

    const std::string enc_k = make_expected_key(_kLen, 'k');
    for (const bool records : {false, true}) {
      std::string want;
      if (records) {
        want.append("\xd4\x72\x40\x92", 4U);
        want.append(enc_k);
        want.append("\xa4tail\x2a\x07", 7U);
      } else {
        want.push_back(static_cast<char>(0x82U));
        want.append(enc_k);
        want.append("\x2a\xa4tail\x07", 7U);
      }

      std::string got;
      mp::write_into(Dto{42, 7}, got,
                     mp::WriteOptions{.msgpackr_records = records});
      ASSERT_EQ(got.size(), want.size()) << "len=" << _kLen << " rec=" << records;
      EXPECT_EQ(got, want) << "len=" << _kLen << " rec=" << records;

      const auto rt = mp::read<Dto>(
          std::string_view(got), mp::ReadOptions{.allow_msgpackr_records = true});
      ASSERT_TRUE(rt.has_value()) << rt.error().what();
      EXPECT_EQ(rt->value, 42);
      EXPECT_EQ(rt->tail, 7);
    }
  };
  check_fixed.template operator()<252U>();
  check_fixed.template operator()<253U>();
  check_fixed.template operator()<255U>();
  check_fixed.template operator()<256U>();
  check_fixed.template operator()<65532U>();
  check_fixed.template operator()<65533U>();
  check_fixed.template operator()<65536U>();

  // 2. Conditional-emit struct (!all_fixed_emit) with dynamic string prefix
  //    preceding an optional 65533-byte key (engaged + omitted), maps & records
  {
    const std::string enc_w = make_expected_key(65533U, 'w');
    for (const bool records : {false, true}) {
      const mp::WriteOptions wopts{.msgpackr_records = records};
      const mp::ReadOptions ropts{.allow_msgpackr_records = true};

      WideKeyCondDto full{std::string(5000U, 'p'), 19, 88};
      std::string wire_full;
      mp::write_into(full, wire_full, wopts);
      EXPECT_NE(wire_full.find(enc_w), std::string::npos) << "rec=" << records;
      const auto dec_full =
          mp::read<WideKeyCondDto>(std::string_view(wire_full), ropts);
      ASSERT_TRUE(dec_full.has_value()) << dec_full.error().what();
      EXPECT_EQ(dec_full->prefix, full.prefix);
      EXPECT_EQ(dec_full->wide, 19);
      EXPECT_EQ(dec_full->tail, 88);

      // Omitted wide optional: wide key must NOT appear on wire
      WideKeyCondDto sparse{"hi", std::nullopt, 5};
      std::string got_sparse;
      mp::write_into(sparse, got_sparse, wopts);
      EXPECT_LT(got_sparse.size(), 64U);
      const auto dec_sparse =
          mp::read<WideKeyCondDto>(std::string_view(got_sparse), ropts);
      ASSERT_TRUE(dec_sparse.has_value()) << dec_sparse.error().what();
      EXPECT_EQ(dec_sparse->prefix, "hi");
      EXPECT_FALSE(dec_sparse->wide.has_value());
      EXPECT_EQ(dec_sparse->tail, 5);
    }
  }

  // 3. Aggregate total_key_bytes > 65535 across multiple sub-64KiB keys
  {
    using WHolder = mp::internal::DirectMsgPackWrite<
        rfl::Processors<>>::template PlanHolder<WideKeyAggDto>;
    static_assert(WHolder::kFieldInfo.total_key_bytes == 80011U);
    for (const bool records : {false, true}) {
      const auto wire = mp::write(WideKeyAggDto{11, 22, 33},
                                  mp::WriteOptions{.msgpackr_records = records});
      const auto dec = mp::read<WideKeyAggDto>(
          wire, mp::ReadOptions{.allow_msgpackr_records = true});
      ASSERT_TRUE(dec.has_value()) << dec.error().what();
      EXPECT_EQ(dec->first, 11);
      EXPECT_EQ(dec->second, 22);
      EXPECT_EQ(dec->tail, 33);
    }
  }

  // 4. Dynamic maps & ExtraFields with 65536-byte keys (maps + records)
  {
    const std::string k65536(65536U, 'z');
    for (const bool records : {false, true}) {
      const mp::WriteOptions wopts{.msgpackr_records = records};
      const mp::ReadOptions ropts{.allow_msgpackr_records = true};

      std::map<std::string, int> dyn;
      dyn[k65536] = 123;
      dyn["short"] = 456;
      const auto dyn_wire = mp::write(dyn, wopts);
      const auto dyn_dec =
          mp::read<std::map<std::string, int>>(dyn_wire, ropts);
      ASSERT_TRUE(dyn_dec.has_value()) << dyn_dec.error().what();
      EXPECT_EQ(dyn_dec->at(k65536), 123);
      EXPECT_EQ(dyn_dec->at("short"), 456);

      WideKeyExtraDto ex;
      ex.id = 9;
      ex.extra[k65536] = 77;
      const auto ex_wire = mp::write(ex, wopts);
      const auto ex_dec = mp::read<WideKeyExtraDto>(ex_wire, ropts);
      ASSERT_TRUE(ex_dec.has_value()) << ex_dec.error().what();
      EXPECT_EQ(ex_dec->id, 9);
      EXPECT_EQ(ex_dec->extra.get(k65536).value(), 77);
    }
  }
}

struct Pass10FastOptAndPackedDto {
  std::string name;
  std::optional<double> optF64;
  std::optional<std::string> optStr;
  std::optional<std::int32_t> optI32;
  std::optional<bool> optBool;
  std::optional<std::int64_t> optI64;
  std::optional<std::uint32_t> optU32;
  std::optional<std::uint64_t> optU64;
  std::vector<std::vector<double>> levels;
};

struct Pass10MiddleExtraDto {
  int head = 0;
  rfl::ExtraFields<int> extra;
  int tail = 0;
};

TEST(MsgPackDirectTableTest, Pass10PackedNamesOobAndFastOptWrite) {
  namespace mp = rfl::msgpack::native;
  using mp::internal::DirectMsgPackRead;
  using mp::internal::DirectMsgPackWrite;
  using mp::internal::MpFieldKind;

  // 1. PackedFieldNames adoption in MpReadPlan (narrow + wide + NamedTuple)
  using WSimpleHolder = DirectMsgPackWrite<rfl::Processors<>>::
      template PlanHolder<Pass10FastOptAndPackedDto>;
  static_assert(WSimpleHolder::kFieldInfo.num_custom == 0U);
  static_assert(WSimpleHolder::kFieldInfo.entries[8].kind ==
                MpFieldKind::VecVecF64);

  using RSimpleHolder = DirectMsgPackRead<rfl::Processors<>>::
      template ReadPlanHolder<Pass10FastOptAndPackedDto, false>;
  static_assert(RSimpleHolder::kFieldLayout.num_custom == 0U);
  EXPECT_EQ(RSimpleHolder::packed_names_ptr(),
            static_cast<const void*>(
                rfl::internal::DirectPackedFieldNames<
                    typename RSimpleHolder::Names>::kData.data));
  EXPECT_EQ(static_cast<std::uint8_t>(RSimpleHolder::kPlanBlob[20]) &
                mp::internal::kMpReadPlanWideNames,
            0U);

  using RWideNamesHolder = DirectMsgPackRead<rfl::Processors<>>::
      template ReadPlanHolder<WideKeyAggDto, false>;
  EXPECT_NE(static_cast<std::uint8_t>(RWideNamesHolder::kPlanBlob[20]) &
                mp::internal::kMpReadPlanWideNames,
            0U);

  using TestNT =
      rfl::NamedTuple<rfl::Field<"alpha", int>, rfl::Field<"beta", std::string>,
                      rfl::Field<"gamma", double>>;
  using RNTHolder = DirectMsgPackRead<rfl::Processors<>>::
      template NamedTupleReadPlanHolder<TestNT>;
  EXPECT_EQ(RNTHolder::plan_ref().packed_names,
            static_cast<const void*>(RNTHolder::kPackedNames.data));
  EXPECT_EQ(static_cast<std::uint8_t>(RNTHolder::kPlanBlob[20]) &
                mp::internal::kMpReadPlanWideNames,
            0U);

  // 2. Full + sparse + NoOptionals + reversed-key OOB round-trip (maps & records)
  for (const bool rec : {false, true}) {
    const mp::WriteOptions wopts{.msgpackr_records = rec};
    const mp::ReadOptions ropts{.allow_msgpackr_records = true};

    Pass10FastOptAndPackedDto full;
    full.name = "Mic/Aux";
    full.optF64 = 1920.5;
    full.optStr = "cam";
    full.optI32 = -17;
    full.optBool = true;
    full.optI64 = -9000000000LL;
    full.optU32 = 4000000000U;
    full.optU64 = 18000000000000000000ULL;
    full.levels = {{0.1, 0.2, 0.3}, {0.4, 0.5, 0.6}, {0.7, 0.8, 0.9}};

    const auto wire = mp::write(full, wopts);
    const auto dec = mp::read<Pass10FastOptAndPackedDto>(wire, ropts);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->name, "Mic/Aux");
    EXPECT_EQ(dec->optF64, 1920.5);
    EXPECT_EQ(dec->optStr, "cam");
    EXPECT_EQ(dec->optI32, -17);
    EXPECT_EQ(dec->optBool, true);
    EXPECT_EQ(dec->optI64, -9000000000LL);
    EXPECT_EQ(dec->optU32, 4000000000U);
    EXPECT_EQ(dec->optU64, 18000000000000000000ULL);
    EXPECT_EQ(dec->levels, full.levels);

    // Sparse + >15 VecVecF64 fallback path (both outer > 15 and inner > 15)
    Pass10FastOptAndPackedDto sparse;
    sparse.name = "WideLevels";
    sparse.levels.resize(18U, std::vector<double>(2U, 0.25));
    sparse.levels[0] = std::vector<double>(20U, 0.75);
    const auto swire = mp::write(sparse, wopts);
    const auto sdec = mp::read<Pass10FastOptAndPackedDto>(swire, ropts);
    ASSERT_TRUE(sdec.has_value()) << sdec.error().what();
    EXPECT_EQ(sdec->name, "WideLevels");
    EXPECT_FALSE(sdec->optF64.has_value());
    EXPECT_FALSE(sdec->optStr.has_value());
    EXPECT_FALSE(sdec->optI32.has_value());
    EXPECT_FALSE(sdec->optBool.has_value());
    EXPECT_FALSE(sdec->optI64.has_value());
    EXPECT_FALSE(sdec->optU32.has_value());
    EXPECT_FALSE(sdec->optU64.has_value());
    EXPECT_EQ(sdec->levels, sparse.levels);

    // NoOptionals emits explicit nil for empty Opt* fields
    const auto nwire = mp::write<rfl::NoOptionals>(sparse, wopts);
    const auto ngen = mp::read<rfl::Generic::Object>(nwire, ropts);
    ASSERT_TRUE(ngen.has_value()) << ngen.error().what();
    EXPECT_TRUE(ngen->get("optF64").value().is_null());
    EXPECT_TRUE(ngen->get("optStr").value().is_null());
    const auto ndec = mp::read<Pass10FastOptAndPackedDto>(nwire, ropts);
    ASSERT_TRUE(ndec.has_value()) << ndec.error().what();
    EXPECT_FALSE(ndec->optF64.has_value());
    EXPECT_FALSE(ndec->optStr.has_value());
  }

  // 3. Reversed-order keys (exercises mp_match_key_oob hash + linear paths)
  {
    rfl::Generic::Object rev;
    rev["levels"] = rfl::Generic::Array{};
    rev["optU32"] = std::int64_t{99};
    rev["optI64"] = std::int64_t{-55};
    rev["optBool"] = false;
    rev["optI32"] = std::int64_t{7};
    rev["optStr"] = std::string("rev");
    rev["optF64"] = 3.25;
    rev["unknownExtra"] = std::string("ignored");
    rev["name"] = std::string("Reversed");
    const auto rdec =
        mp::read<Pass10FastOptAndPackedDto>(mp::write(rfl::Generic(rev)));
    ASSERT_TRUE(rdec.has_value()) << rdec.error().what();
    EXPECT_EQ(rdec->name, "Reversed");
    EXPECT_EQ(rdec->optF64, 3.25);
    EXPECT_EQ(rdec->optStr, "rev");
    EXPECT_EQ(rdec->optI32, 7);
    EXPECT_EQ(rdec->optBool, false);
    EXPECT_EQ(rdec->optI64, -55);
    EXPECT_EQ(rdec->optU32, 99U);
    EXPECT_TRUE(rdec->levels.empty());

    // Reversed NamedTuple (linear OOB scan <= 4 fields)
    rfl::Generic::Object nt_rev;
    nt_rev["gamma"] = 2.5;
    nt_rev["beta"] = std::string("hi");
    nt_rev["alpha"] = std::int64_t{11};
    const auto nt_dec = mp::read<TestNT>(mp::write(rfl::Generic(nt_rev)));
    ASSERT_TRUE(nt_dec.has_value()) << nt_dec.error().what();
    EXPECT_EQ(rfl::get<"alpha">(*nt_dec), 11);
    EXPECT_EQ(rfl::get<"beta">(*nt_dec), "hi");
    EXPECT_DOUBLE_EQ(rfl::get<"gamma">(*nt_dec), 2.5);

    // ExtraFields in the middle (n_in_order stops at pos_extra; tail matched via OOB)
    Pass10MiddleExtraDto mid;
    mid.head = 10;
    mid.tail = 20;
    mid.extra["dyn1"] = 30;
    mid.extra["dyn2"] = 40;
    const auto mid_dec = mp::read<Pass10MiddleExtraDto>(mp::write(mid));
    ASSERT_TRUE(mid_dec.has_value()) << mid_dec.error().what();
    EXPECT_EQ(mid_dec->head, 10);
    EXPECT_EQ(mid_dec->tail, 20);
    EXPECT_EQ(mid_dec->extra.get("dyn1").value(), 30);
    EXPECT_EQ(mid_dec->extra.get("dyn2").value(), 40);

    // Missing required field reports packed field name accurately
    rfl::Generic::Object missing;
    missing["optF64"] = 1.0;
    const auto miss_dec =
        mp::read<Pass10FastOptAndPackedDto>(mp::write(rfl::Generic(missing)));
    ASSERT_FALSE(miss_dec.has_value());
    EXPECT_NE(miss_dec.error().what().find("name"), std::string::npos)
        << miss_dec.error().what();
    EXPECT_NE(miss_dec.error().what().find("levels"), std::string::npos)
        << miss_dec.error().what();
  }
}

using Pass11NonEmptyStr = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;
using Pass11NonNegI64 = rfl::Validator<std::int64_t, rfl::Minimum<0>>;
using Pass11NonNegF64 = rfl::Validator<double, rfl::Minimum<0.0>>;
using Pass11NonIntNttpStr =
    rfl::Validator<std::string, rfl::Size<rfl::Minimum<1ULL>>>;
using Pass11NonIntNttpI64 = rfl::Validator<std::int64_t, rfl::Minimum<0LL>>;

struct Pass11TrimmingValidator {
  static rfl::Result<std::string> validate(std::string _s) {
    while (!_s.empty() && _s.back() == ' ') _s.pop_back();
    if (_s.empty()) return rfl::error("Trimmed string must be non-empty.");
    return _s;
  }
};
using Pass11TrimmedStr = rfl::Validator<std::string, Pass11TrimmingValidator>;

struct Pass11KnownValidatorDto {
  Pass11NonEmptyStr sceneName = Pass11NonEmptyStr::from_value("default").value();
  std::optional<Pass11NonEmptyStr> sceneUuid;
  Pass11NonNegI64 sceneItemId = Pass11NonNegI64::from_value(0).value();
  std::optional<Pass11NonNegI64> delayMs;
  std::uint32_t baseWidth = 0;
  std::int32_t alignment = 0;
  double fps = 0.0;
};

struct Pass11KnownValidatorSlotsDto {
  Pass11NonEmptyStr sceneName;
  std::optional<Pass11NonEmptyStr> sceneUuid;
  Pass11NonNegI64 sceneItemId;
  std::optional<Pass11NonNegI64> delayMs;
  Pass11NonNegF64 gain;
  Pass11NonIntNttpStr diagOnlyStr;
  Pass11NonIntNttpI64 diagOnlyI64;
  Pass11TrimmedStr trimmed;
};

struct Pass11InnerObj {
  std::int32_t alignment = 0;
  std::uint32_t width = 0;
};

struct Pass11ParityDto {
  std::uint32_t baseWidth = 0;
  std::uint16_t imageWidth = 0;
  std::int32_t sceneItemId = 0;
  double fps = 0.0;
  Pass11InnerObj transform{};
  Pass11NonEmptyStr sceneName = Pass11NonEmptyStr::from_value("x").value();
  Pass11NonNegI64 nonNeg = Pass11NonNegI64::from_value(0).value();
};

struct Pass11NonEmptyDefaultChild {
  std::optional<int> opt_i = 42;
  rfl::Omittable<std::string> omit_s = std::string("preset");
  std::optional<Pass11NonEmptyStr> opt_nes =
      Pass11NonEmptyStr::from_value("init").value();
  std::optional<Pass11NonNegI64> opt_nni =
      Pass11NonNegI64::from_value(7).value();
};

struct Pass11NonEmptyDefaultParent {
  Pass11NonEmptyDefaultChild child{};
  std::optional<Pass11NonEmptyDefaultChild> opt_child;
  std::vector<Pass11NonEmptyDefaultChild> vec_child;
  std::array<Pass11NonEmptyDefaultChild, 2> arr_child{};
  rfl::Rename<"rn", std::optional<int>> renamed_opt = 99;
};

struct Pass11RuntimeDefaultDto {
  std::optional<int> maybe =
      std::is_constant_evaluated() ? std::nullopt : std::optional<int>(123);
  int req = 0;
};

struct Pass11TuInner {
  int val = 0;
};

struct Pass11TuOuter {
  Pass11TuInner inner{};
};

TEST(MsgPackDirectTableTest,
     Pass11ZeroRelocReadPlanKnownValidatorsAndDiagnosticParity) {
  namespace mp = rfl::msgpack::native;
  using mp::internal::DirectMsgPackRead;
  using mp::internal::MpFieldKind;
  using mp::internal::MpReadPlan;

  // 1. Pure-.rodata kPlanBlob + known-validator MpFieldKind dispatch
  static_assert(sizeof(MpReadPlan) == 24U);
  static_assert(std::has_unique_object_representations_v<MpReadPlan>);

  using RKnownHolder = DirectMsgPackRead<rfl::Processors<>>::
      template ReadPlanHolder<Pass11KnownValidatorDto, false>;
  static_assert(RKnownHolder::kFieldLayout.num_custom == 0U);
  static_assert(!RKnownHolder::kHasCustom);
  static_assert(!RKnownHolder::kUseSingleReadFn);
  static_assert(!RKnownHolder::kHasCustomArr);
  static_assert(!RKnownHolder::kDirectResetFn);
  static_assert(!RKnownHolder::kHasAuxStruct);
  static_assert(RKnownHolder::kFieldLayout.descs[0].kind ==
                MpFieldKind::NonEmptyString);
  static_assert(RKnownHolder::kFieldLayout.descs[1].kind ==
                MpFieldKind::OptNonEmptyString);
  static_assert(RKnownHolder::kFieldLayout.descs[2].kind ==
                MpFieldKind::NonNegI64);
  static_assert(RKnownHolder::kFieldLayout.descs[3].kind ==
                MpFieldKind::OptNonNegI64);

  // *DiagOnly (non-int NTTPs) and custom normalizing validators stay Custom.
  using RSlotsHolder = DirectMsgPackRead<rfl::Processors<>>::
      template ReadPlanHolder<Pass11KnownValidatorSlotsDto, true>;
  static_assert(RSlotsHolder::kFieldLayout.descs[0].kind ==
                MpFieldKind::NonEmptyString);
  static_assert(RSlotsHolder::kFieldLayout.descs[1].kind ==
                MpFieldKind::OptNonEmptyString);
  static_assert(RSlotsHolder::kFieldLayout.descs[2].kind ==
                MpFieldKind::NonNegI64);
  static_assert(RSlotsHolder::kFieldLayout.descs[3].kind ==
                MpFieldKind::OptNonNegI64);
  static_assert(RSlotsHolder::kFieldLayout.descs[4].kind == MpFieldKind::Custom);
  static_assert(RSlotsHolder::kFieldLayout.descs[5].kind == MpFieldKind::Custom);
  static_assert(RSlotsHolder::kFieldLayout.descs[6].kind == MpFieldKind::Custom);
  static_assert(RSlotsHolder::kFieldLayout.descs[7].kind == MpFieldKind::Custom);
  static_assert(RSlotsHolder::kHasCustomArr);
  static_assert(!RSlotsHolder::kUseSingleReadFn);

  // 2. Known-validator round-trip + error wording parity (in-place & slots,
  //    maps & msgpackr records, Direct & DOM paths).
  for (const bool rec : {false, true}) {
    const mp::WriteOptions wopts{.msgpackr_records = rec};
    const mp::ReadOptions ropts{.allow_msgpackr_records = true};

    Pass11KnownValidatorDto dto;
    dto.sceneName = Pass11NonEmptyStr::from_value("Main").value();
    dto.sceneUuid = Pass11NonEmptyStr::from_value("uuid-1").value();
    dto.sceneItemId = Pass11NonNegI64::from_value(0).value();
    dto.delayMs = Pass11NonNegI64::from_value(250).value();
    dto.baseWidth = 1920U;
    dto.alignment = 5;
    dto.fps = 59.94;
    const auto wire = mp::write(dto, wopts);
    const auto dec = mp::read<Pass11KnownValidatorDto>(wire, ropts);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->sceneName.value(), "Main");
    ASSERT_TRUE(dec->sceneUuid.has_value());
    EXPECT_EQ(dec->sceneUuid->value(), "uuid-1");
    EXPECT_EQ(dec->sceneItemId.value(), 0);
    ASSERT_TRUE(dec->delayMs.has_value());
    EXPECT_EQ(dec->delayMs->value(), 250);

    // Omitted and explicit-nil optional known validators
    rfl::Generic::Object sparse;
    sparse["sceneName"] = std::string("Sparse");
    sparse["sceneUuid"] = std::nullopt;
    sparse["sceneItemId"] = std::int64_t{42};
    sparse["baseWidth"] = std::int64_t{1280};
    sparse["alignment"] = std::int64_t{0};
    sparse["fps"] = 30.0;
    const auto sdec = mp::read<Pass11KnownValidatorDto>(
        mp::write(rfl::Generic(sparse), wopts), ropts);
    ASSERT_TRUE(sdec.has_value()) << sdec.error().what();
    EXPECT_FALSE(sdec->sceneUuid.has_value());
    EXPECT_FALSE(sdec->delayMs.has_value());

    // Slots-mode DTO with known + DiagOnly + Minimum<0.0> + normalizing validator
    rfl::Generic::Object sraw;
    sraw["sceneName"] = std::string("SlotScene");
    sraw["sceneUuid"] = std::string("slot-uuid");
    sraw["sceneItemId"] = std::int64_t{9};
    sraw["delayMs"] = std::nullopt;
    sraw["gain"] = 1.5;
    sraw["diagOnlyStr"] = std::string("ok");
    sraw["diagOnlyI64"] = std::int64_t{0};
    sraw["trimmed"] = std::string("keep   ");
    const auto slots_dec = mp::read<Pass11KnownValidatorSlotsDto>(
        mp::write(rfl::Generic(sraw), wopts), ropts);
    ASSERT_TRUE(slots_dec.has_value()) << slots_dec.error().what();
    EXPECT_EQ(slots_dec->sceneName.value(), "SlotScene");
    ASSERT_TRUE(slots_dec->sceneUuid.has_value());
    EXPECT_EQ(slots_dec->sceneUuid->value(), "slot-uuid");
    EXPECT_EQ(slots_dec->sceneItemId.value(), 9);
    EXPECT_FALSE(slots_dec->delayMs.has_value());
    EXPECT_DOUBLE_EQ(slots_dec->gain.value(), 1.5);
    EXPECT_EQ(slots_dec->diagOnlyStr.value(), "ok");
    EXPECT_EQ(slots_dec->diagOnlyI64.value(), 0);
    EXPECT_EQ(slots_dec->trimmed.value(), "keep");
  }

  // Known-validator exact error wording parity against rfl::json::read
  {
    const auto check_parity = [](const rfl::Generic& g) {
      const auto mp_bytes = mp::write(g);
      const auto json_str = rfl::json::write(g);
      const auto mp_res = mp::read<Pass11ParityDto>(mp_bytes);
      const auto json_res = rfl::json::read<Pass11ParityDto>(json_str);
      ASSERT_FALSE(mp_res.has_value());
      ASSERT_FALSE(json_res.has_value());
      EXPECT_EQ(mp_res.error().what(), json_res.error().what());

      // Also verify DOM Reader path (InputVarType) matches verbatim.
      mp::internal::MsgPackDoc doc;
      ASSERT_FALSE(mp::internal::parse_doc(mp_bytes, {}, doc, true).has_value());
      const mp::Reader reader{};
      const auto dom_res =
          rfl::parsing::Parser<mp::Reader, mp::Writer, Pass11ParityDto,
                               rfl::Processors<>>::
              read(reader, mp::Reader::InputVarType{&doc, doc.root});
      ASSERT_FALSE(dom_res.has_value());
      EXPECT_EQ(dom_res.error().what(), json_res.error().what());
    };

    auto make_valid = []() {
      rfl::Generic::Object o;
      o["baseWidth"] = std::int64_t{1920};
      o["imageWidth"] = std::int64_t{640};
      o["sceneItemId"] = std::int64_t{3};
      o["fps"] = 60.0;
      rfl::Generic::Object tr;
      tr["alignment"] = std::int64_t{5};
      tr["width"] = std::int64_t{100};
      o["transform"] = tr;
      o["sceneName"] = std::string("Scene");
      o["nonNeg"] = std::int64_t{0};
      return o;
    };

    // Negative integer widths (-1, -33, -129, -32769, -2147483649) -> uint
    // MUST return "Could not cast to uint." (OBS 401), never "out of range" (402).
    for (const std::int64_t neg :
         {std::int64_t{-1}, std::int64_t{-33}, std::int64_t{-129},
          std::int64_t{-32769}, std::int64_t{-2147483649LL}}) {
      auto o = make_valid();
      o["baseWidth"] = neg;
      check_parity(rfl::Generic(o));
      auto o2 = make_valid();
      o2["imageWidth"] = neg;
      check_parity(rfl::Generic(o2));
    }

    // Positive uint overflow MUST retain "Integer is out of range for the target type."
    {
      auto o = make_valid();
      o["baseWidth"] = std::int64_t{4294967296LL};
      const auto res = mp::read<Pass11ParityDto>(mp::write(rfl::Generic(o)));
      ASSERT_FALSE(res.has_value());
      EXPECT_NE(res.error().what().find(
                    "Integer is out of range for the target type."),
                std::string::npos)
          << res.error().what();
      check_parity(rfl::Generic(o));

      auto o2 = make_valid();
      o2["imageWidth"] = std::int64_t{65536};
      check_parity(rfl::Generic(o2));
    }

    // Fractional float -> uint and -> int MUST match "Could not cast to uint./int."
    {
      auto o = make_valid();
      o["baseWidth"] = 0.5;
      check_parity(rfl::Generic(o));

      auto o2 = make_valid();
      o2["sceneItemId"] = 0.5;
      check_parity(rfl::Generic(o2));
    }

    // Non-numeric -> int, uint, double, object!
    {
      auto o1 = make_valid();
      o1["sceneItemId"] = std::string("bad");
      check_parity(rfl::Generic(o1));

      auto o2 = make_valid();
      o2["baseWidth"] = std::string("bad");
      check_parity(rfl::Generic(o2));

      auto o3 = make_valid();
      o3["fps"] = std::string("bad");
      check_parity(rfl::Generic(o3));

      auto o4 = make_valid();
      o4["transform"] = std::string("not-an-object");
      check_parity(rfl::Generic(o4));

      auto o5 = make_valid();
      o5["transform"] = rfl::Generic::Array{};
      check_parity(rfl::Generic(o5));

      auto o6 = make_valid();
      o6["baseWidth"] = std::nullopt;
      check_parity(rfl::Generic(o6));

      auto o7 = make_valid();
      o7["sceneItemId"] = true;
      check_parity(rfl::Generic(o7));

      auto o8 = make_valid();
      o8["fps"] = true;
      check_parity(rfl::Generic(o8));
    }

    // Signed overflow/underflow -> out of range
    {
      auto o = make_valid();
      o["sceneItemId"] = std::int64_t{-2147483649LL};
      check_parity(rfl::Generic(o));
    }

    // Known validator errors (empty string, -1, INT64_MIN, wrong type)
    {
      auto o1 = make_valid();
      o1["sceneName"] = std::string("");
      check_parity(rfl::Generic(o1));

      auto o2 = make_valid();
      o2["nonNeg"] = std::int64_t{-1};
      check_parity(rfl::Generic(o2));

      auto o3 = make_valid();
      o3["nonNeg"] = std::numeric_limits<std::int64_t>::min();
      check_parity(rfl::Generic(o3));

      auto o4 = make_valid();
      o4["nonNeg"] = 0.5;
      check_parity(rfl::Generic(o4));

      auto o5 = make_valid();
      o5["sceneName"] = std::nullopt;
      check_parity(rfl::Generic(o5));
    }
  }

  // 3. fresh_empty propagation with non-empty default initializers across
  //    root, nested struct, optional, vector, array, TaggedUnion, Rename,
  //    is_constant_evaluated() runtime defaults, DefaultIfMissing, and node reads.
  {
    const auto empty_map = mp::write(rfl::Generic(rfl::Generic::Object{}));

    // Root & node read: omitted resettable fields MUST reset to std::nullopt!
    const auto c_root = mp::read<Pass11NonEmptyDefaultChild>(empty_map);
    ASSERT_TRUE(c_root.has_value()) << c_root.error().what();
    EXPECT_FALSE(c_root->opt_i.has_value());
    EXPECT_FALSE(c_root->omit_s.has_value());
    EXPECT_FALSE(c_root->opt_nes.has_value());
    EXPECT_FALSE(c_root->opt_nni.has_value());

    mp::internal::MsgPackDoc edoc;
    ASSERT_FALSE(mp::internal::parse_doc(empty_map, {}, edoc, true).has_value());
    const auto c_node = mp::read<Pass11NonEmptyDefaultChild>(
        mp::Reader::InputVarType{&edoc, edoc.root});
    ASSERT_TRUE(c_node.has_value()) << c_node.error().what();
    EXPECT_FALSE(c_node->opt_i.has_value());
    EXPECT_FALSE(c_node->omit_s.has_value());
    EXPECT_FALSE(c_node->opt_nes.has_value());
    EXPECT_FALSE(c_node->opt_nni.has_value());

    // DefaultIfMissing preserves non-empty defaults when omitted!
    const auto c_dim =
        mp::read<Pass11NonEmptyDefaultChild, rfl::DefaultIfMissing>(empty_map);
    ASSERT_TRUE(c_dim.has_value()) << c_dim.error().what();
    EXPECT_EQ(c_dim->opt_i, 42);
    ASSERT_TRUE(c_dim->omit_s.has_value());
    EXPECT_EQ(*c_dim->omit_s, "preset");
    ASSERT_TRUE(c_dim->opt_nes.has_value());
    EXPECT_EQ(c_dim->opt_nes->value(), "init");
    ASSERT_TRUE(c_dim->opt_nni.has_value());
    EXPECT_EQ(c_dim->opt_nni->value(), 7);

    // Nested struct, optional<Child>, vector<Child>, array<Child,2>, Rename
    rfl::Generic::Object parent_g;
    parent_g["child"] = rfl::Generic::Object{};
    parent_g["opt_child"] = rfl::Generic::Object{};
    parent_g["vec_child"] = rfl::Generic::Array{rfl::Generic::Object{}};
    parent_g["arr_child"] =
        rfl::Generic::Array{rfl::Generic::Object{}, rfl::Generic::Object{}};
    const auto p_dec =
        mp::read<Pass11NonEmptyDefaultParent>(mp::write(rfl::Generic(parent_g)));
    ASSERT_TRUE(p_dec.has_value()) << p_dec.error().what();
    EXPECT_FALSE(p_dec->child.opt_i.has_value());
    EXPECT_FALSE(p_dec->child.omit_s.has_value());
    EXPECT_FALSE(p_dec->child.opt_nes.has_value());
    EXPECT_FALSE(p_dec->child.opt_nni.has_value());
    ASSERT_TRUE(p_dec->opt_child.has_value());
    EXPECT_FALSE(p_dec->opt_child->opt_i.has_value());
    ASSERT_EQ(p_dec->vec_child.size(), 1U);
    EXPECT_FALSE(p_dec->vec_child[0].opt_i.has_value());
    EXPECT_FALSE(p_dec->arr_child[0].opt_i.has_value());
    EXPECT_FALSE(p_dec->arr_child[1].opt_i.has_value());
    EXPECT_FALSE(p_dec->renamed_opt.value().has_value());

    // Runtime std::is_constant_evaluated() default initializer
    rfl::Generic::Object rt_g;
    rt_g["req"] = std::int64_t{1};
    const auto rt_dec =
        mp::read<Pass11RuntimeDefaultDto>(mp::write(rfl::Generic(rt_g)));
    ASSERT_TRUE(rt_dec.has_value()) << rt_dec.error().what();
    EXPECT_FALSE(rt_dec->maybe.has_value());
    EXPECT_EQ(rt_dec->req, 1);

    // TaggedUnion with non-empty default child
    using TuDefault = rfl::TaggedUnion<"type", Pass11NonEmptyDefaultChild>;
    rfl::Generic::Object tu_g;
    tu_g["type"] = std::string("Pass11NonEmptyDefaultChild");
    const auto tu_dec = mp::read<TuDefault>(mp::write(rfl::Generic(tu_g)));
    ASSERT_TRUE(tu_dec.has_value()) << tu_dec.error().what();
    const auto* alt =
        rfl::get_if<Pass11NonEmptyDefaultChild>(&tu_dec->variant());
    ASSERT_NE(alt, nullptr);
    EXPECT_FALSE(alt->opt_i.has_value());
    EXPECT_FALSE(alt->opt_nes.has_value());

    // TaggedUnion ignored_key MUST NOT leak into nested structs under NoExtraFields
    using TuScoped = rfl::TaggedUnion<"type", Pass11TuOuter>;
    rfl::Generic::Object tu_inner_bad;
    tu_inner_bad["val"] = std::int64_t{7};
    tu_inner_bad["type"] = std::string("sneaky_extra");
    rfl::Generic::Object tu_outer_bad;
    tu_outer_bad["type"] = std::string("Pass11TuOuter");
    tu_outer_bad["inner"] = tu_inner_bad;
    const auto tu_scoped_res = mp::read<TuScoped, rfl::NoExtraFields>(
        mp::write(rfl::Generic(tu_outer_bad)));
    EXPECT_FALSE(tu_scoped_res.has_value());
  }
}

struct Pass12WireEnv {
  std::uint8_t op = 0;
  rfl::msgpack::Raw d;
};

struct Pass12Selector {
  std::optional<Pass11NonEmptyStr> canvasUuid;
  std::optional<Pass11NonEmptyStr> sceneName;
  Pass11NonNegI64 sceneItemId;
};

struct Pass12BuiltinSlotsDto {
  std::optional<Pass11NonEmptyStr> optStr;
  Pass11NonEmptyStr reqStr;
  Pass11NonNegI64 reqId;
  std::optional<Pass11NonNegI64> optId;
  rfl::Omittable<std::string> omitStr;
  std::optional<rfl::msgpack::Raw> optRaw;
  std::vector<std::string> tags;
  std::vector<double> vals;
  std::vector<std::vector<double>> levels;
};

struct Pass12FlattenedBuiltinSlotsDto {
  rfl::Flatten<Pass12Selector> sel;
  bool enabled = false;
  rfl::Present<std::optional<std::string>> note;
};

struct Pass12DecoupledInPlaceDto {
  rfl::Bytestring bin;
  rfl::Generic any;
  std::optional<rfl::Generic> optAny;
  std::vector<bool> vb;
  std::vector<std::int32_t> vi32;
  std::vector<std::int64_t> vi64;
  std::vector<std::uint32_t> vu32;
  std::vector<std::uint64_t> vu64;
  std::vector<float> vf32;
};

struct Pass12DecoupledSlotsDto {
  Pass11NonEmptyStr label;
  rfl::Bytestring bin;
  rfl::Generic any;
  std::optional<rfl::Generic> optAny;
  std::vector<bool> vb;
  std::vector<std::int32_t> vi32;
  std::vector<std::int64_t> vi64;
  std::vector<std::uint32_t> vu32;
  std::vector<std::uint64_t> vu64;
  std::vector<float> vf32;
};

TEST(MsgPackDirectTableTest, Pass12BuiltinSlotsRawInPlaceAndDecoupledKinds) {
  namespace mp = rfl::msgpack::native;
  using mp::internal::DirectMsgPackRead;

  // 1. Raw-bearing structs now qualify for zero-copy in-place mode; pure-builtin
  //    slots DTOs (flat & rfl::Flatten) qualify for mp_read_struct_slots_builtin.
  static_assert(DirectMsgPackRead<rfl::Processors<>>::
                    template kUseInPlaceStruct<Pass12WireEnv>);
  static_assert(!DirectMsgPackRead<rfl::Processors<>>::
                    template kUseInPlaceStruct<Pass12BuiltinSlotsDto>);
  static_assert(
      mp::internal::mp_can_use_builtin_raw_slots<Pass12BuiltinSlotsDto>());
  static_assert(mp::internal::mp_can_use_builtin_raw_slots<
                Pass12FlattenedBuiltinSlotsDto>());

  // 2. WireEnvelope in-place round-trip (maps & msgpackr records)
  for (const bool rec : {false, true}) {
    const mp::WriteOptions wopts{.msgpackr_records = rec};
    const mp::ReadOptions ropts{.allow_msgpackr_records = true};

    auto payload_raw = rfl::msgpack::Raw::from_trusted_bytes(
        mp::write(rfl::Generic::Object{}), false);
    Pass12WireEnv env{1, payload_raw};
    const auto wire = mp::write(env, wopts);
    const auto dec = mp::read<Pass12WireEnv>(wire, ropts);
    ASSERT_TRUE(dec.has_value()) << dec.error().what();
    EXPECT_EQ(dec->op, 1U);
    EXPECT_FALSE(dec->d.bytes().empty());

    // Builtin slots DTO: full population + record fallback retry
    Pass12BuiltinSlotsDto bdto{
        .optStr = Pass11NonEmptyStr::from_value("opt-non-empty").value(),
        .reqStr = Pass11NonEmptyStr::from_value("req-non-empty").value(),
        .reqId = Pass11NonNegI64::from_value(42).value(),
        .optId = Pass11NonNegI64::from_value(7).value(),
        .omitStr = std::string("present-omit"),
        .optRaw = payload_raw,
        .tags = {"alpha", "beta-long-heap-string-exceeding-sso-threshold"},
        .vals = {1.5, -2.25},
        .levels = {{0.125, 0.25}, {0.5}},
    };
    const auto bwire = mp::write(bdto, wopts);
    const auto bdec = mp::read<Pass12BuiltinSlotsDto>(bwire, ropts);
    ASSERT_TRUE(bdec.has_value()) << bdec.error().what();
    ASSERT_TRUE(bdec->optStr.has_value());
    EXPECT_EQ(bdec->optStr->value(), "opt-non-empty");
    EXPECT_EQ(bdec->reqStr.value(), "req-non-empty");
    EXPECT_EQ(bdec->reqId.value(), 42);
    ASSERT_TRUE(bdec->optId.has_value());
    EXPECT_EQ(bdec->optId->value(), 7);
    ASSERT_TRUE(bdec->omitStr.has_value());
    EXPECT_EQ(*bdec->omitStr, "present-omit");
    ASSERT_TRUE(bdec->optRaw.has_value());
    EXPECT_EQ(bdec->tags.size(), 2U);
    EXPECT_EQ(bdec->tags[1], "beta-long-heap-string-exceeding-sso-threshold");
    EXPECT_EQ(bdec->vals.size(), 2U);
    EXPECT_EQ(bdec->levels.size(), 2U);

    // Mid-parse failure cleanup on builtin slots (partially populated heap
    // strings/vectors/raw must be destroyed cleanly with zero leaks under ASan)
    rfl::Generic::Object bad_slots;
    bad_slots["optStr"] =
        std::string("heap-allocated-string-exceeding-sso-buffer-12345");
    bad_slots["reqStr"] =
        std::string("another-heap-allocated-string-exceeding-sso-12345");
    bad_slots["omitStr"] =
        std::string("third-heap-allocated-string-exceeding-sso-12345");
    bad_slots["tags"] = rfl::Generic::Array{
        std::string("tag-heap-allocated-string-exceeding-sso-12345")};
    bad_slots["reqId"] = std::int64_t{-5};  // fails Minimum<0> after heap allocs!
    const auto bad_dec = mp::read<Pass12BuiltinSlotsDto>(
        mp::write(rfl::Generic(bad_slots), wopts), ropts);
    EXPECT_FALSE(bad_dec.has_value());

    // rfl::Flatten builtin slots DTO (omitted & explicit-nil optionals)
    rfl::Generic::Object flat_g;
    flat_g["sceneName"] = std::string("Main Scene");
    flat_g["canvasUuid"] = std::nullopt;
    flat_g["sceneItemId"] = std::int64_t{19};
    flat_g["enabled"] = true;
    flat_g["note"] = std::nullopt;
    const auto fdec = mp::read<Pass12FlattenedBuiltinSlotsDto>(
        mp::write(rfl::Generic(flat_g), wopts), ropts);
    ASSERT_TRUE(fdec.has_value()) << fdec.error().what();
    EXPECT_FALSE(fdec->sel.value_.canvasUuid.has_value());
    ASSERT_TRUE(fdec->sel.value_.sceneName.has_value());
    EXPECT_EQ(fdec->sel.value_.sceneName->value(), "Main Scene");
    EXPECT_EQ(fdec->sel.value_.sceneItemId.value(), 19);
    EXPECT_TRUE(fdec->enabled);
    EXPECT_FALSE(fdec->note.value_.has_value());

    // Unwrapped NamedTuple slots with optional + omittable + NoOptionals
    using NtSlots = rfl::NamedTuple<
        rfl::Field<"req", Pass11NonEmptyStr>,
        rfl::Field<"opt", std::optional<std::string>>,
        rfl::Field<"omit", rfl::Omittable<int>>>;
    rfl::Generic::Object nt_g;
    nt_g["req"] = std::string("ok");
    nt_g["opt"] = std::nullopt;
    const auto nt_dec =
        mp::read<NtSlots>(mp::write(rfl::Generic(nt_g), wopts), ropts);
    ASSERT_TRUE(nt_dec.has_value()) << nt_dec.error().what();
    EXPECT_EQ(rfl::get<"req">(*nt_dec).value(), "ok");
    EXPECT_FALSE(rfl::get<"opt">(*nt_dec).has_value());
    EXPECT_FALSE(rfl::get<"omit">(*nt_dec).has_value());

    // 3. All 9 decoupled MpFieldKind types round-trip (in-place AND slots mode)
    Pass12DecoupledInPlaceDto dip{
        .bin = rfl::Bytestring{std::byte{0xde}, std::byte{0xad}, std::byte{0xbe},
                               std::byte{0xef}},
        .any = rfl::Generic(std::int64_t{-42}),
        .optAny = rfl::Generic(std::string("generic-str")),
        .vb = {true, false, true, true},
        .vi32 = {-100, 0, 100000},
        .vi64 = {std::numeric_limits<std::int64_t>::min(), 0,
                 std::numeric_limits<std::int64_t>::max()},
        .vu32 = {0U, 127U, 0xffffffffU},
        .vu64 = {0ULL, std::numeric_limits<std::uint64_t>::max()},
        .vf32 = {-1.5f, 0.0f, 3.25f},
    };
    const auto dip_dec =
        mp::read<Pass12DecoupledInPlaceDto>(mp::write(dip, wopts), ropts);
    ASSERT_TRUE(dip_dec.has_value()) << dip_dec.error().what();
    EXPECT_EQ(dip_dec->bin, dip.bin);
    EXPECT_EQ(dip_dec->any.to_int().value(), -42);
    ASSERT_TRUE(dip_dec->optAny.has_value());
    EXPECT_EQ(dip_dec->optAny->to_string().value(), "generic-str");
    EXPECT_EQ(dip_dec->vb, dip.vb);
    EXPECT_EQ(dip_dec->vi32, dip.vi32);
    EXPECT_EQ(dip_dec->vi64, dip.vi64);
    EXPECT_EQ(dip_dec->vu32, dip.vu32);
    EXPECT_EQ(dip_dec->vu64, dip.vu64);
    EXPECT_EQ(dip_dec->vf32, dip.vf32);

    Pass12DecoupledSlotsDto dsl{
        .label = Pass11NonEmptyStr::from_value("slots-decoupled").value(),
        .bin = dip.bin,
        .any = rfl::Generic(true),
        .optAny = std::nullopt,
        .vb = dip.vb,
        .vi32 = dip.vi32,
        .vi64 = dip.vi64,
        .vu32 = dip.vu32,
        .vu64 = dip.vu64,
        .vf32 = dip.vf32,
    };
    const auto dsl_dec =
        mp::read<Pass12DecoupledSlotsDto>(mp::write(dsl, wopts), ropts);
    ASSERT_TRUE(dsl_dec.has_value()) << dsl_dec.error().what();
    EXPECT_EQ(dsl_dec->label.value(), "slots-decoupled");
    EXPECT_EQ(dsl_dec->bin, dsl.bin);
    EXPECT_TRUE(dsl_dec->any.to_bool().value());
    EXPECT_FALSE(dsl_dec->optAny.has_value());
    EXPECT_EQ(dsl_dec->vb, dsl.vb);
    EXPECT_EQ(dsl_dec->vi32, dsl.vi32);
    EXPECT_EQ(dsl_dec->vi64, dsl.vi64);
    EXPECT_EQ(dsl_dec->vu32, dsl.vu32);
    EXPECT_EQ(dsl_dec->vu64, dsl.vu64);
    EXPECT_EQ(dsl_dec->vf32, dsl.vf32);
  }
}

TEST(MsgPackDirectTableTest, Pass12StreamingTranscodeBridgeParity) {
  namespace mp = rfl::msgpack::native;

  // 1. Lossless 64-bit integer, float .0 distinction, escapes, and UTF-8 parity
  const std::string edge_json =
      R"({"u64":18446744073709551615,"i64":-9223372036854775808,)"
      R"("i32min":-2147483648,"i16min":-32768,"i8min":-128,"n32":-32,"n1":-1,)"
      R"("z":0,"p127":127,"u8":255,"u16":65535,"u32":4294967295,)"
      R"("f0":0.0,"fn0":-0.0,"f1":1.0,"f1920":1920.0,"ffrac":12.25,)"
      R"("t":true,"f":false,"n":null,"empty_s":"","empty_a":[],"empty_o":{},)"
      R"("esc":"a\"b\\c\bd\fe\nf\rg\th","utf8":"héllo🚀","k\"\\n":"v"})";
  const auto enc_str = mp::from_json_to_string(edge_json);
  ASSERT_TRUE(enc_str.has_value()) << enc_str.error().what();
  const auto dec_str = mp::to_json_string(*enc_str);
  ASSERT_TRUE(dec_str.has_value()) << dec_str.error().what();
  EXPECT_EQ(*dec_str, edge_json);

  // from_json_to_bytes + span overload match string overload byte-for-byte
  const auto enc_bytes = mp::from_json_to_bytes(edge_json);
  ASSERT_TRUE(enc_bytes.has_value()) << enc_bytes.error().what();
  ASSERT_EQ(enc_bytes->size(), enc_str->size());
  EXPECT_EQ(std::memcmp(enc_bytes->data(), enc_str->data(), enc_str->size()), 0);
  const auto dec_span = mp::to_json_string(std::span<const std::byte>(*enc_bytes));
  ASSERT_TRUE(dec_span.has_value()) << dec_span.error().what();
  EXPECT_EQ(*dec_span, edge_json);

  // 2. Special numeric rules: -0 -> fixint 0; float32 preserves .0; >UINT64_MAX -> double
  const auto neg_zero = mp::from_json_to_bytes("-0");
  ASSERT_TRUE(neg_zero.has_value());
  ASSERT_EQ(neg_zero->size(), 1U);
  EXPECT_EQ((*neg_zero)[0], std::byte{0x00});

  const std::vector<std::byte> f32_one = {std::byte{0xca}, std::byte{0x3f},
                                          std::byte{0x80}, std::byte{0x00},
                                          std::byte{0x00}};
  const auto f32_json = mp::to_json_string(f32_one);
  ASSERT_TRUE(f32_json.has_value()) << f32_json.error().what();
  EXPECT_EQ(*f32_json, "1.0");

  const auto big_int = mp::from_json_to_bytes("18446744073709551616");
  ASSERT_TRUE(big_int.has_value());
  ASSERT_EQ(big_int->size(), 9U);
  EXPECT_EQ((*big_int)[0], std::byte{0xcb});

  // 3. Large containers (>15 items, >255 B strings, >4 KiB total exercising
  //    DirectJsonBuf TLS/heap spill)
  std::string big_json = "{\"items\":[";
  for (int i = 0; i < 64; ++i) {
    if (i > 0) big_json += ",";
    big_json += "{\"idx\":" + std::to_string(i) + ",\"blob\":\"" +
                std::string(300, static_cast<char>('a' + (i % 26))) + "\"}";
  }
  big_json += "]}";
  const auto big_mp = mp::from_json_to_string(big_json);
  ASSERT_TRUE(big_mp.has_value()) << big_mp.error().what();
  const auto big_rt = mp::to_json_string(*big_mp);
  ASSERT_TRUE(big_rt.has_value()) << big_rt.error().what();
  EXPECT_EQ(*big_rt, big_json);

  // 4. msgpackr records & ReadOptions overload (including 0x40..0x7f fixint check)
  const std::string rec_json = R"({"a":64,"b":127,"c":"ok"})";
  const auto rec_mp = mp::from_json_to_string(
      rec_json, mp::WriteOptions{.msgpackr_records = true});
  ASSERT_TRUE(rec_mp.has_value()) << rec_mp.error().what();
  // Default streaming overload rejects msgpackr record extension
  EXPECT_FALSE(mp::to_json_string(*rec_mp).has_value());
  // ReadOptions overload with allow_msgpackr_records decodes it losslessly
  const auto rec_rt = mp::to_json_string(
      *rec_mp, mp::ReadOptions{.allow_msgpackr_records = true});
  ASSERT_TRUE(rec_rt.has_value()) << rec_rt.error().what();
  EXPECT_EQ(*rec_rt, rec_json);

  // 5. Strict rejection parity (empty, trailing, 0xc1, bin, ext, non-str key,
  //    bad UTF-8, NaN/Inf, OOM counts, exact depth boundary 128 vs 129)
  EXPECT_FALSE(mp::to_json_string(std::string_view("")).has_value());
  EXPECT_FALSE(mp::to_json_string(std::string_view("\x01\x02", 2)).has_value());
  EXPECT_FALSE(mp::to_json_string(std::string_view("\xc1", 1)).has_value());
  EXPECT_FALSE(mp::to_json_string(std::string_view("\xc4\x01\x00", 3)).has_value());
  EXPECT_FALSE(mp::to_json_string(std::string_view("\xd4\x01\x00", 3)).has_value());
  EXPECT_FALSE(mp::to_json_string(std::string_view("\x81\x01\x02", 3)).has_value());
  EXPECT_FALSE(mp::to_json_string(std::string_view("\xa2\xff\xfe", 3)).has_value());
  EXPECT_FALSE(
      mp::to_json_string(std::string_view("\xa3\xed\xa0\x80", 4)).has_value());
  EXPECT_FALSE(
      mp::to_json_string(
          std::string_view("\xcb\x7f\xf8\x00\x00\x00\x00\x00\x00", 9))
          .has_value());
  EXPECT_FALSE(
      mp::to_json_string(std::string_view("\xca\x7f\x80\x00\x00", 5)).has_value());
  EXPECT_FALSE(
      mp::to_json_string(std::string_view("\xdd\xff\xff\xff\xff", 5)).has_value());
  EXPECT_FALSE(
      mp::to_json_string(std::string_view("\xdf\xff\xff\xff\xff", 5)).has_value());
  EXPECT_FALSE(mp::from_json_to_string("").has_value());
  EXPECT_FALSE(mp::from_json_to_string("1 2").has_value());
  EXPECT_FALSE(mp::from_json_to_string("1e400").has_value());

  // Exact depth boundary: 128 nested arrays succeed, 129 fail in BOTH directions
  std::string d128_mp(128, '\x91');
  d128_mp.push_back('\x01');
  EXPECT_TRUE(mp::to_json_string(d128_mp, 128).has_value());
  std::string d129_mp(129, '\x91');
  d129_mp.push_back('\x01');
  EXPECT_FALSE(mp::to_json_string(d129_mp, 128).has_value());

  const std::string d128_j = std::string(128, '[') + "1" + std::string(128, ']');
  const std::string d129_j = std::string(129, '[') + "1" + std::string(129, ']');
  EXPECT_TRUE(mp::from_json_to_string(d128_j, 128).has_value());
  EXPECT_FALSE(mp::from_json_to_string(d129_j, 128).has_value());
}

}  // namespace test_rpc_msgpack
