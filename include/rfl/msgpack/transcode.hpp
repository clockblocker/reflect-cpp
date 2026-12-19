#ifndef RFL_MSGPACK_TRANSCODE_HPP_
#define RFL_MSGPACK_TRANSCODE_HPP_

#include <algorithm>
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
#include "../json/Raw.hpp"
#include "../json/internal/DirectJsonBuf.hpp"
#include "../json/internal/JsonDom.hpp"
#include "Raw.hpp"
#include "internal/DirectMsgPackBuf.hpp"
#include "internal/NativeMsgPack.hpp"

namespace rfl::msgpack::native {

namespace internal {

inline std::optional<Error> encode_json_dom_to_msgpack(
    const rfl::json::internal::JsonDomNode* _node, DirectWriter& _out) {
  using Kind = rfl::json::internal::JsonDomNode::Kind;
  if (!_node) {
    _out.write_nil();
    return std::nullopt;
  }
  switch (_node->kind()) {
    case Kind::Null:
      _out.write_nil();
      return std::nullopt;
    case Kind::Bool:
      _out.write_bool(_node->as_bool());
      return std::nullopt;
    case Kind::Int:
      _out.write_int(_node->as_sint());
      return std::nullopt;
    case Kind::Uint:
      _out.write_uint(_node->as_uint());
      return std::nullopt;
    case Kind::Double: {
      const double d = _node->as_num();
      if (!std::isfinite(d)) {
        return Error(
            "Non-finite floating-point value cannot be transcoded to "
            "MessagePack");
      }
      _out.write_float64(d);
      return std::nullopt;
    }
    case Kind::String:
      _out.write_str(_node->as_str());
      return std::nullopt;
    case Kind::Array: {
      _out.write_array_header(_node->arr_size());
      for (const auto* it = _node->arr_head(); it != nullptr; it = it->next) {
        if (auto err = encode_json_dom_to_msgpack(it->val, _out)) {
          return err;
        }
      }
      return std::nullopt;
    }
    case Kind::Object: {
      if (_out.msgpackr_records()) {
        _out.write_record_prefix(_node->obj_size());
        for (const auto* it = _node->obj_head(); it != nullptr; it = it->next) {
          _out.write_str(it->key_sv());
        }
        for (const auto* it = _node->obj_head(); it != nullptr; it = it->next) {
          if (auto err = encode_json_dom_to_msgpack(it->val, _out)) {
            return err;
          }
        }
      } else {
        _out.write_map_header(_node->obj_size());
        for (const auto* it = _node->obj_head(); it != nullptr; it = it->next) {
          _out.write_str(it->key_sv());
          if (auto err = encode_json_dom_to_msgpack(it->val, _out)) {
            return err;
          }
        }
      }
      return std::nullopt;
    }
    case Kind::Raw:
      return Error("Unexpected raw JSON DOM node during MessagePack transcode");
  }
  return Error("Unknown JSON DOM node kind");
}

inline std::optional<Error> encode_msgpack_node_to_json(
    const MsgPackDoc& _doc, const std::uint32_t _idx,
    rfl::json::internal::DirectJsonBuf& _buf) {
  const auto& n = _doc.node(_idx);
  switch (n.kind) {
    case NodeKind::Nil:
    case NodeKind::Undefined:
      _buf.write_null();
      return std::nullopt;
    case NodeKind::Bool:
      _buf.write_bool(n.data.b_val);
      return std::nullopt;
    case NodeKind::Int:
      _buf.write_i64(n.data.i_val);
      return std::nullopt;
    case NodeKind::Uint:
      _buf.write_u64(n.data.u_val);
      return std::nullopt;
    case NodeKind::Float32:
    case NodeKind::Float64: {
      if (!std::isfinite(n.data.d_val)) {
        return Error(
            "Non-finite floating-point value cannot be encoded as RFC 8259 "
            "JSON");
      }
      _buf.write_double(n.data.d_val);
      return std::nullopt;
    }
    case NodeKind::Str: {
      const auto sv = _doc.str_view(n);
      _buf.write_string(sv.data(), sv.size());
      return std::nullopt;
    }
    case NodeKind::Bin:
      return Error(
          "MessagePack binary payload cannot be encoded as RFC 8259 JSON");
    case NodeKind::Ext:
      return Error(
          "MessagePack extension value cannot be encoded as RFC 8259 JSON");
    case NodeKind::Array: {
      _buf.put('[');
      const std::uint32_t first = n.data.span_val.offset;
      const std::uint32_t count = n.data.span_val.count;
      for (std::uint32_t i = 0; i < count; ++i) {
        if (i > 0U) _buf.put(',');
        if (auto err = encode_msgpack_node_to_json(
                _doc, _doc.array_items[first + i], _buf)) {
          return err;
        }
      }
      _buf.put(']');
      return std::nullopt;
    }
    case NodeKind::Map: {
      _buf.put('{');
      const std::uint32_t first = n.data.span_val.offset;
      const std::uint32_t count = n.data.span_val.count;
      bool emitted = false;
      for (std::uint32_t i = 0; i < count; ++i) {
        const auto& e = _doc.map_entries[first + i];
        const auto& kn = _doc.node(e.key);
        if (kn.kind != NodeKind::Str) {
          return Error(
              "MessagePack map with non-string key cannot be encoded as RFC "
              "8259 JSON");
        }
        if (_doc.node(e.val).kind == NodeKind::Undefined) continue;
        _buf.write_key(_doc.str_view(kn), emitted);
        emitted = true;
        if (auto err = encode_msgpack_node_to_json(_doc, e.val, _buf)) {
          return err;
        }
      }
      _buf.put('}');
      return std::nullopt;
    }
  }
  return Error("Unknown MessagePack node kind");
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

  std::optional<Error> encode(const rfl::json::internal::JsonDomNode* _node) {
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
        if (auto err = write_array_header(_node->arr_size())) return err;
        for (const auto* it = _node->arr_head(); it != nullptr; it = it->next) {
          if (auto err = encode(it->val)) return err;
        }
        return std::nullopt;
      }
      case Kind::Object: {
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
            if (auto err = encode(it->val)) return err;
          }
        } else {
          if (auto err = write_map_header(_node->obj_size())) return err;
          for (const auto* it = _node->obj_head(); it != nullptr;
               it = it->next) {
            if (auto err = write_str(it->key_sv())) return err;
            if (auto err = encode(it->val)) return err;
          }
        }
        return std::nullopt;
      }
      case Kind::Raw:
        return Error(
            "Unexpected raw JSON DOM node during MessagePack transcode");
    }
    return Error("Unknown JSON DOM node kind");
  }
};

struct StreamingMsgPackToJson {
  const std::byte* cur;
  const std::byte* end;
  int max_depth;
  rfl::json::internal::DirectJsonBuf& buf;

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

  std::optional<Error> decode_str_payload(const std::size_t _len,
                                          const bool _as_key,
                                          const bool _comma) {
    if (rem() < _len) {
      return Error("Truncated MessagePack string payload");
    }
    const std::byte* const s = cur;
    cur += _len;
    const char* const cs = reinterpret_cast<const char*>(s);
    if (!transcode_is_valid_utf8(cs, _len)) {
      return Error("Invalid UTF-8 in MessagePack string");
    }
    if (_as_key) {
      buf.write_key(std::string_view(cs, _len), _comma);
    } else {
      buf.write_string(cs, _len);
    }
    return std::nullopt;
  }

  std::optional<Error> decode_map_key(const bool _comma) {
    std::uint8_t tag = 0;
    if (!read_u8(tag)) {
      return Error("Unexpected end of MessagePack input");
    }
    if ((tag & 0xe0U) == 0xa0U) {
      return decode_str_payload(tag & 0x1fU, true, _comma);
    }
    if (tag == 0xd9U) {
      std::uint8_t len = 0;
      if (!read_u8(len)) return Error("Truncated MessagePack str8 length");
      return decode_str_payload(len, true, _comma);
    }
    if (tag == 0xdaU) {
      std::uint16_t len = 0;
      if (!read_be16(len)) return Error("Truncated MessagePack str16 length");
      return decode_str_payload(len, true, _comma);
    }
    if (tag == 0xdbU) {
      std::uint32_t len = 0;
      if (!read_be32(len)) return Error("Truncated MessagePack str32 length");
      return decode_str_payload(len, true, _comma);
    }
    return Error(
        "MessagePack map with non-string key cannot be encoded as RFC 8259 "
        "JSON");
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
    for (std::size_t i = 0; i < _count; ++i) {
      if (auto err = decode_map_key(i > 0U)) return err;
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
      return decode_str_payload(tag & 0x1fU, false, false);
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
      case 0xd4U:
      case 0xd5U:
      case 0xd6U:
      case 0xd7U:
      case 0xd8U:
        return Error(
            "MessagePack extension value cannot be encoded as RFC 8259 JSON");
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
        return decode_str_payload(len, false, false);
      }
      case 0xdaU: {
        std::uint16_t len = 0;
        if (!read_be16(len)) return Error("Truncated MessagePack str16 length");
        return decode_str_payload(len, false, false);
      }
      case 0xdbU: {
        std::uint32_t len = 0;
        if (!read_be32(len)) return Error("Truncated MessagePack str32 length");
        return decode_str_payload(len, false, false);
      }
      case 0xdcU: {
        std::uint16_t count = 0;
        if (!read_be16(count))
          return Error("Truncated MessagePack array16 count");
        return decode_array(count, _depth);
      }
      case 0xddU: {
        std::uint32_t count = 0;
        if (!read_be32(count))
          return Error("Truncated MessagePack array32 count");
        return decode_array(count, _depth);
      }
      case 0xdeU: {
        std::uint16_t count = 0;
        if (!read_be16(count))
          return Error("Truncated MessagePack map16 count");
        return decode_map(count, _depth);
      }
      case 0xdfU: {
        std::uint32_t count = 0;
        if (!read_be32(count))
          return Error("Truncated MessagePack map32 count");
        return decode_map(count, _depth);
      }
      default:
        return Error("Unsupported or invalid MessagePack format byte");
    }
  }
};

inline std::optional<Error> decode_msgpack_stream_to_json(
    const std::span<const std::byte> _msgpack, const int _max_depth,
    rfl::json::internal::DirectJsonBuf& _buf) {
  if (_msgpack.empty()) {
    return Error("Empty MessagePack input");
  }
  StreamingMsgPackToJson dec{
      _msgpack.data(),
      _msgpack.data() + _msgpack.size(),
      std::clamp(_max_depth, 1, 1024),
      _buf,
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
/// compact MessagePack bytes stored in a `std::string`, avoiding intermediate
/// `rfl::json::Raw` / `rfl::msgpack::Raw` copies and requiring zero
/// `NativeMsgPack*.cpp` runtime symbols (works with both
/// `REFLECTCPP_NATIVE_MSGPACK=OFF` and `ON`).
inline Result<std::string> from_json_to_string(
    const std::string_view _json, const WriteOptions& _opts = {},
    const int _max_depth = 128) {
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  const std::size_t depth_limit =
      static_cast<std::size_t>(std::clamp(_max_depth, 1, 1024));
  if (!rfl::json::internal::parse_json_dom(_json, 0, doc, err_msg,
                                           depth_limit)) {
    return error(err_msg.empty() ? std::string("Invalid JSON input")
                                 : std::move(err_msg));
  }
  rfl::json::internal::DirectJsonBuf buf;
  internal::JsonDomToMsgPackBuf enc{buf, _opts.msgpackr_records};
  if (auto err = enc.encode(doc.root)) {
    return error(std::move(*err));
  }
  return buf.to_string();
}

inline Result<std::string> from_json_to_string(const std::string_view _json,
                                               const int _max_depth) {
  return from_json_to_string(_json, WriteOptions{}, _max_depth);
}

/// Losslessly transcodes compact RFC 8259 JSON text directly into canonical
/// compact MessagePack bytes stored in a `std::vector<std::byte>`, requiring
/// zero `NativeMsgPack*.cpp` runtime symbols.
inline Result<std::vector<std::byte>> from_json_to_bytes(
    const std::string_view _json, const WriteOptions& _opts = {},
    const int _max_depth = 128) {
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  const std::size_t depth_limit =
      static_cast<std::size_t>(std::clamp(_max_depth, 1, 1024));
  if (!rfl::json::internal::parse_json_dom(_json, 0, doc, err_msg,
                                           depth_limit)) {
    return error(err_msg.empty() ? std::string("Invalid JSON input")
                                 : std::move(err_msg));
  }
  rfl::json::internal::DirectJsonBuf buf;
  internal::JsonDomToMsgPackBuf enc{buf, _opts.msgpackr_records};
  if (auto err = enc.encode(doc.root)) {
    return error(std::move(*err));
  }
  const auto* const raw = reinterpret_cast<const std::byte*>(buf.data);
  return std::vector<std::byte>(raw, raw + buf.size());
}

inline Result<std::vector<std::byte>> from_json_to_bytes(
    const std::string_view _json, const int _max_depth) {
  return from_json_to_bytes(_json, WriteOptions{}, _max_depth);
}

/// Losslessly transcodes an opaque `rfl::json::Raw` value into
/// `rfl::msgpack::Raw`, preserving full 64-bit signed (`int64_t`) and unsigned
/// (`uint64_t`) integers without `rfl::Generic` widening.
///
/// Opt-in cross-encoding helper: not included by `<rfl/msgpack/native.hpp>`,
/// `<rfl/msgpack/Raw.hpp>`, or `<rfl/json.hpp>` so same-encoding JSON and
/// MessagePack paths remain completely decoupled.
inline Result<rfl::msgpack::Raw> from_json_raw(
    const rfl::json::Raw& _json, const WriteOptions& _opts = {},
    const int _max_depth = 128) {
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  const std::size_t depth_limit =
      static_cast<std::size_t>(std::clamp(_max_depth, 1, 1024));
  if (!rfl::json::internal::parse_json_dom(_json.str(), 0, doc, err_msg,
                                           depth_limit)) {
    return error(err_msg.empty() ? std::string("Invalid JSON input")
                                 : std::move(err_msg));
  }
  internal::DirectMsgPackBuf buf(_opts.msgpackr_records);
  DirectWriter dw(buf);
  if (auto err = internal::encode_json_dom_to_msgpack(doc.root, dw)) {
    return error(std::move(*err));
  }
  return rfl::msgpack::Raw::from_trusted_bytes(buf.span(),
                                               _opts.msgpackr_records);
}

/// Streams a valid `rfl::json::Raw` directly into a `DirectWriter` without an
/// intermediate `rfl::msgpack::Raw` buffer allocation and without linking
/// `reflectcpp_native_msgpack_legacy`.
inline std::optional<Error> write_json_raw_to(const rfl::json::Raw& _json,
                                              DirectWriter& _out,
                                              const int _max_depth = 128) {
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  const std::size_t depth_limit =
      static_cast<std::size_t>(std::clamp(_max_depth, 1, 1024));
  if (!rfl::json::internal::parse_json_dom(_json.str(), 0, doc, err_msg,
                                           depth_limit)) {
    return Error(err_msg.empty() ? std::string("Invalid JSON input")
                                 : std::move(err_msg));
  }
  return internal::encode_json_dom_to_msgpack(doc.root, _out);
}

/// Zero-DOM streaming transcode from standard MessagePack bytes directly into
/// compact RFC 8259 JSON text. Preserves full 64-bit signed/unsigned integers
/// and float-vs-integer distinction (`.0` suffix on integral floats), enforces
/// strict RFC 3629 UTF-8 and bounded depth, and rejects `bin`, `ext`,
/// non-finite floats, non-string map keys, and trailing bytes — without
/// building an intermediate `MsgPackDoc` or linking `parse_doc`.
inline Result<std::string> to_json_string(
    const std::span<const std::byte> _msgpack, const int _max_depth = 128) {
  rfl::json::internal::DirectJsonBuf buf;
  if (auto err =
          internal::decode_msgpack_stream_to_json(_msgpack, _max_depth, buf)) {
    return error(std::move(*err));
  }
  return buf.to_string();
}

inline Result<std::string> to_json_string(const std::string_view _msgpack,
                                          const int _max_depth = 128) {
  return to_json_string(
      std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(_msgpack.data()), _msgpack.size()),
      _max_depth);
}

/// Transcodes MessagePack bytes into compact RFC 8259 JSON text honoring
/// `ReadOptions` (including optional `msgpackr` record/undefined extensions).
inline Result<std::string> to_json_string(
    const std::span<const std::byte> _msgpack, const ReadOptions& _opts) {
  rfl::json::internal::DirectJsonBuf buf;
  if (!_opts.allow_msgpackr_records && !_opts.allow_msgpackr_undefined) {
    if (auto err = internal::decode_msgpack_stream_to_json(
            _msgpack, _opts.max_depth, buf)) {
      return error(std::move(*err));
    }
    return buf.to_string();
  }
  ReadOptions effective_opts = _opts;
  effective_opts.validate_utf8 = true;
  effective_opts.require_string_map_keys = true;
  internal::MsgPackDoc doc;
  if (auto err = internal::parse_doc(_msgpack, effective_opts, doc, true)) {
    return error(std::move(*err));
  }
  if (auto err = internal::encode_msgpack_node_to_json(doc, doc.root, buf)) {
    return error(std::move(*err));
  }
  return buf.to_string();
}

inline Result<std::string> to_json_string(const std::string_view _msgpack,
                                          const ReadOptions& _opts) {
  return to_json_string(
      std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(_msgpack.data()), _msgpack.size()),
      _opts);
}

/// Losslessly transcodes an opaque `rfl::msgpack::Raw` value into compact RFC
/// 8259 `rfl::json::Raw`, preserving full 64-bit signed (`int64_t`) and
/// unsigned (`uint64_t`) integers without `double` widening.
///
/// Defaults to `ReadOptions::json_compatible()`, enforcing valid UTF-8, finite
/// floats, string map keys, bounded nesting depth, and rejecting `bin`/`ext`
/// and `msgpackr` record/undefined extensions in a single pass.
///
/// Strict RFC 8259 UTF-8 validation (`validate_utf8 = true`) is always enforced
/// regardless of `_opts`, and non-finite floats, `bin`, `ext`, and non-string
/// map keys are always rejected so the returned `rfl::json::Raw` is guaranteed
/// valid RFC 8259 JSON. When `_opts.allow_msgpackr_undefined` is explicitly
/// enabled, `msgpackr` `undefined` (`0xd4 0x00 0x00`) behaves like JavaScript
/// `JSON.stringify`: map entries with `undefined` values are omitted, and root
/// or array `undefined` values become JSON `null`.
inline Result<rfl::json::Raw> to_json_raw(
    const rfl::msgpack::Raw& _msgpack,
    const ReadOptions& _opts = ReadOptions::json_compatible()) {
  auto s = to_json_string(_msgpack.bytes(), _opts);
  if (!s) {
    return error(std::move(s.error()));
  }
  return rfl::json::Raw::from_trusted_string(std::move(*s));
}

}  // namespace rfl::msgpack::native

#endif
