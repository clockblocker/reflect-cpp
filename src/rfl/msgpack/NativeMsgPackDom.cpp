#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rfl/Generic.hpp"
#include "rfl/internal/cold.hpp"
#include "rfl/internal/noinline.hpp"
#include "NativeMsgPackCommon.hpp"

namespace rfl::msgpack::native::internal {

// ---------------------------------------------------------------------------
// Strict RFC 3629 UTF-8 Validator (shared by DOM parser and streaming reader)
// ---------------------------------------------------------------------------

RFL_COLD bool is_valid_utf8_slow_impl(const std::uint8_t* _p,
                                      const std::size_t _n,
                                      std::size_t _i) noexcept {
  while (_i < _n) {
    const std::uint8_t c0 = _p[_i];
    if (c0 <= 0x7fU) {
      ++_i;
      continue;
    }
    if (c0 >= 0xc2U && c0 <= 0xdfU) {
      if (_i + 1U >= _n) return false;
      const std::uint8_t c1 = _p[_i + 1U];
      if ((c1 & 0xc0U) != 0x80U) return false;
      _i += 2U;
      continue;
    }
    if (c0 >= 0xe0U && c0 <= 0xefU) {
      if (_i + 2U >= _n) return false;
      const std::uint8_t c1 = _p[_i + 1U];
      const std::uint8_t c2 = _p[_i + 2U];
      if ((c1 & 0xc0U) != 0x80U || (c2 & 0xc0U) != 0x80U) return false;
      if (c0 == 0xe0U && c1 < 0xa0U) return false;
      if (c0 == 0xedU && c1 >= 0xa0U) return false;
      _i += 3U;
      continue;
    }
    if (c0 >= 0xf0U && c0 <= 0xf4U) {
      if (_i + 3U >= _n) return false;
      const std::uint8_t c1 = _p[_i + 1U];
      const std::uint8_t c2 = _p[_i + 2U];
      const std::uint8_t c3 = _p[_i + 3U];
      if ((c1 & 0xc0U) != 0x80U || (c2 & 0xc0U) != 0x80U ||
          (c3 & 0xc0U) != 0x80U) {
        return false;
      }
      if (c0 == 0xf0U && c1 < 0x90U) return false;
      if (c0 == 0xf4U && c1 > 0x8fU) return false;
      _i += 4U;
      continue;
    }
    return false;
  }
  return true;
}

bool is_valid_utf8(const std::span<const std::byte> _bytes) noexcept {
  return is_valid_utf8_ptr(_bytes.data(), _bytes.size());
}

// ---------------------------------------------------------------------------
// Arena DOM Parser & Node Serializer
// ---------------------------------------------------------------------------

std::optional<std::uint32_t> MsgPackDoc::map_find(
    const std::uint32_t _map_idx, const std::string_view _key) const noexcept {
  const auto& n = nodes[_map_idx];
  if (n.kind != NodeKind::Map) return std::nullopt;
  const std::uint32_t first = n.data.span_val.offset;
  const std::uint32_t end_idx = first + n.data.span_val.count;
  for (std::uint32_t i = first; i < end_idx; ++i) {
    const auto& entry = map_entries[i];
    const auto& kn = nodes[entry.key];
    if (kn.kind == NodeKind::Str && str_view(kn) == _key) {
      return entry.val;
    }
  }
  return std::nullopt;
}

namespace {

RFL_COLD RFL_NOINLINE std::optional<Error> dom_err(const char* _msg) {
  return Error(_msg);
}

RFL_COLD RFL_NOINLINE std::optional<Error> dom_err_str(std::string&& _msg) {
  return Error(std::move(_msg));
}

RFL_COLD void buf_write_ext(DirectMsgPackBuf& _buf, const std::int8_t _type,
                            const std::span<const std::byte> _data) {
  const std::size_t n = _data.size();
  const auto t = static_cast<std::byte>(static_cast<std::uint8_t>(_type));
  std::byte hdr[6];
  std::size_t hlen = 2U;
  if (n == 1U) {
    hdr[0] = std::byte{0xd4};
    hdr[1] = t;
  } else if (n == 2U) {
    hdr[0] = std::byte{0xd5};
    hdr[1] = t;
  } else if (n == 4U) {
    hdr[0] = std::byte{0xd6};
    hdr[1] = t;
  } else if (n == 8U) {
    hdr[0] = std::byte{0xd7};
    hdr[1] = t;
  } else if (n == 16U) {
    hdr[0] = std::byte{0xd8};
    hdr[1] = t;
  } else if (n <= 0xffU) {
    hdr[0] = std::byte{0xc7};
    hdr[1] = static_cast<std::byte>(n);
    hdr[2] = t;
    hlen = 3U;
  } else if (n <= 0xffffU) {
    hdr[0] = std::byte{0xc8};
    store_be16(hdr + 1, static_cast<std::uint16_t>(n));
    hdr[3] = t;
    hlen = 4U;
  } else {
    hdr[0] = std::byte{0xc9};
    store_be32(hdr + 1, static_cast<std::uint32_t>(n));
    hdr[5] = t;
    hlen = 6U;
  }
  _buf.append_bytes(hdr, hlen);
  if (n > 0U) {
    _buf.append_bytes(_data.data(), n);
  }
}

template <class T>
RFL_COLD void append_tail(std::vector<T>& _dst, const std::vector<T>& _src,
                          const std::size_t _base) {
  const std::size_t n = _src.size() - _base;
  if (n == 0U) return;
  const std::size_t old_sz = _dst.size();
  _dst.resize(old_sz + n);
  std::memcpy(_dst.data() + old_sz, _src.data() + _base, n * sizeof(T));
}

struct RecordDefEntry {
  std::uint32_t key_offset = 0;
  std::uint32_t key_count = 0;
  bool valid = false;
  bool extended = false;
};

struct DocParser {
  std::span<const std::byte> buf{};
  ReadOptions opts{};
  MsgPackDoc* doc = nullptr;
  std::size_t pos = 0;
  std::array<RecordDefEntry, 64> records{};
  std::vector<std::pair<std::uint16_t, RecordDefEntry>> ext_records{};
  std::vector<std::uint32_t> arr_scratch{};
  std::vector<MapEntry> map_scratch{};

  RFL_COLD void push_leaf_node(const std::size_t _start, MsgPackNode _node,
                               std::uint32_t& _out_idx) {
    _node.raw_offset = static_cast<std::uint32_t>(_start);
    _node.raw_length = static_cast<std::uint32_t>(pos - _start);
    _out_idx = static_cast<std::uint32_t>(doc->nodes.size());
    doc->nodes.push_back(_node);
  }

  RFL_COLD std::optional<Error> parse_str_node(std::uint32_t& _out_idx) {
    if (pos >= buf.size()) {
      return dom_err("Unexpected end of MessagePack input while reading string");
    }
    const std::size_t start = pos;
    std::size_t len = 0;
    std::string err;
    const auto st = scan_str_header_common(buf, pos, len, err);
    if (st == FrameScanResult::Status::Incomplete) {
      return dom_err("Unexpected end of MessagePack input while reading string");
    }
    if (st != FrameScanResult::Status::Complete) {
      return dom_err_str(std::move(err));
    }
    if (buf.size() - pos < len) {
      return dom_err("Truncated MessagePack string payload");
    }
    const std::size_t data_off = pos;
    if (opts.validate_utf8 && !is_valid_utf8_ptr(buf.data() + data_off, len)) {
      return dom_err("Invalid UTF-8 in MessagePack string");
    }
    pos += len;
    MsgPackNode node{};
    node.kind = NodeKind::Str;
    node.data.span_val = {static_cast<std::uint32_t>(data_off),
                          static_cast<std::uint32_t>(len)};
    push_leaf_node(start, node, _out_idx);
    return std::nullopt;
  }

  RFL_COLD std::optional<Error> parse_record_keys(std::uint32_t& _out_pool_off,
                                                  std::uint32_t& _out_count) {
    std::uint32_t count = 0;
    std::string err;
    const auto st = scan_array_header_common(buf, pos, count, err);
    if (st == FrameScanResult::Status::Incomplete) {
      return dom_err(
          "Unexpected end of MessagePack input while reading record keys");
    }
    if (st != FrameScanResult::Status::Complete) {
      return dom_err_str(std::move(err));
    }
    if (count > buf.size() - pos) {
      return dom_err("MessagePack record key count exceeds remaining input size");
    }
    const std::size_t base = arr_scratch.size();
    for (std::uint32_t i = 0; i < count; ++i) {
      std::uint32_t kidx = 0;
      if (auto kerr = parse_str_node(kidx)) {
        arr_scratch.resize(base);
        return kerr;
      }
      arr_scratch.push_back(kidx);
    }
    _out_pool_off = static_cast<std::uint32_t>(doc->record_key_pool.size());
    _out_count = count;
    append_tail(doc->record_key_pool, arr_scratch, base);
    arr_scratch.resize(base);
    return std::nullopt;
  }

  RFL_COLD std::optional<Error> parse_record_values(
      const std::size_t _start_off, const std::uint32_t _key_off,
      const std::uint32_t _key_count, const int _depth,
      std::uint32_t& _out_idx) {
    if (_depth >= opts.max_depth) {
      return dom_err("Maximum MessagePack nesting depth exceeded");
    }
    if (_key_count > buf.size() - pos) {
      return dom_err("Truncated MessagePack record values");
    }
    const std::size_t base = map_scratch.size();
    for (std::uint32_t i = 0; i < _key_count; ++i) {
      std::uint32_t vidx = 0;
      if (auto verr = parse_node(_depth + 1, vidx)) {
        map_scratch.resize(base);
        return verr;
      }
      map_scratch.push_back(MapEntry{doc->record_key_pool[_key_off + i], vidx});
    }
    const std::uint32_t map_off =
        static_cast<std::uint32_t>(doc->map_entries.size());
    append_tail(doc->map_entries, map_scratch, base);
    map_scratch.resize(base);
    MsgPackNode node{};
    node.kind = NodeKind::Map;
    node.data.span_val = {map_off, _key_count};
    push_leaf_node(_start_off, node, _out_idx);
    return std::nullopt;
  }

  RFL_COLD std::optional<Error> parse_array(const std::size_t _start_off,
                                            const std::uint32_t _count,
                                            const int _depth,
                                            std::uint32_t& _out_idx) {
    if (_depth >= opts.max_depth) {
      return dom_err("Maximum MessagePack nesting depth exceeded");
    }
    if (_count > buf.size() - pos) {
      return dom_err("MessagePack array size exceeds remaining input bytes");
    }
    const std::size_t base = arr_scratch.size();
    for (std::uint32_t i = 0; i < _count; ++i) {
      std::uint32_t item_idx = 0;
      if (auto err = parse_node(_depth + 1, item_idx)) {
        arr_scratch.resize(base);
        return err;
      }
      arr_scratch.push_back(item_idx);
    }
    const std::uint32_t off =
        static_cast<std::uint32_t>(doc->array_items.size());
    append_tail(doc->array_items, arr_scratch, base);
    arr_scratch.resize(base);
    MsgPackNode node{};
    node.kind = NodeKind::Array;
    node.data.span_val = {off, _count};
    push_leaf_node(_start_off, node, _out_idx);
    return std::nullopt;
  }

  RFL_COLD std::optional<Error> parse_map(const std::size_t _start_off,
                                          const std::uint32_t _count,
                                          const int _depth,
                                          std::uint32_t& _out_idx) {
    if (_depth >= opts.max_depth) {
      return dom_err("Maximum MessagePack nesting depth exceeded");
    }
    if (_count > (buf.size() - pos) / 2U) {
      return dom_err("MessagePack map size exceeds remaining input bytes");
    }
    const std::size_t base = map_scratch.size();
    for (std::uint32_t i = 0; i < _count; ++i) {
      std::uint32_t kidx = 0;
      std::uint32_t vidx = 0;
      if (auto err = parse_node(_depth + 1, kidx)) {
        map_scratch.resize(base);
        return err;
      }
      if (opts.require_string_map_keys &&
          doc->node(kidx).kind != NodeKind::Str) {
        map_scratch.resize(base);
        return dom_err("Non-string key in MessagePack map");
      }
      if (auto err = parse_node(_depth + 1, vidx)) {
        map_scratch.resize(base);
        return err;
      }
      map_scratch.push_back(MapEntry{kidx, vidx});
    }
    const std::uint32_t off =
        static_cast<std::uint32_t>(doc->map_entries.size());
    append_tail(doc->map_entries, map_scratch, base);
    map_scratch.resize(base);
    MsgPackNode node{};
    node.kind = NodeKind::Map;
    node.data.span_val = {off, _count};
    push_leaf_node(_start_off, node, _out_idx);
    return std::nullopt;
  }

  RFL_COLD std::optional<Error> parse_node(const int _depth,
                                           std::uint32_t& _out_idx) {
    if (pos >= buf.size()) {
      return dom_err("Unexpected end of MessagePack input");
    }
    const std::size_t start = pos;
    const std::uint8_t b = u8_at(buf, pos++);

    if (b <= 0x7fU) {
      if (opts.allow_msgpackr_records && b >= 0x40U) {
        const std::uint8_t id = static_cast<std::uint8_t>(b & 0x3fU);
        const auto& rec = records[id];
        if (rec.extended) {
          if (pos >= buf.size()) {
            return dom_err("Truncated extended msgpackr record reference");
          }
          const std::uint8_t hi = u8_at(buf, pos++);
          const std::uint16_t key = static_cast<std::uint16_t>(
              (static_cast<std::uint16_t>(hi) << 6U) | id);
          for (const auto& kv : ext_records) {
            if (kv.first == key && kv.second.valid) {
              return parse_record_values(start, kv.second.key_offset,
                                         kv.second.key_count, _depth, _out_idx);
            }
          }
          return dom_err("Unknown extended msgpackr record reference");
        }
        if (rec.valid) {
          return parse_record_values(start, rec.key_offset, rec.key_count,
                                     _depth, _out_idx);
        }
      }
      MsgPackNode n{};
      n.kind = NodeKind::Uint;
      n.data.u_val = b;
      push_leaf_node(start, n, _out_idx);
      return std::nullopt;
    }

    if (b <= 0x8fU) {
      return parse_map(start, static_cast<std::uint32_t>(b & 0x0fU), _depth,
                       _out_idx);
    }
    if (b <= 0x9fU) {
      return parse_array(start, static_cast<std::uint32_t>(b & 0x0fU), _depth,
                         _out_idx);
    }
    if (b <= 0xbfU) {
      const std::uint32_t len = static_cast<std::uint32_t>(b & 0x1fU);
      if (buf.size() - pos < len) {
        return dom_err("Truncated MessagePack fixstr");
      }
      const std::uint32_t off = static_cast<std::uint32_t>(pos);
      if (opts.validate_utf8 && !is_valid_utf8_ptr(buf.data() + off, len)) {
        return dom_err("Invalid UTF-8 in MessagePack string");
      }
      pos += len;
      MsgPackNode n{};
      n.kind = NodeKind::Str;
      n.data.span_val = {off, len};
      push_leaf_node(start, n, _out_idx);
      return std::nullopt;
    }
    if (b >= 0xe0U) {
      MsgPackNode n{};
      n.kind = NodeKind::Int;
      n.data.i_val = static_cast<std::int8_t>(b);
      push_leaf_node(start, n, _out_idx);
      return std::nullopt;
    }

    switch (b) {
      case 0xc0U: {
        MsgPackNode n{};
        n.kind = NodeKind::Nil;
        push_leaf_node(start, n, _out_idx);
        return std::nullopt;
      }
      case 0xc1U:
        return dom_err("Reserved MessagePack byte 0xc1");
      case 0xc2U:
      case 0xc3U: {
        MsgPackNode n{};
        n.kind = NodeKind::Bool;
        n.data.b_val = (b == 0xc3U);
        push_leaf_node(start, n, _out_idx);
        return std::nullopt;
      }
      case 0xc4U:
      case 0xc5U:
      case 0xc6U: {
        std::uint32_t len = 0;
        if (b == 0xc4U) {
          if (buf.size() - pos < 1U) return dom_err("Truncated bin8 header");
          len = u8_at(buf, pos++);
        } else if (b == 0xc5U) {
          if (buf.size() - pos < 2U) return dom_err("Truncated bin16 header");
          len = load_be16(buf.data() + pos);
          pos += 2U;
        } else {
          if (buf.size() - pos < 4U) return dom_err("Truncated bin32 header");
          len = load_be32(buf.data() + pos);
          pos += 4U;
        }
        if (buf.size() - pos < len) return dom_err("Truncated bin payload");
        if (opts.reject_binary) {
          return dom_err("MessagePack binary payloads are disallowed");
        }
        const std::uint32_t off = static_cast<std::uint32_t>(pos);
        pos += len;
        MsgPackNode n{};
        n.kind = NodeKind::Bin;
        n.data.span_val = {off, len};
        push_leaf_node(start, n, _out_idx);
        return std::nullopt;
      }
      case 0xc7U:
      case 0xc8U:
      case 0xc9U: {
        std::uint32_t len = 0;
        if (b == 0xc7U) {
          if (buf.size() - pos < 2U) return dom_err("Truncated ext8 header");
          len = u8_at(buf, pos++);
        } else if (b == 0xc8U) {
          if (buf.size() - pos < 3U) return dom_err("Truncated ext16 header");
          len = load_be16(buf.data() + pos);
          pos += 2U;
        } else {
          if (buf.size() - pos < 5U) return dom_err("Truncated ext32 header");
          len = load_be32(buf.data() + pos);
          pos += 4U;
        }
        const auto ext_type = static_cast<std::int8_t>(u8_at(buf, pos++));
        if (buf.size() - pos < len) return dom_err("Truncated ext payload");
        if (opts.reject_ext) {
          return dom_err("MessagePack extension values are disallowed");
        }
        const std::uint32_t off = static_cast<std::uint32_t>(pos);
        pos += len;
        MsgPackNode n{};
        n.kind = NodeKind::Ext;
        n.ext_type = ext_type;
        n.data.span_val = {off, len};
        push_leaf_node(start, n, _out_idx);
        return std::nullopt;
      }
      case 0xcaU: {
        if (buf.size() - pos < 4U) return dom_err("Truncated float32");
        const float fval = std::bit_cast<float>(load_be32(buf.data() + pos));
        pos += 4U;
        if (opts.reject_non_finite_floats && !std::isfinite(fval)) {
          return dom_err("Non-finite float32 in MessagePack input");
        }
        MsgPackNode n{};
        n.kind = NodeKind::Float32;
        n.data.d_val = static_cast<double>(fval);
        push_leaf_node(start, n, _out_idx);
        return std::nullopt;
      }
      case 0xcbU: {
        if (buf.size() - pos < 8U) return dom_err("Truncated float64");
        const double dval = std::bit_cast<double>(load_be64(buf.data() + pos));
        pos += 8U;
        if (opts.reject_non_finite_floats && !std::isfinite(dval)) {
          return dom_err("Non-finite float64 in MessagePack input");
        }
        MsgPackNode n{};
        n.kind = NodeKind::Float64;
        n.data.d_val = dval;
        push_leaf_node(start, n, _out_idx);
        return std::nullopt;
      }
      case 0xccU:
      case 0xcdU:
      case 0xceU:
      case 0xcfU: {
        std::uint64_t val = 0;
        if (b == 0xccU) {
          if (buf.size() - pos < 1U) return dom_err("Truncated uint8");
          val = u8_at(buf, pos++);
        } else if (b == 0xcdU) {
          if (buf.size() - pos < 2U) return dom_err("Truncated uint16");
          val = load_be16(buf.data() + pos);
          pos += 2U;
        } else if (b == 0xceU) {
          if (buf.size() - pos < 4U) return dom_err("Truncated uint32");
          val = load_be32(buf.data() + pos);
          pos += 4U;
        } else {
          if (buf.size() - pos < 8U) return dom_err("Truncated uint64");
          val = load_be64(buf.data() + pos);
          pos += 8U;
        }
        MsgPackNode n{};
        n.kind = NodeKind::Uint;
        n.data.u_val = val;
        push_leaf_node(start, n, _out_idx);
        return std::nullopt;
      }
      case 0xd0U:
      case 0xd1U:
      case 0xd2U:
      case 0xd3U: {
        std::int64_t val = 0;
        if (b == 0xd0U) {
          if (buf.size() - pos < 1U) return dom_err("Truncated int8");
          val = static_cast<std::int8_t>(u8_at(buf, pos++));
        } else if (b == 0xd1U) {
          if (buf.size() - pos < 2U) return dom_err("Truncated int16");
          val = static_cast<std::int16_t>(load_be16(buf.data() + pos));
          pos += 2U;
        } else if (b == 0xd2U) {
          if (buf.size() - pos < 4U) return dom_err("Truncated int32");
          val = static_cast<std::int32_t>(load_be32(buf.data() + pos));
          pos += 4U;
        } else {
          if (buf.size() - pos < 8U) return dom_err("Truncated int64");
          val = static_cast<std::int64_t>(load_be64(buf.data() + pos));
          pos += 8U;
        }
        MsgPackNode n{};
        n.kind = NodeKind::Int;
        n.data.i_val = val;
        push_leaf_node(start, n, _out_idx);
        return std::nullopt;
      }
      case 0xd4U: {
        if (buf.size() - pos < 2U) return dom_err("Truncated fixext1");
        const std::uint8_t ext_type = u8_at(buf, pos);
        const std::uint8_t data0 = u8_at(buf, pos + 1);
        const std::uint32_t data_off = static_cast<std::uint32_t>(pos + 1);
        pos += 2U;
        if (opts.allow_msgpackr_records && ext_type == 0x72U) {
          doc->used_records = true;
          std::uint32_t koff = 0;
          std::uint32_t kcnt = 0;
          if (auto err = parse_record_keys(koff, kcnt)) return err;
          const std::uint8_t id = static_cast<std::uint8_t>(data0 & 0x3fU);
          records[id] = RecordDefEntry{koff, kcnt, true, false};
          return parse_record_values(start, koff, kcnt, _depth, _out_idx);
        }
        if (opts.allow_msgpackr_undefined && ext_type == 0x00U &&
            data0 == 0x00U) {
          MsgPackNode n{};
          n.kind = NodeKind::Undefined;
          push_leaf_node(start, n, _out_idx);
          return std::nullopt;
        }
        if (opts.reject_ext) {
          return dom_err("MessagePack extension values are disallowed");
        }
        MsgPackNode n{};
        n.kind = NodeKind::Ext;
        n.ext_type = static_cast<std::int8_t>(ext_type);
        n.data.span_val = {data_off, 1U};
        push_leaf_node(start, n, _out_idx);
        return std::nullopt;
      }
      case 0xd5U: {
        if (buf.size() - pos < 3U) return dom_err("Truncated fixext2");
        const std::uint8_t ext_type = u8_at(buf, pos);
        const std::uint8_t data0 = u8_at(buf, pos + 1);
        const std::uint8_t data1 = u8_at(buf, pos + 2);
        const std::uint32_t data_off = static_cast<std::uint32_t>(pos + 1);
        pos += 3U;
        if (opts.allow_msgpackr_records && ext_type == 0x72U) {
          doc->used_records = true;
          std::uint32_t koff = 0;
          std::uint32_t kcnt = 0;
          if (auto err = parse_record_keys(koff, kcnt)) return err;
          const std::uint8_t id = static_cast<std::uint8_t>(data0 & 0x3fU);
          records[id].extended = true;
          const std::uint16_t key = static_cast<std::uint16_t>(
              (static_cast<std::uint16_t>(data1) << 6U) | id);
          RecordDefEntry def{koff, kcnt, true, false};
          bool updated = false;
          for (auto& kv : ext_records) {
            if (kv.first == key) {
              kv.second = def;
              updated = true;
              break;
            }
          }
          if (!updated) ext_records.emplace_back(key, def);
          return parse_record_values(start, koff, kcnt, _depth, _out_idx);
        }
        if (opts.reject_ext) {
          return dom_err("MessagePack extension values are disallowed");
        }
        MsgPackNode n{};
        n.kind = NodeKind::Ext;
        n.ext_type = static_cast<std::int8_t>(ext_type);
        n.data.span_val = {data_off, 2U};
        push_leaf_node(start, n, _out_idx);
        return std::nullopt;
      }
      case 0xd6U:
      case 0xd7U:
      case 0xd8U: {
        const std::uint32_t len =
            (b == 0xd6U) ? 4U : ((b == 0xd7U) ? 8U : 16U);
        if (buf.size() - pos < 1U + len) return dom_err("Truncated fixext");
        if (opts.reject_ext) {
          return dom_err("MessagePack extension values are disallowed");
        }
        const auto ext_type = static_cast<std::int8_t>(u8_at(buf, pos++));
        const std::uint32_t off = static_cast<std::uint32_t>(pos);
        pos += len;
        MsgPackNode n{};
        n.kind = NodeKind::Ext;
        n.ext_type = ext_type;
        n.data.span_val = {off, len};
        push_leaf_node(start, n, _out_idx);
        return std::nullopt;
      }
      case 0xd9U:
      case 0xdaU:
      case 0xdbU: {
        std::uint32_t len = 0;
        if (b == 0xd9U) {
          if (buf.size() - pos < 1U) return dom_err("Truncated str8 header");
          len = u8_at(buf, pos++);
        } else if (b == 0xdaU) {
          if (buf.size() - pos < 2U) return dom_err("Truncated str16 header");
          len = load_be16(buf.data() + pos);
          pos += 2U;
        } else {
          if (buf.size() - pos < 4U) return dom_err("Truncated str32 header");
          len = load_be32(buf.data() + pos);
          pos += 4U;
        }
        if (buf.size() - pos < len) return dom_err("Truncated str payload");
        const std::uint32_t off = static_cast<std::uint32_t>(pos);
        if (opts.validate_utf8 && !is_valid_utf8_ptr(buf.data() + off, len)) {
          return dom_err("Invalid UTF-8 in MessagePack string");
        }
        pos += len;
        MsgPackNode n{};
        n.kind = NodeKind::Str;
        n.data.span_val = {off, len};
        push_leaf_node(start, n, _out_idx);
        return std::nullopt;
      }
      case 0xdcU: {
        if (buf.size() - pos < 2U) return dom_err("Truncated array16 header");
        const std::uint32_t count = load_be16(buf.data() + pos);
        pos += 2U;
        return parse_array(start, count, _depth, _out_idx);
      }
      case 0xddU: {
        if (buf.size() - pos < 4U) return dom_err("Truncated array32 header");
        const std::uint32_t count = load_be32(buf.data() + pos);
        pos += 4U;
        return parse_array(start, count, _depth, _out_idx);
      }
      case 0xdeU: {
        if (buf.size() - pos < 2U) return dom_err("Truncated map16 header");
        const std::uint32_t count = load_be16(buf.data() + pos);
        pos += 2U;
        return parse_map(start, count, _depth, _out_idx);
      }
      case 0xdfU: {
        if (buf.size() - pos < 4U) return dom_err("Truncated map32 header");
        const std::uint32_t count = load_be32(buf.data() + pos);
        pos += 4U;
        return parse_map(start, count, _depth, _out_idx);
      }
      default:
        return dom_err("Unknown MessagePack token");
    }
  }
};

}  // namespace

RFL_COLD std::optional<Error> parse_doc(const std::span<const std::byte> _buf,
                                        const ReadOptions& _opts,
                                        MsgPackDoc& _doc,
                                        const bool _require_full_consumption,
                                        std::size_t* _consumed) {
  if (_buf.empty()) {
    return dom_err("Empty MessagePack input");
  }
  if (_buf.size() > std::numeric_limits<std::uint32_t>::max()) {
    return dom_err("MessagePack input exceeds 4 GiB limit");
  }
  _doc = MsgPackDoc{};
  _doc.source = _buf;
  _doc.nodes.reserve(std::min<std::size_t>(_buf.size(), 64U));

  ReadOptions clamped = _opts;
  clamped.max_depth = std::clamp(clamped.max_depth, 1, 1024);

  DocParser parser{};
  parser.buf = _buf;
  parser.opts = clamped;
  parser.doc = &_doc;

  std::uint32_t root_idx = 0;
  if (auto err = parser.parse_node(0, root_idx)) {
    return err;
  }
  _doc.root = root_idx;
  if (_consumed != nullptr) {
    *_consumed = parser.pos;
  }
  if (_require_full_consumption && parser.pos != _buf.size()) {
    return dom_err("Trailing bytes after MessagePack value");
  }
  return std::nullopt;
}

RFL_COLD void write_node_to_direct_buf(const MsgPackDoc& _doc,
                                       const std::uint32_t _idx,
                                       DirectMsgPackBuf& _buf) {
  const auto& n = _doc.node(_idx);
  const bool rec = _buf.msgpackr_records;
  switch (n.kind) {
    case NodeKind::Nil:
    case NodeKind::Undefined:
      _buf.write_nil();
      return;
    case NodeKind::Bool:
      _buf.write_bool(n.data.b_val);
      return;
    case NodeKind::Int:
      _buf.write_int(n.data.i_val);
      return;
    case NodeKind::Uint:
      _buf.write_uint(n.data.u_val);
      return;
    case NodeKind::Float32:
      _buf.write_float32(static_cast<float>(n.data.d_val));
      return;
    case NodeKind::Float64:
      _buf.write_float64(n.data.d_val);
      return;
    case NodeKind::Str: {
      const auto sv = _doc.str_view(n);
      _buf.write_str(sv.data(), sv.size());
      return;
    }
    case NodeKind::Bin: {
      const auto sp = _doc.bin_span(n);
      _buf.write_bin(sp.data(), sp.size());
      return;
    }
    case NodeKind::Ext:
      buf_write_ext(_buf, n.ext_type, _doc.bin_span(n));
      return;
    case NodeKind::Array: {
      const std::uint32_t first = n.data.span_val.offset;
      const std::uint32_t count = n.data.span_val.count;
      _buf.write_array_header(count);
      for (std::uint32_t i = 0; i < count; ++i) {
        write_node_to_direct_buf(_doc, _doc.array_items[first + i], _buf);
      }
      return;
    }
    case NodeKind::Map: {
      const std::uint32_t first = n.data.span_val.offset;
      const std::uint32_t count = n.data.span_val.count;
      bool all_string_keys = true;
      std::size_t active_count = 0;
      for (std::uint32_t i = 0; i < count; ++i) {
        const auto& e = _doc.map_entries[first + i];
        if (_doc.node(e.val).kind == NodeKind::Undefined) continue;
        ++active_count;
        if (_doc.node(e.key).kind != NodeKind::Str) {
          all_string_keys = false;
        }
      }
      if (rec && all_string_keys) {
        _buf.write_record_prefix(active_count);
        for (std::uint32_t i = 0; i < count; ++i) {
          const auto& e = _doc.map_entries[first + i];
          if (_doc.node(e.val).kind == NodeKind::Undefined) continue;
          const auto ksv = _doc.str_view(_doc.node(e.key));
          _buf.write_str(ksv.data(), ksv.size());
        }
        for (std::uint32_t i = 0; i < count; ++i) {
          const auto& e = _doc.map_entries[first + i];
          if (_doc.node(e.val).kind == NodeKind::Undefined) continue;
          write_node_to_direct_buf(_doc, e.val, _buf);
        }
      } else {
        _buf.write_map_header(active_count);
        for (std::uint32_t i = 0; i < count; ++i) {
          const auto& e = _doc.map_entries[first + i];
          if (_doc.node(e.val).kind == NodeKind::Undefined) continue;
          write_node_to_direct_buf(_doc, e.key, _buf);
          write_node_to_direct_buf(_doc, e.val, _buf);
        }
      }
      return;
    }
  }
}

RFL_COLD void write_node_to_buf(const MsgPackDoc& _doc,
                                const std::uint32_t _idx,
                                std::vector<std::byte>& _out,
                                const WriteOptions& _opts) {
  DirectMsgPackBuf buf(_opts.msgpackr_records);
  write_node_to_direct_buf(_doc, _idx, buf);
  buf.append_to_vector(_out);
}

RFL_COLD Result<Generic> node_to_generic(const MsgPackDoc& _doc,
                                         const std::uint32_t _idx) noexcept {
  const auto& n = _doc.node(_idx);
  switch (n.kind) {
    case NodeKind::Nil:
    case NodeKind::Undefined:
      return Generic{};
    case NodeKind::Bool:
      return Generic(n.data.b_val);
    case NodeKind::Int:
      return Generic(n.data.i_val);
    case NodeKind::Uint:
      if (n.data.u_val <= static_cast<std::uint64_t>(
                              std::numeric_limits<std::int64_t>::max())) {
        return Generic(static_cast<std::int64_t>(n.data.u_val));
      }
      return error(
          "MessagePack uint64 value exceeds signed int64 range representable "
          "by rfl::Generic; use rfl::msgpack::Raw or a typed uint64_t field.");
    case NodeKind::Float32:
    case NodeKind::Float64:
      return Generic(n.data.d_val);
    case NodeKind::Str:
      return Generic(std::string(_doc.str_view(n)));
    case NodeKind::Bin:
      return error(
          "MessagePack binary payload cannot be represented losslessly in "
          "rfl::Generic; use rfl::msgpack::Raw or rfl::Bytestring.");
    case NodeKind::Ext:
      return error("Cannot convert MessagePack ext value to rfl::Generic.");
    case NodeKind::Array: {
      const std::uint32_t first = n.data.span_val.offset;
      const std::uint32_t count = n.data.span_val.count;
      Generic::Array arr;
      arr.reserve(count);
      for (std::uint32_t i = 0; i < count; ++i) {
        auto item = node_to_generic(_doc, _doc.array_items[first + i]);
        if (!item) return error(std::move(item).error());
        arr.push_back(std::move(*item));
      }
      return Generic(std::move(arr));
    }
    case NodeKind::Map: {
      const std::uint32_t first = n.data.span_val.offset;
      const std::uint32_t count = n.data.span_val.count;
      Generic::Object obj;
      for (std::uint32_t i = 0; i < count; ++i) {
        const auto& e = _doc.map_entries[first + i];
        if (_doc.node(e.val).kind == NodeKind::Undefined) continue;
        const auto& kn = _doc.node(e.key);
        if (kn.kind != NodeKind::Str) {
          return error(
              "Cannot convert MessagePack map with non-string key to "
              "rfl::Generic::Object.");
        }
        auto val = node_to_generic(_doc, e.val);
        if (!val) return error(std::move(val).error());
        obj[std::string(_doc.str_view(kn))] = std::move(*val);
      }
      return Generic(std::move(obj));
    }
  }
  return error("Unknown MessagePack node kind.");
}

}  // namespace rfl::msgpack::native::internal
