#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rfl/Generic.hpp"
#include "rfl/Omittable.hpp"
#include "rfl/Present.hpp"
#include "rfl/Size.hpp"
#include "rfl/Validator.hpp"
#include "rfl/comparisons.hpp"
#include "rfl/internal/PackedFieldNames.hpp"
#include "rfl/internal/always_inline.hpp"
#include "rfl/internal/cold.hpp"
#include "rfl/internal/direct/KeyHash.hpp"
#include "rfl/internal/noinline.hpp"
#include "NativeMsgPackCommon.hpp"
#include "rfl/msgpack/Raw.hpp"
#include "rfl/parsing/cold_errors.hpp"
#include "rfl/parsing/to_single_error_message.hpp"
#include "rfl/parsing/wrap_error.hpp"

namespace rfl::msgpack::native::internal {

// ---------------------------------------------------------------------------
// Compact Hot/Cold Streaming Reader Primitives
// ---------------------------------------------------------------------------

namespace {

using DirectNonEmptyStringValidator =
    rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;
using DirectNonNegI64Validator = rfl::Validator<std::int64_t, rfl::Minimum<0>>;

struct DepthGuard {
  int& depth;
  explicit DepthGuard(int& _d) noexcept : depth(_d) { ++depth; }
  ~DepthGuard() noexcept { --depth; }
};

RFL_COLD RFL_NOINLINE bool set_ctx_err(MpReadCtx& _ctx,
                                       const char* _msg) noexcept {
  _ctx.err = Error(_msg);
  return false;
}

RFL_COLD RFL_NOINLINE bool fail_non_empty_str_err(MpReadCtx& _ctx) noexcept {
  return set_ctx_err(
      _ctx,
      "Size validation failed: Value expected to be greater than or equal to "
      "1, but got 0.");
}

RFL_COLD RFL_NOINLINE bool fail_non_neg_i64_err(MpReadCtx& _ctx,
                                                const std::int64_t _v) noexcept {
  // Exact wording of rfl::Minimum<0>::validate(_v) without pulling
  // std::to_string / Error::materialize_lazy into NativeMsgPackRead.o.
  static constexpr std::string_view kPrefix =
      "Value expected to be greater than or equal to 0, but got ";
  char buf[96];
  std::memcpy(buf, kPrefix.data(), kPrefix.size());
  std::size_t pos = kPrefix.size();
  std::uint64_t mag = 0U;
  if (_v < 0) {
    buf[pos++] = '-';
    mag = 0ULL - static_cast<std::uint64_t>(_v);
  } else {
    mag = static_cast<std::uint64_t>(_v);
  }
  char digits[24];
  std::size_t nd = 0;
  do {
    digits[nd++] = static_cast<char>('0' + (mag % 10U));
    mag /= 10U;
  } while (mag != 0U);
  while (nd > 0U) {
    buf[pos++] = digits[--nd];
  }
  buf[pos++] = '.';
  buf[pos] = '\0';
  return set_ctx_err(_ctx, buf);
}

RFL_COLD RFL_NOINLINE bool wrap_vec_err(MpReadCtx& _ctx,
                                        const std::uint32_t _idx) {
  if (!_ctx.hit_msgpackr_record && _ctx.err) {
    _ctx.err = parsing::wrap_error("", _idx, std::move(*_ctx.err));
  }
  return false;
}

RFL_ALWAYS_INLINE bool check_msgpackr_record_at(
    MpReadCtx& _ctx, const std::uint8_t _b) noexcept {
  if (!_ctx.opts.allow_msgpackr_records) return false;
  if (_b == 0xd4U && static_cast<std::size_t>(_ctx.end - _ctx.p) >= 2U &&
      load_u8(_ctx.p) == 0x72U) {
    _ctx.hit_msgpackr_record = true;
    return true;
  }
  if (_b == 0xd5U && static_cast<std::size_t>(_ctx.end - _ctx.p) >= 3U &&
      load_u8(_ctx.p) == 0x72U) {
    _ctx.hit_msgpackr_record = true;
    return true;
  }
  return false;
}

RFL_ALWAYS_INLINE bool peek_is_undefined(const MpReadCtx& _ctx) noexcept {
  if (_ctx.p >= _ctx.end || load_u8(_ctx.p) != 0xd4U) [[likely]] {
    return false;
  }
  return _ctx.opts.allow_msgpackr_undefined &&
         static_cast<std::size_t>(_ctx.end - _ctx.p) >= 3U &&
         load_u8(_ctx.p + 1) == 0x00U && load_u8(_ctx.p + 2) == 0x00U;
}

RFL_ALWAYS_INLINE bool is_nil_or_undef_fast(MpReadCtx& _ctx) noexcept {
  if (_ctx.p < _ctx.end) [[likely]] {
    const std::uint8_t b = load_u8(_ctx.p);
    if (b == 0xc0U) {
      ++_ctx.p;
      return true;
    }
    if (b == 0xd4U) [[unlikely]] {
      return mp_is_undefined_consume(_ctx);
    }
  }
  return false;
}

RFL_NOINLINE bool rd_str_slow(MpReadCtx& _ctx, std::string_view& _out,
                              bool& _was_str) noexcept {
  if (_ctx.p >= _ctx.end) {
    return set_ctx_err(_ctx, "Unexpected end of MessagePack input");
  }
  const std::byte* const p0 = _ctx.p;
  const std::uint8_t b = load_u8(p0);
  const std::size_t rem = static_cast<std::size_t>(_ctx.end - p0);
  std::size_t len = 0;
  std::size_t hdr = 1U;
  if ((b & 0xe0U) == 0xa0U) {
    len = b & 0x1fU;
  } else if (b == 0xd9U) {
    if (rem < 2U) return set_ctx_err(_ctx, "Truncated str8 header");
    len = load_u8(p0 + 1);
    hdr = 2U;
  } else if (b == 0xdaU) {
    if (rem < 3U) return set_ctx_err(_ctx, "Truncated str16 header");
    len = load_be16(p0 + 1);
    hdr = 3U;
  } else if (b == 0xdbU) {
    if (rem < 5U) return set_ctx_err(_ctx, "Truncated str32 header");
    len = load_be32(p0 + 1);
    hdr = 5U;
  } else {
    if (_ctx.opts.allow_msgpackr_records) {
      if ((b == 0xd4U && rem >= 3U && load_u8(p0 + 1) == 0x72U) ||
          (b == 0xd5U && rem >= 4U && load_u8(p0 + 1) == 0x72U)) {
        _ctx.hit_msgpackr_record = true;
      }
    }
    return false;
  }
  _was_str = true;
  if (rem - hdr < len) {
    return set_ctx_err(_ctx, "Truncated MessagePack string payload");
  }
  _out = std::string_view(reinterpret_cast<const char*>(p0 + hdr), len);
  _ctx.p = p0 + hdr + len;
  return true;
}

RFL_ALWAYS_INLINE bool rd_str_raw(MpReadCtx& _ctx, std::string_view& _out,
                                  bool& _was_str) noexcept {
  _was_str = false;
  if (_ctx.p < _ctx.end) [[likely]] {
    const std::byte* const p0 = _ctx.p;
    const std::uint8_t b = load_u8(p0);
    if ((b & 0xe0U) == 0xa0U) [[likely]] {
      const std::size_t len = b & 0x1fU;
      _was_str = true;
      if (static_cast<std::size_t>(_ctx.end - (p0 + 1)) >= len) [[likely]] {
        _out = std::string_view(reinterpret_cast<const char*>(p0 + 1), len);
        _ctx.p = p0 + 1 + len;
        return true;
      }
      return set_ctx_err(_ctx, "Truncated MessagePack string payload");
    }
  }
  return rd_str_slow(_ctx, _out, _was_str);
}

RFL_NOINLINE bool rd_str_validated(MpReadCtx& _ctx,
                                   std::string_view& _out) noexcept {
  bool was_str = false;
  if (!rd_str_raw(_ctx, _out, was_str)) [[unlikely]] {
    if (!_ctx.err && !_ctx.hit_msgpackr_record) {
      return set_ctx_err(_ctx, "Could not cast to string.");
    }
    return false;
  }
  if (_ctx.opts.validate_utf8 && !is_valid_utf8_ptr(_out.data(), _out.size()))
      [[unlikely]] {
    return set_ctx_err(_ctx, "Invalid UTF-8 in MessagePack string");
  }
  return true;
}

RFL_ALWAYS_INLINE bool rd_str_validated_fast(MpReadCtx& _ctx,
                                             std::string_view& _out) noexcept {
  if (!_ctx.opts.validate_utf8 && _ctx.p < _ctx.end) [[likely]] {
    const std::byte* const p0 = _ctx.p;
    const std::uint8_t b = load_u8(p0);
    if ((b & 0xe0U) == 0xa0U) [[likely]] {
      const std::size_t len = b & 0x1fU;
      if (static_cast<std::size_t>(_ctx.end - (p0 + 1)) >= len) [[likely]] {
        _out = std::string_view(reinterpret_cast<const char*>(p0 + 1), len);
        _ctx.p = p0 + 1 + len;
        return true;
      }
    }
  }
  return rd_str_validated(_ctx, _out);
}

RFL_COLD RFL_NOINLINE bool rd_bool_slow(MpReadCtx& _ctx) noexcept {
  if (_ctx.p >= _ctx.end) {
    return set_ctx_err(_ctx, "Unexpected end of MessagePack input");
  }
  const std::uint8_t b = load_u8(_ctx.p);
  ++_ctx.p;
  if (check_msgpackr_record_at(_ctx, b)) return false;
  --_ctx.p;
  if (b == 0xc1U) return set_ctx_err(_ctx, "Reserved MessagePack byte 0xc1");
  return set_ctx_err(_ctx, "Could not cast to boolean.");
}

RFL_ALWAYS_INLINE bool rd_bool_raw(MpReadCtx& _ctx, bool& _out) noexcept {
  if (_ctx.p < _ctx.end) [[likely]] {
    const std::uint8_t b = load_u8(_ctx.p);
    if (b == 0xc2U || b == 0xc3U) [[likely]] {
      ++_ctx.p;
      _out = (b == 0xc3U);
      return true;
    }
  }
  return rd_bool_slow(_ctx);
}

RFL_NOINLINE bool rd_i64_slow(MpReadCtx& _ctx, std::int64_t& _out,
                              const std::int64_t _min_val,
                              const std::int64_t _max_val) noexcept {
  if (_ctx.p >= _ctx.end) {
    return set_ctx_err(_ctx, "Unexpected end of MessagePack input");
  }
  const std::byte* const p0 = _ctx.p;
  const std::uint8_t b = load_u8(p0);
  if (b <= 0x7fU) {
    const std::int64_t v = static_cast<std::int64_t>(b);
    if (v < _min_val || v > _max_val) {
      return set_ctx_err(_ctx, "Integer is out of range for the target type.");
    }
    _ctx.p = p0 + 1;
    _out = v;
    return true;
  }
  if (b >= 0xe0U) {
    const std::int64_t v = static_cast<std::int8_t>(b);
    if (v < _min_val || v > _max_val) {
      return set_ctx_err(_ctx, "Integer is out of range for the target type.");
    }
    _ctx.p = p0 + 1;
    _out = v;
    return true;
  }
  const std::size_t rem = static_cast<std::size_t>(_ctx.end - p0);
  switch (b) {
    case 0xccU:
    case 0xcdU:
    case 0xceU:
    case 0xcfU: {
      std::uint64_t u = 0;
      std::size_t sz = 0;
      if (b == 0xccU) {
        if (rem < 2U) return set_ctx_err(_ctx, "Truncated uint8");
        u = load_u8(p0 + 1);
        sz = 2U;
      } else if (b == 0xcdU) {
        if (rem < 3U) return set_ctx_err(_ctx, "Truncated uint16");
        u = load_be16(p0 + 1);
        sz = 3U;
      } else if (b == 0xceU) {
        if (rem < 5U) return set_ctx_err(_ctx, "Truncated uint32");
        u = load_be32(p0 + 1);
        sz = 5U;
      } else {
        if (rem < 9U) return set_ctx_err(_ctx, "Truncated uint64");
        u = load_be64(p0 + 1);
        sz = 9U;
      }
      if (_max_val < 0 || u > static_cast<std::uint64_t>(_max_val) ||
          static_cast<std::int64_t>(u) < _min_val) {
        return set_ctx_err(_ctx,
                           "Integer is out of range for the target type.");
      }
      _ctx.p = p0 + sz;
      _out = static_cast<std::int64_t>(u);
      return true;
    }
    case 0xd0U:
    case 0xd1U:
    case 0xd2U:
    case 0xd3U: {
      std::int64_t v = 0;
      std::size_t sz = 0;
      if (b == 0xd0U) {
        if (rem < 2U) return set_ctx_err(_ctx, "Truncated int8");
        v = static_cast<std::int8_t>(load_u8(p0 + 1));
        sz = 2U;
      } else if (b == 0xd1U) {
        if (rem < 3U) return set_ctx_err(_ctx, "Truncated int16");
        v = static_cast<std::int16_t>(load_be16(p0 + 1));
        sz = 3U;
      } else if (b == 0xd2U) {
        if (rem < 5U) return set_ctx_err(_ctx, "Truncated int32");
        v = static_cast<std::int32_t>(load_be32(p0 + 1));
        sz = 5U;
      } else {
        if (rem < 9U) return set_ctx_err(_ctx, "Truncated int64");
        v = static_cast<std::int64_t>(load_be64(p0 + 1));
        sz = 9U;
      }
      if (v < _min_val || v > _max_val) {
        return set_ctx_err(_ctx,
                           "Integer is out of range for the target type.");
      }
      _ctx.p = p0 + sz;
      _out = v;
      return true;
    }
    case 0xc1U:
      return set_ctx_err(_ctx, "Reserved MessagePack byte 0xc1");
    default:
      ++_ctx.p;
      if (check_msgpackr_record_at(_ctx, b)) return false;
      --_ctx.p;
      return set_ctx_err(_ctx, "Could not cast to int.");
  }
}

RFL_ALWAYS_INLINE bool rd_i64_raw(MpReadCtx& _ctx, std::int64_t& _out,
                                  const std::int64_t _min_val,
                                  const std::int64_t _max_val) noexcept {
  if (_ctx.p < _ctx.end) [[likely]] {
    const std::uint8_t b = load_u8(_ctx.p);
    if (b <= 0x7fU && static_cast<std::int64_t>(b) <= _max_val &&
        static_cast<std::int64_t>(b) >= _min_val) [[likely]] {
      ++_ctx.p;
      _out = static_cast<std::int64_t>(b);
      return true;
    }
  }
  return rd_i64_slow(_ctx, _out, _min_val, _max_val);
}

RFL_NOINLINE bool rd_u64_slow(MpReadCtx& _ctx, std::uint64_t& _out,
                              const std::uint64_t _max_val) noexcept {
  if (_ctx.p >= _ctx.end) {
    return set_ctx_err(_ctx, "Unexpected end of MessagePack input");
  }
  const std::byte* const p0 = _ctx.p;
  const std::uint8_t b = load_u8(p0);
  if (b <= 0x7fU) {
    const std::uint64_t u = b;
    if (u > _max_val) {
      return set_ctx_err(_ctx, "Integer is out of range for the target type.");
    }
    _ctx.p = p0 + 1;
    _out = u;
    return true;
  }
  if (b >= 0xe0U) {
    return set_ctx_err(_ctx, "Could not cast to uint.");
  }
  const std::size_t rem = static_cast<std::size_t>(_ctx.end - p0);
  switch (b) {
    case 0xccU:
    case 0xcdU:
    case 0xceU:
    case 0xcfU: {
      std::uint64_t u = 0;
      std::size_t sz = 0;
      if (b == 0xccU) {
        if (rem < 2U) return set_ctx_err(_ctx, "Truncated uint8");
        u = load_u8(p0 + 1);
        sz = 2U;
      } else if (b == 0xcdU) {
        if (rem < 3U) return set_ctx_err(_ctx, "Truncated uint16");
        u = load_be16(p0 + 1);
        sz = 3U;
      } else if (b == 0xceU) {
        if (rem < 5U) return set_ctx_err(_ctx, "Truncated uint32");
        u = load_be32(p0 + 1);
        sz = 5U;
      } else {
        if (rem < 9U) return set_ctx_err(_ctx, "Truncated uint64");
        u = load_be64(p0 + 1);
        sz = 9U;
      }
      if (u > _max_val) {
        return set_ctx_err(_ctx,
                           "Integer is out of range for the target type.");
      }
      _ctx.p = p0 + sz;
      _out = u;
      return true;
    }
    case 0xd0U:
    case 0xd1U:
    case 0xd2U:
    case 0xd3U: {
      std::int64_t sv = 0;
      std::size_t sz = 0;
      if (b == 0xd0U) {
        if (rem < 2U) return set_ctx_err(_ctx, "Truncated int8");
        sv = static_cast<std::int8_t>(load_u8(p0 + 1));
        sz = 2U;
      } else if (b == 0xd1U) {
        if (rem < 3U) return set_ctx_err(_ctx, "Truncated int16");
        sv = static_cast<std::int16_t>(load_be16(p0 + 1));
        sz = 3U;
      } else if (b == 0xd2U) {
        if (rem < 5U) return set_ctx_err(_ctx, "Truncated int32");
        sv = static_cast<std::int32_t>(load_be32(p0 + 1));
        sz = 5U;
      } else {
        if (rem < 9U) return set_ctx_err(_ctx, "Truncated int64");
        sv = static_cast<std::int64_t>(load_be64(p0 + 1));
        sz = 9U;
      }
      if (sv < 0) {
        return set_ctx_err(_ctx, "Could not cast to uint.");
      }
      if (static_cast<std::uint64_t>(sv) > _max_val) {
        return set_ctx_err(_ctx,
                           "Integer is out of range for the target type.");
      }
      _ctx.p = p0 + sz;
      _out = static_cast<std::uint64_t>(sv);
      return true;
    }
    case 0xc1U:
      return set_ctx_err(_ctx, "Reserved MessagePack byte 0xc1");
    default:
      ++_ctx.p;
      if (check_msgpackr_record_at(_ctx, b)) return false;
      --_ctx.p;
      return set_ctx_err(_ctx, "Could not cast to uint.");
  }
}

RFL_ALWAYS_INLINE bool rd_u64_raw(MpReadCtx& _ctx, std::uint64_t& _out,
                                  const std::uint64_t _max_val) noexcept {
  if (_ctx.p < _ctx.end) [[likely]] {
    const std::uint8_t b = load_u8(_ctx.p);
    if (b <= 0x7fU && static_cast<std::uint64_t>(b) <= _max_val) [[likely]] {
      ++_ctx.p;
      _out = b;
      return true;
    }
  }
  return rd_u64_slow(_ctx, _out, _max_val);
}

RFL_NOINLINE bool rd_f64_slow(MpReadCtx& _ctx, double& _out) noexcept {
  if (_ctx.p >= _ctx.end) {
    return set_ctx_err(_ctx, "Unexpected end of MessagePack input");
  }
  const std::byte* const p0 = _ctx.p;
  const std::uint8_t b = load_u8(p0);
  const std::size_t rem = static_cast<std::size_t>(_ctx.end - p0);
  if (b == 0xcbU) {
    if (rem < 9U) return set_ctx_err(_ctx, "Truncated float64");
    const double d = std::bit_cast<double>(load_be64(p0 + 1));
    if (_ctx.opts.reject_non_finite_floats && !std::isfinite(d)) {
      return set_ctx_err(_ctx, "Non-finite float64 in MessagePack input");
    }
    _ctx.p = p0 + 9;
    _out = d;
    return true;
  }
  if (b == 0xcaU) {
    if (rem < 5U) return set_ctx_err(_ctx, "Truncated float32");
    const float f = std::bit_cast<float>(load_be32(p0 + 1));
    if (_ctx.opts.reject_non_finite_floats && !std::isfinite(f)) {
      return set_ctx_err(_ctx, "Non-finite float32 in MessagePack input");
    }
    _ctx.p = p0 + 5;
    _out = static_cast<double>(f);
    return true;
  }
  if (b <= 0x7fU) {
    _ctx.p = p0 + 1;
    _out = static_cast<double>(b);
    return true;
  }
  if (b >= 0xe0U) {
    _ctx.p = p0 + 1;
    _out = static_cast<double>(static_cast<std::int8_t>(b));
    return true;
  }
  switch (b) {
    case 0xccU:
      if (rem < 2U) return set_ctx_err(_ctx, "Truncated uint8");
      _ctx.p = p0 + 2;
      _out = static_cast<double>(load_u8(p0 + 1));
      return true;
    case 0xcdU:
      if (rem < 3U) return set_ctx_err(_ctx, "Truncated uint16");
      _ctx.p = p0 + 3;
      _out = static_cast<double>(load_be16(p0 + 1));
      return true;
    case 0xceU:
      if (rem < 5U) return set_ctx_err(_ctx, "Truncated uint32");
      _ctx.p = p0 + 5;
      _out = static_cast<double>(load_be32(p0 + 1));
      return true;
    case 0xcfU:
      if (rem < 9U) return set_ctx_err(_ctx, "Truncated uint64");
      _ctx.p = p0 + 9;
      _out = static_cast<double>(load_be64(p0 + 1));
      return true;
    case 0xd0U:
      if (rem < 2U) return set_ctx_err(_ctx, "Truncated int8");
      _ctx.p = p0 + 2;
      _out = static_cast<double>(static_cast<std::int8_t>(load_u8(p0 + 1)));
      return true;
    case 0xd1U:
      if (rem < 3U) return set_ctx_err(_ctx, "Truncated int16");
      _ctx.p = p0 + 3;
      _out = static_cast<double>(static_cast<std::int16_t>(load_be16(p0 + 1)));
      return true;
    case 0xd2U:
      if (rem < 5U) return set_ctx_err(_ctx, "Truncated int32");
      _ctx.p = p0 + 5;
      _out = static_cast<double>(static_cast<std::int32_t>(load_be32(p0 + 1)));
      return true;
    case 0xd3U:
      if (rem < 9U) return set_ctx_err(_ctx, "Truncated int64");
      _ctx.p = p0 + 9;
      _out = static_cast<double>(static_cast<std::int64_t>(load_be64(p0 + 1)));
      return true;
    case 0xc1U:
      return set_ctx_err(_ctx, "Reserved MessagePack byte 0xc1");
    default:
      ++_ctx.p;
      if (check_msgpackr_record_at(_ctx, b)) return false;
      --_ctx.p;
      return set_ctx_err(_ctx, "Could not cast to double.");
  }
}

RFL_ALWAYS_INLINE bool rd_f64_raw(MpReadCtx& _ctx, double& _out) noexcept {
  if (static_cast<std::size_t>(_ctx.end - _ctx.p) >= 9U &&
      load_u8(_ctx.p) == 0xcbU) [[likely]] {
    const double d = std::bit_cast<double>(load_be64(_ctx.p + 1));
    if (!_ctx.opts.reject_non_finite_floats || std::isfinite(d)) [[likely]] {
      _ctx.p += 9;
      _out = d;
      return true;
    }
  }
  return rd_f64_slow(_ctx, _out);
}

RFL_NOINLINE bool rd_bin_raw(MpReadCtx& _ctx,
                             std::span<const std::byte>& _out) noexcept {
  if (_ctx.p >= _ctx.end) {
    return set_ctx_err(_ctx, "Unexpected end of MessagePack input");
  }
  const std::byte* const p0 = _ctx.p;
  const std::uint8_t b = load_u8(p0);
  const std::size_t rem = static_cast<std::size_t>(_ctx.end - p0);
  std::size_t len = 0;
  std::size_t hdr = 0;
  if (b == 0xc4U) {
    if (rem < 2U) return set_ctx_err(_ctx, "Truncated bin8 header");
    len = load_u8(p0 + 1);
    hdr = 2U;
  } else if (b == 0xc5U) {
    if (rem < 3U) return set_ctx_err(_ctx, "Truncated bin16 header");
    len = load_be16(p0 + 1);
    hdr = 3U;
  } else if (b == 0xc6U) {
    if (rem < 5U) return set_ctx_err(_ctx, "Truncated bin32 header");
    len = load_be32(p0 + 1);
    hdr = 5U;
  } else {
    ++_ctx.p;
    if (check_msgpackr_record_at(_ctx, b)) return false;
    --_ctx.p;
    if (b == 0xc1U) return set_ctx_err(_ctx, "Reserved MessagePack byte 0xc1");
    return set_ctx_err(_ctx, "Could not cast to bytestring.");
  }
  if (rem - hdr < len) return set_ctx_err(_ctx, "Truncated bin payload");
  if (_ctx.opts.reject_binary) {
    return set_ctx_err(_ctx, "MessagePack binary payloads are disallowed");
  }
  _out = std::span<const std::byte>(p0 + hdr, len);
  _ctx.p = p0 + hdr + len;
  return true;
}

RFL_NOINLINE bool rd_array_header_raw(MpReadCtx& _ctx,
                                      std::uint32_t& _count) noexcept {
  if (_ctx.p >= _ctx.end) {
    return set_ctx_err(_ctx, "Unexpected end of MessagePack input");
  }
  if (_ctx.depth >= _ctx.opts.max_depth) {
    return set_ctx_err(_ctx, "Maximum MessagePack nesting depth exceeded");
  }
  const std::byte* const p0 = _ctx.p;
  const std::uint8_t b = load_u8(p0);
  const std::size_t rem = static_cast<std::size_t>(_ctx.end - p0);
  std::uint32_t cnt = 0;
  std::size_t hdr = 1U;
  if ((b & 0xf0U) == 0x90U) [[likely]] {
    cnt = b & 0x0fU;
  } else if (b == 0xdcU) {
    if (rem < 3U) return set_ctx_err(_ctx, "Truncated array16 header");
    cnt = load_be16(p0 + 1);
    hdr = 3U;
  } else if (b == 0xddU) {
    if (rem < 5U) return set_ctx_err(_ctx, "Truncated array32 header");
    cnt = load_be32(p0 + 1);
    hdr = 5U;
  } else {
    ++_ctx.p;
    if (check_msgpackr_record_at(_ctx, b)) return false;
    --_ctx.p;
    if (b == 0xc1U) return set_ctx_err(_ctx, "Reserved MessagePack byte 0xc1");
    return set_ctx_err(_ctx, "Could not cast to an array.");
  }
  if (cnt > rem - hdr) {
    return set_ctx_err(_ctx,
                       "MessagePack array size exceeds remaining input bytes");
  }
  _ctx.p = p0 + hdr;
  _count = cnt;
  return true;
}

RFL_NOINLINE bool rd_map_header_raw(MpReadCtx& _ctx,
                                    std::uint32_t& _count) noexcept {
  if (_ctx.p >= _ctx.end) {
    return set_ctx_err(_ctx, "Unexpected end of MessagePack input");
  }
  if (_ctx.depth >= _ctx.opts.max_depth) {
    return set_ctx_err(_ctx, "Maximum MessagePack nesting depth exceeded");
  }
  const std::byte* const p0 = _ctx.p;
  const std::uint8_t b = load_u8(p0);
  const std::size_t rem = static_cast<std::size_t>(_ctx.end - p0);
  std::uint32_t cnt = 0;
  std::size_t hdr = 1U;
  if ((b & 0xf0U) == 0x80U) [[likely]] {
    cnt = b & 0x0fU;
  } else if (b == 0xdeU) {
    if (rem < 3U) return set_ctx_err(_ctx, "Truncated map16 header");
    cnt = load_be16(p0 + 1);
    hdr = 3U;
  } else if (b == 0xdfU) {
    if (rem < 5U) return set_ctx_err(_ctx, "Truncated map32 header");
    cnt = load_be32(p0 + 1);
    hdr = 5U;
  } else {
    ++_ctx.p;
    if (check_msgpackr_record_at(_ctx, b)) return false;
    --_ctx.p;
    if (b == 0xc1U) return set_ctx_err(_ctx, "Reserved MessagePack byte 0xc1");
    return set_ctx_err(_ctx, "Could not cast to object!");
  }
  if (cnt > (rem - hdr) / 2U) {
    return set_ctx_err(_ctx,
                       "MessagePack map size exceeds remaining input bytes");
  }
  _ctx.p = p0 + hdr;
  _count = cnt;
  return true;
}

RFL_ALWAYS_INLINE bool rd_map_header_fast(MpReadCtx& _ctx,
                                          std::uint32_t& _count) noexcept {
  if (_ctx.p < _ctx.end && _ctx.depth < _ctx.opts.max_depth) [[likely]] {
    const std::byte* const p0 = _ctx.p;
    const std::uint8_t b = load_u8(p0);
    if ((b & 0xf0U) == 0x80U) [[likely]] {
      const std::uint32_t cnt = b & 0x0fU;
      if (cnt <= static_cast<std::size_t>(_ctx.end - (p0 + 1)) / 2U) [[likely]] {
        _ctx.p = p0 + 1;
        _count = cnt;
        return true;
      }
    }
  }
  return rd_map_header_raw(_ctx, _count);
}

RFL_ALWAYS_INLINE bool skip_scalar_inline(MpReadCtx& _ctx) {
  if (_ctx.p >= _ctx.end) [[unlikely]] {
    return set_ctx_err(_ctx, "Unexpected end of MessagePack input");
  }
  const std::byte* const p0 = _ctx.p;
  const std::uint8_t b = load_u8(p0);
  if (b <= 0x7fU || b >= 0xe0U) [[likely]] {
    _ctx.p = p0 + 1;
    return true;
  }
  if ((b & 0xe0U) == 0xa0U || b == 0xd9U) [[likely]] {
    std::size_t hdr = 1U;
    std::size_t len = b & 0x1fU;
    if (b == 0xd9U) {
      if (static_cast<std::size_t>(_ctx.end - p0) < 2U) [[unlikely]] {
        return set_ctx_err(_ctx, "Truncated str8 header");
      }
      hdr = 2U;
      len = load_u8(p0 + 1);
    }
    if (static_cast<std::size_t>(_ctx.end - p0) < hdr + len) [[unlikely]] {
      return set_ctx_err(_ctx, "Truncated MessagePack string");
    }
    if (_ctx.opts.validate_utf8 && !is_valid_utf8_ptr(p0 + hdr, len))
        [[unlikely]] {
      return set_ctx_err(_ctx, "Invalid UTF-8 in MessagePack string");
    }
    _ctx.p = p0 + hdr + len;
    return true;
  }
  if (b == 0xc0U || b == 0xc2U || b == 0xc3U) {
    _ctx.p = p0 + 1;
    return true;
  }
  if (b >= 0xccU && b <= 0xd3U) {
    static constexpr std::uint8_t kSizes[8] = {2, 3, 5, 9, 2, 3, 5, 9};
    const std::size_t sz = kSizes[b - 0xccU];
    if (static_cast<std::size_t>(_ctx.end - p0) < sz) [[unlikely]] {
      return set_ctx_err(_ctx, "Truncated integer");
    }
    _ctx.p = p0 + sz;
    return true;
  }
  return mp_skip_value(_ctx);
}

RFL_NOINLINE bool skip_map_entries(MpReadCtx& _ctx, const std::uint32_t _cnt) {
  if (_ctx.depth >= _ctx.opts.max_depth) {
    return set_ctx_err(_ctx, "Maximum MessagePack nesting depth exceeded");
  }
  if (_cnt > static_cast<std::size_t>(_ctx.end - _ctx.p) / 2U) {
    return set_ctx_err(_ctx,
                       "MessagePack map size exceeds remaining input bytes");
  }
  DepthGuard dg(_ctx.depth);
  for (std::uint32_t i = 0; i < _cnt; ++i) {
    if (_ctx.opts.require_string_map_keys) {
      std::string_view ksv;
      bool was_str = false;
      if (!rd_str_raw(_ctx, ksv, was_str)) {
        if (!_ctx.err && !_ctx.hit_msgpackr_record) {
          return set_ctx_err(_ctx, "Non-string key in MessagePack map");
        }
        return false;
      }
      if (_ctx.opts.validate_utf8 &&
          !is_valid_utf8_ptr(ksv.data(), ksv.size())) {
        return set_ctx_err(_ctx, "Invalid UTF-8 in MessagePack string");
      }
    } else {
      if (!mp_skip_value(_ctx)) return false;
    }
    if (!skip_scalar_inline(_ctx)) return false;
  }
  return true;
}

RFL_NOINLINE bool skip_array_entries(MpReadCtx& _ctx,
                                     const std::uint32_t _cnt) {
  if (_ctx.depth >= _ctx.opts.max_depth) {
    return set_ctx_err(_ctx, "Maximum MessagePack nesting depth exceeded");
  }
  if (_cnt > static_cast<std::size_t>(_ctx.end - _ctx.p)) {
    return set_ctx_err(_ctx,
                       "MessagePack array size exceeds remaining input bytes");
  }
  DepthGuard dg(_ctx.depth);
  for (std::uint32_t i = 0; i < _cnt; ++i) {
    if (!skip_scalar_inline(_ctx)) return false;
  }
  return true;
}

}  // namespace

bool mp_is_nil_or_undefined_consume(MpReadCtx& _ctx) noexcept {
  if (_ctx.p >= _ctx.end) return false;
  if (load_u8(_ctx.p) == 0xc0U) {
    ++_ctx.p;
    return true;
  }
  if (peek_is_undefined(_ctx)) {
    _ctx.p += 3;
    return true;
  }
  return false;
}

bool mp_is_undefined_consume(MpReadCtx& _ctx) noexcept {
  if (peek_is_undefined(_ctx)) {
    _ctx.p += 3;
    return true;
  }
  return false;
}

bool mp_skip_value(MpReadCtx& _ctx) {
  if (_ctx.p >= _ctx.end) [[unlikely]] {
    return set_ctx_err(_ctx, "Unexpected end of MessagePack input");
  }
  const std::uint8_t b = load_u8(_ctx.p++);
  if (b <= 0x7fU || b >= 0xe0U) return true;
  if (b <= 0x8fU) return skip_map_entries(_ctx, b & 0x0fU);
  if (b <= 0x9fU) return skip_array_entries(_ctx, b & 0x0fU);
  if (b <= 0xbfU) {
    const std::size_t len = b & 0x1fU;
    if (static_cast<std::size_t>(_ctx.end - _ctx.p) < len) {
      return set_ctx_err(_ctx, "Truncated MessagePack fixstr");
    }
    if (_ctx.opts.validate_utf8 && !is_valid_utf8_ptr(_ctx.p, len)) {
      return set_ctx_err(_ctx, "Invalid UTF-8 in MessagePack string");
    }
    _ctx.p += len;
    return true;
  }
  const std::size_t rem = static_cast<std::size_t>(_ctx.end - _ctx.p);
  switch (b) {
    case 0xc0U:
    case 0xc2U:
    case 0xc3U:
      return true;
    case 0xc1U:
      return set_ctx_err(_ctx, "Reserved MessagePack byte 0xc1");
    case 0xc4U:
    case 0xc5U:
    case 0xc6U: {
      std::size_t len = 0;
      if (b == 0xc4U) {
        if (rem < 1U) return set_ctx_err(_ctx, "Truncated bin8 header");
        len = load_u8(_ctx.p++);
      } else if (b == 0xc5U) {
        if (rem < 2U) return set_ctx_err(_ctx, "Truncated bin16 header");
        len = load_be16(_ctx.p);
        _ctx.p += 2;
      } else {
        if (rem < 4U) return set_ctx_err(_ctx, "Truncated bin32 header");
        len = load_be32(_ctx.p);
        _ctx.p += 4;
      }
      if (static_cast<std::size_t>(_ctx.end - _ctx.p) < len) {
        return set_ctx_err(_ctx, "Truncated bin payload");
      }
      if (_ctx.opts.reject_binary) {
        return set_ctx_err(_ctx, "MessagePack binary payloads are disallowed");
      }
      _ctx.p += len;
      return true;
    }
    case 0xc7U:
    case 0xc8U:
    case 0xc9U: {
      std::size_t len = 0;
      if (b == 0xc7U) {
        if (rem < 2U) return set_ctx_err(_ctx, "Truncated ext8 header");
        len = load_u8(_ctx.p);
        _ctx.p += 2;
      } else if (b == 0xc8U) {
        if (rem < 3U) return set_ctx_err(_ctx, "Truncated ext16 header");
        len = load_be16(_ctx.p);
        _ctx.p += 3;
      } else {
        if (rem < 5U) return set_ctx_err(_ctx, "Truncated ext32 header");
        len = load_be32(_ctx.p);
        _ctx.p += 5;
      }
      if (static_cast<std::size_t>(_ctx.end - _ctx.p) < len) {
        return set_ctx_err(_ctx, "Truncated ext payload");
      }
      if (_ctx.opts.reject_ext) {
        return set_ctx_err(_ctx, "MessagePack extension values are disallowed");
      }
      _ctx.p += len;
      return true;
    }
    case 0xcaU: {
      if (rem < 4U) return set_ctx_err(_ctx, "Truncated float32");
      const float f = std::bit_cast<float>(load_be32(_ctx.p));
      _ctx.p += 4;
      if (_ctx.opts.reject_non_finite_floats && !std::isfinite(f)) {
        return set_ctx_err(_ctx, "Non-finite float32 in MessagePack input");
      }
      return true;
    }
    case 0xcbU: {
      if (rem < 8U) return set_ctx_err(_ctx, "Truncated float64");
      const double d = std::bit_cast<double>(load_be64(_ctx.p));
      _ctx.p += 8;
      if (_ctx.opts.reject_non_finite_floats && !std::isfinite(d)) {
        return set_ctx_err(_ctx, "Non-finite float64 in MessagePack input");
      }
      return true;
    }
    case 0xccU:
    case 0xd0U:
      if (rem < 1U) return set_ctx_err(_ctx, "Truncated integer");
      _ctx.p += 1;
      return true;
    case 0xcdU:
    case 0xd1U:
      if (rem < 2U) return set_ctx_err(_ctx, "Truncated integer");
      _ctx.p += 2;
      return true;
    case 0xceU:
    case 0xd2U:
      if (rem < 4U) return set_ctx_err(_ctx, "Truncated integer");
      _ctx.p += 4;
      return true;
    case 0xcfU:
    case 0xd3U:
      if (rem < 8U) return set_ctx_err(_ctx, "Truncated integer");
      _ctx.p += 8;
      return true;
    case 0xd4U: {
      if (rem < 2U) return set_ctx_err(_ctx, "Truncated fixext1");
      const std::uint8_t ext_type = load_u8(_ctx.p);
      const std::uint8_t data0 = load_u8(_ctx.p + 1);
      if (_ctx.opts.allow_msgpackr_records && ext_type == 0x72U) {
        _ctx.hit_msgpackr_record = true;
        return false;
      }
      if (_ctx.opts.allow_msgpackr_undefined && ext_type == 0x00U &&
          data0 == 0x00U) {
        _ctx.p += 2;
        return true;
      }
      if (_ctx.opts.reject_ext) {
        return set_ctx_err(_ctx, "MessagePack extension values are disallowed");
      }
      _ctx.p += 2;
      return true;
    }
    case 0xd5U: {
      if (rem < 3U) return set_ctx_err(_ctx, "Truncated fixext2");
      if (_ctx.opts.allow_msgpackr_records && load_u8(_ctx.p) == 0x72U) {
        _ctx.hit_msgpackr_record = true;
        return false;
      }
      if (_ctx.opts.reject_ext) {
        return set_ctx_err(_ctx, "MessagePack extension values are disallowed");
      }
      _ctx.p += 3;
      return true;
    }
    case 0xd6U:
    case 0xd7U:
    case 0xd8U: {
      const std::size_t len = (b == 0xd6U) ? 4U : ((b == 0xd7U) ? 8U : 16U);
      if (rem < 1U + len) return set_ctx_err(_ctx, "Truncated fixext");
      if (_ctx.opts.reject_ext) {
        return set_ctx_err(_ctx, "MessagePack extension values are disallowed");
      }
      _ctx.p += 1U + len;
      return true;
    }
    case 0xd9U:
    case 0xdaU:
    case 0xdbU: {
      std::size_t len = 0;
      if (b == 0xd9U) {
        if (rem < 1U) return set_ctx_err(_ctx, "Truncated str8 header");
        len = load_u8(_ctx.p++);
      } else if (b == 0xdaU) {
        if (rem < 2U) return set_ctx_err(_ctx, "Truncated str16 header");
        len = load_be16(_ctx.p);
        _ctx.p += 2;
      } else {
        if (rem < 4U) return set_ctx_err(_ctx, "Truncated str32 header");
        len = load_be32(_ctx.p);
        _ctx.p += 4;
      }
      if (static_cast<std::size_t>(_ctx.end - _ctx.p) < len) {
        return set_ctx_err(_ctx, "Truncated str payload");
      }
      if (_ctx.opts.validate_utf8 && !is_valid_utf8_ptr(_ctx.p, len)) {
        return set_ctx_err(_ctx, "Invalid UTF-8 in MessagePack string");
      }
      _ctx.p += len;
      return true;
    }
    case 0xdcU:
      if (rem < 2U) return set_ctx_err(_ctx, "Truncated array16 header");
      {
        const std::uint32_t cnt = load_be16(_ctx.p);
        _ctx.p += 2;
        return skip_array_entries(_ctx, cnt);
      }
    case 0xddU:
      if (rem < 4U) return set_ctx_err(_ctx, "Truncated array32 header");
      {
        const std::uint32_t cnt = load_be32(_ctx.p);
        _ctx.p += 4;
        return skip_array_entries(_ctx, cnt);
      }
    case 0xdeU:
      if (rem < 2U) return set_ctx_err(_ctx, "Truncated map16 header");
      {
        const std::uint32_t cnt = load_be16(_ctx.p);
        _ctx.p += 2;
        return skip_map_entries(_ctx, cnt);
      }
    case 0xdfU:
      if (rem < 4U) return set_ctx_err(_ctx, "Truncated map32 header");
      {
        const std::uint32_t cnt = load_be32(_ctx.p);
        _ctx.p += 4;
        return skip_map_entries(_ctx, cnt);
      }
    default:
      return set_ctx_err(_ctx, "Unknown MessagePack token");
  }
}

bool mp_read_bool(MpReadCtx& _ctx, bool& _out) { return rd_bool_raw(_ctx, _out); }

bool mp_read_i64(MpReadCtx& _ctx, std::int64_t& _out,
                 const std::int64_t _min_val, const std::int64_t _max_val) {
  return rd_i64_slow(_ctx, _out, _min_val, _max_val);
}

bool mp_read_u64(MpReadCtx& _ctx, std::uint64_t& _out,
                 const std::uint64_t _max_val) {
  return rd_u64_slow(_ctx, _out, _max_val);
}

bool mp_read_f64(MpReadCtx& _ctx, double& _out) {
  return rd_f64_slow(_ctx, _out);
}

bool mp_read_str_view(MpReadCtx& _ctx, std::string_view& _out) {
  return rd_str_validated_fast(_ctx, _out);
}

bool mp_read_string(MpReadCtx& _ctx, std::string& _out) {
  std::string_view sv;
  if (!rd_str_validated_fast(_ctx, sv)) return false;
  _out.assign(sv.data(), sv.size());
  return true;
}

bool mp_read_bin_span(MpReadCtx& _ctx, std::span<const std::byte>& _out) {
  return rd_bin_raw(_ctx, _out);
}

bool mp_read_raw(MpReadCtx& _ctx, Raw& _out) {
  if (peek_is_undefined(_ctx)) [[unlikely]] {
    _ctx.p += 3;
    _out.assign_trusted_bytes({}, false);
    return true;
  }
  const std::byte* const start = _ctx.p;
  if (!mp_skip_value(_ctx)) return false;
  _out.assign_trusted_bytes(
      std::span<const std::byte>(start,
                                 static_cast<std::size_t>(_ctx.p - start)),
      false);
  return true;
}

RFL_COLD bool mp_read_generic(MpReadCtx& _ctx, Generic& _out) {
  if (_ctx.p >= _ctx.end) [[unlikely]] {
    return set_ctx_err(_ctx, "Unexpected end of MessagePack input");
  }
  const std::byte* const p0 = _ctx.p;
  const std::uint8_t b = load_u8(p0);
  if (b <= 0x7fU) {
    _ctx.p = p0 + 1;
    _out = Generic(static_cast<std::int64_t>(b));
    return true;
  }
  if (b >= 0xe0U) {
    _ctx.p = p0 + 1;
    _out = Generic(static_cast<std::int64_t>(static_cast<std::int8_t>(b)));
    return true;
  }
  if ((b & 0xe0U) == 0xa0U || b == 0xd9U || b == 0xdaU || b == 0xdbU) {
    std::string_view sv;
    if (!rd_str_validated(_ctx, sv)) return false;
    _out = Generic(std::string(sv.data(), sv.size()));
    return true;
  }
  if ((b & 0xf0U) == 0x90U || b == 0xdcU || b == 0xddU) {
    std::uint32_t cnt = 0;
    if (!rd_array_header_raw(_ctx, cnt)) return false;
    DepthGuard dg(_ctx.depth);
    Generic::Array arr;
    arr.reserve(cnt);
    for (std::uint32_t i = 0; i < cnt; ++i) {
      Generic elem;
      if (!mp_read_generic(_ctx, elem)) return false;
      arr.push_back(std::move(elem));
    }
    _out = Generic(std::move(arr));
    return true;
  }
  if ((b & 0xf0U) == 0x80U || b == 0xdeU || b == 0xdfU) {
    std::uint32_t cnt = 0;
    if (!rd_map_header_raw(_ctx, cnt)) return false;
    DepthGuard dg(_ctx.depth);
    Generic::Object obj;
    if (cnt > 0U) obj.reserve(cnt);
    for (std::uint32_t i = 0; i < cnt; ++i) {
      std::string_view ksv;
      bool was_str = false;
      if (!rd_str_raw(_ctx, ksv, was_str)) {
        if (_ctx.hit_msgpackr_record) return false;
        if (!_ctx.err) {
          return set_ctx_err(
              _ctx,
              "Cannot convert MessagePack map with non-string key to "
              "rfl::Generic::Object.");
        }
        return false;
      }
      if (_ctx.opts.validate_utf8 &&
          !is_valid_utf8_ptr(ksv.data(), ksv.size())) {
        return set_ctx_err(_ctx, "Invalid UTF-8 in MessagePack string");
      }
      if (peek_is_undefined(_ctx)) {
        _ctx.p += 3;
        continue;
      }
      Generic val;
      if (!mp_read_generic(_ctx, val)) return false;
      obj[std::string(ksv.data(), ksv.size())] = std::move(val);
    }
    _out = Generic(std::move(obj));
    return true;
  }
  const std::size_t rem = static_cast<std::size_t>(_ctx.end - p0);
  switch (b) {
    case 0xc0U:
      _ctx.p = p0 + 1;
      _out = Generic{};
      return true;
    case 0xc1U:
      return set_ctx_err(_ctx, "Reserved MessagePack byte 0xc1");
    case 0xc2U:
    case 0xc3U:
      _ctx.p = p0 + 1;
      _out = Generic(b == 0xc3U);
      return true;
    case 0xc4U:
    case 0xc5U:
    case 0xc6U: {
      std::span<const std::byte> bin_sp;
      if (!rd_bin_raw(_ctx, bin_sp)) return false;
      return set_ctx_err(
          _ctx,
          "MessagePack binary payload cannot be represented losslessly in "
          "rfl::Generic; use rfl::msgpack::Raw or rfl::Bytestring.");
    }
    case 0xcaU:
    case 0xcbU: {
      double d = 0.0;
      if (!rd_f64_slow(_ctx, d)) return false;
      _out = Generic(d);
      return true;
    }
    case 0xccU:
    case 0xcdU:
    case 0xceU:
    case 0xcfU: {
      std::uint64_t u = 0;
      if (!rd_u64_slow(_ctx, u, std::numeric_limits<std::uint64_t>::max())) {
        return false;
      }
      if (u > static_cast<std::uint64_t>(
                  std::numeric_limits<std::int64_t>::max())) {
        return set_ctx_err(
            _ctx,
            "MessagePack uint64 value exceeds signed int64 range representable "
            "by rfl::Generic; use rfl::msgpack::Raw or a typed uint64_t "
            "field.");
      }
      _out = Generic(static_cast<std::int64_t>(u));
      return true;
    }
    case 0xd0U:
    case 0xd1U:
    case 0xd2U:
    case 0xd3U: {
      std::int64_t v = 0;
      if (!rd_i64_slow(_ctx, v, std::numeric_limits<std::int64_t>::min(),
                       std::numeric_limits<std::int64_t>::max())) {
        return false;
      }
      _out = Generic(v);
      return true;
    }
    case 0xd4U: {
      if (rem < 3U) return set_ctx_err(_ctx, "Truncated fixext1");
      const std::uint8_t ext_type = load_u8(p0 + 1);
      const std::uint8_t data0 = load_u8(p0 + 2);
      if (_ctx.opts.allow_msgpackr_records && ext_type == 0x72U) {
        _ctx.hit_msgpackr_record = true;
        return false;
      }
      if (_ctx.opts.allow_msgpackr_undefined && ext_type == 0x00U &&
          data0 == 0x00U) {
        _ctx.p = p0 + 3;
        _out = Generic{};
        return true;
      }
      if (_ctx.opts.reject_ext) {
        return set_ctx_err(_ctx, "MessagePack extension values are disallowed");
      }
      return set_ctx_err(_ctx,
                         "Cannot convert MessagePack ext value to rfl::Generic.");
    }
    case 0xd5U: {
      if (rem < 4U) return set_ctx_err(_ctx, "Truncated fixext2");
      if (_ctx.opts.allow_msgpackr_records && load_u8(p0 + 1) == 0x72U) {
        _ctx.hit_msgpackr_record = true;
        return false;
      }
      if (_ctx.opts.reject_ext) {
        return set_ctx_err(_ctx, "MessagePack extension values are disallowed");
      }
      return set_ctx_err(_ctx,
                         "Cannot convert MessagePack ext value to rfl::Generic.");
    }
    case 0xc7U:
    case 0xc8U:
    case 0xc9U:
    case 0xd6U:
    case 0xd7U:
    case 0xd8U:
      if (!mp_skip_value(_ctx)) return false;
      return set_ctx_err(_ctx,
                         "Cannot convert MessagePack ext value to rfl::Generic.");
    default:
      return set_ctx_err(_ctx, "Unknown MessagePack token");
  }
}

bool mp_read_array_header(MpReadCtx& _ctx, std::uint32_t& _count) {
  return rd_array_header_raw(_ctx, _count);
}

bool mp_read_map_header(MpReadCtx& _ctx, std::uint32_t& _count) {
  return rd_map_header_raw(_ctx, _count);
}

bool mp_read_map_key_str(MpReadCtx& _ctx, const std::uint32_t _elem_idx,
                         std::string_view& _out_key) {
  bool was_str = false;
  if (!rd_str_raw(_ctx, _out_key, was_str)) [[unlikely]] {
    if (_ctx.hit_msgpackr_record) return false;
    if (!_ctx.err) {
      _ctx.err = Error("Key in element " + std::to_string(_elem_idx) +
                       " was not a string.");
    }
    return false;
  }
  if (_ctx.opts.validate_utf8 &&
      !is_valid_utf8_ptr(_out_key.data(), _out_key.size())) [[unlikely]] {
    return set_ctx_err(_ctx, "Invalid UTF-8 in MessagePack string");
  }
  return true;
}

bool mp_find_tagged_union_disc(MpReadCtx& _ctx, const std::string_view _disc,
                               std::optional<std::string_view>& _out) {
  _out.reset();
  std::uint32_t cnt = 0;
  if (!rd_map_header_raw(_ctx, cnt)) return false;
  DepthGuard dg(_ctx.depth);
  for (std::uint32_t i = 0; i < cnt; ++i) {
    std::string_view ksv;
    if (!mp_read_map_key_str(_ctx, i, ksv)) return false;
    if (peek_is_undefined(_ctx)) {
      _ctx.p += 3;
      continue;
    }
    if (ksv == _disc) {
      std::string_view vsv;
      bool was_str = false;
      const std::byte* const vp = _ctx.p;
      if (rd_str_raw(_ctx, vsv, was_str)) {
        if (_ctx.opts.validate_utf8 &&
            !is_valid_utf8_ptr(vsv.data(), vsv.size())) {
          return set_ctx_err(_ctx, "Invalid UTF-8 in MessagePack string");
        }
        _out = vsv;
        return true;
      }
      if (_ctx.hit_msgpackr_record || _ctx.err) return false;
      _ctx.p = vp;
      _ctx.err =
          parsing::make_tagged_union_missing_discriminator_error(_disc, false);
      return false;
    }
    if (!mp_skip_value(_ctx)) return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Compact Bulk Vector Readers (sharing slow decoders, zero code bloat)
// ---------------------------------------------------------------------------

bool mp_read_vec_f64(MpReadCtx& _ctx, std::vector<double>& _out) {
  std::uint32_t cnt = 0;
  if (!rd_array_header_raw(_ctx, cnt)) return false;
  DepthGuard dg(_ctx.depth);
  _out.clear();
  _out.reserve(cnt);
  for (std::uint32_t i = 0; i < cnt; ++i) {
    double v = 0.0;
    if (!rd_f64_raw(_ctx, v)) return wrap_vec_err(_ctx, i);
    _out.push_back(v);
  }
  return true;
}

RFL_COLD bool mp_read_vec_f32(MpReadCtx& _ctx, std::vector<float>& _out) {
  std::uint32_t cnt = 0;
  if (!rd_array_header_raw(_ctx, cnt)) return false;
  DepthGuard dg(_ctx.depth);
  _out.clear();
  _out.reserve(cnt);
  for (std::uint32_t i = 0; i < cnt; ++i) {
    double v = 0.0;
    if (!rd_f64_slow(_ctx, v)) return wrap_vec_err(_ctx, i);
    _out.push_back(static_cast<float>(v));
  }
  return true;
}

RFL_COLD bool mp_read_vec_i32(MpReadCtx& _ctx,
                              std::vector<std::int32_t>& _out) {
  std::uint32_t cnt = 0;
  if (!rd_array_header_raw(_ctx, cnt)) return false;
  DepthGuard dg(_ctx.depth);
  _out.clear();
  _out.reserve(cnt);
  for (std::uint32_t i = 0; i < cnt; ++i) {
    std::int64_t v = 0;
    if (!rd_i64_raw(_ctx, v, std::numeric_limits<std::int32_t>::min(),
                    std::numeric_limits<std::int32_t>::max())) {
      return wrap_vec_err(_ctx, i);
    }
    _out.push_back(static_cast<std::int32_t>(v));
  }
  return true;
}

RFL_COLD bool mp_read_vec_i64(MpReadCtx& _ctx,
                              std::vector<std::int64_t>& _out) {
  std::uint32_t cnt = 0;
  if (!rd_array_header_raw(_ctx, cnt)) return false;
  DepthGuard dg(_ctx.depth);
  _out.clear();
  _out.reserve(cnt);
  for (std::uint32_t i = 0; i < cnt; ++i) {
    std::int64_t v = 0;
    if (!rd_i64_raw(_ctx, v, std::numeric_limits<std::int64_t>::min(),
                    std::numeric_limits<std::int64_t>::max())) {
      return wrap_vec_err(_ctx, i);
    }
    _out.push_back(v);
  }
  return true;
}

RFL_COLD bool mp_read_vec_u32(MpReadCtx& _ctx,
                              std::vector<std::uint32_t>& _out) {
  std::uint32_t cnt = 0;
  if (!rd_array_header_raw(_ctx, cnt)) return false;
  DepthGuard dg(_ctx.depth);
  _out.clear();
  _out.reserve(cnt);
  for (std::uint32_t i = 0; i < cnt; ++i) {
    std::uint64_t v = 0;
    if (!rd_u64_raw(_ctx, v, std::numeric_limits<std::uint32_t>::max())) {
      return wrap_vec_err(_ctx, i);
    }
    _out.push_back(static_cast<std::uint32_t>(v));
  }
  return true;
}

RFL_COLD bool mp_read_vec_u64(MpReadCtx& _ctx,
                              std::vector<std::uint64_t>& _out) {
  std::uint32_t cnt = 0;
  if (!rd_array_header_raw(_ctx, cnt)) return false;
  DepthGuard dg(_ctx.depth);
  _out.clear();
  _out.reserve(cnt);
  for (std::uint32_t i = 0; i < cnt; ++i) {
    std::uint64_t v = 0;
    if (!rd_u64_raw(_ctx, v, std::numeric_limits<std::uint64_t>::max())) {
      return wrap_vec_err(_ctx, i);
    }
    _out.push_back(v);
  }
  return true;
}

bool mp_read_vec_str(MpReadCtx& _ctx, std::vector<std::string>& _out) {
  std::uint32_t cnt = 0;
  if (!rd_array_header_raw(_ctx, cnt)) return false;
  DepthGuard dg(_ctx.depth);
  _out.clear();
  _out.reserve(cnt);
  for (std::uint32_t i = 0; i < cnt; ++i) {
    std::string_view sv;
    if (!rd_str_validated(_ctx, sv)) return wrap_vec_err(_ctx, i);
    _out.emplace_back(sv.data(), sv.size());
  }
  return true;
}

RFL_COLD bool mp_read_vec_bool(MpReadCtx& _ctx, std::vector<bool>& _out) {
  std::uint32_t cnt = 0;
  if (!rd_array_header_raw(_ctx, cnt)) return false;
  DepthGuard dg(_ctx.depth);
  _out.clear();
  _out.reserve(cnt);
  for (std::uint32_t i = 0; i < cnt; ++i) {
    bool v = false;
    if (!rd_bool_raw(_ctx, v)) return wrap_vec_err(_ctx, i);
    _out.push_back(v);
  }
  return true;
}

bool mp_read_vec_vec_f64(MpReadCtx& _ctx,
                         std::vector<std::vector<double>>& _out) {
  std::uint32_t cnt = 0;
  if (!rd_array_header_raw(_ctx, cnt)) return false;
  DepthGuard dg(_ctx.depth);
  _out.clear();
  _out.reserve(cnt);
  for (std::uint32_t i = 0; i < cnt; ++i) {
    std::vector<double> inner;
    if (!mp_read_vec_f64(_ctx, inner)) return wrap_vec_err(_ctx, i);
    _out.push_back(std::move(inner));
  }
  return true;
}

// ---------------------------------------------------------------------------
// Compact Table-Driven Zero-DOM Struct Reader
// ---------------------------------------------------------------------------

namespace {

RFL_COLD RFL_NOINLINE int mp_match_key_wide(
    const std::size_t _n, const int _pos_extra, const char* const _offs,
    const char* const _blob, const std::string_view _ksv) noexcept {
  for (std::size_t i = 0; i < _n; ++i) {
    if (static_cast<int>(i) == _pos_extra) continue;
    const std::size_t s =
        rfl::internal::packed_names_detail::load_u32_le(_offs + i * 4U);
    const std::size_t e =
        rfl::internal::packed_names_detail::load_u32_le(_offs + (i + 1U) * 4U);
    if (_ksv == std::string_view(_blob + s, e - s)) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

RFL_NOINLINE int mp_match_key_oob(const std::byte* const _plan_blob,
                                  const char* const _offs,
                                  const char* const _blob,
                                  const char* const _key_ptr,
                                  const std::size_t _key_len) noexcept {
  MpReadPlan hdr{};
  std::memcpy(&hdr, _plan_blob, sizeof(hdr));
  const std::string_view ksv(_key_ptr, _key_len);
  const std::size_t n = hdr.num_fields;
  const int pos_extra = hdr.pos_extra;
  if (hdr.wide_names()) [[unlikely]] {
    return mp_match_key_wide(n, pos_extra, _offs, _blob, ksv);
  }

  auto narrow_eq = [&](const std::size_t _i) noexcept -> bool {
    std::size_t s = 0U;
    std::size_t exp_len = 0U;
    if constexpr (std::endian::native == std::endian::little) {
      std::uint32_t pair = 0U;
      std::memcpy(&pair, _offs + _i * 2U, sizeof(pair));
      s = pair & 0xFFFFU;
      exp_len = (pair >> 16U) - s;
    } else {
      s = rfl::internal::packed_names_detail::load_u16_le(_offs + _i * 2U);
      exp_len = rfl::internal::packed_names_detail::load_u16_le(
                    _offs + (_i + 1U) * 2U) -
                s;
    }
    return _key_len == exp_len &&
           rfl::internal::direct::fast_key_eq(_key_ptr, _blob + s, _key_len);
  };

  if (hdr.hash_mask != 0U) {
    const std::byte* const hash_tbl =
        _plan_blob + sizeof(MpReadPlan) + n * sizeof(MpReadFieldDesc);
    const std::uint32_t h =
        hdr.use_word_hash() ? rfl::internal::direct::word_key_hash(ksv)
                            : rfl::internal::direct::fnv1a_32(ksv);
    const std::uint8_t tag = static_cast<std::uint8_t>(h >> 24);
    std::size_t slot = static_cast<std::size_t>(h) & hdr.hash_mask;
    for (;;) {
      const std::uint8_t idx = load_u8(hash_tbl + slot * 2U);
      if (idx == 0xFFU) return -1;
      if (load_u8(hash_tbl + slot * 2U + 1U) == tag && narrow_eq(idx))
          [[likely]] {
        return static_cast<int>(idx);
      }
      slot = (slot + 1U) & hdr.hash_mask;
    }
  }

  for (std::size_t i = 0; i < n; ++i) {
    if (static_cast<int>(i) == pos_extra) continue;
    if (narrow_eq(i)) return static_cast<int>(i);
  }
  return -1;
}

template <class T>
RFL_ALWAYS_INLINE void write_in_place_or_slot(void* _ptr, const T& _val,
                                              const bool _slots_mode) {
  if (!_slots_mode) {
    std::memcpy(_ptr, &_val, sizeof(T));
  } else {
    static_cast<std::optional<T>*>(_ptr)->emplace(_val);
  }
}

template <class T>
RFL_ALWAYS_INLINE void store_opt_val(void* _ptr, const bool _is_null,
                                     T&& _val) {
  if (_is_null) {
    static_cast<std::optional<T>*>(_ptr)->reset();
  } else {
    static_cast<std::optional<T>*>(_ptr)->emplace(std::move(_val));
  }
}

template <class T>
RFL_ALWAYS_INLINE void store_omit_val(void* _ptr, T&& _val) {
  static_cast<Omittable<T>*>(_ptr)->emplace(std::move(_val));
}

template <class T>
RFL_ALWAYS_INLINE void store_pres_opt_val(void* _ptr, const bool _slots_mode,
                                          const bool _is_null, T&& _val) {
  if (_is_null) {
    if (!_slots_mode) {
      static_cast<Present<std::optional<T>>*>(_ptr)->value_.reset();
    } else {
      static_cast<std::optional<Present<std::optional<T>>>*>(_ptr)->emplace(
          std::nullopt);
    }
  } else if (!_slots_mode) {
    static_cast<Present<std::optional<T>>*>(_ptr)->value_.emplace(
        std::move(_val));
  } else {
    static_cast<std::optional<Present<std::optional<T>>>*>(_ptr)->emplace(
        std::optional<T>(std::move(_val)));
  }
}

RFL_NOINLINE bool mp_read_field_cold(MpReadCtx& _ctx,
                                     const MpReadFieldDesc& _fd, void* _ptr,
                                     const bool _slots_mode) {
  switch (_fd.kind) {
    case MpFieldKind::I8: {
      std::int64_t v = 0;
      if (!rd_i64_slow(_ctx, v, std::numeric_limits<std::int8_t>::min(),
                       std::numeric_limits<std::int8_t>::max())) {
        return false;
      }
      write_in_place_or_slot(_ptr, static_cast<std::int8_t>(v), _slots_mode);
      return true;
    }
    case MpFieldKind::I16: {
      std::int64_t v = 0;
      if (!rd_i64_slow(_ctx, v, std::numeric_limits<std::int16_t>::min(),
                       std::numeric_limits<std::int16_t>::max())) {
        return false;
      }
      write_in_place_or_slot(_ptr, static_cast<std::int16_t>(v), _slots_mode);
      return true;
    }
    case MpFieldKind::U16: {
      std::uint64_t v = 0;
      if (!rd_u64_slow(_ctx, v, std::numeric_limits<std::uint16_t>::max())) {
        return false;
      }
      write_in_place_or_slot(_ptr, static_cast<std::uint16_t>(v), _slots_mode);
      return true;
    }
    case MpFieldKind::F32: {
      double v = 0.0;
      if (!rd_f64_slow(_ctx, v)) return false;
      write_in_place_or_slot(_ptr, static_cast<float>(v), _slots_mode);
      return true;
    }
    case MpFieldKind::OptI8: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        store_opt_val<std::int8_t>(_ptr, true, 0);
        return true;
      }
      std::int64_t v = 0;
      if (!rd_i64_slow(_ctx, v, std::numeric_limits<std::int8_t>::min(),
                       std::numeric_limits<std::int8_t>::max())) {
        return false;
      }
      store_opt_val<std::int8_t>(_ptr, false, static_cast<std::int8_t>(v));
      return true;
    }
    case MpFieldKind::OptI16: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        store_opt_val<std::int16_t>(_ptr, true, 0);
        return true;
      }
      std::int64_t v = 0;
      if (!rd_i64_slow(_ctx, v, std::numeric_limits<std::int16_t>::min(),
                       std::numeric_limits<std::int16_t>::max())) {
        return false;
      }
      store_opt_val<std::int16_t>(_ptr, false, static_cast<std::int16_t>(v));
      return true;
    }
    case MpFieldKind::OptI64: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        store_opt_val<std::int64_t>(_ptr, true, 0);
        return true;
      }
      std::int64_t v = 0;
      if (!rd_i64_slow(_ctx, v, std::numeric_limits<std::int64_t>::min(),
                       std::numeric_limits<std::int64_t>::max())) {
        return false;
      }
      store_opt_val<std::int64_t>(_ptr, false, std::move(v));
      return true;
    }
    case MpFieldKind::OptU8: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        store_opt_val<std::uint8_t>(_ptr, true, 0);
        return true;
      }
      std::uint64_t v = 0;
      if (!rd_u64_slow(_ctx, v, std::numeric_limits<std::uint8_t>::max())) {
        return false;
      }
      store_opt_val<std::uint8_t>(_ptr, false, static_cast<std::uint8_t>(v));
      return true;
    }
    case MpFieldKind::OptU16: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        store_opt_val<std::uint16_t>(_ptr, true, 0);
        return true;
      }
      std::uint64_t v = 0;
      if (!rd_u64_slow(_ctx, v, std::numeric_limits<std::uint16_t>::max())) {
        return false;
      }
      store_opt_val<std::uint16_t>(_ptr, false, static_cast<std::uint16_t>(v));
      return true;
    }
    case MpFieldKind::OptU32: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        store_opt_val<std::uint32_t>(_ptr, true, 0);
        return true;
      }
      std::uint64_t v = 0;
      if (!rd_u64_slow(_ctx, v, std::numeric_limits<std::uint32_t>::max())) {
        return false;
      }
      store_opt_val<std::uint32_t>(_ptr, false, static_cast<std::uint32_t>(v));
      return true;
    }
    case MpFieldKind::OptU64: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        store_opt_val<std::uint64_t>(_ptr, true, 0);
        return true;
      }
      std::uint64_t v = 0;
      if (!rd_u64_slow(_ctx, v, std::numeric_limits<std::uint64_t>::max())) {
        return false;
      }
      store_opt_val<std::uint64_t>(_ptr, false, std::move(v));
      return true;
    }
    case MpFieldKind::OptF32: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        store_opt_val<float>(_ptr, true, 0.0f);
        return true;
      }
      double v = 0.0;
      if (!rd_f64_slow(_ctx, v)) return false;
      store_opt_val<float>(_ptr, false, static_cast<float>(v));
      return true;
    }
    case MpFieldKind::OptRaw: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        static_cast<std::optional<Raw>*>(_ptr)->reset();
        return true;
      }
      const std::byte* const start = _ctx.p;
      if (!mp_skip_value(_ctx)) return false;
      const std::span<const std::byte> sp(
          start, static_cast<std::size_t>(_ctx.p - start));
      auto& o = *static_cast<std::optional<Raw>*>(_ptr);
      if (o.has_value())
        o->assign_trusted_bytes(sp, false);
      else
        o.emplace(Raw::from_trusted_bytes(sp, false));
      return true;
    }
    case MpFieldKind::OmitBool: {
      bool v = false;
      if (!rd_bool_raw(_ctx, v)) return false;
      store_omit_val<bool>(_ptr, std::move(v));
      return true;
    }
    case MpFieldKind::OmitI32: {
      std::int64_t v = 0;
      if (!rd_i64_slow(_ctx, v, std::numeric_limits<std::int32_t>::min(),
                       std::numeric_limits<std::int32_t>::max())) {
        return false;
      }
      store_omit_val<std::int32_t>(_ptr, static_cast<std::int32_t>(v));
      return true;
    }
    case MpFieldKind::OmitI64: {
      std::int64_t v = 0;
      if (!rd_i64_slow(_ctx, v, std::numeric_limits<std::int64_t>::min(),
                       std::numeric_limits<std::int64_t>::max())) {
        return false;
      }
      store_omit_val<std::int64_t>(_ptr, std::move(v));
      return true;
    }
    case MpFieldKind::OmitU32: {
      std::uint64_t v = 0;
      if (!rd_u64_slow(_ctx, v, std::numeric_limits<std::uint32_t>::max())) {
        return false;
      }
      store_omit_val<std::uint32_t>(_ptr, static_cast<std::uint32_t>(v));
      return true;
    }
    case MpFieldKind::OmitF64: {
      double v = 0.0;
      if (!rd_f64_slow(_ctx, v)) return false;
      store_omit_val<double>(_ptr, std::move(v));
      return true;
    }
    case MpFieldKind::PresOptBool: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        store_pres_opt_val<bool>(_ptr, _slots_mode, true, false);
        return true;
      }
      bool v = false;
      if (!rd_bool_raw(_ctx, v)) return false;
      store_pres_opt_val<bool>(_ptr, _slots_mode, false, std::move(v));
      return true;
    }
    case MpFieldKind::PresOptI64: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        store_pres_opt_val<std::int64_t>(_ptr, _slots_mode, true, 0);
        return true;
      }
      std::int64_t v = 0;
      if (!rd_i64_slow(_ctx, v, std::numeric_limits<std::int64_t>::min(),
                       std::numeric_limits<std::int64_t>::max())) {
        return false;
      }
      store_pres_opt_val<std::int64_t>(_ptr, _slots_mode, false, std::move(v));
      return true;
    }
    case MpFieldKind::PresOptU64: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        store_pres_opt_val<std::uint64_t>(_ptr, _slots_mode, true, 0);
        return true;
      }
      std::uint64_t v = 0;
      if (!rd_u64_slow(_ctx, v, std::numeric_limits<std::uint64_t>::max())) {
        return false;
      }
      store_pres_opt_val<std::uint64_t>(_ptr, _slots_mode, false, std::move(v));
      return true;
    }
    case MpFieldKind::PresOptString: {
      if (mp_is_nil_or_undefined_consume(_ctx)) {
        if (!_slots_mode) {
          static_cast<Present<std::optional<std::string>>*>(_ptr)
              ->value_.reset();
        } else {
          static_cast<std::optional<Present<std::optional<std::string>>>*>(_ptr)
              ->emplace(std::nullopt);
        }
        return true;
      }
      std::string_view sv;
      if (!rd_str_validated(_ctx, sv)) return false;
      if (!_slots_mode) {
        auto& o =
            static_cast<Present<std::optional<std::string>>*>(_ptr)->value_;
        if (o.has_value())
          o->assign(sv.data(), sv.size());
        else
          o.emplace(sv.data(), sv.size());
      } else {
        static_cast<std::optional<Present<std::optional<std::string>>>*>(_ptr)
            ->emplace(std::optional<std::string>(std::in_place, sv.data(),
                                                 sv.size()));
      }
      return true;
    }
    case MpFieldKind::VecF64: {
      if (!_slots_mode) {
        return mp_read_vec_f64(_ctx, *static_cast<std::vector<double>*>(_ptr));
      }
      return mp_read_vec_f64(
          _ctx,
          static_cast<std::optional<std::vector<double>>*>(_ptr)->emplace());
    }
    case MpFieldKind::VecString: {
      if (!_slots_mode) {
        return mp_read_vec_str(_ctx,
                               *static_cast<std::vector<std::string>*>(_ptr));
      }
      return mp_read_vec_str(
          _ctx, static_cast<std::optional<std::vector<std::string>>*>(_ptr)
                    ->emplace());
    }
    case MpFieldKind::VecVecF64: {
      if (!_slots_mode) {
        return mp_read_vec_vec_f64(
            _ctx, *static_cast<std::vector<std::vector<double>>*>(_ptr));
      }
      return mp_read_vec_vec_f64(
          _ctx,
          static_cast<std::optional<std::vector<std::vector<double>>>*>(_ptr)
              ->emplace());
    }
    case MpFieldKind::NonEmptyString: {
      std::string_view sv;
      if (!rd_str_validated(_ctx, sv)) return false;
      if (sv.empty()) [[unlikely]] {
        return fail_non_empty_str_err(_ctx);
      }
      if (!_slots_mode) {
        (void)DirectNonEmptyStringValidator::assign_validated_fast(
            *static_cast<DirectNonEmptyStringValidator*>(_ptr),
            std::string(sv.data(), sv.size()));
      } else {
        (void)DirectNonEmptyStringValidator::emplace_validated_fast(
            *static_cast<std::optional<DirectNonEmptyStringValidator>*>(_ptr),
            std::string(sv.data(), sv.size()));
      }
      return true;
    }
    case MpFieldKind::OptNonEmptyString: {
      if (is_nil_or_undef_fast(_ctx)) {
        static_cast<std::optional<DirectNonEmptyStringValidator>*>(_ptr)
            ->reset();
        return true;
      }
      std::string_view sv;
      if (!rd_str_validated(_ctx, sv)) return false;
      if (sv.empty()) [[unlikely]] {
        return fail_non_empty_str_err(_ctx);
      }
      auto& o =
          *static_cast<std::optional<DirectNonEmptyStringValidator>*>(_ptr);
      if (o.has_value()) {
        (void)DirectNonEmptyStringValidator::assign_validated_fast(
            *o, std::string(sv.data(), sv.size()));
      } else {
        (void)DirectNonEmptyStringValidator::emplace_validated_fast(
            o, std::string(sv.data(), sv.size()));
      }
      return true;
    }
    case MpFieldKind::NonNegI64: {
      std::int64_t v = 0;
      if (!rd_i64_slow(_ctx, v, std::numeric_limits<std::int64_t>::min(),
                       std::numeric_limits<std::int64_t>::max())) {
        return false;
      }
      if (v < 0) [[unlikely]] {
        return fail_non_neg_i64_err(_ctx, v);
      }
      if (!_slots_mode) {
        (void)DirectNonNegI64Validator::assign_validated_fast(
            *static_cast<DirectNonNegI64Validator*>(_ptr), std::move(v));
      } else {
        (void)DirectNonNegI64Validator::emplace_validated_fast(
            *static_cast<std::optional<DirectNonNegI64Validator>*>(_ptr),
            std::move(v));
      }
      return true;
    }
    case MpFieldKind::OptNonNegI64: {
      if (is_nil_or_undef_fast(_ctx)) {
        static_cast<std::optional<DirectNonNegI64Validator>*>(_ptr)->reset();
        return true;
      }
      std::int64_t v = 0;
      if (!rd_i64_slow(_ctx, v, std::numeric_limits<std::int64_t>::min(),
                       std::numeric_limits<std::int64_t>::max())) {
        return false;
      }
      if (v < 0) [[unlikely]] {
        return fail_non_neg_i64_err(_ctx, v);
      }
      auto& o = *static_cast<std::optional<DirectNonNegI64Validator>*>(_ptr);
      if (o.has_value()) {
        (void)DirectNonNegI64Validator::assign_validated_fast(*o, std::move(v));
      } else {
        (void)DirectNonNegI64Validator::emplace_validated_fast(o, std::move(v));
      }
      return true;
    }
    default:
      return false;
  }
}

/// Hot-path field dispatcher kept compact in `mp_read_struct_table`;
/// rarer kinds delegate to `mp_read_field_cold`.
RFL_ALWAYS_INLINE bool mp_read_field_value(
    MpReadCtx& _ctx, const MpReadFieldDesc& _fd, const MpReadCustomArg _custom,
    const std::uint8_t _has_custom, void* _ptr, const bool _slots_mode) {
  switch (_fd.kind) {
    case MpFieldKind::Bool: {
      bool v = false;
      if (!rd_bool_raw(_ctx, v)) return false;
      write_in_place_or_slot(_ptr, v, _slots_mode);
      return true;
    }
    case MpFieldKind::I32: {
      std::int64_t v = 0;
      if (!rd_i64_raw(_ctx, v, std::numeric_limits<std::int32_t>::min(),
                      std::numeric_limits<std::int32_t>::max())) {
        return false;
      }
      write_in_place_or_slot(_ptr, static_cast<std::int32_t>(v), _slots_mode);
      return true;
    }
    case MpFieldKind::I64: {
      std::int64_t v = 0;
      if (!rd_i64_raw(_ctx, v, std::numeric_limits<std::int64_t>::min(),
                      std::numeric_limits<std::int64_t>::max())) {
        return false;
      }
      write_in_place_or_slot(_ptr, v, _slots_mode);
      return true;
    }
    case MpFieldKind::U8: {
      std::uint64_t v = 0;
      if (!rd_u64_raw(_ctx, v, std::numeric_limits<std::uint8_t>::max())) {
        return false;
      }
      write_in_place_or_slot(_ptr, static_cast<std::uint8_t>(v), _slots_mode);
      return true;
    }
    case MpFieldKind::U32: {
      std::uint64_t v = 0;
      if (!rd_u64_raw(_ctx, v, std::numeric_limits<std::uint32_t>::max())) {
        return false;
      }
      write_in_place_or_slot(_ptr, static_cast<std::uint32_t>(v), _slots_mode);
      return true;
    }
    case MpFieldKind::U64: {
      std::uint64_t v = 0;
      if (!rd_u64_raw(_ctx, v, std::numeric_limits<std::uint64_t>::max())) {
        return false;
      }
      write_in_place_or_slot(_ptr, v, _slots_mode);
      return true;
    }
    case MpFieldKind::F64: {
      double v = 0.0;
      if (!rd_f64_raw(_ctx, v)) return false;
      write_in_place_or_slot(_ptr, v, _slots_mode);
      return true;
    }
    case MpFieldKind::String: {
      std::string_view sv;
      if (!rd_str_validated(_ctx, sv)) return false;
      if (!_slots_mode) {
        static_cast<std::string*>(_ptr)->assign(sv.data(), sv.size());
      } else {
        static_cast<std::optional<std::string>*>(_ptr)->emplace(sv.data(),
                                                                sv.size());
      }
      return true;
    }
    case MpFieldKind::Raw: {
      if (!_slots_mode) {
        return mp_read_raw(_ctx, *static_cast<Raw*>(_ptr));
      }
      if (peek_is_undefined(_ctx)) [[unlikely]] {
        _ctx.p += 3;
        static_cast<std::optional<Raw>*>(_ptr)->emplace();
        return true;
      }
      const std::byte* const start = _ctx.p;
      if (!mp_skip_value(_ctx)) return false;
      static_cast<std::optional<Raw>*>(_ptr)->emplace(Raw::from_trusted_bytes(
          std::span<const std::byte>(
              start, static_cast<std::size_t>(_ctx.p - start)),
          false));
      return true;
    }
    case MpFieldKind::OptBool: {
      if (_ctx.p < _ctx.end) [[likely]] {
        const std::uint8_t b = load_u8(_ctx.p);
        if (b == 0xc2U || b == 0xc3U) [[likely]] {
          ++_ctx.p;
          store_opt_val<bool>(_ptr, false, b == 0xc3U);
          return true;
        }
        if (b == 0xc0U) {
          ++_ctx.p;
          store_opt_val<bool>(_ptr, true, false);
          return true;
        }
        if (b == 0xd4U && mp_is_undefined_consume(_ctx)) [[unlikely]] {
          store_opt_val<bool>(_ptr, true, false);
          return true;
        }
      }
      return rd_bool_slow(_ctx);
    }
    case MpFieldKind::OptI32: {
      if (_ctx.p < _ctx.end) [[likely]] {
        const std::uint8_t b = load_u8(_ctx.p);
        if (b <= 0x7fU) [[likely]] {
          ++_ctx.p;
          store_opt_val<std::int32_t>(_ptr, false, static_cast<std::int32_t>(b));
          return true;
        }
        if (b == 0xc0U) {
          ++_ctx.p;
          store_opt_val<std::int32_t>(_ptr, true, 0);
          return true;
        }
        if (b == 0xd4U && mp_is_undefined_consume(_ctx)) [[unlikely]] {
          store_opt_val<std::int32_t>(_ptr, true, 0);
          return true;
        }
      }
      std::int64_t v = 0;
      if (!rd_i64_slow(_ctx, v, std::numeric_limits<std::int32_t>::min(),
                       std::numeric_limits<std::int32_t>::max())) {
        return false;
      }
      store_opt_val<std::int32_t>(_ptr, false, static_cast<std::int32_t>(v));
      return true;
    }
    case MpFieldKind::OptF64: {
      if (static_cast<std::size_t>(_ctx.end - _ctx.p) >= 9U &&
          load_u8(_ctx.p) == 0xcbU) [[likely]] {
        const double d = std::bit_cast<double>(load_be64(_ctx.p + 1));
        if (!_ctx.opts.reject_non_finite_floats || std::isfinite(d)) [[likely]] {
          _ctx.p += 9;
          store_opt_val<double>(_ptr, false, double(d));
          return true;
        }
      }
      if (is_nil_or_undef_fast(_ctx)) {
        store_opt_val<double>(_ptr, true, 0.0);
        return true;
      }
      double v = 0.0;
      if (!rd_f64_slow(_ctx, v)) return false;
      store_opt_val<double>(_ptr, false, std::move(v));
      return true;
    }
    case MpFieldKind::OptString: {
      if (is_nil_or_undef_fast(_ctx)) {
        static_cast<std::optional<std::string>*>(_ptr)->reset();
        return true;
      }
      std::string_view sv;
      if (!rd_str_validated(_ctx, sv)) return false;
      auto& o = *static_cast<std::optional<std::string>*>(_ptr);
      if (o.has_value())
        o->assign(sv.data(), sv.size());
      else
        o.emplace(sv.data(), sv.size());
      return true;
    }
    case MpFieldKind::OmitU64: {
      std::uint64_t v = 0;
      if (!rd_u64_raw(_ctx, v, std::numeric_limits<std::uint64_t>::max())) {
        return false;
      }
      store_omit_val<std::uint64_t>(_ptr, std::move(v));
      return true;
    }
    case MpFieldKind::OmitString: {
      std::string_view sv;
      if (!rd_str_validated(_ctx, sv)) return false;
      auto& o = *static_cast<Omittable<std::string>*>(_ptr);
      if (o.has_value())
        o->assign(sv.data(), sv.size());
      else
        o.emplace(sv.data(), sv.size());
      return true;
    }
    case MpFieldKind::OmitRaw: {
      const std::byte* const start = _ctx.p;
      if (!mp_skip_value(_ctx)) return false;
      const std::span<const std::byte> sp(
          start, static_cast<std::size_t>(_ctx.p - start));
      auto& o = *static_cast<Omittable<Raw>*>(_ptr);
      if (o.has_value())
        o->assign_trusted_bytes(sp, false);
      else
        o.emplace(Raw::from_trusted_bytes(sp, false));
      return true;
    }
    case MpFieldKind::NonNegI64: {
      if (_ctx.p < _ctx.end) [[likely]] {
        const std::uint8_t b = load_u8(_ctx.p);
        if (b <= 0x7fU) [[likely]] {
          ++_ctx.p;
          std::int64_t v = static_cast<std::int64_t>(b);
          if (!_slots_mode) {
            (void)DirectNonNegI64Validator::assign_validated_fast(
                *static_cast<DirectNonNegI64Validator*>(_ptr), std::move(v));
          } else {
            (void)DirectNonNegI64Validator::emplace_validated_fast(
                *static_cast<std::optional<DirectNonNegI64Validator>*>(_ptr),
                std::move(v));
          }
          return true;
        }
      }
      return mp_read_field_cold(_ctx, _fd, _ptr, _slots_mode);
    }
    case MpFieldKind::Custom:
      return ((_has_custom == 2U) ? _custom.single_fn
                                  : _custom.fns[_fd.custom_idx])(_ctx, _ptr);
    case MpFieldKind::SkipField:
    case MpFieldKind::ExtraFields:
      return true;
    default:
      return mp_read_field_cold(_ctx, _fd, _ptr, _slots_mode);
  }
}

RFL_COLD RFL_NOINLINE bool record_field_err_and_skip(
    MpReadCtx& _ctx, const std::string_view _field_name,
    const std::byte* _val_start, const bool _fail_fast,
    std::vector<Error>& _errs) {
  if (_ctx.hit_msgpackr_record) return false;
  Error field_err =
      _ctx.err ? std::move(*_ctx.err) : Error("Failed to parse value.");
  _ctx.err.reset();
  Error wrapped = parsing::wrap_field_error(_field_name, std::move(field_err));
  if (_fail_fast) {
    _ctx.err = std::move(wrapped);
    return false;
  }
  _errs.push_back(std::move(wrapped));
  _ctx.p = _val_start;
  if (!mp_skip_value(_ctx)) {
    if (_ctx.hit_msgpackr_record) return false;
    if (!_errs.empty()) {
      _ctx.err = parsing::to_single_error(std::move(_errs));
    }
    return false;
  }
  return true;
}

RFL_COLD RFL_NOINLINE bool collect_missing_field_errs(
    MpReadCtx& _ctx, const void* const _packed_names,
    const std::uint64_t _miss0, const std::uint64_t _miss1,
    const bool _fail_fast, std::vector<Error>& _errs) {
  const auto names =
      rfl::internal::PackedFieldNamesView::decode(_packed_names);
  const std::uint64_t mwords[2] = {_miss0, _miss1};
  for (std::size_t w = 0; w < 2U; ++w) {
    std::uint64_t m = mwords[w];
    while (m != 0ULL) {
      const std::size_t bit = static_cast<std::size_t>(std::countr_zero(m));
      m &= (m - 1ULL);
      const std::size_t i = (w << 6) | bit;
      Error merr = parsing::make_field_not_found_error(names.at(i));
      if (_fail_fast) {
        _ctx.err = std::move(merr);
        return false;
      }
      _errs.push_back(std::move(merr));
    }
  }
  return true;
}

RFL_COLD RFL_NOINLINE void mp_reset_unseen_opt_fields(
    const MpReadAuxArg _aux, const std::uint8_t _flags,
    const std::byte* const _fields_raw, void* const* _ptrs,
    const std::uint64_t _rst0, const std::uint64_t _rst1) {
  std::uint64_t custom_rst[2] = {0ULL, 0ULL};
  const std::uint64_t words[2] = {_rst0, _rst1};
  for (std::size_t w = 0; w < 2U; ++w) {
    std::uint64_t m = words[w];
    while (m != 0ULL) {
      const std::size_t bit = static_cast<std::size_t>(std::countr_zero(m));
      m &= (m - 1ULL);
      const std::size_t i = (w << 6) | bit;
      void* const p = _ptrs[i];
      const auto kind =
          static_cast<MpFieldKind>(load_u8(_fields_raw + i * sizeof(MpReadFieldDesc)));
      switch (kind) {
        case MpFieldKind::OptBool:
          static_cast<std::optional<bool>*>(p)->reset();
          break;
        case MpFieldKind::OptI8:
          static_cast<std::optional<std::int8_t>*>(p)->reset();
          break;
        case MpFieldKind::OptI16:
          static_cast<std::optional<std::int16_t>*>(p)->reset();
          break;
        case MpFieldKind::OptI32:
          static_cast<std::optional<std::int32_t>*>(p)->reset();
          break;
        case MpFieldKind::OptI64:
          static_cast<std::optional<std::int64_t>*>(p)->reset();
          break;
        case MpFieldKind::OptU8:
          static_cast<std::optional<std::uint8_t>*>(p)->reset();
          break;
        case MpFieldKind::OptU16:
          static_cast<std::optional<std::uint16_t>*>(p)->reset();
          break;
        case MpFieldKind::OptU32:
          static_cast<std::optional<std::uint32_t>*>(p)->reset();
          break;
        case MpFieldKind::OptU64:
          static_cast<std::optional<std::uint64_t>*>(p)->reset();
          break;
        case MpFieldKind::OptF32:
          static_cast<std::optional<float>*>(p)->reset();
          break;
        case MpFieldKind::OptF64:
          static_cast<std::optional<double>*>(p)->reset();
          break;
        case MpFieldKind::OptString:
          static_cast<std::optional<std::string>*>(p)->reset();
          break;
        case MpFieldKind::OptRaw:
          static_cast<std::optional<Raw>*>(p)->reset();
          break;
        case MpFieldKind::OmitBool:
          static_cast<Omittable<bool>*>(p)->reset();
          break;
        case MpFieldKind::OmitI32:
          static_cast<Omittable<std::int32_t>*>(p)->reset();
          break;
        case MpFieldKind::OmitI64:
          static_cast<Omittable<std::int64_t>*>(p)->reset();
          break;
        case MpFieldKind::OmitU32:
          static_cast<Omittable<std::uint32_t>*>(p)->reset();
          break;
        case MpFieldKind::OmitU64:
          static_cast<Omittable<std::uint64_t>*>(p)->reset();
          break;
        case MpFieldKind::OmitF64:
          static_cast<Omittable<double>*>(p)->reset();
          break;
        case MpFieldKind::OmitString:
          static_cast<Omittable<std::string>*>(p)->reset();
          break;
        case MpFieldKind::OmitRaw:
          static_cast<Omittable<Raw>*>(p)->reset();
          break;
        case MpFieldKind::OptNonEmptyString:
          static_cast<std::optional<DirectNonEmptyStringValidator>*>(p)
              ->reset();
          break;
        case MpFieldKind::OptNonNegI64:
          static_cast<std::optional<DirectNonNegI64Validator>*>(p)->reset();
          break;
        default:
          custom_rst[w] |= (std::uint64_t{1} << bit);
          break;
      }
    }
  }
  if ((custom_rst[0] | custom_rst[1]) != 0ULL) {
    const MpResetUnseenFn fn =
        (_flags & kMpReadPlanDirectResetFn) != 0U
            ? _aux.reset_fn
            : (_aux.ptr != nullptr ? _aux.ptr->reset_unseen_fn : nullptr);
    if (fn != nullptr) {
      fn(_ptrs, custom_rst);
    }
  }
}

RFL_COLD RFL_NOINLINE std::optional<Error> mp_normalize_records_to_buf(
    const std::span<const std::byte> _bytes, const ReadOptions& _clamped,
    DirectMsgPackBuf& _norm_buf) noexcept {
  MsgPackDoc doc;
  if (auto err = parse_doc(_bytes, _clamped, doc, true)) {
    return err;
  }
  write_node_to_direct_buf(doc, doc.root, _norm_buf);
  return std::nullopt;
}

RFL_COLD RFL_NOINLINE std::optional<Error> mp_read_root_record_fallback(
    const std::span<const std::byte> _bytes, const ReadOptions& _clamped,
    void* _opt_out, const MpReadCustomFn _read_fn,
    const MpResetOptFn _reset_fn) noexcept {
  _reset_fn(_opt_out);
  DirectMsgPackBuf norm_buf(false);
  if (auto err = mp_normalize_records_to_buf(_bytes, _clamped, norm_buf)) {
    return err;
  }
  ReadOptions norm_opts = _clamped;
  norm_opts.allow_msgpackr_records = false;
  norm_opts.allow_msgpackr_undefined = false;
  MpReadCtx nctx{};
  const auto nspan = norm_buf.span();
  nctx.start = nspan.data();
  nctx.p = nspan.data();
  nctx.end = nspan.data() + nspan.size();
  nctx.opts = norm_opts;
  if (_read_fn(nctx, _opt_out)) {
    if (nctx.p == nctx.end) {
      return std::nullopt;
    }
    _reset_fn(_opt_out);
    return Error("Trailing bytes after MessagePack value");
  }
  _reset_fn(_opt_out);
  return nctx.err ? std::move(*nctx.err)
                  : Error("Failed to parse MessagePack input.");
}

RFL_COLD RFL_NOINLINE std::optional<Error> mp_read_root_struct_record_fallback(
    const std::span<const std::byte> _bytes, const ReadOptions& _clamped,
    const MpReadPlanRef* _plan, void* const* _ptrs) noexcept {
  DirectMsgPackBuf norm_buf(false);
  if (auto err = mp_normalize_records_to_buf(_bytes, _clamped, norm_buf)) {
    return err;
  }
  ReadOptions norm_opts = _clamped;
  norm_opts.allow_msgpackr_records = false;
  norm_opts.allow_msgpackr_undefined = false;
  MpReadCtx nctx{};
  const auto nspan = norm_buf.span();
  nctx.start = nspan.data();
  nctx.p = nspan.data();
  nctx.end = nspan.data() + nspan.size();
  nctx.opts = norm_opts;
  nctx.fresh_empty = false;
  if (mp_read_struct_table(nctx, _plan->blob, _plan->packed_names, _ptrs,
                           _plan->custom, _plan->aux)) {
    if (nctx.p == nctx.end) {
      return std::nullopt;
    }
    return Error("Trailing bytes after MessagePack value");
  }
  return nctx.err ? std::move(*nctx.err)
                  : Error("Failed to parse MessagePack input.");
}

RFL_NOINLINE void mp_init_builtin_slots(const std::byte* const _plan_blob,
                                        void* const* _ptrs) noexcept {
  const std::uint8_t n = load_u8(_plan_blob + 18U);
  const std::byte* const fields_raw = _plan_blob + sizeof(MpReadPlan);
  for (std::size_t i = 0U; i < n; ++i) {
    void* const p = _ptrs[i];
    const auto kind = static_cast<MpFieldKind>(
        load_u8(fields_raw + i * sizeof(MpReadFieldDesc)));
    switch (kind) {
      case MpFieldKind::Bool:
      case MpFieldKind::OptBool:
        ::new (p) std::optional<bool>();
        break;
      case MpFieldKind::I8:
      case MpFieldKind::OptI8:
        ::new (p) std::optional<std::int8_t>();
        break;
      case MpFieldKind::I16:
      case MpFieldKind::OptI16:
        ::new (p) std::optional<std::int16_t>();
        break;
      case MpFieldKind::I32:
      case MpFieldKind::OptI32:
        ::new (p) std::optional<std::int32_t>();
        break;
      case MpFieldKind::I64:
      case MpFieldKind::OptI64:
        ::new (p) std::optional<std::int64_t>();
        break;
      case MpFieldKind::U8:
      case MpFieldKind::OptU8:
        ::new (p) std::optional<std::uint8_t>();
        break;
      case MpFieldKind::U16:
      case MpFieldKind::OptU16:
        ::new (p) std::optional<std::uint16_t>();
        break;
      case MpFieldKind::U32:
      case MpFieldKind::OptU32:
        ::new (p) std::optional<std::uint32_t>();
        break;
      case MpFieldKind::U64:
      case MpFieldKind::OptU64:
        ::new (p) std::optional<std::uint64_t>();
        break;
      case MpFieldKind::F32:
      case MpFieldKind::OptF32:
        ::new (p) std::optional<float>();
        break;
      case MpFieldKind::F64:
      case MpFieldKind::OptF64:
        ::new (p) std::optional<double>();
        break;
      case MpFieldKind::String:
      case MpFieldKind::OptString:
        ::new (p) std::optional<std::string>();
        break;
      case MpFieldKind::Raw:
      case MpFieldKind::OptRaw:
        ::new (p) std::optional<Raw>();
        break;
      case MpFieldKind::OmitBool:
        ::new (p) Omittable<bool>();
        break;
      case MpFieldKind::OmitI32:
        ::new (p) Omittable<std::int32_t>();
        break;
      case MpFieldKind::OmitI64:
        ::new (p) Omittable<std::int64_t>();
        break;
      case MpFieldKind::OmitU32:
        ::new (p) Omittable<std::uint32_t>();
        break;
      case MpFieldKind::OmitU64:
        ::new (p) Omittable<std::uint64_t>();
        break;
      case MpFieldKind::OmitF64:
        ::new (p) Omittable<double>();
        break;
      case MpFieldKind::OmitString:
        ::new (p) Omittable<std::string>();
        break;
      case MpFieldKind::OmitRaw:
        ::new (p) Omittable<Raw>();
        break;
      case MpFieldKind::PresOptBool:
        ::new (p) std::optional<Present<std::optional<bool>>>();
        break;
      case MpFieldKind::PresOptI64:
        ::new (p) std::optional<Present<std::optional<std::int64_t>>>();
        break;
      case MpFieldKind::PresOptU64:
        ::new (p) std::optional<Present<std::optional<std::uint64_t>>>();
        break;
      case MpFieldKind::PresOptString:
        ::new (p) std::optional<Present<std::optional<std::string>>>();
        break;
      case MpFieldKind::VecF64:
        ::new (p) std::optional<std::vector<double>>();
        break;
      case MpFieldKind::VecString:
        ::new (p) std::optional<std::vector<std::string>>();
        break;
      case MpFieldKind::VecVecF64:
        ::new (p) std::optional<std::vector<std::vector<double>>>();
        break;
      case MpFieldKind::NonEmptyString:
      case MpFieldKind::OptNonEmptyString:
        ::new (p) std::optional<DirectNonEmptyStringValidator>();
        break;
      case MpFieldKind::NonNegI64:
      case MpFieldKind::OptNonNegI64:
        ::new (p) std::optional<DirectNonNegI64Validator>();
        break;
      case MpFieldKind::Custom:
      case MpFieldKind::SkipField:
      case MpFieldKind::ExtraFields:
        break;
    }
  }
}

RFL_COLD RFL_NOINLINE void mp_destroy_builtin_slots(
    const std::byte* const _plan_blob, void* const* _ptrs) noexcept {
  const std::uint8_t n = load_u8(_plan_blob + 18U);
  const std::byte* const fields_raw = _plan_blob + sizeof(MpReadPlan);
  for (std::size_t i = n; i-- > 0U;) {
    void* const p = _ptrs[i];
    const auto kind = static_cast<MpFieldKind>(
        load_u8(fields_raw + i * sizeof(MpReadFieldDesc)));
    switch (kind) {
      case MpFieldKind::String:
      case MpFieldKind::OptString:
        std::launder(static_cast<std::optional<std::string>*>(p))->~optional();
        break;
      case MpFieldKind::Raw:
      case MpFieldKind::OptRaw:
        std::launder(static_cast<std::optional<Raw>*>(p))->~optional();
        break;
      case MpFieldKind::OmitString:
        std::launder(static_cast<Omittable<std::string>*>(p))->~Omittable();
        break;
      case MpFieldKind::OmitRaw:
        std::launder(static_cast<Omittable<Raw>*>(p))->~Omittable();
        break;
      case MpFieldKind::PresOptString:
        std::launder(
            static_cast<std::optional<Present<std::optional<std::string>>>*>(p))
            ->~optional();
        break;
      case MpFieldKind::VecF64:
        std::launder(static_cast<std::optional<std::vector<double>>*>(p))
            ->~optional();
        break;
      case MpFieldKind::VecString:
        std::launder(static_cast<std::optional<std::vector<std::string>>*>(p))
            ->~optional();
        break;
      case MpFieldKind::VecVecF64:
        std::launder(
            static_cast<std::optional<std::vector<std::vector<double>>>*>(p))
            ->~optional();
        break;
      case MpFieldKind::NonEmptyString:
      case MpFieldKind::OptNonEmptyString:
        std::launder(
            static_cast<std::optional<DirectNonEmptyStringValidator>*>(p))
            ->~optional();
        break;
      default:
        break;
    }
  }
}

RFL_COLD RFL_NOINLINE bool mp_read_root_struct_fail_cold(
    MpReadCtx& _ctx, const std::span<const std::byte> _bytes,
    const ReadOptions& _clamped, const MpReadPlanRef* _plan, void* const* _ptrs,
    void* _err_buf, void* _obj,
    const MpResetAndRetieFn _reset_obj_fn) noexcept {
  if (_ctx.hit_msgpackr_record) {
    if (_reset_obj_fn != nullptr && _obj != nullptr) {
      _reset_obj_fn(_obj, const_cast<void**>(_ptrs));
    }
    if (auto err =
            mp_read_root_struct_record_fallback(_bytes, _clamped, _plan, _ptrs)) {
      ::new (_err_buf) Error(std::move(*err));
      return false;
    }
    return true;
  }
  ::new (_err_buf) Error(_ctx.err ? std::move(*_ctx.err)
                                  : Error("Failed to parse MessagePack input."));
  return false;
}

}  // namespace

bool mp_read_struct_table(MpReadCtx& _ctx, const std::byte* _plan_blob,
                          const void* _packed_names, void* const* _ptrs,
                          const MpReadCustomArg _custom,
                          const MpReadAuxArg _aux) {
  const bool check_eof = (_ctx.depth == 0) && _ctx.check_eof_at_depth0;
  std::uint32_t count = 0;
  if (!rd_map_header_fast(_ctx, count)) return false;
  DepthGuard dg(_ctx.depth);

  std::uint64_t seen[2] = {0ULL, 0ULL};
  std::vector<Error> errs;

  const std::uint8_t num_fields = load_u8(_plan_blob + 18U);
  const int pos_extra = static_cast<std::int8_t>(load_u8(_plan_blob + 19U));
  const std::uint8_t plan_flags = load_u8(_plan_blob + 20U);
  const std::uint8_t has_custom = load_u8(_plan_blob + 21U);
  const std::byte* const fields_raw = _plan_blob + sizeof(MpReadPlan);
  const bool slots_mode = (plan_flags & kMpReadPlanSlotsMode) != 0U;
  const bool fail_fast = (plan_flags & kMpReadPlanFailFast) != 0U;
  const bool validate_utf8 = _ctx.opts.validate_utf8;
  const bool wide_names = (plan_flags & kMpReadPlanWideNames) != 0U;
  const std::uint32_t n_in_order =
      wide_names ? 0U
                 : (pos_extra >= 0 ? static_cast<std::uint32_t>(pos_extra)
                                   : static_cast<std::uint32_t>(num_fields));
  const char* const names_offs =
      static_cast<const char*>(_packed_names) +
      rfl::internal::kPackedNamesHeaderBytes;
  const char* const names_blob =
      names_offs + (static_cast<std::size_t>(num_fields) + 1U) *
                       (wide_names ? 4U : 2U);
  const MpReadAuxOps* const aux_ops =
      (plan_flags & kMpReadPlanDirectResetFn) != 0U ? nullptr : _aux.ptr;
  const std::string_view* const ignored_key = _ctx.ignored_key;
  if (ignored_key != nullptr) [[unlikely]] {
    _ctx.ignored_key = nullptr;
  }

  for (std::uint32_t elem = 0; elem < count; ++elem) {
    const char* key_ptr = nullptr;
    std::size_t key_len = 0U;
    if (_ctx.p < _ctx.end) [[likely]] {
      const std::byte* const p0 = _ctx.p;
      const std::uint8_t b = load_u8(p0);
      if ((b & 0xe0U) == 0xa0U) [[likely]] {
        const std::size_t len = b & 0x1fU;
        if (static_cast<std::size_t>(_ctx.end - (p0 + 1)) >= len) [[likely]] {
          key_ptr = reinterpret_cast<const char*>(p0 + 1);
          key_len = len;
          _ctx.p = p0 + 1 + len;
        }
      }
    }
    if (key_ptr == nullptr) [[unlikely]] {
      std::string_view tmp_sv;
      bool was_str = false;
      if (!rd_str_slow(_ctx, tmp_sv, was_str)) {
        if (_ctx.hit_msgpackr_record) return false;
        if (!_ctx.err) {
          _ctx.err = Error("Key in element " + std::to_string(elem) +
                           " was not a string.");
        }
        return false;
      }
      key_ptr = tmp_sv.data();
      key_len = tmp_sv.size();
    }

    if (peek_is_undefined(_ctx)) [[unlikely]] {
      if (validate_utf8 && !is_valid_utf8_ptr(key_ptr, key_len)) {
        return set_ctx_err(_ctx, "Invalid UTF-8 in MessagePack string");
      }
      _ctx.p += 3;
      continue;
    }

    int idx = -1;
    if (elem < n_in_order) [[likely]] {
      std::size_t s = 0U;
      std::size_t exp_len = 0U;
      if constexpr (std::endian::native == std::endian::little) {
        std::uint32_t pair = 0U;
        std::memcpy(&pair, names_offs + elem * 2U, sizeof(pair));
        s = pair & 0xFFFFU;
        exp_len = (pair >> 16U) - s;
      } else {
        s = rfl::internal::packed_names_detail::load_u16_le(names_offs +
                                                            elem * 2U);
        exp_len = rfl::internal::packed_names_detail::load_u16_le(
                      names_offs + (elem + 1U) * 2U) -
                  s;
      }
      if (key_len == exp_len &&
          rfl::internal::direct::fast_key_eq(key_ptr, names_blob + s, key_len))
          [[likely]] {
        idx = static_cast<int>(elem);
      }
    }
    if (idx < 0) [[unlikely]] {
      idx = mp_match_key_oob(_plan_blob, names_offs, names_blob, key_ptr,
                             key_len);
    }

    if (validate_utf8 &&
        (idx < 0 || (plan_flags & kMpReadPlanAllNamesAscii) == 0U))
        [[unlikely]] {
      if (!is_valid_utf8_ptr(key_ptr, key_len)) {
        return set_ctx_err(_ctx, "Invalid UTF-8 in MessagePack string");
      }
    }

    if (idx >= 0) [[likely]] {
      const auto u = static_cast<std::size_t>(idx);
      MpReadFieldDesc fd{};
      std::memcpy(&fd, fields_raw + u * sizeof(MpReadFieldDesc), sizeof(fd));
      if (fd.kind == MpFieldKind::SkipField) [[unlikely]] {
        if (!mp_skip_value(_ctx)) return false;
        continue;
      }
      const std::uint64_t bit_mask = std::uint64_t{1} << (u & 63U);
      if ((seen[u >> 6] & bit_mask) != 0ULL) [[unlikely]] {
        if (!mp_skip_value(_ctx)) return false;
        continue;
      }
      seen[u >> 6] |= bit_mask;
      const std::byte* const val_start = _ctx.p;
      if (!mp_read_field_value(_ctx, fd, _custom, has_custom, _ptrs[u],
                               slots_mode)) [[unlikely]] {
        const std::string_view fname =
            rfl::internal::packed_field_name(_packed_names, u);
        if (!record_field_err_and_skip(_ctx, fname, val_start, fail_fast,
                                       errs)) {
          return false;
        }
      }
    } else if (ignored_key &&
               std::string_view(key_ptr, key_len) == *ignored_key) {
      if (!mp_skip_value(_ctx)) return false;
    } else if (pos_extra >= 0) {
      if (aux_ops && aux_ops->extra_read_fn) {
        const std::string_view key_sv(key_ptr, key_len);
        const std::byte* const val_start = _ctx.p;
        if (!aux_ops->extra_read_fn(_ctx, _ptrs[pos_extra], key_sv))
            [[unlikely]] {
          if (!record_field_err_and_skip(_ctx, key_sv, val_start, fail_fast,
                                         errs)) {
            return false;
          }
        }
      } else {
        if (!mp_skip_value(_ctx)) return false;
      }
    } else if ((plan_flags & kMpReadPlanNoExtraFields) != 0U) [[unlikely]] {
      if (!mp_skip_value(_ctx)) return false;
      const std::string_view key_sv(key_ptr, key_len);
      Error uerr =
          (plan_flags & kMpReadPlanHasDefaultOrDim) != 0U
              ? parsing::make_unused_field_with_default_error(key_sv)
              : parsing::make_unused_field_error(key_sv);
      if (fail_fast) {
        _ctx.err = std::move(uerr);
        return false;
      }
      errs.push_back(std::move(uerr));
    } else {
      if (!mp_skip_value(_ctx)) return false;
    }
  }

  MpReadPlan hdr{};
  std::memcpy(&hdr, _plan_blob, sizeof(hdr));
  const std::uint64_t miss0 = hdr.required_mask & ~seen[0];
  const std::uint64_t miss1 =
      (aux_ops != nullptr) ? (aux_ops->required_mask_hi & ~seen[1]) : 0ULL;
  if ((miss0 | miss1) != 0ULL) [[unlikely]] {
    if (!collect_missing_field_errs(_ctx, _packed_names, miss0, miss1,
                                    fail_fast, errs)) {
      return false;
    }
  }

  if (!errs.empty()) [[unlikely]] {
    _ctx.err = parsing::to_single_error(std::move(errs));
    return false;
  }

  if (!slots_mode && !_ctx.fresh_empty) {
    const std::uint64_t rst0 = hdr.resettable_mask & ~seen[0];
    const std::uint64_t rst1 =
        (aux_ops != nullptr) ? (aux_ops->resettable_mask_hi & ~seen[1]) : 0ULL;
    if ((rst0 | rst1) != 0ULL) [[unlikely]] {
      mp_reset_unseen_opt_fields(_aux, plan_flags, fields_raw, _ptrs, rst0,
                                 rst1);
    }
  }

  if (check_eof && _ctx.p != _ctx.end) [[unlikely]] {
    return set_ctx_err(_ctx, "Trailing bytes after MessagePack value");
  }

  return true;
}

bool mp_read_struct_table_ignored(MpReadCtx& _ctx, const std::byte* _plan_blob,
                                  const void* _packed_names, void* const* _ptrs,
                                  const MpReadCustomArg _custom,
                                  const MpReadAuxArg _aux,
                                  const std::string_view* _ignored_key) {
  const std::string_view* const prev = _ctx.ignored_key;
  _ctx.ignored_key = _ignored_key;
  const bool ok =
      mp_read_struct_table(_ctx, _plan_blob, _packed_names, _ptrs, _custom, _aux);
  _ctx.ignored_key = prev;
  return ok;
}

bool mp_read_empty_struct(MpReadCtx& _ctx, const bool _no_extra_fields,
                          const bool _fail_fast,
                          const std::string_view* _ignored_key) {
  std::uint32_t count = 0;
  if (!rd_map_header_raw(_ctx, count)) return false;
  if (count == 0U) [[likely]]
    return true;
  DepthGuard dg(_ctx.depth);
  std::vector<Error> errs;
  for (std::uint32_t i = 0; i < count; ++i) {
    std::string_view ksv;
    if (!mp_read_map_key_str(_ctx, i, ksv)) return false;
    if (peek_is_undefined(_ctx)) {
      _ctx.p += 3;
      continue;
    }
    if (!mp_skip_value(_ctx)) return false;
    if (_ignored_key && ksv == *_ignored_key) continue;
    if (_no_extra_fields) {
      Error uerr = parsing::make_unused_field_error(ksv);
      if (_fail_fast) {
        _ctx.err = std::move(uerr);
        return false;
      }
      errs.push_back(std::move(uerr));
    }
  }
  if (!errs.empty()) {
    _ctx.err = parsing::to_single_error(std::move(errs));
    return false;
  }
  return true;
}

std::optional<Error> mp_read_root(const std::span<const std::byte> _bytes,
                                  const ReadOptions& _opts, void* _opt_out,
                                  const MpReadCustomFn _read_fn,
                                  const MpResetOptFn _reset_fn) noexcept {
  if (_bytes.empty()) [[unlikely]] {
    return Error("Empty MessagePack input");
  }
  ReadOptions clamped = _opts;
  clamped.max_depth = std::clamp(clamped.max_depth, 1, 1024);

  MpReadCtx ctx{};
  ctx.start = _bytes.data();
  ctx.p = _bytes.data();
  ctx.end = _bytes.data() + _bytes.size();
  ctx.opts = clamped;

  if (_read_fn(ctx, _opt_out)) [[likely]] {
    if (ctx.p == ctx.end) [[likely]] {
      return std::nullopt;
    }
    _reset_fn(_opt_out);
    return Error("Trailing bytes after MessagePack value");
  }

  if (ctx.hit_msgpackr_record) [[unlikely]] {
    return mp_read_root_record_fallback(_bytes, clamped, _opt_out, _read_fn,
                                        _reset_fn);
  }

  _reset_fn(_opt_out);
  return ctx.err ? std::move(*ctx.err)
                 : Error("Failed to parse MessagePack input.");
}

std::optional<Error> mp_read_root_struct_in_place(
    const std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const MpReadPlanRef* _plan, void* const* _ptrs) noexcept {
  alignas(Error) std::byte err_buf[sizeof(Error)];
  if (mp_read_root_struct_in_place_into_buf(_bytes, _opts, _plan, _ptrs,
                                            err_buf)) [[likely]] {
    return std::nullopt;
  }
  Error* const src = std::launder(reinterpret_cast<Error*>(err_buf));
  std::optional<Error> out(std::move(*src));
  src->~Error();
  return out;
}

std::optional<Error> mp_read_root_struct_in_place_resettable(
    const std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const MpReadPlanRef* _plan, void** _ptrs, void* _obj,
    const MpResetAndRetieFn _reset_obj_fn) noexcept {
  alignas(Error) std::byte err_buf[sizeof(Error)];
  if (mp_read_root_struct_in_place_resettable_into_buf(
          _bytes, _opts, _plan, _ptrs, err_buf, _obj, _reset_obj_fn))
      [[likely]] {
    return std::nullopt;
  }
  Error* const src = std::launder(reinterpret_cast<Error*>(err_buf));
  std::optional<Error> out(std::move(*src));
  src->~Error();
  return out;
}

namespace {

RFL_COLD RFL_NOINLINE std::optional<Error> mp_read_root_node_norm_fallback(
    const MsgPackDoc& _doc, const std::uint32_t _idx, void* _opt_out,
    const MpReadCustomFn _read_fn, const MpResetOptFn _reset_fn) noexcept {
  DirectMsgPackBuf norm_buf(false);
  write_node_to_direct_buf(_doc, _idx, norm_buf);
  ReadOptions norm_opts{};
  norm_opts.max_depth = 1024;
  norm_opts.allow_msgpackr_records = false;
  norm_opts.allow_msgpackr_undefined = false;
  return mp_read_root(norm_buf.span(), norm_opts, _opt_out, _read_fn,
                      _reset_fn);
}

RFL_COLD RFL_NOINLINE bool mp_read_root_node_struct_norm_fallback_into_buf(
    const MsgPackDoc& _doc, const std::uint32_t _idx,
    const MpReadPlanRef* _plan, void* const* _ptrs, void* _err_buf) noexcept {
  DirectMsgPackBuf norm_buf(false);
  write_node_to_direct_buf(_doc, _idx, norm_buf);
  ReadOptions norm_opts{};
  norm_opts.max_depth = 1024;
  norm_opts.allow_msgpackr_records = false;
  norm_opts.allow_msgpackr_undefined = false;
  return mp_read_root_struct_in_place_into_buf(norm_buf.span(), norm_opts,
                                               _plan, _ptrs, _err_buf);
}

}  // namespace

std::optional<Error> mp_read_root_node(const MsgPackDoc* _doc,
                                       const std::uint32_t _idx, void* _opt_out,
                                       const MpReadCustomFn _read_fn,
                                       const MpResetOptFn _reset_fn) noexcept {
  if (!_doc) [[unlikely]] {
    return Error("Null MessagePack document.");
  }
  const auto& n = _doc->node(_idx);
  if (!_doc->used_records && n.kind != NodeKind::Undefined) [[likely]] {
    ReadOptions slice_opts{};
    slice_opts.max_depth = 1024;
    slice_opts.allow_msgpackr_records = false;
    slice_opts.allow_msgpackr_undefined = true;
    return mp_read_root(_doc->raw_slice(n), slice_opts, _opt_out, _read_fn,
                        _reset_fn);
  }
  return mp_read_root_node_norm_fallback(*_doc, _idx, _opt_out, _read_fn,
                                         _reset_fn);
}

std::optional<Error> mp_read_root_node_struct_in_place(
    const MsgPackDoc* _doc, const std::uint32_t _idx,
    const MpReadPlanRef* _plan, void* const* _ptrs) noexcept {
  alignas(Error) std::byte err_buf[sizeof(Error)];
  if (mp_read_root_node_struct_in_place_into_buf(_doc, _idx, _plan, _ptrs,
                                                 err_buf)) [[likely]] {
    return std::nullopt;
  }
  Error* const src = std::launder(reinterpret_cast<Error*>(err_buf));
  std::optional<Error> out(std::move(*src));
  src->~Error();
  return out;
}

RFL_COLD void mp_set_default_opt_err(MpReadCtx& _ctx) noexcept {
  _ctx.err = Error("Failed to default-construct optional field.");
}

namespace {

RFL_COLD RFL_NOINLINE bool mp_read_root_struct_slots_record_fallback(
    const std::span<const std::byte> _bytes, const ReadOptions& _clamped,
    const MpReadPlanRef* _plan, void* _raw_out,
    const MpReadSlotsIntoRawFn _slots_fn) noexcept {
  DirectMsgPackBuf norm_buf(false);
  if (auto err = mp_normalize_records_to_buf(_bytes, _clamped, norm_buf)) {
    ::new (_raw_out) Error(std::move(*err));
    return false;
  }
  ReadOptions norm_opts = _clamped;
  norm_opts.allow_msgpackr_records = false;
  norm_opts.allow_msgpackr_undefined = false;
  MpReadCtx nctx{};
  const auto nspan = norm_buf.span();
  nctx.start = nspan.data();
  nctx.p = nspan.data();
  nctx.end = nspan.data() + nspan.size();
  nctx.opts = norm_opts;
  nctx.check_eof_at_depth0 = true;
  if (_slots_fn(nctx, _plan, _raw_out, nullptr)) {
    return true;
  }
  ::new (_raw_out) Error(nctx.err ? std::move(*nctx.err)
                                  : Error("Failed to parse MessagePack input."));
  return false;
}

RFL_COLD RFL_NOINLINE bool mp_read_root_node_struct_slots_norm_fallback(
    const MsgPackDoc& _doc, const std::uint32_t _idx,
    const MpReadPlanRef* _plan, void* _raw_out,
    const MpReadSlotsIntoRawFn _slots_fn) noexcept {
  DirectMsgPackBuf norm_buf(false);
  write_node_to_direct_buf(_doc, _idx, norm_buf);
  ReadOptions norm_opts{};
  norm_opts.max_depth = 1024;
  norm_opts.allow_msgpackr_records = false;
  norm_opts.allow_msgpackr_undefined = false;
  return mp_read_root_struct_slots_into_err(norm_buf.span(), norm_opts, _plan,
                                            _raw_out, _slots_fn);
}

}  // namespace

bool mp_read_struct_slots_builtin(MpReadCtx& _ctx, const MpReadPlanRef* _plan,
                                  void* const* _ptrs,
                                  const std::string_view* _ignored_key) {
  mp_init_builtin_slots(_plan->blob, _ptrs);
  struct BuiltinSlotsGuard {
    const std::byte* blob;
    void* const* ptrs;
    bool active;
    RFL_ALWAYS_INLINE ~BuiltinSlotsGuard() noexcept {
      if (active) [[unlikely]] {
        mp_destroy_builtin_slots(blob, ptrs);
      }
    }
  } guard{_plan->blob, _ptrs, true};
  const bool ok =
      _ignored_key
          ? mp_read_struct_table_ignored(_ctx, _plan->blob, _plan->packed_names,
                                         _ptrs, _plan->custom, _plan->aux,
                                         _ignored_key)
          : mp_read_struct_table(_ctx, _plan->blob, _plan->packed_names, _ptrs,
                                 _plan->custom, _plan->aux);
  if (ok) [[likely]] {
    guard.active = false;
    return true;
  }
  return false;
}

bool mp_read_root_struct_slots_plain_into_err(
    const std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const std::byte* const _plan_blob, const void* const _packed_names,
    void* _raw_out, const MpReadSlotsIntoRawFn _slots_fn) noexcept {
  if (_bytes.empty()) [[unlikely]] {
    ::new (_raw_out) Error("Empty MessagePack input");
    return false;
  }
  ReadOptions clamped = _opts;
  clamped.max_depth = std::clamp(clamped.max_depth, 1, 1024);

  MpReadCtx ctx{};
  ctx.start = _bytes.data();
  ctx.p = _bytes.data();
  ctx.end = _bytes.data() + _bytes.size();
  ctx.opts = clamped;
  ctx.check_eof_at_depth0 = true;

  const MpReadPlanRef plan{_plan_blob, _packed_names, {}, {}, false};
  if (_slots_fn(ctx, &plan, _raw_out, nullptr)) [[likely]] {
    return true;
  }

  if (ctx.hit_msgpackr_record) [[unlikely]] {
    return mp_read_root_struct_slots_record_fallback(_bytes, clamped, &plan,
                                                     _raw_out, _slots_fn);
  }

  ::new (_raw_out) Error(ctx.err ? std::move(*ctx.err)
                                 : Error("Failed to parse MessagePack input."));
  return false;
}

bool mp_read_root_struct_slots_into_err(
    const std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const MpReadPlanRef* _plan, void* _raw_out,
    const MpReadSlotsIntoRawFn _slots_fn) noexcept {
  if (_bytes.empty()) [[unlikely]] {
    ::new (_raw_out) Error("Empty MessagePack input");
    return false;
  }
  ReadOptions clamped = _opts;
  clamped.max_depth = std::clamp(clamped.max_depth, 1, 1024);

  MpReadCtx ctx{};
  ctx.start = _bytes.data();
  ctx.p = _bytes.data();
  ctx.end = _bytes.data() + _bytes.size();
  ctx.opts = clamped;
  ctx.check_eof_at_depth0 = true;

  if (_slots_fn(ctx, _plan, _raw_out, nullptr)) [[likely]] {
    return true;
  }

  if (ctx.hit_msgpackr_record) [[unlikely]] {
    return mp_read_root_struct_slots_record_fallback(_bytes, clamped, _plan,
                                                     _raw_out, _slots_fn);
  }

  ::new (_raw_out) Error(ctx.err ? std::move(*ctx.err)
                                 : Error("Failed to parse MessagePack input."));
  return false;
}

bool mp_read_root_node_struct_slots_into_err(
    const MsgPackDoc* _doc, const std::uint32_t _idx,
    const MpReadPlanRef* _plan, void* _raw_out,
    const MpReadSlotsIntoRawFn _slots_fn) noexcept {
  if (!_doc) [[unlikely]] {
    ::new (_raw_out) Error("Null MessagePack document.");
    return false;
  }
  const auto& n = _doc->node(_idx);
  if (!_doc->used_records && n.kind != NodeKind::Undefined) [[likely]] {
    ReadOptions slice_opts{};
    slice_opts.max_depth = 1024;
    slice_opts.allow_msgpackr_records = false;
    slice_opts.allow_msgpackr_undefined = true;
    return mp_read_root_struct_slots_into_err(_doc->raw_slice(n), slice_opts,
                                              _plan, _raw_out, _slots_fn);
  }
  return mp_read_root_node_struct_slots_norm_fallback(*_doc, _idx, _plan,
                                                      _raw_out, _slots_fn);
}

bool mp_read_root_struct_plain_into_buf(
    const std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const std::byte* const _plan_blob, const void* const _packed_names,
    void* const* _ptrs, void* _err_buf) noexcept {
  if (_bytes.empty()) [[unlikely]] {
    ::new (_err_buf) Error("Empty MessagePack input");
    return false;
  }
  ReadOptions clamped = _opts;
  clamped.max_depth = std::clamp(clamped.max_depth, 1, 1024);

  MpReadCtx ctx{};
  ctx.start = _bytes.data();
  ctx.p = _bytes.data();
  ctx.end = _bytes.data() + _bytes.size();
  ctx.opts = clamped;
  ctx.check_eof_at_depth0 = true;
  ctx.fresh_empty = true;

  if (mp_read_struct_table(ctx, _plan_blob, _packed_names, _ptrs, {}, {}))
      [[likely]] {
    return true;
  }

  const MpReadPlanRef plan{_plan_blob, _packed_names, {}, {}, true};
  return mp_read_root_struct_fail_cold(ctx, _bytes, clamped, &plan, _ptrs,
                                       _err_buf, nullptr, nullptr);
}

bool mp_read_root_struct_in_place_into_buf(
    const std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const MpReadPlanRef* _plan, void* const* _ptrs, void* _err_buf) noexcept {
  if (_bytes.empty()) [[unlikely]] {
    ::new (_err_buf) Error("Empty MessagePack input");
    return false;
  }
  ReadOptions clamped = _opts;
  clamped.max_depth = std::clamp(clamped.max_depth, 1, 1024);

  MpReadCtx ctx{};
  ctx.start = _bytes.data();
  ctx.p = _bytes.data();
  ctx.end = _bytes.data() + _bytes.size();
  ctx.opts = clamped;
  ctx.check_eof_at_depth0 = true;
  ctx.fresh_empty = _plan->fresh_empty;

  if (mp_read_struct_table(ctx, _plan->blob, _plan->packed_names, _ptrs,
                           _plan->custom, _plan->aux)) [[likely]] {
    return true;
  }

  return mp_read_root_struct_fail_cold(ctx, _bytes, clamped, _plan, _ptrs,
                                       _err_buf, nullptr, nullptr);
}

bool mp_read_root_struct_in_place_resettable_into_buf(
    const std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const MpReadPlanRef* _plan, void** _ptrs, void* _err_buf, void* _obj,
    const MpResetAndRetieFn _reset_obj_fn) noexcept {
  if (_bytes.empty()) [[unlikely]] {
    ::new (_err_buf) Error("Empty MessagePack input");
    return false;
  }
  ReadOptions clamped = _opts;
  clamped.max_depth = std::clamp(clamped.max_depth, 1, 1024);

  MpReadCtx ctx{};
  ctx.start = _bytes.data();
  ctx.p = _bytes.data();
  ctx.end = _bytes.data() + _bytes.size();
  ctx.opts = clamped;
  ctx.check_eof_at_depth0 = true;
  ctx.fresh_empty = _plan->fresh_empty;

  if (mp_read_struct_table(ctx, _plan->blob, _plan->packed_names, _ptrs,
                           _plan->custom, _plan->aux)) [[likely]] {
    return true;
  }

  return mp_read_root_struct_fail_cold(ctx, _bytes, clamped, _plan, _ptrs,
                                       _err_buf, _obj, _reset_obj_fn);
}

bool mp_read_root_node_struct_plain_into_buf(
    const MsgPackDoc* _doc, const std::uint32_t _idx,
    const std::byte* const _plan_blob, const void* const _packed_names,
    void* const* _ptrs, void* _err_buf) noexcept {
  const MpReadPlanRef plan{_plan_blob, _packed_names, {}, {}, true};
  return mp_read_root_node_struct_in_place_into_buf(_doc, _idx, &plan, _ptrs,
                                                    _err_buf);
}

bool mp_read_root_node_struct_in_place_into_buf(
    const MsgPackDoc* _doc, const std::uint32_t _idx,
    const MpReadPlanRef* _plan, void* const* _ptrs, void* _err_buf) noexcept {
  if (!_doc) [[unlikely]] {
    ::new (_err_buf) Error("Null MessagePack document.");
    return false;
  }
  const auto& n = _doc->node(_idx);
  if (!_doc->used_records && n.kind != NodeKind::Undefined) [[likely]] {
    ReadOptions slice_opts{};
    slice_opts.max_depth = 1024;
    slice_opts.allow_msgpackr_records = false;
    slice_opts.allow_msgpackr_undefined = true;
    return mp_read_root_struct_in_place_into_buf(_doc->raw_slice(n), slice_opts,
                                                 _plan, _ptrs, _err_buf);
  }
  return mp_read_root_node_struct_norm_fallback_into_buf(*_doc, _idx, _plan,
                                                        _ptrs, _err_buf);
}

RFL_COLD void mp_move_and_destroy_err_into(void* _dst,
                                           void* _err_buf) noexcept {
  Error* const src = std::launder(static_cast<Error*>(_err_buf));
  ::new (_dst) Error(std::move(*src));
  src->~Error();
}

RFL_COLD Error mp_null_ptr_error() noexcept {
  return Error("Null MessagePack buffer pointer.");
}

RFL_COLD bool mp_fail_err(MpReadCtx& _ctx, Error&& _err) noexcept {
  _ctx.err = std::move(_err);
  return false;
}

RFL_COLD bool mp_fail_msg(MpReadCtx& _ctx, const char* const _msg) noexcept {
  _ctx.err = Error(_msg);
  return false;
}

namespace {

RFL_ALWAYS_INLINE std::size_t read_packed_name_len(
    const std::uint8_t*& _p) noexcept {
  std::size_t slen = *_p++;
  if (slen == 255U) [[unlikely]] {
    slen = static_cast<std::size_t>(_p[0]) |
           (static_cast<std::size_t>(_p[1]) << 8U);
    _p += 2;
  }
  return slen;
}

RFL_ALWAYS_INLINE std::int32_t find_packed_enum_name(
    const std::uint8_t* _packed_names, const std::size_t _n,
    const char* const _data, const std::size_t _len) noexcept {
  const std::uint8_t* p = _packed_names;
  for (std::size_t i = 0U; i < _n; ++i) {
    const std::size_t slen = read_packed_name_len(p);
    if (slen == _len && (_len == 0U || std::memcmp(p, _data, _len) == 0)) {
      return static_cast<std::int32_t>(i);
    }
    p += slen;
  }
  return -1;
}

}  // namespace

RFL_COLD void mp_set_enum_names_only_err(MpReadCtx& _ctx,
                                         const std::string_view _sv,
                                         const std::uint8_t* const _packed_names,
                                         const std::size_t _n) noexcept {
  std::string msg = "Invalid enum value: '";
  msg += _sv;
  msg += "'. Must be one of [";
  const std::uint8_t* p = _packed_names;
  for (std::size_t i = 0U; i < _n; ++i) {
    if (i > 0U) msg += ", ";
    const std::size_t slen = read_packed_name_len(p);
    msg.append(reinterpret_cast<const char*>(p), slen);
    p += slen;
  }
  msg += "].";
  _ctx.err = Error(std::move(msg));
}

std::int32_t mp_read_enum_name_index(MpReadCtx& _ctx,
                                     const std::uint8_t* const _packed_names,
                                     const std::size_t _n,
                                     const bool _names_only,
                                     std::string_view* const _out_sv) noexcept {
  // Fast inline fixstr path: exact byte-match against compile-time enum names
  // guarantees valid UTF-8 and skips mp_read_str_view call + UTF-8 scan.
  if (_ctx.p < _ctx.end) [[likely]] {
    const auto b = static_cast<std::uint8_t>(*_ctx.p);
    if ((b & 0xe0U) == 0xa0U) [[likely]] {
      const std::size_t len = static_cast<std::size_t>(b & 0x1fU);
      if (static_cast<std::size_t>(_ctx.end - _ctx.p) > len) [[likely]] {
        const char* const data = reinterpret_cast<const char*>(_ctx.p + 1);
        const std::int32_t hit =
            find_packed_enum_name(_packed_names, _n, data, len);
        if (hit >= 0) [[likely]] {
          _ctx.p += 1U + len;
          return hit;
        }
      }
    }
  }
  std::string_view sv;
  if (!mp_read_str_view(_ctx, sv)) [[unlikely]] {
    return -2;
  }
  const std::int32_t hit =
      find_packed_enum_name(_packed_names, _n, sv.data(), sv.size());
  if (hit >= 0) {
    return hit;
  }
  if (_names_only) {
    mp_set_enum_names_only_err(_ctx, sv, _packed_names, _n);
  } else if (_out_sv != nullptr) {
    *_out_sv = sv;
  }
  return -1;
}

RFL_COLD bool mp_parse_enum_signed_cold(MpReadCtx& _ctx,
                                        const std::string_view _sv,
                                        const std::int64_t _min_val,
                                        const std::int64_t _max_val,
                                        const std::uint8_t* const _packed_names,
                                        const std::size_t _n,
                                        std::int64_t& _out) noexcept {
  if (_sv.empty()) {
    mp_set_enum_names_only_err(_ctx, _sv, _packed_names, _n);
    return false;
  }
  std::size_t i = 0U;
  bool neg = false;
  if (_sv[0] == '-') {
    neg = true;
    i = 1U;
    if (i == _sv.size()) {
      mp_set_enum_names_only_err(_ctx, _sv, _packed_names, _n);
      return false;
    }
  }
  const std::uint64_t limit =
      neg ? static_cast<std::uint64_t>(0ULL -
                                       static_cast<std::uint64_t>(_min_val))
          : (_max_val >= 0 ? static_cast<std::uint64_t>(_max_val) : 0ULL);
  std::uint64_t acc = 0ULL;
  for (; i < _sv.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(_sv[i]);
    if (c < '0' || c > '9') {
      mp_set_enum_names_only_err(_ctx, _sv, _packed_names, _n);
      return false;
    }
    const std::uint64_t digit = static_cast<std::uint64_t>(c - '0');
    if (digit > limit || acc > (limit - digit) / 10ULL) {
      mp_set_enum_names_only_err(_ctx, _sv, _packed_names, _n);
      return false;
    }
    acc = acc * 10ULL + digit;
  }
  const std::int64_t val =
      neg ? static_cast<std::int64_t>(0ULL - acc)
          : static_cast<std::int64_t>(acc);
  if (val < _min_val || val > _max_val) {
    mp_set_enum_names_only_err(_ctx, _sv, _packed_names, _n);
    return false;
  }
  _out = val;
  return true;
}

RFL_COLD bool mp_parse_enum_unsigned_cold(
    MpReadCtx& _ctx, const std::string_view _sv, const std::uint64_t _max_val,
    const std::uint8_t* const _packed_names, const std::size_t _n,
    std::uint64_t& _out) noexcept {
  if (_sv.empty()) {
    mp_set_enum_names_only_err(_ctx, _sv, _packed_names, _n);
    return false;
  }
  std::uint64_t acc = 0ULL;
  for (const char ch : _sv) {
    const unsigned char c = static_cast<unsigned char>(ch);
    if (c < '0' || c > '9') {
      mp_set_enum_names_only_err(_ctx, _sv, _packed_names, _n);
      return false;
    }
    const std::uint64_t digit = static_cast<std::uint64_t>(c - '0');
    if (digit > _max_val || acc > (_max_val - digit) / 10ULL) {
      mp_set_enum_names_only_err(_ctx, _sv, _packed_names, _n);
      return false;
    }
    acc = acc * 10ULL + digit;
  }
  _out = acc;
  return true;
}

RFL_COLD void mp_wrap_elem_err(MpReadCtx& _ctx,
                               const std::uint32_t _idx) noexcept {
  if (!_ctx.hit_msgpackr_record && _ctx.err) {
    _ctx.err = parsing::wrap_error("", _idx, std::move(*_ctx.err));
  }
}

RFL_COLD void mp_wrap_field_err(MpReadCtx& _ctx,
                                const std::string_view _key) noexcept {
  if (!_ctx.hit_msgpackr_record && _ctx.err) {
    _ctx.err = parsing::wrap_field_error(_key, std::move(*_ctx.err));
  }
}

}  // namespace rfl::msgpack::native::internal
