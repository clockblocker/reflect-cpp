#ifndef RFL_MSGPACK_INTERNAL_NATIVEMSGPACK_HPP_
#define RFL_MSGPACK_INTERNAL_NATIVEMSGPACK_HPP_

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
#include <type_traits>
#include <utility>
#include <vector>

#include "../../Generic.hpp"
#include "../../Result.hpp"
#include "../../always_false.hpp"
#include "../../concepts.hpp"
#include "../../internal/ptr_cast.hpp"

namespace rfl::msgpack::native {

/// Options controlling native zero-dependency MessagePack decoding.
struct ReadOptions {
  /// Maximum allowed container nesting depth (arrays, maps, records).
  int max_depth = 128;

  /// When true, decode `msgpackr` record extensions (`0xd4 0x72 <id>` /
  /// `0xd5 0x72 <id> <hi>` and single-byte `0x40..0x7f` record references).
  bool allow_msgpackr_records = true;

  /// When true, decode `msgpackr` / `notepack` `undefined` (`fixext1(0, 0)` =
  /// `0xd4 0x00 0x00`) as an omitted/empty value.
  bool allow_msgpackr_undefined = true;

  /// When true, validate all MessagePack strings (including map keys and
  /// ignored/unknown fields) as strict RFC 3629 UTF-8.
  bool validate_utf8 = false;

  /// When true, reject IEEE 754 `NaN` and `+/-Infinity` in `float32`/`float64`
  /// values anywhere in the document (including ignored/unknown fields).
  bool reject_non_finite_floats = false;

  /// When true, reject MessagePack `bin8`/`bin16`/`bin32` payloads anywhere in
  /// the document.
  bool reject_binary = false;

  /// When true, reject MessagePack `ext`/`fixext` values anywhere in the
  /// document (except `msgpackr` records/undefined when
  /// `allow_msgpackr_records` is true).
  bool reject_ext = false;

  /// When true, require every key in every MessagePack map (including
  /// ignored/unknown sub-objects) to be a string.
  bool require_string_map_keys = false;

  /// Preset enforcing the strict JSON-compatible MessagePack value subset
  /// recursively across the entire document (standard maps, string keys, valid
  /// UTF-8, finite floats, no `bin`/`ext`, no `msgpackr` extensions).
  static constexpr ReadOptions json_compatible(
      const int _max_depth = 128) noexcept {
    ReadOptions opts{};
    opts.max_depth = _max_depth;
    opts.allow_msgpackr_records = false;
    opts.allow_msgpackr_undefined = false;
    opts.validate_utf8 = true;
    opts.reject_non_finite_floats = true;
    opts.reject_binary = true;
    opts.reject_ext = true;
    opts.require_string_map_keys = true;
    return opts;
  }
};

/// Options controlling native zero-dependency MessagePack encoding.
struct WriteOptions {
  /// When true, encode objects/maps recursively as self-contained `msgpackr`
  /// record definitions (`0xd4 0x72 0x40` + key array + values) and encode
  /// integers in `[64, 127]` using `uint8` (`0xcc <u8>`) so `msgpackr`
  /// unpackers configured with `useRecords: true` (and `mapsAsObjects: false`)
  /// decode objects as plain JavaScript objects rather than `Map` instances.
  /// When false (default), emit standard compact RFC MessagePack maps/integers.
  bool msgpackr_records = false;
};

/// Outcome of scanning a byte buffer for one complete MessagePack value frame.
struct FrameScanResult {
  enum class Status : std::uint8_t {
    Complete,
    Incomplete,
    Malformed,
  };

  Status status = Status::Incomplete;
  std::size_t frame_length = 0;
  bool used_records = false;
  std::string error_message{};
};

namespace internal {

inline std::uint8_t u8_at(const std::span<const std::byte> _buf,
                          const std::size_t _pos) noexcept {
  return std::to_integer<std::uint8_t>(_buf[_pos]);
}

/// Validates strict RFC 3629 UTF-8 (rejects overlong sequences, UTF-16
/// surrogates U+D800..U+DFFF, code points > U+10FFFF, and truncated sequences).
inline bool is_valid_utf8(const std::span<const std::byte> _bytes) noexcept {
  const std::size_t n = _bytes.size();
  std::size_t i = 0;
  while (i < n) {
    const std::uint8_t c0 = u8_at(_bytes, i);
    if (c0 <= 0x7fU) {
      ++i;
      continue;
    }
    if (c0 >= 0xc2U && c0 <= 0xdfU) {
      if (i + 1U >= n) return false;
      const std::uint8_t c1 = u8_at(_bytes, i + 1U);
      if ((c1 & 0xc0U) != 0x80U) return false;
      i += 2U;
      continue;
    }
    if (c0 >= 0xe0U && c0 <= 0xefU) {
      if (i + 2U >= n) return false;
      const std::uint8_t c1 = u8_at(_bytes, i + 1U);
      const std::uint8_t c2 = u8_at(_bytes, i + 2U);
      if ((c1 & 0xc0U) != 0x80U || (c2 & 0xc0U) != 0x80U) return false;
      if (c0 == 0xe0U && c1 < 0xa0U) return false;  // overlong
      if (c0 == 0xedU && c1 >= 0xa0U) return false;  // UTF-16 surrogate
      i += 3U;
      continue;
    }
    if (c0 >= 0xf0U && c0 <= 0xf4U) {
      if (i + 3U >= n) return false;
      const std::uint8_t c1 = u8_at(_bytes, i + 1U);
      const std::uint8_t c2 = u8_at(_bytes, i + 2U);
      const std::uint8_t c3 = u8_at(_bytes, i + 3U);
      if ((c1 & 0xc0U) != 0x80U || (c2 & 0xc0U) != 0x80U ||
          (c3 & 0xc0U) != 0x80U) {
        return false;
      }
      if (c0 == 0xf0U && c1 < 0x90U) return false;  // overlong
      if (c0 == 0xf4U && c1 > 0x8fU) return false;  // > U+10FFFF
      i += 4U;
      continue;
    }
    return false;
  }
  return true;
}

inline std::uint16_t read_be16(const std::span<const std::byte> _buf,
                               const std::size_t _pos) noexcept {
  return static_cast<std::uint16_t>(
      (static_cast<std::uint16_t>(u8_at(_buf, _pos)) << 8U) |
      static_cast<std::uint16_t>(u8_at(_buf, _pos + 1)));
}

inline std::uint32_t read_be32(const std::span<const std::byte> _buf,
                               const std::size_t _pos) noexcept {
  return (static_cast<std::uint32_t>(u8_at(_buf, _pos)) << 24U) |
         (static_cast<std::uint32_t>(u8_at(_buf, _pos + 1)) << 16U) |
         (static_cast<std::uint32_t>(u8_at(_buf, _pos + 2)) << 8U) |
         static_cast<std::uint32_t>(u8_at(_buf, _pos + 3));
}

inline std::uint64_t read_be64(const std::span<const std::byte> _buf,
                               const std::size_t _pos) noexcept {
  return (static_cast<std::uint64_t>(read_be32(_buf, _pos)) << 32U) |
         static_cast<std::uint64_t>(read_be32(_buf, _pos + 4));
}

inline void push_u8(std::vector<std::byte>& _out,
                    const std::uint8_t _v) {
  _out.push_back(static_cast<std::byte>(_v));
}

inline void push_be16(std::vector<std::byte>& _out,
                      const std::uint16_t _v) {
  _out.push_back(static_cast<std::byte>((_v >> 8U) & 0xffU));
  _out.push_back(static_cast<std::byte>(_v & 0xffU));
}

inline void push_be32(std::vector<std::byte>& _out,
                      const std::uint32_t _v) {
  _out.push_back(static_cast<std::byte>((_v >> 24U) & 0xffU));
  _out.push_back(static_cast<std::byte>((_v >> 16U) & 0xffU));
  _out.push_back(static_cast<std::byte>((_v >> 8U) & 0xffU));
  _out.push_back(static_cast<std::byte>(_v & 0xffU));
}

inline void push_be64(std::vector<std::byte>& _out,
                      const std::uint64_t _v) {
  push_be32(_out, static_cast<std::uint32_t>((_v >> 32U) & 0xffffffffULL));
  push_be32(_out, static_cast<std::uint32_t>(_v & 0xffffffffULL));
}

inline void push_bytes(std::vector<std::byte>& _out, const void* _ptr,
                       const std::size_t _len) {
  if (_len == 0) return;
  const auto* src = static_cast<const std::byte*>(_ptr);
  _out.insert(_out.end(), src, src + _len);
}

inline void encode_nil(std::vector<std::byte>& _out) { push_u8(_out, 0xc0U); }

inline void encode_bool(std::vector<std::byte>& _out, const bool _v) {
  push_u8(_out, _v ? 0xc3U : 0xc2U);
}

inline void encode_uint(std::vector<std::byte>& _out, const std::uint64_t _v,
                        const bool _avoid_record_fixints) {
  if (_v <= 0x3fULL) {
    push_u8(_out, static_cast<std::uint8_t>(_v));
  } else if (_v <= 0x7fULL) {
    if (!_avoid_record_fixints) {
      push_u8(_out, static_cast<std::uint8_t>(_v));
    } else {
      push_u8(_out, 0xccU);
      push_u8(_out, static_cast<std::uint8_t>(_v));
    }
  } else if (_v <= 0xffULL) {
    push_u8(_out, 0xccU);
    push_u8(_out, static_cast<std::uint8_t>(_v));
  } else if (_v <= 0xffffULL) {
    push_u8(_out, 0xcdU);
    push_be16(_out, static_cast<std::uint16_t>(_v));
  } else if (_v <= 0xffffffffULL) {
    push_u8(_out, 0xceU);
    push_be32(_out, static_cast<std::uint32_t>(_v));
  } else {
    push_u8(_out, 0xcfU);
    push_be64(_out, _v);
  }
}

inline void encode_int(std::vector<std::byte>& _out, const std::int64_t _v,
                       const bool _avoid_record_fixints) {
  if (_v >= 0) {
    encode_uint(_out, static_cast<std::uint64_t>(_v), _avoid_record_fixints);
  } else if (_v >= -32) {
    push_u8(_out, static_cast<std::uint8_t>(static_cast<std::int8_t>(_v)));
  } else if (_v >= -128) {
    push_u8(_out, 0xd0U);
    push_u8(_out, static_cast<std::uint8_t>(static_cast<std::int8_t>(_v)));
  } else if (_v >= -32768) {
    push_u8(_out, 0xd1U);
    push_be16(_out, static_cast<std::uint16_t>(static_cast<std::int16_t>(_v)));
  } else if (_v >= std::numeric_limits<std::int32_t>::min()) {
    push_u8(_out, 0xd2U);
    push_be32(_out, static_cast<std::uint32_t>(static_cast<std::int32_t>(_v)));
  } else {
    push_u8(_out, 0xd3U);
    push_be64(_out, static_cast<std::uint64_t>(_v));
  }
}

inline void encode_float32(std::vector<std::byte>& _out, const float _v) {
  push_u8(_out, 0xcaU);
  push_be32(_out, std::bit_cast<std::uint32_t>(_v));
}

inline void encode_float64(std::vector<std::byte>& _out, const double _v) {
  push_u8(_out, 0xcbU);
  push_be64(_out, std::bit_cast<std::uint64_t>(_v));
}

inline void encode_str(std::vector<std::byte>& _out,
                       const std::string_view _s) {
  const std::size_t n = _s.size();
  if (n <= 31U) {
    push_u8(_out, static_cast<std::uint8_t>(0xa0U | n));
  } else if (n <= 0xffU) {
    push_u8(_out, 0xd9U);
    push_u8(_out, static_cast<std::uint8_t>(n));
  } else if (n <= 0xffffU) {
    push_u8(_out, 0xdaU);
    push_be16(_out, static_cast<std::uint16_t>(n));
  } else {
    push_u8(_out, 0xdbU);
    push_be32(_out, static_cast<std::uint32_t>(n));
  }
  push_bytes(_out, _s.data(), n);
}

inline void encode_bin(std::vector<std::byte>& _out, const void* _ptr,
                       const std::size_t _n) {
  if (_n <= 0xffU) {
    push_u8(_out, 0xc4U);
    push_u8(_out, static_cast<std::uint8_t>(_n));
  } else if (_n <= 0xffffU) {
    push_u8(_out, 0xc5U);
    push_be16(_out, static_cast<std::uint16_t>(_n));
  } else {
    push_u8(_out, 0xc6U);
    push_be32(_out, static_cast<std::uint32_t>(_n));
  }
  push_bytes(_out, _ptr, _n);
}

inline void encode_array_header(std::vector<std::byte>& _out,
                                const std::size_t _n) {
  if (_n <= 15U) {
    push_u8(_out, static_cast<std::uint8_t>(0x90U | _n));
  } else if (_n <= 0xffffU) {
    push_u8(_out, 0xdcU);
    push_be16(_out, static_cast<std::uint16_t>(_n));
  } else {
    push_u8(_out, 0xddU);
    push_be32(_out, static_cast<std::uint32_t>(_n));
  }
}

inline void encode_map_header(std::vector<std::byte>& _out,
                              const std::size_t _n) {
  if (_n <= 15U) {
    push_u8(_out, static_cast<std::uint8_t>(0x80U | _n));
  } else if (_n <= 0xffffU) {
    push_u8(_out, 0xdeU);
    push_be16(_out, static_cast<std::uint16_t>(_n));
  } else {
    push_u8(_out, 0xdfU);
    push_be32(_out, static_cast<std::uint32_t>(_n));
  }
}

inline void encode_ext(std::vector<std::byte>& _out, const std::int8_t _type,
                       const std::span<const std::byte> _data) {
  const std::size_t n = _data.size();
  const auto t = static_cast<std::uint8_t>(_type);
  if (n == 1U) {
    push_u8(_out, 0xd4U);
    push_u8(_out, t);
  } else if (n == 2U) {
    push_u8(_out, 0xd5U);
    push_u8(_out, t);
  } else if (n == 4U) {
    push_u8(_out, 0xd6U);
    push_u8(_out, t);
  } else if (n == 8U) {
    push_u8(_out, 0xd7U);
    push_u8(_out, t);
  } else if (n == 16U) {
    push_u8(_out, 0xd8U);
    push_u8(_out, t);
  } else if (n <= 0xffU) {
    push_u8(_out, 0xc7U);
    push_u8(_out, static_cast<std::uint8_t>(n));
    push_u8(_out, t);
  } else if (n <= 0xffffU) {
    push_u8(_out, 0xc8U);
    push_be16(_out, static_cast<std::uint16_t>(n));
    push_u8(_out, t);
  } else {
    push_u8(_out, 0xc9U);
    push_be32(_out, static_cast<std::uint32_t>(n));
    push_u8(_out, t);
  }
  push_bytes(_out, _data.data(), n);
}

inline void encode_record_prefix(std::vector<std::byte>& _out,
                                 const std::size_t _field_count) {
  push_u8(_out, 0xd4U);
  push_u8(_out, 0x72U);
  push_u8(_out, 0x40U);
  encode_array_header(_out, _field_count);
}

// ---------------------------------------------------------------------------
// Iterative Zero-Allocation Frame Boundary Scanner
// ---------------------------------------------------------------------------

inline FrameScanResult::Status scan_str_header(
    const std::span<const std::byte> _buf, std::size_t& _pos,
    std::size_t& _out_len, std::string& _err) {
  if (_pos >= _buf.size()) return FrameScanResult::Status::Incomplete;
  const std::uint8_t b = u8_at(_buf, _pos);
  if ((b & 0xe0U) == 0xa0U) {
    ++_pos;
    _out_len = b & 0x1fU;
    return FrameScanResult::Status::Complete;
  }
  if (b == 0xd9U) {
    if (_buf.size() - _pos < 2U) return FrameScanResult::Status::Incomplete;
    _out_len = u8_at(_buf, _pos + 1);
    _pos += 2U;
    return FrameScanResult::Status::Complete;
  }
  if (b == 0xdaU) {
    if (_buf.size() - _pos < 3U) return FrameScanResult::Status::Incomplete;
    _out_len = read_be16(_buf, _pos + 1);
    _pos += 3U;
    return FrameScanResult::Status::Complete;
  }
  if (b == 0xdbU) {
    if (_buf.size() - _pos < 5U) return FrameScanResult::Status::Incomplete;
    _out_len = read_be32(_buf, _pos + 1);
    _pos += 5U;
    return FrameScanResult::Status::Complete;
  }
  _err = "Expected MessagePack string in record definition key array";
  return FrameScanResult::Status::Malformed;
}

inline FrameScanResult::Status scan_array_header(
    const std::span<const std::byte> _buf, std::size_t& _pos,
    std::uint32_t& _out_count, std::string& _err) {
  if (_pos >= _buf.size()) return FrameScanResult::Status::Incomplete;
  const std::uint8_t b = u8_at(_buf, _pos);
  if ((b & 0xf0U) == 0x90U) {
    ++_pos;
    _out_count = b & 0x0fU;
    return FrameScanResult::Status::Complete;
  }
  if (b == 0xdcU) {
    if (_buf.size() - _pos < 3U) return FrameScanResult::Status::Incomplete;
    _out_count = read_be16(_buf, _pos + 1);
    _pos += 3U;
    return FrameScanResult::Status::Complete;
  }
  if (b == 0xddU) {
    if (_buf.size() - _pos < 5U) return FrameScanResult::Status::Incomplete;
    _out_count = read_be32(_buf, _pos + 1);
    _pos += 5U;
    return FrameScanResult::Status::Complete;
  }
  _err = "Expected MessagePack array of field names after msgpackr record tag";
  return FrameScanResult::Status::Malformed;
}

/// Scans `_buf` iteratively for a single complete MessagePack value frame
/// starting at offset 0. Performs zero recursion and validates depth, reserved
/// bytes (`0xc1`), and `msgpackr` record schemas.
inline FrameScanResult scan_frame_impl(const std::span<const std::byte> _buf,
                                       const ReadOptions& _opts) {
  FrameScanResult res{};
  if (_buf.empty()) {
    res.status = FrameScanResult::Status::Incomplete;
    return res;
  }
  const int max_depth = std::max(1, _opts.max_depth);

  // Stack of remaining value items at each container nesting level.
  // Level 0 starts with 1 (the root value).
  std::vector<std::uint64_t> remaining;
  remaining.reserve(16);
  remaining.push_back(1ULL);

  // Per-frame msgpackr record field counts (-1 = unset).
  std::array<std::int32_t, 64> rec_counts{};
  rec_counts.fill(-1);
  std::array<bool, 64> rec_extended{};
  rec_extended.fill(false);
  std::vector<std::pair<std::uint16_t, std::int32_t>> ext_rec_counts;

  std::size_t pos = 0;

  auto enter_container = [&](const std::uint64_t _items) -> bool {
    if (static_cast<int>(remaining.size()) > max_depth) {
      res.status = FrameScanResult::Status::Malformed;
      res.error_message = "Maximum MessagePack nesting depth exceeded";
      return false;
    }
    if (_items > 0ULL) {
      remaining.push_back(_items);
    }
    return true;
  };

  auto skip_record_keys = [&](std::uint32_t& _out_count) -> FrameScanResult::Status {
    const auto arr_st =
        scan_array_header(_buf, pos, _out_count, res.error_message);
    if (arr_st != FrameScanResult::Status::Complete) return arr_st;
    for (std::uint32_t i = 0; i < _out_count; ++i) {
      std::size_t slen = 0;
      const auto str_st = scan_str_header(_buf, pos, slen, res.error_message);
      if (str_st != FrameScanResult::Status::Complete) return str_st;
      if (_buf.size() - pos < slen) {
        return FrameScanResult::Status::Incomplete;
      }
      pos += slen;
    }
    return FrameScanResult::Status::Complete;
  };

  while (!remaining.empty()) {
    if (pos >= _buf.size()) {
      res.status = FrameScanResult::Status::Incomplete;
      return res;
    }

    // Consume one item slot from current container before potentially pushing
    // a child container.
    --remaining.back();
    const std::uint8_t b = u8_at(_buf, pos++);

    if (b <= 0x7fU) {
      if (_opts.allow_msgpackr_records && b >= 0x40U) {
        const std::uint8_t id = static_cast<std::uint8_t>(b & 0x3fU);
        if (rec_extended[id]) {
          if (pos >= _buf.size()) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint8_t hi = u8_at(_buf, pos++);
          const std::uint16_t key =
              static_cast<std::uint16_t>((static_cast<std::uint16_t>(hi) << 6U) |
                                         id);
          std::int32_t count = -1;
          for (const auto& kv : ext_rec_counts) {
            if (kv.first == key) {
              count = kv.second;
              break;
            }
          }
          if (count < 0) {
            res.status = FrameScanResult::Status::Malformed;
            res.error_message = "Unknown extended msgpackr record reference";
            return res;
          }
          if (!enter_container(static_cast<std::uint64_t>(count))) return res;
        } else if (rec_counts[id] >= 0) {
          if (!enter_container(static_cast<std::uint64_t>(rec_counts[id]))) {
            return res;
          }
        }
      }
    } else if (b <= 0x8fU) {
      const std::uint64_t count = static_cast<std::uint64_t>(b & 0x0fU);
      if (!enter_container(count * 2ULL)) return res;
    } else if (b <= 0x9fU) {
      const std::uint64_t count = static_cast<std::uint64_t>(b & 0x0fU);
      if (!enter_container(count)) return res;
    } else if (b <= 0xbfU) {
      const std::size_t len = static_cast<std::size_t>(b & 0x1fU);
      if (_buf.size() - pos < len) {
        res.status = FrameScanResult::Status::Incomplete;
        return res;
      }
      pos += len;
    } else if (b >= 0xe0U) {
      // Negative fixint.
    } else {
      switch (b) {
        case 0xc0U:  // nil
        case 0xc2U:  // false
        case 0xc3U:  // true
          break;
        case 0xc1U:
          res.status = FrameScanResult::Status::Malformed;
          res.error_message = "Reserved MessagePack byte 0xc1";
          return res;
        case 0xc4U:  // bin 8
        case 0xd9U:  // str 8
        {
          if (_buf.size() - pos < 1U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::size_t len = u8_at(_buf, pos++);
          if (_buf.size() - pos < len) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += len;
          break;
        }
        case 0xc5U:  // bin 16
        case 0xdaU:  // str 16
        {
          if (_buf.size() - pos < 2U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::size_t len = read_be16(_buf, pos);
          pos += 2U;
          if (_buf.size() - pos < len) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += len;
          break;
        }
        case 0xc6U:  // bin 32
        case 0xdbU:  // str 32
        {
          if (_buf.size() - pos < 4U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::size_t len = read_be32(_buf, pos);
          pos += 4U;
          if (_buf.size() - pos < len) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += len;
          break;
        }
        case 0xc7U:  // ext 8
        {
          if (_buf.size() - pos < 2U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::size_t len = u8_at(_buf, pos);
          pos += 2U;  // len + type
          if (_buf.size() - pos < len) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += len;
          break;
        }
        case 0xc8U:  // ext 16
        {
          if (_buf.size() - pos < 3U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::size_t len = read_be16(_buf, pos);
          pos += 3U;  // len(2) + type(1)
          if (_buf.size() - pos < len) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += len;
          break;
        }
        case 0xc9U:  // ext 32
        {
          if (_buf.size() - pos < 5U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::size_t len = read_be32(_buf, pos);
          pos += 5U;  // len(4) + type(1)
          if (_buf.size() - pos < len) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += len;
          break;
        }
        case 0xcaU:  // float 32
        case 0xceU:  // uint 32
        case 0xd2U:  // int 32
          if (_buf.size() - pos < 4U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 4U;
          break;
        case 0xcbU:  // float 64
        case 0xcfU:  // uint 64
        case 0xd3U:  // int 64
          if (_buf.size() - pos < 8U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 8U;
          break;
        case 0xccU:  // uint 8
        case 0xd0U:  // int 8
          if (_buf.size() - pos < 1U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 1U;
          break;
        case 0xcdU:  // uint 16
        case 0xd1U:  // int 16
          if (_buf.size() - pos < 2U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 2U;
          break;
        case 0xd4U:  // fixext 1
        {
          if (_buf.size() - pos < 2U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint8_t ext_type = u8_at(_buf, pos);
          const std::uint8_t data0 = u8_at(_buf, pos + 1);
          pos += 2U;
          if (_opts.allow_msgpackr_records && ext_type == 0x72U) {
            res.used_records = true;
            std::uint32_t key_count = 0;
            const auto st = skip_record_keys(key_count);
            if (st != FrameScanResult::Status::Complete) {
              res.status = st;
              return res;
            }
            const std::uint8_t id = static_cast<std::uint8_t>(data0 & 0x3fU);
            rec_counts[id] = static_cast<std::int32_t>(key_count);
            rec_extended[id] = false;
            if (!enter_container(static_cast<std::uint64_t>(key_count))) {
              return res;
            }
          }
          break;
        }
        case 0xd5U:  // fixext 2
        {
          if (_buf.size() - pos < 3U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint8_t ext_type = u8_at(_buf, pos);
          const std::uint8_t data0 = u8_at(_buf, pos + 1);
          const std::uint8_t data1 = u8_at(_buf, pos + 2);
          pos += 3U;
          if (_opts.allow_msgpackr_records && ext_type == 0x72U) {
            res.used_records = true;
            std::uint32_t key_count = 0;
            const auto st = skip_record_keys(key_count);
            if (st != FrameScanResult::Status::Complete) {
              res.status = st;
              return res;
            }
            const std::uint8_t id = static_cast<std::uint8_t>(data0 & 0x3fU);
            rec_extended[id] = true;
            const std::uint16_t key =
                static_cast<std::uint16_t>((static_cast<std::uint16_t>(data1)
                                            << 6U) |
                                           id);
            bool updated = false;
            for (auto& kv : ext_rec_counts) {
              if (kv.first == key) {
                kv.second = static_cast<std::int32_t>(key_count);
                updated = true;
                break;
              }
            }
            if (!updated) {
              ext_rec_counts.emplace_back(
                  key, static_cast<std::int32_t>(key_count));
            }
            if (!enter_container(static_cast<std::uint64_t>(key_count))) {
              return res;
            }
          }
          break;
        }
        case 0xd6U:  // fixext 4
          if (_buf.size() - pos < 5U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 5U;
          break;
        case 0xd7U:  // fixext 8
          if (_buf.size() - pos < 9U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 9U;
          break;
        case 0xd8U:  // fixext 16
          if (_buf.size() - pos < 17U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 17U;
          break;
        case 0xdcU:  // array 16
        {
          if (_buf.size() - pos < 2U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint64_t count = read_be16(_buf, pos);
          pos += 2U;
          if (!enter_container(count)) return res;
          break;
        }
        case 0xddU:  // array 32
        {
          if (_buf.size() - pos < 4U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint64_t count = read_be32(_buf, pos);
          pos += 4U;
          if (!enter_container(count)) return res;
          break;
        }
        case 0xdeU:  // map 16
        {
          if (_buf.size() - pos < 2U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint64_t count = read_be16(_buf, pos);
          pos += 2U;
          if (!enter_container(count * 2ULL)) return res;
          break;
        }
        case 0xdfU:  // map 32
        {
          if (_buf.size() - pos < 4U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint64_t count = read_be32(_buf, pos);
          pos += 4U;
          if (!enter_container(count * 2ULL)) return res;
          break;
        }
        default:
          res.status = FrameScanResult::Status::Malformed;
          res.error_message = "Unknown MessagePack token";
          return res;
      }
    }

    while (!remaining.empty() && remaining.back() == 0ULL) {
      remaining.pop_back();
    }
  }

  res.status = FrameScanResult::Status::Complete;
  res.frame_length = pos;
  return res;
}

// ---------------------------------------------------------------------------
// Arena-Allocated MessagePack DOM
// ---------------------------------------------------------------------------

enum class NodeKind : std::uint8_t {
  Nil,
  Undefined,
  Bool,
  Int,
  Uint,
  Float32,
  Float64,
  Str,
  Bin,
  Array,
  Map,
  Ext,
};

struct MapEntry {
  std::uint32_t key = 0;
  std::uint32_t val = 0;
};

struct MsgPackNode {
  NodeKind kind = NodeKind::Nil;
  std::int8_t ext_type = 0;
  std::uint32_t raw_offset = 0;
  std::uint32_t raw_length = 0;
  union {
    bool b_val;
    std::int64_t i_val;
    std::uint64_t u_val;
    double d_val;
    struct {
      std::uint32_t offset;
      std::uint32_t count;
    } span_val;
  } data{.u_val = 0};
};

struct MsgPackDoc {
  std::span<const std::byte> source{};
  std::vector<MsgPackNode> nodes{};
  std::vector<std::uint32_t> array_items{};
  std::vector<MapEntry> map_entries{};
  std::vector<std::uint32_t> record_key_pool{};
  bool used_records = false;
  std::uint32_t root = 0;

  const MsgPackNode& node(const std::uint32_t _idx) const noexcept {
    return nodes[_idx];
  }

  std::string_view str_view(const MsgPackNode& _n) const noexcept {
    return std::string_view(
        reinterpret_cast<const char*>(source.data() + _n.data.span_val.offset),
        _n.data.span_val.count);
  }

  std::span<const std::byte> bin_span(const MsgPackNode& _n) const noexcept {
    return source.subspan(_n.data.span_val.offset, _n.data.span_val.count);
  }

  std::span<const std::byte> raw_slice(const MsgPackNode& _n) const noexcept {
    return source.subspan(_n.raw_offset, _n.raw_length);
  }

  std::optional<std::uint32_t> map_find(
      const std::uint32_t _map_idx,
      const std::string_view _key) const noexcept {
    const auto& n = nodes[_map_idx];
    if (n.kind != NodeKind::Map) return std::nullopt;
    const std::uint32_t first = n.data.span_val.offset;
    const std::uint32_t end = first + n.data.span_val.count;
    for (std::uint32_t i = first; i < end; ++i) {
      const auto& entry = map_entries[i];
      const auto& kn = nodes[entry.key];
      if (kn.kind == NodeKind::Str && str_view(kn) == _key) {
        return entry.val;
      }
    }
    return std::nullopt;
  }
};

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

  std::optional<Error> parse_str_node(std::uint32_t& _out_idx) {
    if (pos >= buf.size()) {
      return Error("Unexpected end of MessagePack input while reading string");
    }
    const std::size_t start = pos;
    std::size_t len = 0;
    std::string err;
    const auto st = scan_str_header(buf, pos, len, err);
    if (st == FrameScanResult::Status::Incomplete) {
      return Error("Unexpected end of MessagePack input while reading string");
    }
    if (st != FrameScanResult::Status::Complete) {
      return Error(std::move(err));
    }
    if (buf.size() - pos < len) {
      return Error("Truncated MessagePack string payload");
    }
    const std::size_t data_off = pos;
    if (opts.validate_utf8 && !is_valid_utf8(buf.subspan(data_off, len))) {
      return Error("Invalid UTF-8 in MessagePack string");
    }
    pos += len;
    MsgPackNode node{};
    node.kind = NodeKind::Str;
    node.raw_offset = static_cast<std::uint32_t>(start);
    node.raw_length = static_cast<std::uint32_t>(pos - start);
    node.data.span_val = {static_cast<std::uint32_t>(data_off),
                          static_cast<std::uint32_t>(len)};
    _out_idx = static_cast<std::uint32_t>(doc->nodes.size());
    doc->nodes.push_back(node);
    return std::nullopt;
  }

  std::optional<Error> parse_record_keys(std::uint32_t& _out_pool_off,
                                         std::uint32_t& _out_count) {
    std::uint32_t count = 0;
    std::string err;
    const auto st = scan_array_header(buf, pos, count, err);
    if (st == FrameScanResult::Status::Incomplete) {
      return Error(
          "Unexpected end of MessagePack input while reading record keys");
    }
    if (st != FrameScanResult::Status::Complete) {
      return Error(std::move(err));
    }
    if (count > buf.size() - pos) {
      return Error("MessagePack record key count exceeds remaining input size");
    }
    std::vector<std::uint32_t> key_indices;
    key_indices.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
      std::uint32_t kidx = 0;
      if (auto kerr = parse_str_node(kidx)) return kerr;
      key_indices.push_back(kidx);
    }
    _out_pool_off = static_cast<std::uint32_t>(doc->record_key_pool.size());
    _out_count = count;
    doc->record_key_pool.insert(doc->record_key_pool.end(), key_indices.begin(),
                                key_indices.end());
    return std::nullopt;
  }

  std::optional<Error> parse_record_values(const std::size_t _start_off,
                                           const std::uint32_t _key_off,
                                           const std::uint32_t _key_count,
                                           const int _depth,
                                           std::uint32_t& _out_idx) {
    if (_depth >= opts.max_depth) {
      return Error("Maximum MessagePack nesting depth exceeded");
    }
    if (_key_count > buf.size() - pos) {
      return Error("Truncated MessagePack record values");
    }
    std::vector<MapEntry> entries;
    entries.reserve(_key_count);
    for (std::uint32_t i = 0; i < _key_count; ++i) {
      std::uint32_t vidx = 0;
      if (auto verr = parse_node(_depth + 1, vidx)) return verr;
      entries.push_back(
          MapEntry{doc->record_key_pool[_key_off + i], vidx});
    }
    const std::uint32_t map_off =
        static_cast<std::uint32_t>(doc->map_entries.size());
    doc->map_entries.insert(doc->map_entries.end(), entries.begin(),
                            entries.end());
    MsgPackNode node{};
    node.kind = NodeKind::Map;
    node.raw_offset = static_cast<std::uint32_t>(_start_off);
    node.raw_length = static_cast<std::uint32_t>(pos - _start_off);
    node.data.span_val = {map_off, _key_count};
    _out_idx = static_cast<std::uint32_t>(doc->nodes.size());
    doc->nodes.push_back(node);
    return std::nullopt;
  }

  std::optional<Error> parse_array(const std::size_t _start_off,
                                   const std::uint32_t _count, const int _depth,
                                   std::uint32_t& _out_idx) {
    if (_depth >= opts.max_depth) {
      return Error("Maximum MessagePack nesting depth exceeded");
    }
    if (_count > buf.size() - pos) {
      return Error("MessagePack array size exceeds remaining input bytes");
    }
    std::vector<std::uint32_t> items;
    items.reserve(_count);
    for (std::uint32_t i = 0; i < _count; ++i) {
      std::uint32_t item_idx = 0;
      if (auto err = parse_node(_depth + 1, item_idx)) return err;
      items.push_back(item_idx);
    }
    const std::uint32_t off =
        static_cast<std::uint32_t>(doc->array_items.size());
    doc->array_items.insert(doc->array_items.end(), items.begin(), items.end());
    MsgPackNode node{};
    node.kind = NodeKind::Array;
    node.raw_offset = static_cast<std::uint32_t>(_start_off);
    node.raw_length = static_cast<std::uint32_t>(pos - _start_off);
    node.data.span_val = {off, _count};
    _out_idx = static_cast<std::uint32_t>(doc->nodes.size());
    doc->nodes.push_back(node);
    return std::nullopt;
  }

  std::optional<Error> parse_map(const std::size_t _start_off,
                                 const std::uint32_t _count, const int _depth,
                                 std::uint32_t& _out_idx) {
    if (_depth >= opts.max_depth) {
      return Error("Maximum MessagePack nesting depth exceeded");
    }
    if (_count > (buf.size() - pos) / 2U) {
      return Error("MessagePack map size exceeds remaining input bytes");
    }
    std::vector<MapEntry> entries;
    entries.reserve(_count);
    for (std::uint32_t i = 0; i < _count; ++i) {
      std::uint32_t kidx = 0;
      std::uint32_t vidx = 0;
      if (auto err = parse_node(_depth + 1, kidx)) return err;
      if (opts.require_string_map_keys &&
          doc->node(kidx).kind != NodeKind::Str) {
        return Error("Non-string key in MessagePack map");
      }
      if (auto err = parse_node(_depth + 1, vidx)) return err;
      entries.push_back(MapEntry{kidx, vidx});
    }
    const std::uint32_t off =
        static_cast<std::uint32_t>(doc->map_entries.size());
    doc->map_entries.insert(doc->map_entries.end(), entries.begin(),
                            entries.end());
    MsgPackNode node{};
    node.kind = NodeKind::Map;
    node.raw_offset = static_cast<std::uint32_t>(_start_off);
    node.raw_length = static_cast<std::uint32_t>(pos - _start_off);
    node.data.span_val = {off, _count};
    _out_idx = static_cast<std::uint32_t>(doc->nodes.size());
    doc->nodes.push_back(node);
    return std::nullopt;
  }

  std::optional<Error> parse_node(const int _depth, std::uint32_t& _out_idx) {
    if (pos >= buf.size()) {
      return Error("Unexpected end of MessagePack input");
    }
    const std::size_t start = pos;
    const std::uint8_t b = u8_at(buf, pos++);

    auto push_leaf = [&](MsgPackNode _node) {
      _node.raw_offset = static_cast<std::uint32_t>(start);
      _node.raw_length = static_cast<std::uint32_t>(pos - start);
      _out_idx = static_cast<std::uint32_t>(doc->nodes.size());
      doc->nodes.push_back(_node);
    };

    if (b <= 0x7fU) {
      if (opts.allow_msgpackr_records && b >= 0x40U) {
        const std::uint8_t id = static_cast<std::uint8_t>(b & 0x3fU);
        const auto& rec = records[id];
        if (rec.extended) {
          if (pos >= buf.size()) {
            return Error("Truncated extended msgpackr record reference");
          }
          const std::uint8_t hi = u8_at(buf, pos++);
          const std::uint16_t key =
              static_cast<std::uint16_t>((static_cast<std::uint16_t>(hi) << 6U) |
                                         id);
          for (const auto& kv : ext_records) {
            if (kv.first == key && kv.second.valid) {
              return parse_record_values(start, kv.second.key_offset,
                                         kv.second.key_count, _depth, _out_idx);
            }
          }
          return Error("Unknown extended msgpackr record reference");
        }
        if (rec.valid) {
          return parse_record_values(start, rec.key_offset, rec.key_count,
                                     _depth, _out_idx);
        }
      }
      MsgPackNode n{};
      n.kind = NodeKind::Uint;
      n.data.u_val = b;
      push_leaf(n);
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
        return Error("Truncated MessagePack fixstr");
      }
      const std::uint32_t off = static_cast<std::uint32_t>(pos);
      if (opts.validate_utf8 && !is_valid_utf8(buf.subspan(off, len))) {
        return Error("Invalid UTF-8 in MessagePack string");
      }
      pos += len;
      MsgPackNode n{};
      n.kind = NodeKind::Str;
      n.data.span_val = {off, len};
      push_leaf(n);
      return std::nullopt;
    }
    if (b >= 0xe0U) {
      MsgPackNode n{};
      n.kind = NodeKind::Int;
      n.data.i_val = static_cast<std::int8_t>(b);
      push_leaf(n);
      return std::nullopt;
    }

    switch (b) {
      case 0xc0U: {
        MsgPackNode n{};
        n.kind = NodeKind::Nil;
        push_leaf(n);
        return std::nullopt;
      }
      case 0xc1U:
        return Error("Reserved MessagePack byte 0xc1");
      case 0xc2U:
      case 0xc3U: {
        MsgPackNode n{};
        n.kind = NodeKind::Bool;
        n.data.b_val = (b == 0xc3U);
        push_leaf(n);
        return std::nullopt;
      }
      case 0xc4U:
      case 0xc5U:
      case 0xc6U: {
        std::uint32_t len = 0;
        if (b == 0xc4U) {
          if (buf.size() - pos < 1U) return Error("Truncated bin8 header");
          len = u8_at(buf, pos++);
        } else if (b == 0xc5U) {
          if (buf.size() - pos < 2U) return Error("Truncated bin16 header");
          len = read_be16(buf, pos);
          pos += 2U;
        } else {
          if (buf.size() - pos < 4U) return Error("Truncated bin32 header");
          len = read_be32(buf, pos);
          pos += 4U;
        }
        if (buf.size() - pos < len) return Error("Truncated bin payload");
        if (opts.reject_binary) {
          return Error("MessagePack binary payloads are disallowed");
        }
        const std::uint32_t off = static_cast<std::uint32_t>(pos);
        pos += len;
        MsgPackNode n{};
        n.kind = NodeKind::Bin;
        n.data.span_val = {off, len};
        push_leaf(n);
        return std::nullopt;
      }
      case 0xc7U:
      case 0xc8U:
      case 0xc9U: {
        std::uint32_t len = 0;
        if (b == 0xc7U) {
          if (buf.size() - pos < 2U) return Error("Truncated ext8 header");
          len = u8_at(buf, pos++);
        } else if (b == 0xc8U) {
          if (buf.size() - pos < 3U) return Error("Truncated ext16 header");
          len = read_be16(buf, pos);
          pos += 2U;
        } else {
          if (buf.size() - pos < 5U) return Error("Truncated ext32 header");
          len = read_be32(buf, pos);
          pos += 4U;
        }
        const auto ext_type = static_cast<std::int8_t>(u8_at(buf, pos++));
        if (buf.size() - pos < len) return Error("Truncated ext payload");
        if (opts.reject_ext) {
          return Error("MessagePack extension values are disallowed");
        }
        const std::uint32_t off = static_cast<std::uint32_t>(pos);
        pos += len;
        MsgPackNode n{};
        n.kind = NodeKind::Ext;
        n.ext_type = ext_type;
        n.data.span_val = {off, len};
        push_leaf(n);
        return std::nullopt;
      }
      case 0xcaU: {
        if (buf.size() - pos < 4U) return Error("Truncated float32");
        const std::uint32_t bits = read_be32(buf, pos);
        pos += 4U;
        const float fval = std::bit_cast<float>(bits);
        if (opts.reject_non_finite_floats && !std::isfinite(fval)) {
          return Error("Non-finite float32 in MessagePack input");
        }
        MsgPackNode n{};
        n.kind = NodeKind::Float32;
        n.data.d_val = static_cast<double>(fval);
        push_leaf(n);
        return std::nullopt;
      }
      case 0xcbU: {
        if (buf.size() - pos < 8U) return Error("Truncated float64");
        const std::uint64_t bits = read_be64(buf, pos);
        pos += 8U;
        const double dval = std::bit_cast<double>(bits);
        if (opts.reject_non_finite_floats && !std::isfinite(dval)) {
          return Error("Non-finite float64 in MessagePack input");
        }
        MsgPackNode n{};
        n.kind = NodeKind::Float64;
        n.data.d_val = dval;
        push_leaf(n);
        return std::nullopt;
      }
      case 0xccU:
      case 0xcdU:
      case 0xceU:
      case 0xcfU: {
        std::uint64_t val = 0;
        if (b == 0xccU) {
          if (buf.size() - pos < 1U) return Error("Truncated uint8");
          val = u8_at(buf, pos++);
        } else if (b == 0xcdU) {
          if (buf.size() - pos < 2U) return Error("Truncated uint16");
          val = read_be16(buf, pos);
          pos += 2U;
        } else if (b == 0xceU) {
          if (buf.size() - pos < 4U) return Error("Truncated uint32");
          val = read_be32(buf, pos);
          pos += 4U;
        } else {
          if (buf.size() - pos < 8U) return Error("Truncated uint64");
          val = read_be64(buf, pos);
          pos += 8U;
        }
        MsgPackNode n{};
        n.kind = NodeKind::Uint;
        n.data.u_val = val;
        push_leaf(n);
        return std::nullopt;
      }
      case 0xd0U:
      case 0xd1U:
      case 0xd2U:
      case 0xd3U: {
        std::int64_t val = 0;
        if (b == 0xd0U) {
          if (buf.size() - pos < 1U) return Error("Truncated int8");
          val = static_cast<std::int8_t>(u8_at(buf, pos++));
        } else if (b == 0xd1U) {
          if (buf.size() - pos < 2U) return Error("Truncated int16");
          val = static_cast<std::int16_t>(read_be16(buf, pos));
          pos += 2U;
        } else if (b == 0xd2U) {
          if (buf.size() - pos < 4U) return Error("Truncated int32");
          val = static_cast<std::int32_t>(read_be32(buf, pos));
          pos += 4U;
        } else {
          if (buf.size() - pos < 8U) return Error("Truncated int64");
          val = static_cast<std::int64_t>(read_be64(buf, pos));
          pos += 8U;
        }
        MsgPackNode n{};
        n.kind = NodeKind::Int;
        n.data.i_val = val;
        push_leaf(n);
        return std::nullopt;
      }
      case 0xd4U: {
        if (buf.size() - pos < 2U) return Error("Truncated fixext1");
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
          push_leaf(n);
          return std::nullopt;
        }
        if (opts.reject_ext) {
          return Error("MessagePack extension values are disallowed");
        }
        MsgPackNode n{};
        n.kind = NodeKind::Ext;
        n.ext_type = static_cast<std::int8_t>(ext_type);
        n.data.span_val = {data_off, 1U};
        push_leaf(n);
        return std::nullopt;
      }
      case 0xd5U: {
        if (buf.size() - pos < 3U) return Error("Truncated fixext2");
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
          const std::uint16_t key =
              static_cast<std::uint16_t>((static_cast<std::uint16_t>(data1)
                                          << 6U) |
                                         id);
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
          return Error("MessagePack extension values are disallowed");
        }
        MsgPackNode n{};
        n.kind = NodeKind::Ext;
        n.ext_type = static_cast<std::int8_t>(ext_type);
        n.data.span_val = {data_off, 2U};
        push_leaf(n);
        return std::nullopt;
      }
      case 0xd6U:
      case 0xd7U:
      case 0xd8U: {
        const std::uint32_t len = (b == 0xd6U) ? 4U : ((b == 0xd7U) ? 8U : 16U);
        if (buf.size() - pos < 1U + len) return Error("Truncated fixext");
        if (opts.reject_ext) {
          return Error("MessagePack extension values are disallowed");
        }
        const auto ext_type = static_cast<std::int8_t>(u8_at(buf, pos++));
        const std::uint32_t off = static_cast<std::uint32_t>(pos);
        pos += len;
        MsgPackNode n{};
        n.kind = NodeKind::Ext;
        n.ext_type = ext_type;
        n.data.span_val = {off, len};
        push_leaf(n);
        return std::nullopt;
      }
      case 0xd9U:
      case 0xdaU:
      case 0xdbU: {
        std::uint32_t len = 0;
        if (b == 0xd9U) {
          if (buf.size() - pos < 1U) return Error("Truncated str8 header");
          len = u8_at(buf, pos++);
        } else if (b == 0xdaU) {
          if (buf.size() - pos < 2U) return Error("Truncated str16 header");
          len = read_be16(buf, pos);
          pos += 2U;
        } else {
          if (buf.size() - pos < 4U) return Error("Truncated str32 header");
          len = read_be32(buf, pos);
          pos += 4U;
        }
        if (buf.size() - pos < len) return Error("Truncated str payload");
        const std::uint32_t off = static_cast<std::uint32_t>(pos);
        if (opts.validate_utf8 && !is_valid_utf8(buf.subspan(off, len))) {
          return Error("Invalid UTF-8 in MessagePack string");
        }
        pos += len;
        MsgPackNode n{};
        n.kind = NodeKind::Str;
        n.data.span_val = {off, len};
        push_leaf(n);
        return std::nullopt;
      }
      case 0xdcU: {
        if (buf.size() - pos < 2U) return Error("Truncated array16 header");
        const std::uint32_t count = read_be16(buf, pos);
        pos += 2U;
        return parse_array(start, count, _depth, _out_idx);
      }
      case 0xddU: {
        if (buf.size() - pos < 4U) return Error("Truncated array32 header");
        const std::uint32_t count = read_be32(buf, pos);
        pos += 4U;
        return parse_array(start, count, _depth, _out_idx);
      }
      case 0xdeU: {
        if (buf.size() - pos < 2U) return Error("Truncated map16 header");
        const std::uint32_t count = read_be16(buf, pos);
        pos += 2U;
        return parse_map(start, count, _depth, _out_idx);
      }
      case 0xdfU: {
        if (buf.size() - pos < 4U) return Error("Truncated map32 header");
        const std::uint32_t count = read_be32(buf, pos);
        pos += 4U;
        return parse_map(start, count, _depth, _out_idx);
      }
      default:
        return Error("Unknown MessagePack token");
    }
  }
};

inline std::optional<Error> parse_doc(const std::span<const std::byte> _buf,
                                      const ReadOptions& _opts,
                                      MsgPackDoc& _doc,
                                      const bool _require_full_consumption,
                                      std::size_t* _consumed = nullptr) {
  if (_buf.empty()) {
    return Error("Empty MessagePack input");
  }
  if (_buf.size() > std::numeric_limits<std::uint32_t>::max()) {
    return Error("MessagePack input exceeds 4 GiB limit");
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
    return Error("Trailing bytes after MessagePack value");
  }
  return std::nullopt;
}

// ---------------------------------------------------------------------------
// Re-encoding & rfl::Generic Conversion Helpers
// ---------------------------------------------------------------------------

inline void write_node_to_buf(const MsgPackDoc& _doc,
                              const std::uint32_t _idx,
                              std::vector<std::byte>& _out,
                              const WriteOptions& _opts) {
  const auto& n = _doc.node(_idx);
  switch (n.kind) {
    case NodeKind::Nil:
    case NodeKind::Undefined:
      encode_nil(_out);
      return;
    case NodeKind::Bool:
      encode_bool(_out, n.data.b_val);
      return;
    case NodeKind::Int:
      encode_int(_out, n.data.i_val, _opts.msgpackr_records);
      return;
    case NodeKind::Uint:
      encode_uint(_out, n.data.u_val, _opts.msgpackr_records);
      return;
    case NodeKind::Float32:
      encode_float32(_out, static_cast<float>(n.data.d_val));
      return;
    case NodeKind::Float64:
      encode_float64(_out, n.data.d_val);
      return;
    case NodeKind::Str:
      encode_str(_out, _doc.str_view(n));
      return;
    case NodeKind::Bin: {
      const auto sp = _doc.bin_span(n);
      encode_bin(_out, sp.data(), sp.size());
      return;
    }
    case NodeKind::Ext:
      encode_ext(_out, n.ext_type, _doc.bin_span(n));
      return;
    case NodeKind::Array: {
      const std::uint32_t first = n.data.span_val.offset;
      const std::uint32_t count = n.data.span_val.count;
      encode_array_header(_out, count);
      for (std::uint32_t i = 0; i < count; ++i) {
        write_node_to_buf(_doc, _doc.array_items[first + i], _out, _opts);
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
      if (_opts.msgpackr_records && all_string_keys) {
        encode_record_prefix(_out, active_count);
        for (std::uint32_t i = 0; i < count; ++i) {
          const auto& e = _doc.map_entries[first + i];
          if (_doc.node(e.val).kind == NodeKind::Undefined) continue;
          encode_str(_out, _doc.str_view(_doc.node(e.key)));
        }
        for (std::uint32_t i = 0; i < count; ++i) {
          const auto& e = _doc.map_entries[first + i];
          if (_doc.node(e.val).kind == NodeKind::Undefined) continue;
          write_node_to_buf(_doc, e.val, _out, _opts);
        }
      } else {
        encode_map_header(_out, active_count);
        for (std::uint32_t i = 0; i < count; ++i) {
          const auto& e = _doc.map_entries[first + i];
          if (_doc.node(e.val).kind == NodeKind::Undefined) continue;
          write_node_to_buf(_doc, e.key, _out, _opts);
          write_node_to_buf(_doc, e.val, _out, _opts);
        }
      }
      return;
    }
  }
}

inline Result<Generic> node_to_generic(const MsgPackDoc& _doc,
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
      if (n.data.u_val <=
          static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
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

inline void write_generic_to_buf(const Generic& _g,
                                 std::vector<std::byte>& _out,
                                 const WriteOptions& _opts) {
  std::visit(
      [&]<class T>(const T& _v) {
        if constexpr (std::same_as<T, std::nullopt_t>) {
          encode_nil(_out);
        } else if constexpr (std::same_as<T, bool>) {
          encode_bool(_out, _v);
        } else if constexpr (std::same_as<T, std::int64_t>) {
          encode_int(_out, _v, _opts.msgpackr_records);
        } else if constexpr (std::same_as<T, double>) {
          encode_float64(_out, _v);
        } else if constexpr (std::same_as<T, std::string>) {
          encode_str(_out, _v);
        } else if constexpr (std::same_as<T, Generic::Array>) {
          encode_array_header(_out, _v.size());
          for (const auto& elem : _v) {
            write_generic_to_buf(elem, _out, _opts);
          }
        } else if constexpr (std::same_as<T, Generic::Object>) {
          if (_opts.msgpackr_records) {
            encode_record_prefix(_out, _v.size());
            for (const auto& [k, _] : _v) {
              encode_str(_out, k);
            }
            for (const auto& [_, val] : _v) {
              write_generic_to_buf(val, _out, _opts);
            }
          } else {
            encode_map_header(_out, _v.size());
            for (const auto& [k, val] : _v) {
              encode_str(_out, k);
              write_generic_to_buf(val, _out, _opts);
            }
          }
        }
      },
      _g.variant());
}

// ---------------------------------------------------------------------------
// Native Writer State (Standard Maps + msgpackr Records + Dynamic Field Counts)
// ---------------------------------------------------------------------------

struct RecordFrame {
  std::vector<std::byte> keys_buf{};
  std::vector<std::byte> values_buf{};
  std::size_t count = 0;
};

struct NativeWriterState {
  std::vector<std::byte>* out = nullptr;
  WriteOptions opts{};
  std::vector<RecordFrame> record_stack{};

  std::vector<std::byte>& active_buf() noexcept {
    return record_stack.empty() ? *out : record_stack.back().values_buf;
  }

  void write_raw_bytes(const std::span<const std::byte> _bytes,
                       const bool _is_record_encoded) {
    auto& dst = active_buf();
    if (_bytes.empty()) {
      encode_nil(dst);
      return;
    }
    if (opts.msgpackr_records == _is_record_encoded) {
      push_bytes(dst, _bytes.data(), _bytes.size());
      return;
    }
    // Normalize between standard MessagePack maps and msgpackr records
    // whenever the stored Raw encoding differs from the target WriteOptions.
    MsgPackDoc doc;
    if (!parse_doc(_bytes, ReadOptions{}, doc, true)) {
      write_node_to_buf(doc, doc.root, dst, opts);
    } else {
      push_bytes(dst, _bytes.data(), _bytes.size());
    }
  }
};

}  // namespace internal

// ---------------------------------------------------------------------------
// Native MessagePack Reader (`rfl::parsing::IsReader` compatible)
// ---------------------------------------------------------------------------

struct Reader {
  struct InputVarType {
    const internal::MsgPackDoc* doc = nullptr;
    std::uint32_t idx = 0;
  };

  struct InputArrayType {
    const internal::MsgPackDoc* doc = nullptr;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
  };

  struct InputObjectType {
    const internal::MsgPackDoc* doc = nullptr;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
  };

  template <class T>
  static constexpr bool has_custom_constructor =
      (requires(InputVarType _var) { T::from_native_msgpack_obj(_var); });

  rfl::Result<InputVarType> get_field_from_array(
      const std::size_t _idx, const InputArrayType _arr) const noexcept {
    if (!_arr.doc || _idx >= _arr.count) {
      return error("Index " + std::to_string(_idx) + " out of bounds.");
    }
    return InputVarType{_arr.doc,
                        _arr.doc->array_items[_arr.first + _idx]};
  }

  rfl::Result<InputVarType> get_field_from_object(
      const std::string& _name, const InputObjectType& _obj) const noexcept {
    if (!_obj.doc) {
      return error("Invalid MessagePack object.");
    }
    for (std::uint32_t i = 0; i < _obj.count; ++i) {
      const auto& entry = _obj.doc->map_entries[_obj.first + i];
      const auto& key = _obj.doc->node(entry.key);
      if (key.kind != internal::NodeKind::Str) {
        return error("Key in element " + std::to_string(i) +
                     " was not a string.");
      }
      if (_obj.doc->str_view(key) == _name) {
        if (_obj.doc->node(entry.val).kind == internal::NodeKind::Undefined) {
          return error("No field named '" + _name + "' was found.");
        }
        return InputVarType{_obj.doc, entry.val};
      }
    }
    return error("No field named '" + _name + "' was found.");
  }

  bool is_empty(const InputVarType& _var) const noexcept {
    if (!_var.doc) return true;
    const auto k = _var.doc->node(_var.idx).kind;
    return k == internal::NodeKind::Nil || k == internal::NodeKind::Undefined;
  }

  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType& _var) const noexcept {
    if (!_var.doc) {
      return error("Null MessagePack document.");
    }
    using U = std::remove_cvref_t<T>;
    const auto& n = _var.doc->node(_var.idx);
    const auto k = n.kind;

    if constexpr (std::is_same_v<U, std::string>) {
      if (k != internal::NodeKind::Str) {
        return error("Could not cast to string.");
      }
      const auto sv = _var.doc->str_view(n);
      return std::string(sv.data(), sv.size());

    } else if constexpr (concepts::MutableContiguousByteContainer<U>) {
      using ValueType = typename U::value_type;
      if (k != internal::NodeKind::Bin) {
        return error("Could not cast to bytestring.");
      }
      const auto sp = _var.doc->bin_span(n);
      const auto* data = rfl::internal::ptr_cast<const ValueType*>(sp.data());
      return U(data, data + sp.size());

    } else if constexpr (std::is_same_v<U, bool>) {
      if (k != internal::NodeKind::Bool) {
        return error("Could not cast to boolean.");
      }
      return n.data.b_val;

    } else if constexpr (std::is_floating_point_v<U>) {
      if (k == internal::NodeKind::Float32 ||
          k == internal::NodeKind::Float64) {
        return static_cast<U>(n.data.d_val);
      }
      if (k == internal::NodeKind::Int) {
        return static_cast<U>(n.data.i_val);
      }
      if (k == internal::NodeKind::Uint) {
        return static_cast<U>(n.data.u_val);
      }
      return error(
          "Could not cast to numeric value. The type must be numeric.");

    } else if constexpr (std::is_integral_v<U>) {
      if constexpr (std::is_unsigned_v<U>) {
        if (k == internal::NodeKind::Uint) {
          if (n.data.u_val >
              static_cast<std::uint64_t>(std::numeric_limits<U>::max())) {
            return error("Integer value out of range for unsigned type.");
          }
          return static_cast<U>(n.data.u_val);
        }
        if (k == internal::NodeKind::Int) {
          if (n.data.i_val < 0) {
            return error("Negative integer cannot be cast to unsigned type.");
          }
          const auto uv = static_cast<std::uint64_t>(n.data.i_val);
          if (uv > static_cast<std::uint64_t>(std::numeric_limits<U>::max())) {
            return error("Integer value out of range for unsigned type.");
          }
          return static_cast<U>(uv);
        }
        return error(
            "Could not cast to numeric value. The type must be integral.");
      } else {
        if (k == internal::NodeKind::Int) {
          if (n.data.i_val <
                  static_cast<std::int64_t>(std::numeric_limits<U>::min()) ||
              n.data.i_val >
                  static_cast<std::int64_t>(std::numeric_limits<U>::max())) {
            return error("Integer value out of range for signed type.");
          }
          return static_cast<U>(n.data.i_val);
        }
        if (k == internal::NodeKind::Uint) {
          if (n.data.u_val >
              static_cast<std::uint64_t>(std::numeric_limits<U>::max())) {
            return error("Integer value out of range for signed type.");
          }
          return static_cast<U>(n.data.u_val);
        }
        return error(
            "Could not cast to numeric value. The type must be integral.");
      }
    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  rfl::Result<InputArrayType> to_array(
      const InputVarType& _var) const noexcept {
    if (!_var.doc) return error("Null MessagePack document.");
    const auto& n = _var.doc->node(_var.idx);
    if (n.kind != internal::NodeKind::Array) {
      return error("Could not cast to an array.");
    }
    return InputArrayType{_var.doc, n.data.span_val.offset,
                          n.data.span_val.count};
  }

  rfl::Result<InputObjectType> to_object(
      const InputVarType& _var) const noexcept {
    if (!_var.doc) return error("Null MessagePack document.");
    const auto& n = _var.doc->node(_var.idx);
    if (n.kind != internal::NodeKind::Map) {
      return error("Could not cast to an object.");
    }
    return InputObjectType{_var.doc, n.data.span_val.offset,
                           n.data.span_val.count};
  }

  template <class ArrayReader>
  std::optional<Error> read_array(const ArrayReader& _array_reader,
                                  const InputArrayType& _arr) const noexcept {
    if constexpr (requires { _array_reader.reserve(_arr.count); }) {
      if (auto err = _array_reader.reserve(_arr.count)) {
        return err;
      }
    }
    for (std::uint32_t i = 0; i < _arr.count; ++i) {
      if (auto err = _array_reader.read(
              InputVarType{_arr.doc, _arr.doc->array_items[_arr.first + i]})) {
        return err;
      }
    }
    return std::nullopt;
  }

  template <class ObjectReader>
  std::optional<Error> read_object(const ObjectReader& _object_reader,
                                   const InputObjectType& _obj) const noexcept {
    for (std::uint32_t i = 0; i < _obj.count; ++i) {
      const auto& entry = _obj.doc->map_entries[_obj.first + i];
      const auto& key = _obj.doc->node(entry.key);
      if (key.kind != internal::NodeKind::Str) {
        return rfl::Error("Key in element " + std::to_string(i) +
                          " was not a string.");
      }
      // JS `undefined` fields encoded by `msgpackr` as `fixext1(0, 0)` behave
      // identically to omitted object properties.
      if (_obj.doc->node(entry.val).kind == internal::NodeKind::Undefined) {
        continue;
      }
      _object_reader.read(_obj.doc->str_view(key),
                          InputVarType{_obj.doc, entry.val});
    }
    return std::nullopt;
  }

  template <class T>
  rfl::Result<T> use_custom_constructor(
      const InputVarType& _var) const noexcept {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
      return T::from_native_msgpack_obj(_var);
    } catch (const std::exception& _e) {
      return error(_e.what());
    }
#else
    return T::from_native_msgpack_obj(_var);
#endif
  }
};

// ---------------------------------------------------------------------------
// Native MessagePack Writer (`rfl::parsing::IsWriter` compatible)
// ---------------------------------------------------------------------------

class Writer {
 public:
  struct OutputArrayType {
    std::size_t header_pos = 0;
    std::size_t header_width = 1;
    std::size_t count = 0;
  };

  struct OutputObjectType {
    std::size_t header_pos = 0;
    std::size_t header_width = 1;
    std::size_t count = 0;
    bool is_record = false;
  };

  struct OutputVarType {};

  explicit Writer(internal::NativeWriterState* _state) noexcept
      : state_(_state) {}

  OutputArrayType array_as_root(const std::size_t _size) const {
    return begin_array(_size);
  }

  OutputObjectType object_as_root(const std::size_t _size) const {
    return begin_object(_size);
  }

  OutputVarType null_as_root() const {
    internal::encode_nil(state_->active_buf());
    return {};
  }

  template <class T>
  OutputVarType value_as_root(const T& _var) const {
    encode_value(_var);
    return {};
  }

  OutputVarType raw_as_root(const std::span<const std::byte> _bytes,
                            const bool _is_record_encoded) const {
    state_->write_raw_bytes(_bytes, _is_record_encoded);
    return {};
  }

  OutputArrayType add_array_to_array(const std::size_t _size,
                                     OutputArrayType* _parent) const {
    ++_parent->count;
    return begin_array(_size);
  }

  OutputArrayType add_array_to_object(const std::string_view& _name,
                                      const std::size_t _size,
                                      OutputObjectType* _parent) const {
    write_object_key(_name, _parent);
    return begin_array(_size);
  }

  OutputObjectType add_object_to_array(const std::size_t _size,
                                       OutputArrayType* _parent) const {
    ++_parent->count;
    return begin_object(_size);
  }

  OutputObjectType add_object_to_object(const std::string_view& _name,
                                        const std::size_t _size,
                                        OutputObjectType* _parent) const {
    write_object_key(_name, _parent);
    return begin_object(_size);
  }

  template <class T>
  OutputVarType add_value_to_array(const T& _var,
                                   OutputArrayType* _parent) const {
    ++_parent->count;
    encode_value(_var);
    return {};
  }

  template <class T>
  OutputVarType add_value_to_object(const std::string_view& _name,
                                    const T& _var,
                                    OutputObjectType* _parent) const {
    write_object_key(_name, _parent);
    encode_value(_var);
    return {};
  }

  OutputVarType add_null_to_array(OutputArrayType* _parent) const {
    ++_parent->count;
    internal::encode_nil(state_->active_buf());
    return {};
  }

  OutputVarType add_null_to_object(const std::string_view& _name,
                                   OutputObjectType* _parent) const {
    write_object_key(_name, _parent);
    internal::encode_nil(state_->active_buf());
    return {};
  }

  OutputVarType add_raw_to_array(const std::span<const std::byte> _bytes,
                                 const bool _is_record_encoded,
                                 OutputArrayType* _parent) const {
    ++_parent->count;
    state_->write_raw_bytes(_bytes, _is_record_encoded);
    return {};
  }

  OutputVarType add_raw_to_object(const std::string_view& _name,
                                  const std::span<const std::byte> _bytes,
                                  const bool _is_record_encoded,
                                  OutputObjectType* _parent) const {
    write_object_key(_name, _parent);
    state_->write_raw_bytes(_bytes, _is_record_encoded);
    return {};
  }

  void end_array(OutputArrayType* _arr) const {
    patch_container_header(state_->active_buf(), _arr->header_pos,
                           _arr->header_width, _arr->count,
                           /*is_map=*/false);
  }

  void end_object(OutputObjectType* _obj) const {
    if (_obj->is_record) {
      internal::RecordFrame frame = std::move(state_->record_stack.back());
      state_->record_stack.pop_back();
      auto& dst = state_->active_buf();
      internal::encode_record_prefix(dst, frame.count);
      internal::push_bytes(dst, frame.keys_buf.data(), frame.keys_buf.size());
      internal::push_bytes(dst, frame.values_buf.data(),
                           frame.values_buf.size());
      return;
    }
    patch_container_header(state_->active_buf(), _obj->header_pos,
                           _obj->header_width, _obj->count,
                           /*is_map=*/true);
  }

 private:
  static std::size_t reserved_header_width(const std::size_t _hint) noexcept {
    if (_hint <= 15U) return 1U;
    if (_hint <= 0xffffU) return 3U;
    return 5U;
  }

  static void patch_container_header(std::vector<std::byte>& _buf,
                                     const std::size_t _pos,
                                     const std::size_t _reserved_width,
                                     const std::size_t _count,
                                     const bool _is_map) {
    const std::size_t needed_width =
        (_count <= 15U) ? 1U : ((_count <= 0xffffU) ? 3U : 5U);
    const std::size_t width = std::max(_reserved_width, needed_width);
    if (width > _reserved_width) {
      _buf.insert(_buf.begin() + static_cast<std::ptrdiff_t>(_pos),
                  width - _reserved_width, std::byte{0});
    }
    if (width == 1U) {
      _buf[_pos] = static_cast<std::byte>((_is_map ? 0x80U : 0x90U) | _count);
    } else if (width == 3U) {
      _buf[_pos] = static_cast<std::byte>(_is_map ? 0xdeU : 0xdcU);
      _buf[_pos + 1] = static_cast<std::byte>((_count >> 8U) & 0xffU);
      _buf[_pos + 2] = static_cast<std::byte>(_count & 0xffU);
    } else {
      _buf[_pos] = static_cast<std::byte>(_is_map ? 0xdfU : 0xddU);
      _buf[_pos + 1] = static_cast<std::byte>((_count >> 24U) & 0xffU);
      _buf[_pos + 2] = static_cast<std::byte>((_count >> 16U) & 0xffU);
      _buf[_pos + 3] = static_cast<std::byte>((_count >> 8U) & 0xffU);
      _buf[_pos + 4] = static_cast<std::byte>(_count & 0xffU);
    }
  }

  OutputArrayType begin_array(const std::size_t _size_hint) const {
    auto& buf = state_->active_buf();
    const std::size_t pos = buf.size();
    const std::size_t width = reserved_header_width(_size_hint);
    buf.resize(pos + width, std::byte{0});
    return OutputArrayType{pos, width, 0U};
  }

  OutputObjectType begin_object(const std::size_t _size_hint) const {
    if (state_->opts.msgpackr_records) {
      state_->record_stack.emplace_back();
      return OutputObjectType{0U, 0U, 0U, true};
    }
    auto& buf = state_->active_buf();
    const std::size_t pos = buf.size();
    const std::size_t width = reserved_header_width(_size_hint);
    buf.resize(pos + width, std::byte{0});
    return OutputObjectType{pos, width, 0U, false};
  }

  void write_object_key(const std::string_view _name,
                        OutputObjectType* _parent) const {
    if (_parent->is_record) {
      auto& frame = state_->record_stack.back();
      internal::encode_str(frame.keys_buf, _name);
      ++frame.count;
      return;
    }
    ++_parent->count;
    internal::encode_str(state_->active_buf(), _name);
  }

  template <class T>
  void encode_value(const T& _var) const {
    using Type = std::remove_cvref_t<T>;
    auto& dst = state_->active_buf();
    if constexpr (std::is_same_v<Type, std::string>) {
      internal::encode_str(dst, _var);
    } else if constexpr (concepts::MutableContiguousByteContainer<Type>) {
      internal::encode_bin(dst, _var.data(), _var.size());
    } else if constexpr (std::is_same_v<Type, bool>) {
      internal::encode_bool(dst, _var);
    } else if constexpr (std::is_same_v<Type, float>) {
      internal::encode_float32(dst, _var);
    } else if constexpr (std::is_floating_point_v<Type>) {
      internal::encode_float64(dst, static_cast<double>(_var));
    } else if constexpr (std::is_unsigned_v<Type>) {
      internal::encode_uint(dst, static_cast<std::uint64_t>(_var),
                            state_->opts.msgpackr_records);
    } else if constexpr (std::is_integral_v<Type>) {
      internal::encode_int(dst, static_cast<std::int64_t>(_var),
                           state_->opts.msgpackr_records);
    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  internal::NativeWriterState* state_;
};

/// Scans a byte slice for a single complete MessagePack frame starting at byte
/// 0 (handling `msgpackr` record schemas when `allow_msgpackr_records` is
/// enabled).
inline FrameScanResult scan_frame(const std::span<const std::byte> _bytes,
                                  const ReadOptions& _opts = {}) {
  return internal::scan_frame_impl(_bytes, _opts);
}

inline FrameScanResult scan_frame(const std::string_view _bytes,
                                  const ReadOptions& _opts = {}) {
  return internal::scan_frame_impl(
      std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(_bytes.data()), _bytes.size()),
      _opts);
}

}  // namespace rfl::msgpack::native

#endif
