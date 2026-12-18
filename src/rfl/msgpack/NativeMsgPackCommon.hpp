#ifndef RFL_MSGPACK_SRC_NATIVEMSGPackCOMMON_HPP_
#define RFL_MSGPACK_SRC_NATIVEMSGPackCOMMON_HPP_

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>

#include "rfl/internal/always_inline.hpp"
#include "rfl/internal/cold.hpp"
#include "rfl/internal/noinline.hpp"
#include "rfl/msgpack/internal/DirectMsgPackBuf.hpp"
#include "rfl/msgpack/internal/NativeMsgPack.hpp"

namespace rfl::msgpack::native::internal {

// ---------------------------------------------------------------------------
// Portable Endian Load / Store Helpers
// ---------------------------------------------------------------------------

RFL_ALWAYS_INLINE std::uint16_t bswap16(const std::uint16_t _v) noexcept {
#if defined(__GNUC__) || defined(__clang__)
  return __builtin_bswap16(_v);
#else
  return static_cast<std::uint16_t>((_v << 8U) | (_v >> 8U));
#endif
}

RFL_ALWAYS_INLINE std::uint32_t bswap32(const std::uint32_t _v) noexcept {
#if defined(__GNUC__) || defined(__clang__)
  return __builtin_bswap32(_v);
#else
  return ((_v & 0x000000ffU) << 24U) | ((_v & 0x0000ff00U) << 8U) |
         ((_v & 0x00ff0000U) >> 8U) | ((_v & 0xff000000U) >> 24U);
#endif
}

RFL_ALWAYS_INLINE std::uint64_t bswap64(const std::uint64_t _v) noexcept {
#if defined(__GNUC__) || defined(__clang__)
  return __builtin_bswap64(_v);
#else
  return ((_v & 0x00000000000000ffULL) << 56U) |
         ((_v & 0x000000000000ff00ULL) << 40U) |
         ((_v & 0x0000000000ff0000ULL) << 24U) |
         ((_v & 0x00000000ff000000ULL) << 8U) |
         ((_v & 0x000000ff00000000ULL) >> 8U) |
         ((_v & 0x0000ff0000000000ULL) >> 24U) |
         ((_v & 0x00ff000000000000ULL) >> 40U) |
         ((_v & 0xff00000000000000ULL) >> 56U);
#endif
}

RFL_ALWAYS_INLINE std::uint8_t load_u8(const std::byte* _p) noexcept {
  return static_cast<std::uint8_t>(_p[0]);
}

RFL_ALWAYS_INLINE std::uint8_t u8_at(const std::span<const std::byte> _buf,
                                     const std::size_t _pos) noexcept {
  return static_cast<std::uint8_t>(_buf[_pos]);
}

RFL_ALWAYS_INLINE std::uint16_t load_be16(const std::byte* _p) noexcept {
  std::uint16_t v = 0;
  std::memcpy(&v, _p, 2U);
  if constexpr (std::endian::native == std::endian::little) {
    return bswap16(v);
  }
  return v;
}

RFL_ALWAYS_INLINE std::uint32_t load_be32(const std::byte* _p) noexcept {
  std::uint32_t v = 0;
  std::memcpy(&v, _p, 4U);
  if constexpr (std::endian::native == std::endian::little) {
    return bswap32(v);
  }
  return v;
}

RFL_ALWAYS_INLINE std::uint64_t load_be64(const std::byte* _p) noexcept {
  std::uint64_t v = 0;
  std::memcpy(&v, _p, 8U);
  if constexpr (std::endian::native == std::endian::little) {
    return bswap64(v);
  }
  return v;
}

RFL_ALWAYS_INLINE void store_be16(std::byte* _dst,
                                  const std::uint16_t _v) noexcept {
  const std::uint16_t be =
      (std::endian::native == std::endian::little) ? bswap16(_v) : _v;
  std::memcpy(_dst, &be, 2U);
}

RFL_ALWAYS_INLINE void store_be32(std::byte* _dst,
                                  const std::uint32_t _v) noexcept {
  const std::uint32_t be =
      (std::endian::native == std::endian::little) ? bswap32(_v) : _v;
  std::memcpy(_dst, &be, 4U);
}

RFL_ALWAYS_INLINE void store_be64(std::byte* _dst,
                                  const std::uint64_t _v) noexcept {
  const std::uint64_t be =
      (std::endian::native == std::endian::little) ? bswap64(_v) : _v;
  std::memcpy(_dst, &be, 8U);
}

// ---------------------------------------------------------------------------
// Internal Cross-TU Helpers (Private to libreflectcpp)
// ---------------------------------------------------------------------------

RFL_COLD bool is_valid_utf8_slow_impl(const std::uint8_t* _p, std::size_t _n,
                                      std::size_t _i) noexcept;

RFL_ALWAYS_INLINE bool is_valid_utf8_ptr(const void* _ptr,
                                         const std::size_t _n) noexcept {
  const auto* p = static_cast<const std::uint8_t*>(_ptr);
  std::size_t i = 0;
  while (i + 8U <= _n) {
    std::uint64_t w = 0;
    std::memcpy(&w, p + i, 8U);
    if ((w & 0x8080808080808080ULL) != 0ULL) [[unlikely]] {
      return is_valid_utf8_slow_impl(p, _n, i);
    }
    i += 8U;
  }
  while (i < _n) {
    if (p[i] >= 0x80U) [[unlikely]] {
      return is_valid_utf8_slow_impl(p, _n, i);
    }
    ++i;
  }
  return true;
}

inline FrameScanResult::Status scan_str_header_common(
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
    _out_len = load_be16(_buf.data() + _pos + 1);
    _pos += 3U;
    return FrameScanResult::Status::Complete;
  }
  if (b == 0xdbU) {
    if (_buf.size() - _pos < 5U) return FrameScanResult::Status::Incomplete;
    _out_len = load_be32(_buf.data() + _pos + 1);
    _pos += 5U;
    return FrameScanResult::Status::Complete;
  }
  _err = "Expected MessagePack string in record definition key array";
  return FrameScanResult::Status::Malformed;
}

inline FrameScanResult::Status scan_array_header_common(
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
    _out_count = load_be16(_buf.data() + _pos + 1);
    _pos += 3U;
    return FrameScanResult::Status::Complete;
  }
  if (b == 0xddU) {
    if (_buf.size() - _pos < 5U) return FrameScanResult::Status::Incomplete;
    _out_count = load_be32(_buf.data() + _pos + 1);
    _pos += 5U;
    return FrameScanResult::Status::Complete;
  }
  _err = "Expected MessagePack array of field names after msgpackr record tag";
  return FrameScanResult::Status::Malformed;
}

}  // namespace rfl::msgpack::native::internal

#endif
