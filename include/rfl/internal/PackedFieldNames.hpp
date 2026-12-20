#ifndef RFL_INTERNAL_PACKEDFIELDNAMES_HPP_
#define RFL_INTERNAL_PACKEDFIELDNAMES_HPP_

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <type_traits>

#include "always_inline.hpp"

namespace rfl::internal {

/// Pure-`.rodata` zero-relocation field-name table backed by a single contiguous
/// byte array (strict single-object pointer provenance, zero cross-member
/// pointer arithmetic):
///   bytes [0..2): uint16_t count (little-endian)
///   bytes [2..4): uint16_t wide  (0 => uint16_t offsets, 1 => uint32_t)
///   bytes [4..kBlobOffset): offsets[count + 1] (little-endian)
///   bytes [kBlobOffset..kTotalBytes): contiguous UTF-8 field names
inline constexpr std::size_t kPackedNamesHeaderBytes = 4U;

namespace packed_names_detail {

RFL_ALWAYS_INLINE constexpr std::uint16_t load_u16_le(
    const char* const _p) noexcept {
  if (std::is_constant_evaluated() ||
      std::endian::native != std::endian::little) {
    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(static_cast<unsigned char>(_p[0])) |
        (static_cast<std::uint16_t>(static_cast<unsigned char>(_p[1])) << 8U));
  }
  std::uint16_t v = 0U;
  std::memcpy(&v, _p, sizeof(v));
  return v;
}

RFL_ALWAYS_INLINE constexpr std::uint32_t load_u32_le(
    const char* const _p) noexcept {
  if (std::is_constant_evaluated() ||
      std::endian::native != std::endian::little) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(_p[0])) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(_p[1]))
            << 8U) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(_p[2]))
            << 16U) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(_p[3]))
            << 24U);
  }
  std::uint32_t v = 0U;
  std::memcpy(&v, _p, sizeof(v));
  return v;
}

consteval void store_u16_le(char* const _p, const std::uint16_t _v) noexcept {
  _p[0] = static_cast<char>(_v & 0xFFU);
  _p[1] = static_cast<char>((_v >> 8U) & 0xFFU);
}

consteval void store_u32_le(char* const _p, const std::uint32_t _v) noexcept {
  _p[0] = static_cast<char>(_v & 0xFFU);
  _p[1] = static_cast<char>((_v >> 8U) & 0xFFU);
  _p[2] = static_cast<char>((_v >> 16U) & 0xFFU);
  _p[3] = static_cast<char>((_v >> 24U) & 0xFFU);
}

RFL_ALWAYS_INLINE constexpr std::uint64_t load_u64_le(
    const char* const _p) noexcept {
  if (std::is_constant_evaluated() ||
      std::endian::native != std::endian::little) {
    return static_cast<std::uint64_t>(load_u32_le(_p)) |
           (static_cast<std::uint64_t>(load_u32_le(_p + 4U)) << 32U);
  }
  std::uint64_t v = 0ULL;
  std::memcpy(&v, _p, sizeof(v));
  return v;
}

consteval void store_u64_le(char* const _p, const std::uint64_t _v) noexcept {
  store_u32_le(_p, static_cast<std::uint32_t>(_v & 0xFFFFFFFFULL));
  store_u32_le(_p + 4U, static_cast<std::uint32_t>(_v >> 32U));
}

}  // namespace packed_names_detail

template <std::size_t _kN, std::size_t _kBlobBytes, bool _kWide>
struct PackedFieldNamesStorage {
  static_assert(_kN <= 65535U,
                "PackedFieldNamesStorage supports at most 65535 names.");
  static_assert(_kBlobBytes <= 0xFFFFFFFFULL,
                "PackedFieldNamesStorage blob exceeds uint32_t range.");
  static_assert(_kWide || _kBlobBytes <= 65535U,
                "Narrow PackedFieldNamesStorage requires blob <= 65535 bytes.");

  static constexpr std::size_t kOffsetBytes = _kWide ? 4U : 2U;
  static constexpr std::size_t kBlobOffset =
      kPackedNamesHeaderBytes + (_kN + 1U) * kOffsetBytes;
  static constexpr std::size_t kTotalBytes =
      kBlobOffset + (_kBlobBytes > 0U ? _kBlobBytes : 1U);

  char data[kTotalBytes];

  RFL_ALWAYS_INLINE constexpr const char* raw() const noexcept { return data; }

  RFL_ALWAYS_INLINE constexpr std::string_view at(
      const std::size_t _i) const noexcept {
    if constexpr (_kWide) {
      const std::size_t s = packed_names_detail::load_u32_le(
          data + kPackedNamesHeaderBytes + _i * 4U);
      const std::size_t e = packed_names_detail::load_u32_le(
          data + kPackedNamesHeaderBytes + (_i + 1U) * 4U);
      return std::string_view(data + kBlobOffset + s, e - s);
    } else {
      const std::size_t s = packed_names_detail::load_u16_le(
          data + kPackedNamesHeaderBytes + _i * 2U);
      const std::size_t e = packed_names_detail::load_u16_le(
          data + kPackedNamesHeaderBytes + (_i + 1U) * 2U);
      return std::string_view(data + kBlobOffset + s, e - s);
    }
  }
};

using PackedFieldNamesNarrowSample = PackedFieldNamesStorage<1U, 4U, false>;
using PackedFieldNamesWideSample = PackedFieldNamesStorage<1U, 4U, true>;
static_assert(std::is_standard_layout_v<PackedFieldNamesNarrowSample>);
static_assert(std::is_standard_layout_v<PackedFieldNamesWideSample>);

/// Decoded header view of a `PackedFieldNamesStorage` blob so callers scanning
/// multiple field names hoist `count`/`wide`/`blob_off` decoding outside loops.
struct PackedFieldNamesView {
  const char* offs = nullptr;
  const char* blob = nullptr;
  std::size_t count = 0U;
  bool wide = false;

  RFL_ALWAYS_INLINE static PackedFieldNamesView decode(
      const void* const _packed) noexcept {
    const auto* const base = static_cast<const char*>(_packed);
    const std::size_t n = packed_names_detail::load_u16_le(base);
    const bool is_wide = (packed_names_detail::load_u16_le(base + 2U) != 0U);
    const std::size_t blob_off =
        kPackedNamesHeaderBytes + (n + 1U) * (is_wide ? 4U : 2U);
    return PackedFieldNamesView{
        base + kPackedNamesHeaderBytes,
        base + blob_off,
        n,
        is_wide,
    };
  }

  RFL_ALWAYS_INLINE std::string_view at_narrow(
      const std::size_t _i) const noexcept {
    const std::size_t s = packed_names_detail::load_u16_le(offs + _i * 2U);
    const std::size_t e =
        packed_names_detail::load_u16_le(offs + (_i + 1U) * 2U);
    return std::string_view(blob + s, e - s);
  }

  RFL_ALWAYS_INLINE std::string_view at_wide(
      const std::size_t _i) const noexcept {
    const std::size_t s = packed_names_detail::load_u32_le(offs + _i * 4U);
    const std::size_t e =
        packed_names_detail::load_u32_le(offs + (_i + 1U) * 4U);
    return std::string_view(blob + s, e - s);
  }

  RFL_ALWAYS_INLINE std::string_view at(const std::size_t _i) const noexcept {
    return wide ? at_wide(_i) : at_narrow(_i);
  }
};

RFL_ALWAYS_INLINE std::string_view packed_field_name(
    const void* const _packed, const std::size_t _i) noexcept {
  const auto view = PackedFieldNamesView::decode(_packed);
  if (!view.wide) [[likely]] {
    return view.at_narrow(_i);
  }
  return view.at_wide(_i);
}

template <std::size_t _kN, std::size_t _kBlobBytes>
inline constexpr std::size_t kPackedNamesTotalBytes =
    kPackedNamesHeaderBytes + (_kN + 1U) * ((_kBlobBytes > 65535U) ? 4U : 2U) +
    (_kBlobBytes > 0U ? _kBlobBytes : 1U);

template <std::size_t _kN, std::size_t _kBlobBytes, class _Getter>
consteval void write_packed_names_into(char* const _dst,
                                       _Getter _get) noexcept {
  static_assert(_kN <= 65535U,
                "write_packed_names_into supports at most 65535 names.");
  static_assert(_kBlobBytes <= 0xFFFFFFFFULL,
                "write_packed_names_into blob exceeds uint32_t range.");
  constexpr bool kWide = (_kBlobBytes > 65535U);
  constexpr std::size_t kOffBytes = kWide ? 4U : 2U;
  constexpr std::size_t kBlobOff =
      kPackedNamesHeaderBytes + (_kN + 1U) * kOffBytes;
  _dst[0] = static_cast<char>(_kN & 0xFFU);
  _dst[1] = static_cast<char>((_kN >> 8U) & 0xFFU);
  _dst[2] = static_cast<char>(kWide ? 1U : 0U);
  _dst[3] = 0;
  std::size_t pos = 0U;
  for (std::size_t i = 0U; i < _kN; ++i) {
    char* const op = _dst + kPackedNamesHeaderBytes + i * kOffBytes;
    if constexpr (kWide) {
      op[0] = static_cast<char>(pos & 0xFFU);
      op[1] = static_cast<char>((pos >> 8U) & 0xFFU);
      op[2] = static_cast<char>((pos >> 16U) & 0xFFU);
      op[3] = static_cast<char>((pos >> 24U) & 0xFFU);
    } else {
      op[0] = static_cast<char>(pos & 0xFFU);
      op[1] = static_cast<char>((pos >> 8U) & 0xFFU);
    }
    const std::string_view sv = _get(i);
    for (const char c : sv) _dst[kBlobOff + pos++] = c;
  }
  char* const end_op = _dst + kPackedNamesHeaderBytes + _kN * kOffBytes;
  if constexpr (kWide) {
    end_op[0] = static_cast<char>(pos & 0xFFU);
    end_op[1] = static_cast<char>((pos >> 8U) & 0xFFU);
    end_op[2] = static_cast<char>((pos >> 16U) & 0xFFU);
    end_op[3] = static_cast<char>((pos >> 24U) & 0xFFU);
  } else {
    end_op[0] = static_cast<char>(pos & 0xFFU);
    end_op[1] = static_cast<char>((pos >> 8U) & 0xFFU);
  }
}

template <std::size_t _kN, std::size_t _kBlobBytes, class _Getter>
consteval auto make_packed_field_names(_Getter _get) noexcept {
  static_assert(_kN <= 65535U,
                "make_packed_field_names supports at most 65535 names.");
  static_assert(_kBlobBytes <= 0xFFFFFFFFULL,
                "make_packed_field_names blob exceeds uint32_t range.");
  constexpr bool kWide = (_kBlobBytes > 65535U);
  PackedFieldNamesStorage<_kN, _kBlobBytes, kWide> out{};
  write_packed_names_into<_kN, _kBlobBytes>(out.data, _get);
  return out;
}

}  // namespace rfl::internal

#endif
