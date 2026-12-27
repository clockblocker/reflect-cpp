#ifndef RFL_MSGPACK_TRANSCODE_HPP_
#define RFL_MSGPACK_TRANSCODE_HPP_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../internal/exceptions.hpp"
#include "../json/Flags.hpp"
#include "../json/Reader.hpp"
#include "../json/Writer.hpp"
#include "../json/internal/DirectJsonUtf8.hpp"

namespace rfl::msgpack::native {

/// Options controlling JSON -> MessagePack transcoding.
struct TranscodeWriteOptions {
  /// When true, encodes JSON objects as `msgpackr` record extensions
  /// (`0xd4 0x72 0x40`) and encodes positive integers in `[0x40, 0x7f]` as
  /// `uint8` (`0xcc`) so they cannot collide with `msgpackr` record
  /// references.
  bool msgpackr_records = false;
};

/// Options controlling MessagePack -> JSON transcoding.
struct TranscodeReadOptions {
  /// Maximum container nesting depth (clamped to `[1, 1024]`).
  int max_depth = 128;

  /// When true, accepts `msgpackr` structured record definitions
  /// (`0xd4 0x72 <id>`, `0xd5 0x72 <id> <hi>`) and references (`0x40..0x7f`).
  bool allow_msgpackr_records = false;

  /// When true, accepts `msgpackr` `undefined` (`0xd4 0x00 0x00`) with
  /// `JSON.stringify` semantics: map/record entries whose value is `undefined`
  /// are omitted, while root and array `undefined` values become JSON `null`.
  bool allow_msgpackr_undefined = false;
};

namespace internal {

/// Zero-DOM JSON -> MessagePack streaming encoder driven directly by native
/// `rfl::json::detail::scan_with_depth` + `Token` / `ArrayCursor` /
/// `ObjectCursor` (ZERO `JsonDom`, ZERO `DirectJson*`, ZERO `msgpack-c`).
struct JsonTokenToMsgPack {
  std::string out;
  int max_depth = 128;
  bool msgpackr_records = false;

  void put_u8(const std::uint8_t _v) { out.push_back(static_cast<char>(_v)); }

  void put_be16(const std::uint16_t _v) {
    const char bytes[2] = {
        static_cast<char>((_v >> 8U) & 0xffU),
        static_cast<char>(_v & 0xffU),
    };
    out.append(bytes, 2U);
  }

  void put_be32(const std::uint32_t _v) {
    const char bytes[4] = {
        static_cast<char>((_v >> 24U) & 0xffU),
        static_cast<char>((_v >> 16U) & 0xffU),
        static_cast<char>((_v >> 8U) & 0xffU),
        static_cast<char>(_v & 0xffU),
    };
    out.append(bytes, 4U);
  }

  void put_be64(const std::uint64_t _v) {
    const char bytes[8] = {
        static_cast<char>((_v >> 56U) & 0xffU),
        static_cast<char>((_v >> 48U) & 0xffU),
        static_cast<char>((_v >> 40U) & 0xffU),
        static_cast<char>((_v >> 32U) & 0xffU),
        static_cast<char>((_v >> 24U) & 0xffU),
        static_cast<char>((_v >> 16U) & 0xffU),
        static_cast<char>((_v >> 8U) & 0xffU),
        static_cast<char>(_v & 0xffU),
    };
    out.append(bytes, 8U);
  }

  void write_uint(const std::uint64_t _v) {
    if (_v <= 0x7fULL) {
      if (msgpackr_records && _v >= 0x40ULL) [[unlikely]] {
        const char bytes[2] = {static_cast<char>(0xccU), static_cast<char>(_v)};
        out.append(bytes, 2U);
      } else {
        put_u8(static_cast<std::uint8_t>(_v));
      }
    } else if (_v <= 0xffULL) {
      const char bytes[2] = {static_cast<char>(0xccU), static_cast<char>(_v)};
      out.append(bytes, 2U);
    } else if (_v <= 0xffffULL) {
      put_u8(0xcdU);
      put_be16(static_cast<std::uint16_t>(_v));
    } else if (_v <= 0xffffffffULL) {
      put_u8(0xceU);
      put_be32(static_cast<std::uint32_t>(_v));
    } else {
      put_u8(0xcfU);
      put_be64(_v);
    }
  }

  void write_int(const std::int64_t _v) {
    if (_v >= 0) {
      write_uint(static_cast<std::uint64_t>(_v));
    } else if (_v >= -32) {
      put_u8(static_cast<std::uint8_t>(static_cast<std::int8_t>(_v)));
    } else if (_v >= -128) {
      const char bytes[2] = {
          static_cast<char>(0xd0U),
          static_cast<char>(static_cast<std::int8_t>(_v)),
      };
      out.append(bytes, 2U);
    } else if (_v >= -32768) {
      put_u8(0xd1U);
      put_be16(static_cast<std::uint16_t>(static_cast<std::int16_t>(_v)));
    } else if (_v >= -2147483648LL) {
      put_u8(0xd2U);
      put_be32(static_cast<std::uint32_t>(static_cast<std::int32_t>(_v)));
    } else {
      put_u8(0xd3U);
      put_be64(static_cast<std::uint64_t>(_v));
    }
  }

  void write_float64(const double _d) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &_d, sizeof(bits));
    put_u8(0xcbU);
    put_be64(bits);
  }

  std::optional<Error> write_str(const std::string_view _s) {
    const std::size_t n = _s.size();
    if (n <= 31U) {
      put_u8(static_cast<std::uint8_t>(0xa0U | n));
      out.append(_s.data(), n);
      return std::nullopt;
    }
    if (n <= 0xffU) {
      const char hdr[2] = {static_cast<char>(0xd9U), static_cast<char>(n)};
      out.append(hdr, 2U);
      out.append(_s.data(), n);
      return std::nullopt;
    }
    if (n <= 0xffffU) {
      put_u8(0xdaU);
      put_be16(static_cast<std::uint16_t>(n));
      out.append(_s.data(), n);
      return std::nullopt;
    }
    if (n <= 0xffffffffULL) {
      put_u8(0xdbU);
      put_be32(static_cast<std::uint32_t>(n));
      out.append(_s.data(), n);
      return std::nullopt;
    }
    return Error("JSON string exceeds MessagePack maximum string length");
  }

  std::optional<Error> write_array_header(const std::size_t _n) {
    if (_n <= 15U) {
      put_u8(static_cast<std::uint8_t>(0x90U | _n));
    } else if (_n <= 0xffffU) {
      put_u8(0xdcU);
      put_be16(static_cast<std::uint16_t>(_n));
    } else if (_n <= 0xffffffffULL) {
      put_u8(0xddU);
      put_be32(static_cast<std::uint32_t>(_n));
    } else {
      return Error("JSON array exceeds MessagePack maximum length");
    }
    return std::nullopt;
  }

  std::optional<Error> write_map_header(const std::size_t _n) {
    if (_n <= 15U) {
      put_u8(static_cast<std::uint8_t>(0x80U | _n));
    } else if (_n <= 0xffffU) {
      put_u8(0xdeU);
      put_be16(static_cast<std::uint16_t>(_n));
    } else if (_n <= 0xffffffffULL) {
      put_u8(0xdfU);
      put_be32(static_cast<std::uint32_t>(_n));
    } else {
      return Error("JSON object exceeds MessagePack maximum length");
    }
    return std::nullopt;
  }

  std::optional<Error> encode_token(const rfl::json::detail::Token& _tok,
                                    const int _depth = 0) {
    if (_tok.is_null()) {
      put_u8(0xc0U);
      return std::nullopt;
    }
    if (_tok.bytes == "true") {
      put_u8(0xc3U);
      return std::nullopt;
    }
    if (_tok.bytes == "false") {
      put_u8(0xc2U);
      return std::nullopt;
    }
    if (_tok.bytes.starts_with('"')) {
      std::string_view sv;
      if (_tok.try_clean_string_view(sv)) [[likely]] {
        return write_str(sv);
      }
      auto s = _tok.string();
      if (!s) return s.error();
      return write_str(*s);
    }
    if (_tok.is_array()) {
      if (_depth >= max_depth) {
        return Error("Maximum JSON nesting depth exceeded");
      }
      if (auto err = write_array_header(_tok.count)) return err;
      rfl::json::detail::ArrayCursor cur(_tok);
      rfl::json::detail::Token item;
      while (cur.next(item)) {
        if (auto err = encode_token(item, _depth + 1)) return err;
      }
      return std::nullopt;
    }
    if (_tok.is_object()) {
      if (_depth >= max_depth) {
        return Error("Maximum JSON nesting depth exceeded");
      }
      if (msgpackr_records) [[unlikely]] {
        const char rec_hdr[3] = {
            static_cast<char>(0xd4U),
            static_cast<char>(0x72U),
            static_cast<char>(0x40U),
        };
        out.append(rec_hdr, 3U);
        if (auto err = write_array_header(_tok.count)) return err;
        // Two zero-allocation cursor passes over the same validated slice:
        // pass 1 emits keys, pass 2 emits values.
        {
          rfl::json::detail::ObjectCursor cur(_tok);
          std::string_view key;
          rfl::json::detail::Token val;
          while (cur.next(key, val)) {
            if (auto err = write_str(key)) return err;
          }
        }
        {
          rfl::json::detail::ObjectCursor cur(_tok);
          std::string_view key;
          rfl::json::detail::Token val;
          while (cur.next(key, val)) {
            if (auto err = encode_token(val, _depth + 1)) return err;
          }
        }
      } else {
        if (auto err = write_map_header(_tok.count)) return err;
        rfl::json::detail::ObjectCursor cur(_tok);
        std::string_view key;
        rfl::json::detail::Token val;
        while (cur.next(key, val)) {
          if (auto err = write_str(key)) return err;
          if (auto err = encode_token(val, _depth + 1)) return err;
        }
      }
      return std::nullopt;
    }

    // Numeric token: preserve exact signed/unsigned 64-bit integers and
    // widen out-of-range integers / fractional literals to IEEE-754 float64.
    if (_tok.is_integer()) {
      auto iv = _tok.integer();
      if (iv) {
        constexpr auto kMaxI64 = static_cast<std::uint64_t>(
            (std::numeric_limits<std::int64_t>::max)());
        if (!iv->negative) {
          write_uint(iv->magnitude);
          return std::nullopt;
        }
        if (iv->magnitude <= kMaxI64) {
          write_int(-static_cast<std::int64_t>(iv->magnitude));
          return std::nullopt;
        }
        if (iv->magnitude == kMaxI64 + 1ULL) {
          write_int((std::numeric_limits<std::int64_t>::min)());
          return std::nullopt;
        }
      }
    }
    auto dv = _tok.real();
    if (!dv) {
      return dv.error();
    }
    if (!std::isfinite(*dv)) {
      return Error(
          "Non-finite floating-point value cannot be transcoded to "
          "MessagePack");
    }
    write_float64(*dv);
    return std::nullopt;
  }
};

struct TranscodeRecordDef {
  std::size_t key_offset = 0;
  std::size_t key_count = 0;
  bool valid = false;
  bool extended = false;
};

struct TranscodeRecordState {
  std::array<TranscodeRecordDef, 64> base_defs{};
  std::array<std::vector<TranscodeRecordDef>, 64> ext_defs{};
  std::vector<std::string_view> key_pool;
};

/// Target slot for streaming directly into native `rfl::json::Writer`.
struct JsonEmitTarget {
  enum class Kind : std::uint8_t { Root, Array, Object };
  Kind kind = Kind::Root;
  rfl::json::Writer::OutputArrayType* arr = nullptr;
  rfl::json::Writer::OutputObjectType* obj = nullptr;
  std::string_view key{};
};

/// Zero-DOM streaming MessagePack -> JSON decoder emitting directly into
/// native `rfl::json::Writer` + SIMD `utf8_simd::validate_utf8`.
struct StreamingMsgPackToJson {
  const std::byte* cur;
  const std::byte* end;
  int max_depth;
  rfl::json::Writer& writer;
  TranscodeRecordState* records = nullptr;
  bool allow_msgpackr_undefined = false;

  std::size_t rem() const noexcept {
    return static_cast<std::size_t>(end - cur);
  }

  bool read_u8(std::uint8_t& _v) noexcept {
    if (cur >= end) return false;
    _v = static_cast<std::uint8_t>(*cur++);
    return true;
  }

  bool read_be16(std::uint16_t& _v) noexcept {
    if (rem() < 2U) return false;
    _v = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(static_cast<std::uint8_t>(cur[0])) << 8U) |
        static_cast<std::uint16_t>(static_cast<std::uint8_t>(cur[1])));
    cur += 2;
    return true;
  }

  bool read_be32(std::uint32_t& _v) noexcept {
    if (rem() < 4U) return false;
    _v = (static_cast<std::uint32_t>(static_cast<std::uint8_t>(cur[0]))
          << 24U) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(cur[1]))
          << 16U) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(cur[2])) << 8U) |
         static_cast<std::uint32_t>(static_cast<std::uint8_t>(cur[3]));
    cur += 4;
    return true;
  }

  bool read_be64(std::uint64_t& _v) noexcept {
    if (rem() < 8U) return false;
    _v = (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[0]))
          << 56U) |
         (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[1]))
          << 48U) |
         (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[2]))
          << 40U) |
         (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[3]))
          << 32U) |
         (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[4]))
          << 24U) |
         (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[5]))
          << 16U) |
         (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[6])) << 8U) |
         static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[7]));
    cur += 8;
    return true;
  }

  bool is_msgpackr_undefined_next() const noexcept {
    return rem() >= 3U && static_cast<std::uint8_t>(cur[0]) == 0xd4U &&
           static_cast<std::uint8_t>(cur[1]) == 0x00U &&
           static_cast<std::uint8_t>(cur[2]) == 0x00U;
  }

  void emit_null(const JsonEmitTarget& _target) const {
    if (_target.kind == JsonEmitTarget::Kind::Array) {
      writer.add_null_to_array(_target.arr);
    } else if (_target.kind == JsonEmitTarget::Kind::Object) {
      writer.add_null_to_object(_target.key, _target.obj);
    } else {
      writer.null_as_root();
    }
  }

  template <class T>
  void emit_value(const JsonEmitTarget& _target, const T& _v) const {
    if (_target.kind == JsonEmitTarget::Kind::Array) {
      writer.add_value_to_array(_v, _target.arr);
    } else if (_target.kind == JsonEmitTarget::Kind::Object) {
      writer.add_value_to_object(_target.key, _v, _target.obj);
    } else {
      writer.value_as_root(_v);
    }
  }

  rfl::json::Writer::OutputArrayType open_array(const JsonEmitTarget& _target,
                                                const std::size_t _n) const {
    if (_target.kind == JsonEmitTarget::Kind::Array) {
      return writer.add_array_to_array(_n, _target.arr);
    }
    if (_target.kind == JsonEmitTarget::Kind::Object) {
      return writer.add_array_to_object(_target.key, _n, _target.obj);
    }
    return writer.array_as_root(_n);
  }

  rfl::json::Writer::OutputObjectType open_object(const JsonEmitTarget& _target,
                                                  const std::size_t _n) const {
    if (_target.kind == JsonEmitTarget::Kind::Array) {
      return writer.add_object_to_array(_n, _target.arr);
    }
    if (_target.kind == JsonEmitTarget::Kind::Object) {
      return writer.add_object_to_object(_target.key, _n, _target.obj);
    }
    return writer.object_as_root(_n);
  }

  std::optional<Error> read_str_payload_view(const std::size_t _len,
                                             std::string_view& _out) {
    if (rem() < _len) {
      return Error("Truncated MessagePack string payload");
    }
    const char* const cs = reinterpret_cast<const char*>(cur);
    cur += _len;
#if !RFL_HAS_EXCEPTIONS
    if (!rfl::json::internal::utf8_simd::validate_utf8(cs, _len)) {
      return Error("Invalid UTF-8 in MessagePack string");
    }
#endif
    _out = std::string_view(cs, _len);
    return std::nullopt;
  }

  std::optional<Error> decode_str_value(const JsonEmitTarget& _target,
                                        const std::size_t _len) {
    std::string_view sv;
    if (auto err = read_str_payload_view(_len, sv)) return err;
    emit_value(_target, sv);
    return std::nullopt;
  }

  std::optional<Error> read_map_key_view(std::string_view& _out) {
    std::uint8_t tag = 0;
    if (!read_u8(tag)) {
      return Error("Unexpected end of MessagePack input");
    }
    if ((tag & 0xe0U) == 0xa0U) {
      return read_str_payload_view(tag & 0x1fU, _out);
    }
    if (tag == 0xd9U) {
      std::uint8_t len = 0;
      if (!read_u8(len)) return Error("Truncated MessagePack str8 length");
      return read_str_payload_view(len, _out);
    }
    if (tag == 0xdaU) {
      std::uint16_t len = 0;
      if (!read_be16(len)) return Error("Truncated MessagePack str16 length");
      return read_str_payload_view(len, _out);
    }
    if (tag == 0xdbU) {
      std::uint32_t len = 0;
      if (!read_be32(len)) return Error("Truncated MessagePack str32 length");
      return read_str_payload_view(len, _out);
    }
    return Error(
        "MessagePack map with non-string key cannot be encoded as RFC 8259 "
        "JSON");
  }

  std::optional<Error> parse_record_keys(std::size_t& _out_off,
                                         std::size_t& _out_count) {
    std::uint8_t tag = 0;
    if (!read_u8(tag)) {
      return Error(
          "Unexpected end of MessagePack input while reading record keys");
    }
    std::size_t count = 0;
    if ((tag & 0xf0U) == 0x90U) {
      count = tag & 0x0fU;
    } else if (tag == 0xdcU) {
      std::uint16_t n16 = 0;
      if (!read_be16(n16)) {
        return Error(
            "Unexpected end of MessagePack input while reading record keys");
      }
      count = n16;
    } else if (tag == 0xddU) {
      std::uint32_t n32 = 0;
      if (!read_be32(n32)) {
        return Error(
            "Unexpected end of MessagePack input while reading record keys");
      }
      count = n32;
    } else {
      return Error("Expected MessagePack array for msgpackr record keys");
    }
    if (count > rem()) {
      return Error(
          "MessagePack record key count exceeds remaining input bytes");
    }
    const std::size_t off = records->key_pool.size();
    records->key_pool.reserve(off + count);
    for (std::size_t i = 0; i < count; ++i) {
      std::string_view key_sv;
      if (auto err = read_map_key_view(key_sv)) return err;
#if RFL_HAS_EXCEPTIONS
      if (!rfl::json::internal::utf8_simd::validate_utf8(key_sv.data(),
                                                         key_sv.size())) {
        return Error("Invalid UTF-8 in MessagePack string");
      }
#endif
      records->key_pool.push_back(key_sv);
    }
    _out_off = off;
    _out_count = count;
    return std::nullopt;
  }

  std::optional<Error> decode_record_values(const JsonEmitTarget& _target,
                                            const std::size_t _key_off,
                                            const std::size_t _key_count,
                                            const int _depth) {
    if (_depth >= max_depth) {
      return Error("Maximum MessagePack nesting depth exceeded");
    }
    if (_key_count > rem()) {
      return Error("Truncated MessagePack record values");
    }
    auto obj = open_object(_target, _key_count);
    for (std::size_t i = 0; i < _key_count; ++i) {
      if (allow_msgpackr_undefined && is_msgpackr_undefined_next())
          [[unlikely]] {
        cur += 3;
        continue;
      }
      // Re-index `records->key_pool` each iteration because nested record
      // definitions may append to `key_pool` and reallocate it.
      const JsonEmitTarget field_target{
          .kind = JsonEmitTarget::Kind::Object,
          .arr = nullptr,
          .obj = &obj,
          .key = records->key_pool[_key_off + i],
      };
      if (auto err = decode_value(field_target, _depth + 1)) return err;
    }
    writer.end_object(&obj);
    return std::nullopt;
  }

  std::optional<Error> decode_array(const JsonEmitTarget& _target,
                                    const std::size_t _count,
                                    const int _depth) {
    if (_depth >= max_depth) {
      return Error("Maximum MessagePack nesting depth exceeded");
    }
    if (_count > rem()) {
      return Error("MessagePack array size exceeds remaining input bytes");
    }
    auto arr = open_array(_target, _count);
    const JsonEmitTarget elem_target{
        .kind = JsonEmitTarget::Kind::Array,
        .arr = &arr,
        .obj = nullptr,
        .key = {},
    };
    for (std::size_t i = 0; i < _count; ++i) {
      if (auto err = decode_value(elem_target, _depth + 1)) return err;
    }
    writer.end_array(&arr);
    return std::nullopt;
  }

  std::optional<Error> decode_map(const JsonEmitTarget& _target,
                                  const std::size_t _count, const int _depth) {
    if (_depth >= max_depth) {
      return Error("Maximum MessagePack nesting depth exceeded");
    }
    if (_count > rem() / 2U) {
      return Error("MessagePack map size exceeds remaining input bytes");
    }
    auto obj = open_object(_target, _count);
    for (std::size_t i = 0; i < _count; ++i) {
      std::string_view key_sv;
      if (auto err = read_map_key_view(key_sv)) return err;
      if (allow_msgpackr_undefined && is_msgpackr_undefined_next())
          [[unlikely]] {
#if RFL_HAS_EXCEPTIONS
        if (!rfl::json::internal::utf8_simd::validate_utf8(key_sv.data(),
                                                           key_sv.size())) {
          return Error("Invalid UTF-8 in MessagePack string");
        }
#endif
        cur += 3;
        continue;
      }
      const JsonEmitTarget field_target{
          .kind = JsonEmitTarget::Kind::Object,
          .arr = nullptr,
          .obj = &obj,
          .key = key_sv,
      };
      if (auto err = decode_value(field_target, _depth + 1)) return err;
    }
    writer.end_object(&obj);
    return std::nullopt;
  }

  std::optional<Error> decode_value(const JsonEmitTarget& _target,
                                    const int _depth) {
    std::uint8_t tag = 0;
    if (!read_u8(tag)) {
      return Error("Unexpected end of MessagePack input");
    }
    if (tag <= 0x7fU) {
      if (records != nullptr && tag >= 0x40U) [[unlikely]] {
        const std::uint8_t id = static_cast<std::uint8_t>(tag & 0x3fU);
        const auto& rec = records->base_defs[id];
        if (rec.extended) {
          std::uint8_t hi = 0;
          if (!read_u8(hi)) {
            return Error("Truncated extended msgpackr record reference");
          }
          const auto& ext_slot = records->ext_defs[id];
          if (!ext_slot.empty() && ext_slot[hi].valid) {
            const auto def = ext_slot[hi];
            return decode_record_values(_target, def.key_offset, def.key_count,
                                        _depth);
          }
          return Error("Unknown extended msgpackr record reference");
        }
        if (rec.valid) {
          return decode_record_values(_target, rec.key_offset, rec.key_count,
                                      _depth);
        }
      }
      emit_value(_target, static_cast<std::uint64_t>(tag));
      return std::nullopt;
    }
    if ((tag & 0xf0U) == 0x80U) {
      return decode_map(_target, tag & 0x0fU, _depth);
    }
    if ((tag & 0xf0U) == 0x90U) {
      return decode_array(_target, tag & 0x0fU, _depth);
    }
    if ((tag & 0xe0U) == 0xa0U) {
      return decode_str_value(_target, tag & 0x1fU);
    }
    if (tag >= 0xe0U) {
      emit_value(_target,
                 static_cast<std::int64_t>(static_cast<std::int8_t>(tag)));
      return std::nullopt;
    }
    switch (tag) {
      case 0xc0U:
        emit_null(_target);
        return std::nullopt;
      case 0xc1U:
        return Error("Invalid reserved MessagePack byte 0xc1");
      case 0xc2U:
        emit_value(_target, false);
        return std::nullopt;
      case 0xc3U:
        emit_value(_target, true);
        return std::nullopt;
      case 0xc4U:
      case 0xc5U:
      case 0xc6U:
        return Error(
            "MessagePack binary payload cannot be encoded as RFC 8259 JSON");
      case 0xc7U:
      case 0xc8U:
      case 0xc9U:
      case 0xd6U:
      case 0xd7U:
      case 0xd8U:
        return Error(
            "MessagePack extension value cannot be encoded as RFC 8259 JSON");
      case 0xd4U: {
        if (records == nullptr && !allow_msgpackr_undefined) {
          return Error(
              "MessagePack extension value cannot be encoded as RFC 8259 JSON");
        }
        std::uint8_t ext_type = 0;
        std::uint8_t data0 = 0;
        if (!read_u8(ext_type) || !read_u8(data0)) {
          return Error("Truncated MessagePack fixext1");
        }
        if (records != nullptr && ext_type == 0x72U) {
          if ((data0 & 0xc0U) != 0x40U) {
            return Error("Invalid msgpackr record id");
          }
          if (_depth >= max_depth) {
            return Error("Maximum MessagePack nesting depth exceeded");
          }
          std::size_t koff = 0;
          std::size_t kcnt = 0;
          if (auto err = parse_record_keys(koff, kcnt)) return err;
          const std::uint8_t id = static_cast<std::uint8_t>(data0 & 0x3fU);
          records->base_defs[id] = TranscodeRecordDef{koff, kcnt, true, false};
          return decode_record_values(_target, koff, kcnt, _depth);
        }
        if (allow_msgpackr_undefined && ext_type == 0x00U && data0 == 0x00U) {
          emit_null(_target);
          return std::nullopt;
        }
        return Error(
            "MessagePack extension value cannot be encoded as RFC 8259 JSON");
      }
      case 0xd5U: {
        if (records == nullptr) {
          return Error(
              "MessagePack extension value cannot be encoded as RFC 8259 JSON");
        }
        std::uint8_t ext_type = 0;
        std::uint8_t data0 = 0;
        std::uint8_t data1 = 0;
        if (!read_u8(ext_type) || !read_u8(data0) || !read_u8(data1)) {
          return Error("Truncated MessagePack fixext2");
        }
        if (ext_type == 0x72U) {
          if ((data0 & 0xc0U) != 0x40U) {
            return Error("Invalid msgpackr record id");
          }
          if (_depth >= max_depth) {
            return Error("Maximum MessagePack nesting depth exceeded");
          }
          std::size_t koff = 0;
          std::size_t kcnt = 0;
          if (auto err = parse_record_keys(koff, kcnt)) return err;
          const std::uint8_t id = static_cast<std::uint8_t>(data0 & 0x3fU);
          records->base_defs[id].extended = true;
          auto& ext_slot = records->ext_defs[id];
          if (ext_slot.empty()) {
            ext_slot.resize(256U);
          }
          ext_slot[data1] = TranscodeRecordDef{koff, kcnt, true, false};
          return decode_record_values(_target, koff, kcnt, _depth);
        }
        return Error(
            "MessagePack extension value cannot be encoded as RFC 8259 JSON");
      }
      case 0xcaU: {
        std::uint32_t bits = 0;
        if (!read_be32(bits)) return Error("Truncated MessagePack float32");
        float fv = 0.0f;
        std::memcpy(&fv, &bits, sizeof(fv));
        const double dv = static_cast<double>(fv);
        if (!std::isfinite(dv)) {
          return Error(
              "Non-finite floating-point value cannot be encoded as RFC 8259 "
              "JSON");
        }
        emit_value(_target, dv);
        return std::nullopt;
      }
      case 0xcbU: {
        std::uint64_t bits = 0;
        if (!read_be64(bits)) return Error("Truncated MessagePack float64");
        double dv = 0.0;
        std::memcpy(&dv, &bits, sizeof(dv));
        if (!std::isfinite(dv)) {
          return Error(
              "Non-finite floating-point value cannot be encoded as RFC 8259 "
              "JSON");
        }
        emit_value(_target, dv);
        return std::nullopt;
      }
      case 0xccU: {
        std::uint8_t v = 0;
        if (!read_u8(v)) return Error("Truncated MessagePack uint8");
        emit_value(_target, static_cast<std::uint64_t>(v));
        return std::nullopt;
      }
      case 0xcdU: {
        std::uint16_t v = 0;
        if (!read_be16(v)) return Error("Truncated MessagePack uint16");
        emit_value(_target, static_cast<std::uint64_t>(v));
        return std::nullopt;
      }
      case 0xceU: {
        std::uint32_t v = 0;
        if (!read_be32(v)) return Error("Truncated MessagePack uint32");
        emit_value(_target, static_cast<std::uint64_t>(v));
        return std::nullopt;
      }
      case 0xcfU: {
        std::uint64_t v = 0;
        if (!read_be64(v)) return Error("Truncated MessagePack uint64");
        emit_value(_target, v);
        return std::nullopt;
      }
      case 0xd0U: {
        std::uint8_t raw = 0;
        if (!read_u8(raw)) return Error("Truncated MessagePack int8");
        emit_value(_target,
                   static_cast<std::int64_t>(static_cast<std::int8_t>(raw)));
        return std::nullopt;
      }
      case 0xd1U: {
        std::uint16_t raw = 0;
        if (!read_be16(raw)) return Error("Truncated MessagePack int16");
        emit_value(_target,
                   static_cast<std::int64_t>(static_cast<std::int16_t>(raw)));
        return std::nullopt;
      }
      case 0xd2U: {
        std::uint32_t raw = 0;
        if (!read_be32(raw)) return Error("Truncated MessagePack int32");
        emit_value(_target,
                   static_cast<std::int64_t>(static_cast<std::int32_t>(raw)));
        return std::nullopt;
      }
      case 0xd3U: {
        std::uint64_t raw = 0;
        if (!read_be64(raw)) return Error("Truncated MessagePack int64");
        emit_value(_target, static_cast<std::int64_t>(raw));
        return std::nullopt;
      }
      case 0xd9U: {
        std::uint8_t len = 0;
        if (!read_u8(len)) return Error("Truncated MessagePack str8 length");
        return decode_str_value(_target, len);
      }
      case 0xdaU: {
        std::uint16_t len = 0;
        if (!read_be16(len)) return Error("Truncated MessagePack str16 length");
        return decode_str_value(_target, len);
      }
      case 0xdbU: {
        std::uint32_t len = 0;
        if (!read_be32(len)) return Error("Truncated MessagePack str32 length");
        return decode_str_value(_target, len);
      }
      case 0xdcU: {
        std::uint16_t count = 0;
        if (!read_be16(count)) {
          return Error("Truncated MessagePack array16 count");
        }
        return decode_array(_target, count, _depth);
      }
      case 0xddU: {
        std::uint32_t count = 0;
        if (!read_be32(count)) {
          return Error("Truncated MessagePack array32 count");
        }
        return decode_array(_target, count, _depth);
      }
      case 0xdeU: {
        std::uint16_t count = 0;
        if (!read_be16(count)) {
          return Error("Truncated MessagePack map16 count");
        }
        return decode_map(_target, count, _depth);
      }
      case 0xdfU: {
        std::uint32_t count = 0;
        if (!read_be32(count)) {
          return Error("Truncated MessagePack map32 count");
        }
        return decode_map(_target, count, _depth);
      }
      default:
        return Error("Unsupported or invalid MessagePack format byte");
    }
  }
};

inline std::optional<Error> decode_msgpack_stream_to_json(
    const std::span<const std::byte> _msgpack,
    const TranscodeReadOptions& _opts, rfl::json::Writer& _writer) {
  if (_msgpack.empty()) {
    return Error("Empty MessagePack input");
  }
  const int depth_limit = std::clamp(_opts.max_depth, 1, 1024);
  const JsonEmitTarget root_target{};
#if RFL_HAS_EXCEPTIONS
  try {
#endif
    if (_opts.allow_msgpackr_records) [[unlikely]] {
      TranscodeRecordState rec_state;
      StreamingMsgPackToJson dec{
          _msgpack.data(),
          _msgpack.data() + _msgpack.size(),
          depth_limit,
          _writer,
          &rec_state,
          _opts.allow_msgpackr_undefined,
      };
      if (auto err = dec.decode_value(root_target, 0)) return err;
      if (dec.cur != dec.end) {
        return Error("Trailing bytes after MessagePack value");
      }
      return std::nullopt;
    }
    StreamingMsgPackToJson dec{
        _msgpack.data(),
        _msgpack.data() + _msgpack.size(),
        depth_limit,
        _writer,
        nullptr,
        _opts.allow_msgpackr_undefined,
    };
    if (auto err = dec.decode_value(root_target, 0)) {
      return err;
    }
    if (dec.cur != dec.end) {
      return Error("Trailing bytes after MessagePack value");
    }
    return std::nullopt;
#if RFL_HAS_EXCEPTIONS
  } catch (const std::exception& e) {
    return Error(e.what());
  } catch (...) {
    return Error("Unknown exception while transcoding MessagePack to JSON.");
  }
#endif
}

}  // namespace internal

/// Losslessly transcodes compact RFC 8259 JSON text directly into canonical
/// compact MessagePack bytes stored in a `std::string`.
///
/// Zero-DOM header-only bridge built on native `rfl::json::detail::scan` and
/// requiring only reflect-cpp's built-in JSON core (`REFLECTCPP_MSGPACK=OFF`,
/// zero `msgpack-c` dependency).
inline Result<std::string> from_json_to_string(
    const std::string_view _json, const TranscodeWriteOptions& _opts = {},
    const int _max_depth = 128) {
  const int depth_limit = std::clamp(_max_depth, 1, 1024);
  rfl::json::detail::BoundaryBuf bounds;
  auto root = rfl::json::detail::scan_with_depth(
      _json, bounds, rfl::json::read_default,
      static_cast<std::size_t>(depth_limit));
  if (!root) {
    return error(std::move(root).error());
  }
  internal::JsonTokenToMsgPack enc{{}, depth_limit, _opts.msgpackr_records};
  enc.out.reserve(root->bytes.size());
  if (auto err = enc.encode_token(*root, 0)) {
    return error(std::move(*err));
  }
  return std::move(enc.out);
}

inline Result<std::string> from_json_to_string(const std::string_view _json,
                                               const int _max_depth) {
  return from_json_to_string(_json, TranscodeWriteOptions{}, _max_depth);
}

/// Losslessly transcodes compact RFC 8259 JSON text directly into canonical
/// compact MessagePack bytes stored in a `std::vector<std::byte>`.
///
/// Zero-DOM header-only bridge built on native `rfl::json::detail::scan` and
/// requiring only reflect-cpp's built-in JSON core (`REFLECTCPP_MSGPACK=OFF`,
/// zero `msgpack-c` dependency).
inline Result<std::vector<std::byte>> from_json_to_bytes(
    const std::string_view _json, const TranscodeWriteOptions& _opts = {},
    const int _max_depth = 128) {
  auto encoded = from_json_to_string(_json, _opts, _max_depth);
  if (!encoded) {
    return error(std::move(encoded).error());
  }
  const auto* const raw = reinterpret_cast<const std::byte*>(encoded->data());
  return std::vector<std::byte>(raw, raw + encoded->size());
}

inline Result<std::vector<std::byte>> from_json_to_bytes(
    const std::string_view _json, const int _max_depth) {
  return from_json_to_bytes(_json, TranscodeWriteOptions{}, _max_depth);
}

/// Zero-DOM streaming transcode from MessagePack bytes directly into compact
/// RFC 8259 JSON text via native `rfl::json::Writer`.
///
/// Preserves full 64-bit signed/unsigned integers and float-vs-integer
/// distinction (`.0` suffix on integral floats), enforces strict RFC 3629
/// UTF-8 and bounded depth, and rejects `bin`, `ext`, non-finite floats,
/// non-string map keys, and trailing bytes — with zero `msgpack-c` dependency.
inline Result<std::string> to_json_string(
    const std::span<const std::byte> _msgpack,
    const TranscodeReadOptions& _opts) {
  rfl::json::Writer writer(rfl::json::write_default);
  if (auto err =
          internal::decode_msgpack_stream_to_json(_msgpack, _opts, writer)) {
    return error(std::move(*err));
  }
  return std::move(writer).finish();
}

inline Result<std::string> to_json_string(
    const std::span<const std::byte> _msgpack, const int _max_depth = 128) {
  return to_json_string(_msgpack,
                        TranscodeReadOptions{.max_depth = _max_depth});
}

inline Result<std::string> to_json_string(const std::string_view _msgpack,
                                          const TranscodeReadOptions& _opts) {
  return to_json_string(
      std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(_msgpack.data()), _msgpack.size()),
      _opts);
}

inline Result<std::string> to_json_string(const std::string_view _msgpack,
                                          const int _max_depth = 128) {
  return to_json_string(_msgpack,
                        TranscodeReadOptions{.max_depth = _max_depth});
}

}  // namespace rfl::msgpack::native

#endif
