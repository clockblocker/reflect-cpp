#ifndef RFL_MSGPACK_TRANSCODE_HPP_
#define RFL_MSGPACK_TRANSCODE_HPP_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../json/internal/DirectJsonBuf.hpp"
#include "../json/internal/DirectJsonPrimitives.hpp"
#include "../json/internal/JsonDom.hpp"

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

template <class Doc>
inline bool parse_json_dom_for_transcode(const std::string_view _json,
                                         Doc& _doc, std::string& _err_msg,
                                         const std::size_t _depth_limit) {
  if constexpr (requires(Doc& d) {
                  rfl::json::internal::parse_json_dom(_json, 0, d, _err_msg,
                                                      _depth_limit);
                }) {
    return rfl::json::internal::parse_json_dom(_json, 0, _doc, _err_msg,
                                               _depth_limit);
  } else {
    (void)_depth_limit;
    return rfl::json::internal::parse_json_dom(_json, 0, _doc, _err_msg);
  }
}

inline bool transcode_is_valid_utf8(const char* const _s,
                                    const std::size_t _n) noexcept {
  const char* p = _s;
  const char* const end = _s + _n;
  while (static_cast<std::size_t>(end - p) >= 8U) {
    std::uint64_t w = 0;
    std::memcpy(&w, p, 8U);
    if ((w & 0x8080808080808080ULL) != 0ULL) [[unlikely]] {
      break;
    }
    p += 8;
  }
  while (p < end) {
    if (static_cast<unsigned char>(*p) < 0x80U) [[likely]] {
      ++p;
      continue;
    }
    const std::size_t ulen = rfl::json::internal::validate_utf8_len(p, end);
    if (ulen == 0U) return false;
    p += ulen;
  }
  return true;
}

struct JsonDomToMsgPackBuf {
  rfl::json::internal::DirectJsonBuf& buf;
  int max_depth = 128;
  bool msgpackr_records = false;

  void put_u8(const std::uint8_t _v) { buf.put(static_cast<char>(_v)); }

  void put_be16(const std::uint16_t _v) {
    buf.ensure(2U);
    buf.ptr[0] = static_cast<char>((_v >> 8U) & 0xffU);
    buf.ptr[1] = static_cast<char>(_v & 0xffU);
    buf.ptr += 2;
  }

  void put_be32(const std::uint32_t _v) {
    buf.ensure(4U);
    buf.ptr[0] = static_cast<char>((_v >> 24U) & 0xffU);
    buf.ptr[1] = static_cast<char>((_v >> 16U) & 0xffU);
    buf.ptr[2] = static_cast<char>((_v >> 8U) & 0xffU);
    buf.ptr[3] = static_cast<char>(_v & 0xffU);
    buf.ptr += 4;
  }

  void put_be64(const std::uint64_t _v) {
    buf.ensure(8U);
    buf.ptr[0] = static_cast<char>((_v >> 56U) & 0xffU);
    buf.ptr[1] = static_cast<char>((_v >> 48U) & 0xffU);
    buf.ptr[2] = static_cast<char>((_v >> 40U) & 0xffU);
    buf.ptr[3] = static_cast<char>((_v >> 32U) & 0xffU);
    buf.ptr[4] = static_cast<char>((_v >> 24U) & 0xffU);
    buf.ptr[5] = static_cast<char>((_v >> 16U) & 0xffU);
    buf.ptr[6] = static_cast<char>((_v >> 8U) & 0xffU);
    buf.ptr[7] = static_cast<char>(_v & 0xffU);
    buf.ptr += 8;
  }

  void write_uint(const std::uint64_t _v) {
    if (_v <= 0x7fULL) {
      if (msgpackr_records && _v >= 0x40ULL) [[unlikely]] {
        buf.ensure(2U);
        buf.ptr[0] = static_cast<char>(0xccU);
        buf.ptr[1] = static_cast<char>(_v);
        buf.ptr += 2;
      } else {
        put_u8(static_cast<std::uint8_t>(_v));
      }
    } else if (_v <= 0xffULL) {
      buf.ensure(2U);
      buf.ptr[0] = static_cast<char>(0xccU);
      buf.ptr[1] = static_cast<char>(_v);
      buf.ptr += 2;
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
      buf.ensure(2U);
      buf.ptr[0] = static_cast<char>(0xd0U);
      buf.ptr[1] = static_cast<char>(static_cast<std::int8_t>(_v));
      buf.ptr += 2;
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
      buf.ensure(1U + n);
      *buf.ptr++ = static_cast<char>(0xa0U | n);
      if (n > 0U) {
        std::memcpy(buf.ptr, _s.data(), n);
        buf.ptr += n;
      }
      return std::nullopt;
    }
    if (n <= 0xffU) {
      buf.ensure(2U + n);
      buf.ptr[0] = static_cast<char>(0xd9U);
      buf.ptr[1] = static_cast<char>(n);
      buf.ptr += 2;
      std::memcpy(buf.ptr, _s.data(), n);
      buf.ptr += n;
      return std::nullopt;
    }
    if (n <= 0xffffU) {
      put_u8(0xdaU);
      put_be16(static_cast<std::uint16_t>(n));
      buf.append(_s.data(), n);
      return std::nullopt;
    }
    if (n <= 0xffffffffULL) {
      put_u8(0xdbU);
      put_be32(static_cast<std::uint32_t>(n));
      buf.append(_s.data(), n);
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

  std::optional<Error> encode(const rfl::json::internal::JsonDomNode* _node,
                              const int _depth = 0) {
    using Kind = rfl::json::internal::JsonDomNode::Kind;
    if (!_node) {
      put_u8(0xc0U);
      return std::nullopt;
    }
    switch (_node->kind()) {
      case Kind::Null:
        put_u8(0xc0U);
        return std::nullopt;
      case Kind::Bool:
        put_u8(_node->as_bool() ? 0xc3U : 0xc2U);
        return std::nullopt;
      case Kind::Int:
        write_int(_node->as_sint());
        return std::nullopt;
      case Kind::Uint:
        write_uint(_node->as_uint());
        return std::nullopt;
      case Kind::Double: {
        const double d = _node->as_num();
        if (!std::isfinite(d)) {
          return Error(
              "Non-finite floating-point value cannot be transcoded to "
              "MessagePack");
        }
        write_float64(d);
        return std::nullopt;
      }
      case Kind::String:
        return write_str(_node->as_str());
      case Kind::Array: {
        if (_depth >= max_depth) {
          return Error("Maximum JSON nesting depth exceeded");
        }
        if (auto err = write_array_header(_node->arr_size())) return err;
        for (const auto* it = _node->arr_head(); it != nullptr; it = it->next) {
          if (auto err = encode(it->val, _depth + 1)) return err;
        }
        return std::nullopt;
      }
      case Kind::Object: {
        if (_depth >= max_depth) {
          return Error("Maximum JSON nesting depth exceeded");
        }
        if (msgpackr_records) [[unlikely]] {
          buf.ensure(3U);
          buf.ptr[0] = static_cast<char>(0xd4U);
          buf.ptr[1] = static_cast<char>(0x72U);
          buf.ptr[2] = static_cast<char>(0x40U);
          buf.ptr += 3;
          if (auto err = write_array_header(_node->obj_size())) return err;
          for (const auto* it = _node->obj_head(); it != nullptr;
               it = it->next) {
            if (auto err = write_str(it->key_sv())) return err;
          }
          for (const auto* it = _node->obj_head(); it != nullptr;
               it = it->next) {
            if (auto err = encode(it->val, _depth + 1)) return err;
          }
        } else {
          if (auto err = write_map_header(_node->obj_size())) return err;
          for (const auto* it = _node->obj_head(); it != nullptr;
               it = it->next) {
            if (auto err = write_str(it->key_sv())) return err;
            if (auto err = encode(it->val, _depth + 1)) return err;
          }
        }
        return std::nullopt;
      }
      default:
        return Error(
            "Unsupported JSON DOM node kind during MessagePack transcode");
    }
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
  std::vector<std::pair<std::uint16_t, TranscodeRecordDef>> ext_defs;
  std::vector<std::string_view> key_pool;
};

struct StreamingMsgPackToJson {
  const std::byte* cur;
  const std::byte* end;
  int max_depth;
  rfl::json::internal::DirectJsonBuf& buf;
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
    _v = (static_cast<std::uint32_t>(static_cast<std::uint8_t>(cur[0])) << 24U) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(cur[1])) << 16U) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(cur[2])) << 8U) |
         static_cast<std::uint32_t>(static_cast<std::uint8_t>(cur[3]));
    cur += 4;
    return true;
  }

  bool read_be64(std::uint64_t& _v) noexcept {
    if (rem() < 8U) return false;
    _v = (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[0])) << 56U) |
         (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[1])) << 48U) |
         (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[2])) << 40U) |
         (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[3])) << 32U) |
         (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[4])) << 24U) |
         (static_cast<std::uint64_t>(static_cast<std::uint8_t>(cur[5])) << 16U) |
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

  std::optional<Error> read_str_payload_view(const std::size_t _len,
                                             std::string_view& _out) {
    if (rem() < _len) {
      return Error("Truncated MessagePack string payload");
    }
    const char* const cs = reinterpret_cast<const char*>(cur);
    cur += _len;
    if (!transcode_is_valid_utf8(cs, _len)) {
      return Error("Invalid UTF-8 in MessagePack string");
    }
    _out = std::string_view(cs, _len);
    return std::nullopt;
  }

  std::optional<Error> decode_str_value(const std::size_t _len) {
    std::string_view sv;
    if (auto err = read_str_payload_view(_len, sv)) return err;
    buf.write_string(sv.data(), sv.size());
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
      records->key_pool.push_back(key_sv);
    }
    _out_off = off;
    _out_count = count;
    return std::nullopt;
  }

  std::optional<Error> decode_record_values(const std::size_t _key_off,
                                            const std::size_t _key_count,
                                            const int _depth) {
    if (_depth >= max_depth) {
      return Error("Maximum MessagePack nesting depth exceeded");
    }
    if (_key_count > rem()) {
      return Error("Truncated MessagePack record values");
    }
    buf.put('{');
    bool emitted = false;
    for (std::size_t i = 0; i < _key_count; ++i) {
      if (allow_msgpackr_undefined && is_msgpackr_undefined_next())
          [[unlikely]] {
        cur += 3;
        continue;
      }
      // Re-index `records->key_pool` each iteration because nested record
      // definitions may append to `key_pool` and reallocate it.
      buf.write_key(records->key_pool[_key_off + i], emitted);
      emitted = true;
      if (auto err = decode_value(_depth + 1)) return err;
    }
    buf.put('}');
    return std::nullopt;
  }

  std::optional<Error> decode_array(const std::size_t _count,
                                    const int _depth) {
    if (_depth >= max_depth) {
      return Error("Maximum MessagePack nesting depth exceeded");
    }
    if (_count > rem()) {
      return Error("MessagePack array size exceeds remaining input bytes");
    }
    buf.put('[');
    for (std::size_t i = 0; i < _count; ++i) {
      if (i > 0U) buf.put(',');
      if (auto err = decode_value(_depth + 1)) return err;
    }
    buf.put(']');
    return std::nullopt;
  }

  std::optional<Error> decode_map(const std::size_t _count, const int _depth) {
    if (_depth >= max_depth) {
      return Error("Maximum MessagePack nesting depth exceeded");
    }
    if (_count > rem() / 2U) {
      return Error("MessagePack map size exceeds remaining input bytes");
    }
    buf.put('{');
    bool emitted = false;
    for (std::size_t i = 0; i < _count; ++i) {
      std::string_view key_sv;
      if (auto err = read_map_key_view(key_sv)) return err;
      if (allow_msgpackr_undefined && is_msgpackr_undefined_next())
          [[unlikely]] {
        cur += 3;
        continue;
      }
      buf.write_key(key_sv, emitted);
      emitted = true;
      if (auto err = decode_value(_depth + 1)) return err;
    }
    buf.put('}');
    return std::nullopt;
  }

  std::optional<Error> decode_value(const int _depth) {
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
          const std::uint16_t key = static_cast<std::uint16_t>(
              (static_cast<std::uint16_t>(hi) << 6U) | id);
          for (const auto& kv : records->ext_defs) {
            if (kv.first == key && kv.second.valid) {
              return decode_record_values(kv.second.key_offset,
                                          kv.second.key_count, _depth);
            }
          }
          return Error("Unknown extended msgpackr record reference");
        }
        if (rec.valid) {
          return decode_record_values(rec.key_offset, rec.key_count, _depth);
        }
      }
      buf.write_u64(tag);
      return std::nullopt;
    }
    if ((tag & 0xf0U) == 0x80U) {
      return decode_map(tag & 0x0fU, _depth);
    }
    if ((tag & 0xf0U) == 0x90U) {
      return decode_array(tag & 0x0fU, _depth);
    }
    if ((tag & 0xe0U) == 0xa0U) {
      return decode_str_value(tag & 0x1fU);
    }
    if (tag >= 0xe0U) {
      buf.write_i64(static_cast<std::int8_t>(tag));
      return std::nullopt;
    }
    switch (tag) {
      case 0xc0U:
        buf.write_null();
        return std::nullopt;
      case 0xc1U:
        return Error("Invalid reserved MessagePack byte 0xc1");
      case 0xc2U:
        buf.write_bool(false);
        return std::nullopt;
      case 0xc3U:
        buf.write_bool(true);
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
          if (_depth >= max_depth) {
            return Error("Maximum MessagePack nesting depth exceeded");
          }
          std::size_t koff = 0;
          std::size_t kcnt = 0;
          if (auto err = parse_record_keys(koff, kcnt)) return err;
          const std::uint8_t id = static_cast<std::uint8_t>(data0 & 0x3fU);
          records->base_defs[id] = TranscodeRecordDef{koff, kcnt, true, false};
          return decode_record_values(koff, kcnt, _depth);
        }
        if (allow_msgpackr_undefined && ext_type == 0x00U && data0 == 0x00U) {
          buf.write_null();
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
          if (_depth >= max_depth) {
            return Error("Maximum MessagePack nesting depth exceeded");
          }
          std::size_t koff = 0;
          std::size_t kcnt = 0;
          if (auto err = parse_record_keys(koff, kcnt)) return err;
          const std::uint8_t id = static_cast<std::uint8_t>(data0 & 0x3fU);
          records->base_defs[id].extended = true;
          const std::uint16_t key = static_cast<std::uint16_t>(
              (static_cast<std::uint16_t>(data1) << 6U) | id);
          const TranscodeRecordDef def{koff, kcnt, true, false};
          bool updated = false;
          for (auto& kv : records->ext_defs) {
            if (kv.first == key) {
              kv.second = def;
              updated = true;
              break;
            }
          }
          if (!updated) records->ext_defs.emplace_back(key, def);
          return decode_record_values(koff, kcnt, _depth);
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
        buf.write_double(dv);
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
        buf.write_double(dv);
        return std::nullopt;
      }
      case 0xccU: {
        std::uint8_t v = 0;
        if (!read_u8(v)) return Error("Truncated MessagePack uint8");
        buf.write_u64(v);
        return std::nullopt;
      }
      case 0xcdU: {
        std::uint16_t v = 0;
        if (!read_be16(v)) return Error("Truncated MessagePack uint16");
        buf.write_u64(v);
        return std::nullopt;
      }
      case 0xceU: {
        std::uint32_t v = 0;
        if (!read_be32(v)) return Error("Truncated MessagePack uint32");
        buf.write_u64(v);
        return std::nullopt;
      }
      case 0xcfU: {
        std::uint64_t v = 0;
        if (!read_be64(v)) return Error("Truncated MessagePack uint64");
        buf.write_u64(v);
        return std::nullopt;
      }
      case 0xd0U: {
        std::uint8_t raw = 0;
        if (!read_u8(raw)) return Error("Truncated MessagePack int8");
        buf.write_i64(static_cast<std::int8_t>(raw));
        return std::nullopt;
      }
      case 0xd1U: {
        std::uint16_t raw = 0;
        if (!read_be16(raw)) return Error("Truncated MessagePack int16");
        buf.write_i64(static_cast<std::int16_t>(raw));
        return std::nullopt;
      }
      case 0xd2U: {
        std::uint32_t raw = 0;
        if (!read_be32(raw)) return Error("Truncated MessagePack int32");
        buf.write_i64(static_cast<std::int32_t>(raw));
        return std::nullopt;
      }
      case 0xd3U: {
        std::uint64_t raw = 0;
        if (!read_be64(raw)) return Error("Truncated MessagePack int64");
        buf.write_i64(static_cast<std::int64_t>(raw));
        return std::nullopt;
      }
      case 0xd9U: {
        std::uint8_t len = 0;
        if (!read_u8(len)) return Error("Truncated MessagePack str8 length");
        return decode_str_value(len);
      }
      case 0xdaU: {
        std::uint16_t len = 0;
        if (!read_be16(len)) return Error("Truncated MessagePack str16 length");
        return decode_str_value(len);
      }
      case 0xdbU: {
        std::uint32_t len = 0;
        if (!read_be32(len)) return Error("Truncated MessagePack str32 length");
        return decode_str_value(len);
      }
      case 0xdcU: {
        std::uint16_t count = 0;
        if (!read_be16(count)) {
          return Error("Truncated MessagePack array16 count");
        }
        return decode_array(count, _depth);
      }
      case 0xddU: {
        std::uint32_t count = 0;
        if (!read_be32(count)) {
          return Error("Truncated MessagePack array32 count");
        }
        return decode_array(count, _depth);
      }
      case 0xdeU: {
        std::uint16_t count = 0;
        if (!read_be16(count)) {
          return Error("Truncated MessagePack map16 count");
        }
        return decode_map(count, _depth);
      }
      case 0xdfU: {
        std::uint32_t count = 0;
        if (!read_be32(count)) {
          return Error("Truncated MessagePack map32 count");
        }
        return decode_map(count, _depth);
      }
      default:
        return Error("Unsupported or invalid MessagePack format byte");
    }
  }
};

inline std::optional<Error> decode_msgpack_stream_to_json(
    const std::span<const std::byte> _msgpack,
    const TranscodeReadOptions& _opts,
    rfl::json::internal::DirectJsonBuf& _buf) {
  if (_msgpack.empty()) {
    return Error("Empty MessagePack input");
  }
  const int depth_limit = std::clamp(_opts.max_depth, 1, 1024);
  if (_opts.allow_msgpackr_records) [[unlikely]] {
    TranscodeRecordState rec_state;
    StreamingMsgPackToJson dec{
        _msgpack.data(),
        _msgpack.data() + _msgpack.size(),
        depth_limit,
        _buf,
        &rec_state,
        _opts.allow_msgpackr_undefined,
    };
    if (auto err = dec.decode_value(0)) return err;
    if (dec.cur != dec.end) {
      return Error("Trailing bytes after MessagePack value");
    }
    return std::nullopt;
  }
  StreamingMsgPackToJson dec{
      _msgpack.data(),
      _msgpack.data() + _msgpack.size(),
      depth_limit,
      _buf,
      nullptr,
      _opts.allow_msgpackr_undefined,
  };
  if (auto err = dec.decode_value(0)) {
    return err;
  }
  if (dec.cur != dec.end) {
    return Error("Trailing bytes after MessagePack value");
  }
  return std::nullopt;
}

}  // namespace internal

/// Losslessly transcodes compact RFC 8259 JSON text directly into canonical
/// compact MessagePack bytes stored in a `std::string`.
///
/// Header-only bridge requiring only reflect-cpp's built-in JSON core
/// (`REFLECTCPP_MSGPACK=OFF`, zero `msgpack-c` dependency).
inline Result<std::string> from_json_to_string(
    const std::string_view _json, const TranscodeWriteOptions& _opts = {},
    const int _max_depth = 128) {
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  const int depth_limit = std::clamp(_max_depth, 1, 1024);
  if (!internal::parse_json_dom_for_transcode(
          _json, doc, err_msg, static_cast<std::size_t>(depth_limit))) {
    return error(err_msg.empty() ? std::string("Invalid JSON input")
                                 : std::move(err_msg));
  }
  rfl::json::internal::DirectJsonBuf buf;
  internal::JsonDomToMsgPackBuf enc{buf, depth_limit, _opts.msgpackr_records};
  if (auto err = enc.encode(doc.root, 0)) {
    return error(std::move(*err));
  }
  return buf.to_string();
}

inline Result<std::string> from_json_to_string(const std::string_view _json,
                                               const int _max_depth) {
  return from_json_to_string(_json, TranscodeWriteOptions{}, _max_depth);
}

/// Losslessly transcodes compact RFC 8259 JSON text directly into canonical
/// compact MessagePack bytes stored in a `std::vector<std::byte>`.
///
/// Header-only bridge requiring only reflect-cpp's built-in JSON core
/// (`REFLECTCPP_MSGPACK=OFF`, zero `msgpack-c` dependency).
inline Result<std::vector<std::byte>> from_json_to_bytes(
    const std::string_view _json, const TranscodeWriteOptions& _opts = {},
    const int _max_depth = 128) {
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  const int depth_limit = std::clamp(_max_depth, 1, 1024);
  if (!internal::parse_json_dom_for_transcode(
          _json, doc, err_msg, static_cast<std::size_t>(depth_limit))) {
    return error(err_msg.empty() ? std::string("Invalid JSON input")
                                 : std::move(err_msg));
  }
  rfl::json::internal::DirectJsonBuf buf;
  internal::JsonDomToMsgPackBuf enc{buf, depth_limit, _opts.msgpackr_records};
  if (auto err = enc.encode(doc.root, 0)) {
    return error(std::move(*err));
  }
  const auto* const raw = reinterpret_cast<const std::byte*>(buf.data);
  return std::vector<std::byte>(raw, raw + buf.size());
}

inline Result<std::vector<std::byte>> from_json_to_bytes(
    const std::string_view _json, const int _max_depth) {
  return from_json_to_bytes(_json, TranscodeWriteOptions{}, _max_depth);
}

/// Zero-DOM streaming transcode from MessagePack bytes directly into compact
/// RFC 8259 JSON text.
///
/// Preserves full 64-bit signed/unsigned integers and float-vs-integer
/// distinction (`.0` suffix on integral floats), enforces strict RFC 3629
/// UTF-8 and bounded depth, and rejects `bin`, `ext`, non-finite floats,
/// non-string map keys, and trailing bytes — with zero `msgpack-c` dependency.
inline Result<std::string> to_json_string(
    const std::span<const std::byte> _msgpack,
    const TranscodeReadOptions& _opts) {
  rfl::json::internal::DirectJsonBuf buf;
  if (auto err =
          internal::decode_msgpack_stream_to_json(_msgpack, _opts, buf)) {
    return error(std::move(*err));
  }
  return buf.to_string();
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
