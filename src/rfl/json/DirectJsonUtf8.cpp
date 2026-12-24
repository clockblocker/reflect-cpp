// Independent implementation of Keiser-Lemire SIMD UTF-8 lookup4 validation
// fused with single-pass RFC 8259 JSON escape/quote scanning.
//
// Primary algorithm citations:
//   - John Keiser, Daniel Lemire, "Validating UTF-8 In Less Than One
//     Instruction Per Byte", Software: Practice and Experience 51(5):950-964,
//     2021 (https://doi.org/10.1002/spe.2920, https://arxiv.org/abs/2010.03090),
//     Sections 3-4 (3-table nibble lookup4 + 2/3-continuation carry + EOF
//     incomplete-tail check).
//   - Cross-checked against simdutf/simdutf @ 4cbcc805536102caf33745a581835f115a16cd90
//     (Apache-2.0 / MIT), src/generic/utf8_validation/utf8_lookup4_algorithm.h
//     and include/simdutf/internal/isadetection.h (CPUID + OSXSAVE/XGETBV).
//   - JSON escape fusion: unsigned control-byte detection via
//     `pandn(v, cmplt_epi8(v, 0x20))` combined with `== '"'` and `== '\\'`,
//     sharing the single memory load with lookup4 validation and using a
//     64-byte prefix mask (`kPrefixMask64 + (32 - tz)`) to finalize UTF-8
//     boundaries right before any ASCII escape/quote byte.

#include "rfl/json/internal/DirectJsonUtf8.hpp"

#include <bit>
#include <cstring>

#if (defined(__x86_64__) || defined(_M_AMD64)) && !defined(_M_ARM64EC)
#define RFL_UTF8_X86_64 1
#if defined(_MSC_VER)
#include <intrin.h>
#include <immintrin.h>
#else
#include <cpuid.h>
#include <immintrin.h>
#endif
#else
#define RFL_UTF8_X86_64 0
#endif

#if ((defined(__aarch64__) && defined(__ARM_NEON)) || defined(_M_ARM64) || \
     defined(_M_ARM64EC)) &&                                               \
    !defined(__AARCH64EB__) && !defined(__ARMEB__)
#define RFL_UTF8_NEON64 1
#if defined(_MSC_VER) && !defined(__clang__)
#include <arm64_neon.h>
#else
#include <arm_neon.h>
#endif
#else
#define RFL_UTF8_NEON64 0
#endif

#if RFL_UTF8_X86_64
#if defined(__clang__)
#define RFL_UTF8_TARGET_SSSE3 __attribute__((target("ssse3")))
#define RFL_UTF8_TARGET_AVX2 __attribute__((target("avx2")))
#define RFL_UTF8_VZEROUPPER() ((void)0)
#elif defined(__GNUC__)
#define RFL_UTF8_TARGET_SSSE3 __attribute__((target("ssse3")))
#define RFL_UTF8_TARGET_AVX2 __attribute__((target("avx2")))
// GCC with -fipa-ra may omit vzeroupper on exit to baseline SSE code.
#define RFL_UTF8_VZEROUPPER() _mm256_zeroupper()
#else
// MSVC allows SSSE3/AVX2 intrinsics without /arch flags and does not emit
// AVX2 instructions outside intrinsic calls.
#define RFL_UTF8_TARGET_SSSE3
#define RFL_UTF8_TARGET_AVX2
#define RFL_UTF8_VZEROUPPER() ((void)0)
#endif
#endif

namespace rfl::json::internal::utf8_simd {

namespace {

// Keiser-Lemire (SPE 2021 §3) error bitmask definitions.
inline constexpr std::uint8_t kTooShort = 1U << 0;      // 11______ 0_______ | 11______ 11______
inline constexpr std::uint8_t kTooLong = 1U << 1;       // 0_______ 10______
inline constexpr std::uint8_t kOverlong3 = 1U << 2;     // E0 80..9F
inline constexpr std::uint8_t kTooLarge = 1U << 3;      // F4 90..BF | F5..FF 90..BF
inline constexpr std::uint8_t kSurrogate = 1U << 4;     // ED A0..BF
inline constexpr std::uint8_t kOverlong2 = 1U << 5;     // C0..C1 80..BF
inline constexpr std::uint8_t kOverlong4 = 1U << 6;     // F0 80..8F | F5..FF 80..8F
inline constexpr std::uint8_t kTwoConts = 1U << 7;      // 10______ 10______
inline constexpr std::uint8_t kCarry = kTooShort | kTooLong | kTwoConts;

// 64-byte unaligned prefix mask table: reading W bytes at `kPrefixMask64 + (32 - tz)`
// produces 0xFF in lanes [0, tz) and 0x00 in lanes [tz, W) for 0 <= tz <= 32.
alignas(32) inline constexpr std::uint8_t kPrefixMask64[64] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
};

// RFC 3629 strict single-codepoint scalar validator (matches reflect-cpp's
// validate_utf8_len exactly; used for short tails and non-SIMD fallback).
inline std::size_t scalar_utf8_len(const char* _p,
                                   const char* const _end) noexcept {
  const auto b0 = static_cast<unsigned char>(_p[0]);
  const std::size_t rem = static_cast<std::size_t>(_end - _p);
  if (b0 >= 0xC2U && b0 <= 0xDFU) {
    return (rem >= 2U && (static_cast<unsigned char>(_p[1]) & 0xC0U) == 0x80U)
               ? 2U
               : 0U;
  }
  if (b0 >= 0xE0U && b0 <= 0xEFU) {
    if (rem >= 3U) {
      const auto b1 = static_cast<unsigned char>(_p[1]);
      const auto b2 = static_cast<unsigned char>(_p[2]);
      if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U &&
          !(b0 == 0xE0U && b1 < 0xA0U) && !(b0 == 0xEDU && b1 >= 0xA0U)) {
        return 3U;
      }
    }
    return 0U;
  }
  if (b0 >= 0xF0U && b0 <= 0xF4U) {
    if (rem >= 4U) {
      const auto b1 = static_cast<unsigned char>(_p[1]);
      const auto b2 = static_cast<unsigned char>(_p[2]);
      const auto b3 = static_cast<unsigned char>(_p[3]);
      if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U &&
          (b3 & 0xC0U) == 0x80U && !(b0 == 0xF0U && b1 < 0x90U) &&
          !(b0 == 0xF4U && b1 >= 0x90U)) {
        return 4U;
      }
    }
    return 0U;
  }
  return 0U;
}

inline bool is_json_escape_byte(const unsigned char _c) noexcept {
  return _c < 0x20U || _c == '"' || _c == '\\';
}

inline constexpr char kJsonEscChar[128] = {
    0, 0, 0, 0, 0, 0, 0, 0, 'b', 't', 'n', 0, 'f', 'r', 0, 0,   0,    0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0,   0,   0,   0, 0,   0,   0, '"', 0,    0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0,   0,   0,   0, 0,   0,   0, 0,   0,    0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0,   0,   0,   0, 0,   0,   0, 0,   0,    0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0,   0,   0,   0, 0,   0,   0, 0,   '\\', 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0,   0,   0,   0, 0,   0,   0, 0,   0,    0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0,   0,   0,   0, 0,   0,
};
inline constexpr char kJsonHex[] = "0123456789ABCDEF";

inline std::size_t emit_json_escape_inline(char* const _dst,
                                           const std::size_t _avail,
                                           const unsigned char _c) noexcept {
  const char esc = kJsonEscChar[_c];
  if (esc != 0) [[likely]] {
    if (_avail < 2U) [[unlikely]] return 0U;
    _dst[0] = '\\';
    _dst[1] = esc;
    return 2U;
  }
  if (_avail < 6U) [[unlikely]] return 0U;
  _dst[0] = '\\';
  _dst[1] = 'u';
  _dst[2] = '0';
  _dst[3] = '0';
  _dst[4] = kJsonHex[_c >> 4];
  _dst[5] = kJsonHex[_c & 0x0FU];
  return 6U;
}

inline FusedEscapeCopyResult copy_json_str_utf8_escaped_scalar_from(
    char* const _dst, const std::size_t _dst_cap, const char* const _src,
    const std::size_t _len, std::size_t _si, std::size_t _di) noexcept {
  while (_si < _len) {
    const auto c = static_cast<unsigned char>(_src[_si]);
    if (c < 0x80U) {
      if (is_json_escape_byte(c)) [[unlikely]] {
        const std::size_t wn =
            emit_json_escape_inline(_dst + _di, _dst_cap - _di, c);
        if (wn == 0U) [[unlikely]] return {_si, _di, true};
        _di += wn;
        ++_si;
      } else {
        if (_di >= _dst_cap) [[unlikely]] return {_si, _di, true};
        _dst[_di++] = static_cast<char>(c);
        ++_si;
      }
    } else {
      const std::size_t ulen = scalar_utf8_len(_src + _si, _src + _len);
      if (ulen == 0U) [[unlikely]] return {0U, 0U, false};
      if (_dst_cap - _di < ulen) [[unlikely]] return {_si, _di, true};
      std::memcpy(_dst + _di, _src + _si, ulen);
      _di += ulen;
      _si += ulen;
    }
  }
  return {_si, _di, true};
}

// ============================================================================
// Runtime x86-64 ISA Detection (CPUID + OSXSAVE/XGETBV)
// ============================================================================
#if RFL_UTF8_X86_64
inline void x86_cpuid(std::uint32_t _leaf, std::uint32_t _subleaf,
                      std::uint32_t& _eax, std::uint32_t& _ebx,
                      std::uint32_t& _ecx, std::uint32_t& _edx) noexcept {
#if defined(_MSC_VER)
  int info[4];
  __cpuidex(info, static_cast<int>(_leaf), static_cast<int>(_subleaf));
  _eax = static_cast<std::uint32_t>(info[0]);
  _ebx = static_cast<std::uint32_t>(info[1]);
  _ecx = static_cast<std::uint32_t>(info[2]);
  _edx = static_cast<std::uint32_t>(info[3]);
#else
  __cpuid_count(_leaf, _subleaf, _eax, _ebx, _ecx, _edx);
#endif
}

inline std::uint64_t x86_xgetbv0() noexcept {
#if defined(_MSC_VER)
  return _xgetbv(0);
#else
  std::uint32_t lo = 0, hi = 0;
  __asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
  return (static_cast<std::uint64_t>(hi) << 32) | lo;
#endif
}

IsaLevel detect_x86_isa() noexcept {
  std::uint32_t eax = 0, ebx = 0, ecx = 0, edx = 0;
  x86_cpuid(0, 0, eax, ebx, ecx, edx);
  const std::uint32_t max_leaf = eax;
  if (max_leaf < 1U) return IsaLevel::Scalar;

  x86_cpuid(1, 0, eax, ebx, ecx, edx);
  const bool has_ssse3 = (ecx & (1U << 9)) != 0U;
  const bool has_osxsave = (ecx & (1U << 27)) != 0U;
  const bool has_avx = (ecx & (1U << 28)) != 0U;

  if (has_osxsave && has_avx && max_leaf >= 7U) {
    const std::uint64_t xcr0 = x86_xgetbv0();
    // Both XMM (bit 1) and YMM (bit 2) OS state saving must be enabled.
    if ((xcr0 & 0x6ULL) == 0x6ULL) {
      x86_cpuid(7, 0, eax, ebx, ecx, edx);
      const bool has_avx2 = (ebx & (1U << 5)) != 0U;
      if (has_avx2) return IsaLevel::Avx2;
    }
  }
  if (has_ssse3) return IsaLevel::Ssse3;
  return IsaLevel::Scalar;
}
#endif

// ============================================================================
// SSSE3 (16-byte) Lookup4 + Fused JSON Escape Kernel
// ============================================================================
#if RFL_UTF8_X86_64
RFL_UTF8_TARGET_SSSE3
inline __m128i ssse3_check_utf8_block(const __m128i _v,
                                      const __m128i _prev) noexcept {
  const __m128i prev1 = _mm_alignr_epi8(_v, _prev, 15);
  const __m128i prev2 = _mm_alignr_epi8(_v, _prev, 14);
  const __m128i prev3 = _mm_alignr_epi8(_v, _prev, 13);

  const __m128i mask0f = _mm_set1_epi8(0x0F);
  const __m128i prev1_hi = _mm_and_si128(_mm_srli_epi16(prev1, 4), mask0f);
  const __m128i prev1_lo = _mm_and_si128(prev1, mask0f);
  const __m128i cur_hi = _mm_and_si128(_mm_srli_epi16(_v, 4), mask0f);

  const __m128i tbl_b1_hi = _mm_setr_epi8(
      kTooLong, kTooLong, kTooLong, kTooLong, kTooLong, kTooLong, kTooLong,
      kTooLong, static_cast<char>(kTwoConts), static_cast<char>(kTwoConts),
      static_cast<char>(kTwoConts), static_cast<char>(kTwoConts),
      static_cast<char>(kTooShort | kOverlong2), kTooShort,
      static_cast<char>(kTooShort | kOverlong3 | kSurrogate),
      static_cast<char>(kTooShort | kTooLarge | kOverlong4));

  const __m128i tbl_b1_lo = _mm_setr_epi8(
      static_cast<char>(kCarry | kOverlong3 | kOverlong2 | kOverlong4),
      static_cast<char>(kCarry | kOverlong2), static_cast<char>(kCarry),
      static_cast<char>(kCarry), static_cast<char>(kCarry | kTooLarge),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4 | kSurrogate),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4));

  const __m128i tbl_b2_hi = _mm_setr_epi8(
      kTooShort, kTooShort, kTooShort, kTooShort, kTooShort, kTooShort,
      kTooShort, kTooShort,
      static_cast<char>(kTooLong | kOverlong2 | kTwoConts | kOverlong3 |
                        kOverlong4),
      static_cast<char>(kTooLong | kOverlong2 | kTwoConts | kOverlong3 |
                        kTooLarge),
      static_cast<char>(kTooLong | kOverlong2 | kTwoConts | kSurrogate |
                        kTooLarge),
      static_cast<char>(kTooLong | kOverlong2 | kTwoConts | kSurrogate |
                        kTooLarge),
      kTooShort, kTooShort, kTooShort, kTooShort);

  const __m128i sc = _mm_and_si128(
      _mm_and_si128(_mm_shuffle_epi8(tbl_b1_hi, prev1_hi),
                    _mm_shuffle_epi8(tbl_b1_lo, prev1_lo)),
      _mm_shuffle_epi8(tbl_b2_hi, cur_hi));

  const __m128i is_3rd =
      _mm_subs_epu8(prev2, _mm_set1_epi8(static_cast<char>(0xDF)));
  const __m128i is_4th =
      _mm_subs_epu8(prev3, _mm_set1_epi8(static_cast<char>(0xEF)));
  const __m128i must23 =
      _mm_cmpgt_epi8(_mm_or_si128(is_3rd, is_4th), _mm_setzero_si128());
  const __m128i must23_80 =
      _mm_and_si128(must23, _mm_set1_epi8(static_cast<char>(0x80)));
  return _mm_xor_si128(must23_80, sc);
}

RFL_UTF8_TARGET_SSSE3
inline __m128i ssse3_is_incomplete(const __m128i _v) noexcept {
  const __m128i max_vals = _mm_setr_epi8(
      -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
      static_cast<char>(0xEF), static_cast<char>(0xDF),
      static_cast<char>(0xBF));
  return _mm_subs_epu8(_v, max_vals);
}

// SSE2-only zero check (no SSE4.1 ptest required).
RFL_UTF8_TARGET_SSSE3
inline bool ssse3_has_error(const __m128i _err) noexcept {
  return _mm_movemask_epi8(_mm_cmpeq_epi8(_err, _mm_setzero_si128())) !=
         0xFFFF;
}

// Exact JSON escape mask: bytes < 0x20 (unsigned!), '"', or '\\'.
// Uses `pandn(v, cmplt_epi8(v, 0x20))` so bytes >= 0x80 are NEVER flagged.
RFL_UTF8_TARGET_SSSE3
inline std::uint32_t ssse3_json_escape_mask(const __m128i _v) noexcept {
  const __m128i ctrl =
      _mm_andnot_si128(_v, _mm_cmplt_epi8(_v, _mm_set1_epi8(0x20)));
  const __m128i esc = _mm_or_si128(
      ctrl, _mm_or_si128(_mm_cmpeq_epi8(_v, _mm_set1_epi8('"')),
                         _mm_cmpeq_epi8(_v, _mm_set1_epi8('\\'))));
  return static_cast<std::uint32_t>(_mm_movemask_epi8(esc));
}

template <bool kCopy>
RFL_UTF8_TARGET_SSSE3
inline std::size_t ssse3_json_utf8_fused_impl(char* _dst, const char* _src,
                                              const std::size_t _len,
                                              bool& _valid_out) noexcept {
  if (_len < 16U) {
    if constexpr (kCopy) {
      const auto r = copy_json_str_utf8_scalar(_dst, _src, _len);
      _valid_out = r.valid;
      return r.consumed;
    } else {
      const auto r = scan_json_str_utf8_scalar(_src, _src + _len);
      _valid_out = r.valid;
      return r.valid ? static_cast<std::size_t>(r.stop - _src) : 0U;
    }
  }

  __m128i err = _mm_setzero_si128();
  __m128i prev_in = _mm_setzero_si128();
  __m128i prev_inc = _mm_setzero_si128();
  std::size_t i = 0U;

  while (i + 16U <= _len) {
    const __m128i v =
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(_src + i));
    const std::uint32_t esc = ssse3_json_escape_mask(v);
    if (esc == 0U) [[likely]] {
      if constexpr (kCopy) {
        _mm_storeu_si128(reinterpret_cast<__m128i*>(_dst + i), v);
      }
      if (_mm_movemask_epi8(v) == 0) {
        err = _mm_or_si128(err, prev_inc);
        prev_inc = _mm_setzero_si128();
        prev_in = v;
        if ((i == 16U || (i & 255U) == 0U) && ssse3_has_error(err)) [[unlikely]] {
          _valid_out = false;
          return 0U;
        }
      } else {
        err = _mm_or_si128(err, ssse3_check_utf8_block(v, prev_in));
        prev_inc = ssse3_is_incomplete(v);
        prev_in = v;
        if ((i == 0U || (i & 255U) == 0U) && ssse3_has_error(err)) [[unlikely]] {
          _valid_out = false;
          return 0U;
        }
      }
      i += 16U;
      continue;
    }
    const std::size_t tz = static_cast<std::size_t>(std::countr_zero(esc));
    if (tz == 0U) {
      err = _mm_or_si128(err, prev_inc);
    } else {
      const __m128i pm = _mm_loadu_si128(
          reinterpret_cast<const __m128i*>(kPrefixMask64 + (32U - tz)));
      const __m128i vp = _mm_and_si128(v, pm);
      if (_mm_movemask_epi8(vp) == 0) {
        err = _mm_or_si128(err, prev_inc);
      } else {
        err = _mm_or_si128(err, ssse3_check_utf8_block(vp, prev_in));
      }
      if constexpr (kCopy) {
        std::memcpy(_dst + i, _src + i, tz);
      }
    }
    _valid_out = !ssse3_has_error(err);
    return _valid_out ? (i + tz) : 0U;
  }

  // Remaining tail [i, _len): 0..15 bytes.
  const std::size_t rem = _len - i;
  if (rem == 0U) {
    err = _mm_or_si128(err, prev_inc);
    _valid_out = !ssse3_has_error(err);
    return _valid_out ? _len : 0U;
  }

  alignas(16) unsigned char tail[16]{};
  std::memcpy(tail, _src + i, rem);
  const __m128i tv = _mm_load_si128(reinterpret_cast<const __m128i*>(tail));
  const std::uint32_t valid_bits = (1U << rem) - 1U;
  const std::uint32_t esc = ssse3_json_escape_mask(tv) & valid_bits;
  if (esc == 0U) {
    if (_mm_movemask_epi8(tv) == 0) {
      err = _mm_or_si128(err, prev_inc);
    } else {
      // Zero byte at index `rem` automatically catches any incomplete sequence
      // at the end of `rem` bytes.
      err = _mm_or_si128(err, ssse3_check_utf8_block(tv, prev_in));
    }
    if constexpr (kCopy) {
      std::memcpy(_dst + i, tail, rem);
    }
    _valid_out = !ssse3_has_error(err);
    return _valid_out ? _len : 0U;
  }

  const std::size_t tz = static_cast<std::size_t>(std::countr_zero(esc));
  if (tz == 0U) {
    err = _mm_or_si128(err, prev_inc);
  } else {
    const __m128i pm = _mm_loadu_si128(
        reinterpret_cast<const __m128i*>(kPrefixMask64 + (32U - tz)));
    const __m128i vp = _mm_and_si128(tv, pm);
    if (_mm_movemask_epi8(vp) == 0) {
      err = _mm_or_si128(err, prev_inc);
    } else {
      err = _mm_or_si128(err, ssse3_check_utf8_block(vp, prev_in));
    }
    if constexpr (kCopy) {
      std::memcpy(_dst + i, tail, tz);
    }
  }
  _valid_out = !ssse3_has_error(err);
  return _valid_out ? (i + tz) : 0U;
}

RFL_UTF8_TARGET_SSSE3
inline FusedEscapeCopyResult ssse3_json_utf8_escaped_impl(
    char* const _dst, const std::size_t _dst_cap, const char* const _src,
    const std::size_t _len) noexcept {
  if (_len < 16U || _dst_cap < 16U) {
    return copy_json_str_utf8_escaped_scalar_from(_dst, _dst_cap, _src, _len,
                                                  0U, 0U);
  }
  __m128i err = _mm_setzero_si128();
  __m128i prev_in = _mm_setzero_si128();
  __m128i prev_inc = _mm_setzero_si128();
  std::size_t si = 0U;
  std::size_t di = 0U;

  while (si + 16U <= _len && _dst_cap - di >= 16U) {
    const __m128i v =
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(_src + si));
    const std::uint32_t esc = ssse3_json_escape_mask(v);
    if (esc == 0U) [[likely]] {
      _mm_storeu_si128(reinterpret_cast<__m128i*>(_dst + di), v);
      if (_mm_movemask_epi8(v) == 0) {
        err = _mm_or_si128(err, prev_inc);
        prev_inc = _mm_setzero_si128();
        prev_in = v;
      } else {
        err = _mm_or_si128(err, ssse3_check_utf8_block(v, prev_in));
        prev_inc = ssse3_is_incomplete(v);
        prev_in = v;
      }
      si += 16U;
      di += 16U;
      continue;
    }
    const std::size_t tz = static_cast<std::size_t>(std::countr_zero(esc));
    if (tz == 0U) {
      err = _mm_or_si128(err, prev_inc);
    } else {
      const __m128i pm = _mm_loadu_si128(
          reinterpret_cast<const __m128i*>(kPrefixMask64 + (32U - tz)));
      const __m128i vp = _mm_and_si128(v, pm);
      if (_mm_movemask_epi8(vp) == 0) {
        err = _mm_or_si128(err, prev_inc);
      } else {
        err = _mm_or_si128(err, ssse3_check_utf8_block(vp, prev_in));
      }
      std::memcpy(_dst + di, _src + si, tz);
      si += tz;
      di += tz;
    }
    prev_in = _mm_setzero_si128();
    prev_inc = _mm_setzero_si128();
    // Emit one or more consecutive ASCII escapes without exiting SIMD.
    do {
      const auto ch = static_cast<unsigned char>(_src[si]);
      const std::size_t wn =
          emit_json_escape_inline(_dst + di, _dst_cap - di, ch);
      if (wn == 0U) [[unlikely]] {
        if (ssse3_has_error(err)) return {0U, 0U, false};
        return {si, di, true};
      }
      di += wn;
      ++si;
    } while (si < _len && is_json_escape_byte(static_cast<unsigned char>(_src[si])));
  }

  // Finalize any incomplete sequence carried from SIMD blocks before handing
  // remaining tail bytes to scalar (ensuring exact UTF-8 boundary continuity).
  if (si < _len) {
    if (ssse3_has_error(prev_inc)) {
      // Back up to codepoint boundary inside the last SIMD block (<= 3 bytes).
      std::size_t back = 0U;
      while (back < 3U && back < si &&
             (static_cast<unsigned char>(_src[si - 1U - back]) & 0xC0U) == 0x80U) {
        ++back;
      }
      if (back < si) ++back;
      if (back <= di) {
        si -= back;
        di -= back;
        prev_inc = _mm_setzero_si128();
      }
    }
  } else {
    err = _mm_or_si128(err, prev_inc);
  }
  if (ssse3_has_error(err)) [[unlikely]] return {0U, 0U, false};
  return copy_json_str_utf8_escaped_scalar_from(_dst, _dst_cap, _src, _len, si,
                                                di);
}

// ============================================================================
// AVX2 (32-byte) Lookup4 + Fused JSON Escape Kernel
// ============================================================================
RFL_UTF8_TARGET_AVX2
inline __m256i avx2_prev_1(const __m256i _cur, const __m256i _prev) noexcept {
  return _mm256_alignr_epi8(_cur, _mm256_permute2x128_si256(_prev, _cur, 0x21),
                            15);
}

RFL_UTF8_TARGET_AVX2
inline __m256i avx2_prev_2(const __m256i _cur, const __m256i _prev) noexcept {
  return _mm256_alignr_epi8(_cur, _mm256_permute2x128_si256(_prev, _cur, 0x21),
                            14);
}

RFL_UTF8_TARGET_AVX2
inline __m256i avx2_prev_3(const __m256i _cur, const __m256i _prev) noexcept {
  return _mm256_alignr_epi8(_cur, _mm256_permute2x128_si256(_prev, _cur, 0x21),
                            13);
}

RFL_UTF8_TARGET_AVX2
inline __m256i avx2_check_utf8_block(const __m256i _v,
                                     const __m256i _prev) noexcept {
  const __m256i prev1 = avx2_prev_1(_v, _prev);
  const __m256i prev2 = avx2_prev_2(_v, _prev);
  const __m256i prev3 = avx2_prev_3(_v, _prev);

  const __m256i mask0f = _mm256_set1_epi8(0x0F);
  const __m256i prev1_hi = _mm256_and_si256(_mm256_srli_epi16(prev1, 4), mask0f);
  const __m256i prev1_lo = _mm256_and_si256(prev1, mask0f);
  const __m256i cur_hi = _mm256_and_si256(_mm256_srli_epi16(_v, 4), mask0f);

  const __m256i tbl_b1_hi = _mm256_setr_epi8(
      kTooLong, kTooLong, kTooLong, kTooLong, kTooLong, kTooLong, kTooLong,
      kTooLong, static_cast<char>(kTwoConts), static_cast<char>(kTwoConts),
      static_cast<char>(kTwoConts), static_cast<char>(kTwoConts),
      static_cast<char>(kTooShort | kOverlong2), kTooShort,
      static_cast<char>(kTooShort | kOverlong3 | kSurrogate),
      static_cast<char>(kTooShort | kTooLarge | kOverlong4), kTooLong, kTooLong,
      kTooLong, kTooLong, kTooLong, kTooLong, kTooLong, kTooLong,
      static_cast<char>(kTwoConts), static_cast<char>(kTwoConts),
      static_cast<char>(kTwoConts), static_cast<char>(kTwoConts),
      static_cast<char>(kTooShort | kOverlong2), kTooShort,
      static_cast<char>(kTooShort | kOverlong3 | kSurrogate),
      static_cast<char>(kTooShort | kTooLarge | kOverlong4));

  const __m256i tbl_b1_lo = _mm256_setr_epi8(
      static_cast<char>(kCarry | kOverlong3 | kOverlong2 | kOverlong4),
      static_cast<char>(kCarry | kOverlong2), static_cast<char>(kCarry),
      static_cast<char>(kCarry), static_cast<char>(kCarry | kTooLarge),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4 | kSurrogate),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kOverlong3 | kOverlong2 | kOverlong4),
      static_cast<char>(kCarry | kOverlong2), static_cast<char>(kCarry),
      static_cast<char>(kCarry), static_cast<char>(kCarry | kTooLarge),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4 | kSurrogate),
      static_cast<char>(kCarry | kTooLarge | kOverlong4),
      static_cast<char>(kCarry | kTooLarge | kOverlong4));

  const __m256i tbl_b2_hi = _mm256_setr_epi8(
      kTooShort, kTooShort, kTooShort, kTooShort, kTooShort, kTooShort,
      kTooShort, kTooShort,
      static_cast<char>(kTooLong | kOverlong2 | kTwoConts | kOverlong3 |
                        kOverlong4),
      static_cast<char>(kTooLong | kOverlong2 | kTwoConts | kOverlong3 |
                        kTooLarge),
      static_cast<char>(kTooLong | kOverlong2 | kTwoConts | kSurrogate |
                        kTooLarge),
      static_cast<char>(kTooLong | kOverlong2 | kTwoConts | kSurrogate |
                        kTooLarge),
      kTooShort, kTooShort, kTooShort, kTooShort, kTooShort, kTooShort,
      kTooShort, kTooShort, kTooShort, kTooShort, kTooShort, kTooShort,
      static_cast<char>(kTooLong | kOverlong2 | kTwoConts | kOverlong3 |
                        kOverlong4),
      static_cast<char>(kTooLong | kOverlong2 | kTwoConts | kOverlong3 |
                        kTooLarge),
      static_cast<char>(kTooLong | kOverlong2 | kTwoConts | kSurrogate |
                        kTooLarge),
      static_cast<char>(kTooLong | kOverlong2 | kTwoConts | kSurrogate |
                        kTooLarge),
      kTooShort, kTooShort, kTooShort, kTooShort);

  const __m256i sc = _mm256_and_si256(
      _mm256_and_si256(_mm256_shuffle_epi8(tbl_b1_hi, prev1_hi),
                       _mm256_shuffle_epi8(tbl_b1_lo, prev1_lo)),
      _mm256_shuffle_epi8(tbl_b2_hi, cur_hi));

  const __m256i is_3rd =
      _mm256_subs_epu8(prev2, _mm256_set1_epi8(static_cast<char>(0xDF)));
  const __m256i is_4th =
      _mm256_subs_epu8(prev3, _mm256_set1_epi8(static_cast<char>(0xEF)));
  const __m256i must23 =
      _mm256_cmpgt_epi8(_mm256_or_si256(is_3rd, is_4th), _mm256_setzero_si256());
  const __m256i must23_80 =
      _mm256_and_si256(must23, _mm256_set1_epi8(static_cast<char>(0x80)));
  return _mm256_xor_si256(must23_80, sc);
}

RFL_UTF8_TARGET_AVX2
inline __m256i avx2_is_incomplete(const __m256i _v) noexcept {
  const __m256i max_vals = _mm256_setr_epi8(
      -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
      -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, static_cast<char>(0xEF),
      static_cast<char>(0xDF), static_cast<char>(0xBF));
  return _mm256_subs_epu8(_v, max_vals);
}

RFL_UTF8_TARGET_AVX2
inline bool avx2_has_error(const __m256i _err) noexcept {
  return !_mm256_testz_si256(_err, _err);
}

RFL_UTF8_TARGET_AVX2
inline std::uint32_t avx2_json_escape_mask(const __m256i _v) noexcept {
  const __m256i ctrl =
      _mm256_andnot_si256(_v, _mm256_cmpgt_epi8(_mm256_set1_epi8(0x20), _v));
  const __m256i esc = _mm256_or_si256(
      ctrl, _mm256_or_si256(_mm256_cmpeq_epi8(_v, _mm256_set1_epi8('"')),
                            _mm256_cmpeq_epi8(_v, _mm256_set1_epi8('\\'))));
  return static_cast<std::uint32_t>(_mm256_movemask_epi8(esc));
}

template <bool kCopy>
RFL_UTF8_TARGET_AVX2
inline std::size_t avx2_json_utf8_fused_impl(char* _dst, const char* _src,
                                             const std::size_t _len,
                                             bool& _valid_out) noexcept {
  if (_len < 32U) {
    if (_len < 16U) {
      if constexpr (kCopy) {
        const auto r = copy_json_str_utf8_scalar(_dst, _src, _len);
        _valid_out = r.valid;
        return r.consumed;
      } else {
        const auto r = scan_json_str_utf8_scalar(_src, _src + _len);
        _valid_out = r.valid;
        return r.valid ? static_cast<std::size_t>(r.stop - _src) : 0U;
      }
    }
    // 16..31 bytes: single padded 32B vector avoids loop setup.
    alignas(32) unsigned char buf[32]{};
    std::memcpy(buf, _src, _len);
    const __m256i v = _mm256_load_si256(reinterpret_cast<const __m256i*>(buf));
    const std::uint32_t valid_bits =
        static_cast<std::uint32_t>((1ULL << _len) - 1ULL);
    const std::uint32_t esc = avx2_json_escape_mask(v) & valid_bits;
    const __m256i zero = _mm256_setzero_si256();
    if (esc == 0U) {
      if (_mm256_movemask_epi8(v) != 0) {
        const __m256i err = avx2_check_utf8_block(v, zero);
        if (avx2_has_error(err)) {
          RFL_UTF8_VZEROUPPER();
          _valid_out = false;
          return 0U;
        }
      }
      if constexpr (kCopy) {
        std::memcpy(_dst, buf, _len);
      }
      RFL_UTF8_VZEROUPPER();
      _valid_out = true;
      return _len;
    }
    const std::size_t tz = static_cast<std::size_t>(std::countr_zero(esc));
    if (tz > 0U) {
      const __m256i pm = _mm256_loadu_si256(
          reinterpret_cast<const __m256i*>(kPrefixMask64 + (32U - tz)));
      const __m256i vp = _mm256_and_si256(v, pm);
      if (_mm256_movemask_epi8(vp) != 0) {
        const __m256i err = avx2_check_utf8_block(vp, zero);
        if (avx2_has_error(err)) {
          RFL_UTF8_VZEROUPPER();
          _valid_out = false;
          return 0U;
        }
      }
      if constexpr (kCopy) {
        std::memcpy(_dst, buf, tz);
      }
    }
    RFL_UTF8_VZEROUPPER();
    _valid_out = true;
    return tz;
  }

  __m256i err = _mm256_setzero_si256();
  __m256i prev_in = _mm256_setzero_si256();
  __m256i prev_inc = _mm256_setzero_si256();
  std::size_t i = 0U;

  // Unrolled 64B fast path for long runs without escapes.
  while (i + 64U <= _len) {
    const __m256i v0 =
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(_src + i));
    const __m256i v1 =
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(_src + i + 32U));
    const std::uint32_t esc0 = avx2_json_escape_mask(v0);
    const std::uint32_t esc1 = avx2_json_escape_mask(v1);
    if ((esc0 | esc1) == 0U) [[likely]] {
      if constexpr (kCopy) {
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(_dst + i), v0);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(_dst + i + 32U), v1);
      }
      if (_mm256_movemask_epi8(_mm256_or_si256(v0, v1)) == 0) {
        err = _mm256_or_si256(err, prev_inc);
        prev_inc = _mm256_setzero_si256();
        prev_in = v1;
        if ((i == 64U || (i & 255U) == 0U) && avx2_has_error(err)) [[unlikely]] {
          RFL_UTF8_VZEROUPPER();
          _valid_out = false;
          return 0U;
        }
      } else {
        err = _mm256_or_si256(err, avx2_check_utf8_block(v0, prev_in));
        err = _mm256_or_si256(err, avx2_check_utf8_block(v1, v0));
        prev_inc = avx2_is_incomplete(v1);
        prev_in = v1;
        if ((i == 0U || (i & 255U) == 0U) && avx2_has_error(err)) [[unlikely]] {
          RFL_UTF8_VZEROUPPER();
          _valid_out = false;
          return 0U;
        }
      }
      i += 64U;
      continue;
    }
    break;
  }

  while (i + 32U <= _len) {
    const __m256i v =
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(_src + i));
    const std::uint32_t esc = avx2_json_escape_mask(v);
    if (esc == 0U) [[likely]] {
      if constexpr (kCopy) {
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(_dst + i), v);
      }
      if (_mm256_movemask_epi8(v) == 0) {
        err = _mm256_or_si256(err, prev_inc);
        prev_inc = _mm256_setzero_si256();
        prev_in = v;
        if ((i == 32U || (i & 255U) == 0U) && avx2_has_error(err)) [[unlikely]] {
          RFL_UTF8_VZEROUPPER();
          _valid_out = false;
          return 0U;
        }
      } else {
        err = _mm256_or_si256(err, avx2_check_utf8_block(v, prev_in));
        prev_inc = avx2_is_incomplete(v);
        prev_in = v;
        if ((i == 0U || (i & 255U) == 0U) && avx2_has_error(err)) [[unlikely]] {
          RFL_UTF8_VZEROUPPER();
          _valid_out = false;
          return 0U;
        }
      }
      i += 32U;
      continue;
    }
    const std::size_t tz = static_cast<std::size_t>(std::countr_zero(esc));
    if (tz == 0U) {
      err = _mm256_or_si256(err, prev_inc);
    } else {
      const __m256i pm = _mm256_loadu_si256(
          reinterpret_cast<const __m256i*>(kPrefixMask64 + (32U - tz)));
      const __m256i vp = _mm256_and_si256(v, pm);
      if (_mm256_movemask_epi8(vp) == 0) {
        err = _mm256_or_si256(err, prev_inc);
      } else {
        err = _mm256_or_si256(err, avx2_check_utf8_block(vp, prev_in));
      }
      if constexpr (kCopy) {
        std::memcpy(_dst + i, _src + i, tz);
      }
    }
    const bool ok = !avx2_has_error(err);
    RFL_UTF8_VZEROUPPER();
    _valid_out = ok;
    return ok ? (i + tz) : 0U;
  }

  // Remaining tail [i, _len): 0..31 bytes.
  const std::size_t rem = _len - i;
  if (rem == 0U) {
    err = _mm256_or_si256(err, prev_inc);
    const bool ok = !avx2_has_error(err);
    RFL_UTF8_VZEROUPPER();
    _valid_out = ok;
    return ok ? _len : 0U;
  }

  alignas(32) unsigned char tail[32]{};
  std::memcpy(tail, _src + i, rem);
  const __m256i tv = _mm256_load_si256(reinterpret_cast<const __m256i*>(tail));
  const std::uint32_t valid_bits =
      static_cast<std::uint32_t>((1ULL << rem) - 1ULL);
  const std::uint32_t esc = avx2_json_escape_mask(tv) & valid_bits;
  if (esc == 0U) {
    if (_mm256_movemask_epi8(tv) == 0) {
      err = _mm256_or_si256(err, prev_inc);
    } else {
      err = _mm256_or_si256(err, avx2_check_utf8_block(tv, prev_in));
    }
    if constexpr (kCopy) {
      std::memcpy(_dst + i, tail, rem);
    }
    const bool ok = !avx2_has_error(err);
    RFL_UTF8_VZEROUPPER();
    _valid_out = ok;
    return ok ? _len : 0U;
  }

  const std::size_t tz = static_cast<std::size_t>(std::countr_zero(esc));
  if (tz == 0U) {
    err = _mm256_or_si256(err, prev_inc);
  } else {
    const __m256i pm = _mm256_loadu_si256(
        reinterpret_cast<const __m256i*>(kPrefixMask64 + (32U - tz)));
    const __m256i vp = _mm256_and_si256(tv, pm);
    if (_mm256_movemask_epi8(vp) == 0) {
      err = _mm256_or_si256(err, prev_inc);
    } else {
      err = _mm256_or_si256(err, avx2_check_utf8_block(vp, prev_in));
    }
    if constexpr (kCopy) {
      std::memcpy(_dst + i, tail, tz);
    }
  }
  const bool ok = !avx2_has_error(err);
  RFL_UTF8_VZEROUPPER();
  _valid_out = ok;
  return ok ? (i + tz) : 0U;
}

RFL_UTF8_TARGET_AVX2
inline FusedEscapeCopyResult avx2_json_utf8_escaped_impl(
    char* const _dst, const std::size_t _dst_cap, const char* const _src,
    const std::size_t _len) noexcept {
  if (_len < 32U || _dst_cap < 32U) {
    return copy_json_str_utf8_escaped_scalar_from(_dst, _dst_cap, _src, _len,
                                                  0U, 0U);
  }
  __m256i err = _mm256_setzero_si256();
  __m256i prev_in = _mm256_setzero_si256();
  __m256i prev_inc = _mm256_setzero_si256();
  std::size_t si = 0U;
  std::size_t di = 0U;

  // Unrolled 64B loop for long unescaped runs.
  while (si + 64U <= _len && _dst_cap - di >= 64U) {
    const __m256i v0 =
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(_src + si));
    const __m256i v1 =
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(_src + si + 32U));
    const std::uint32_t esc0 = avx2_json_escape_mask(v0);
    const std::uint32_t esc1 = avx2_json_escape_mask(v1);
    if ((esc0 | esc1) == 0U) [[likely]] {
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(_dst + di), v0);
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(_dst + di + 32U), v1);
      if (_mm256_movemask_epi8(_mm256_or_si256(v0, v1)) == 0) {
        err = _mm256_or_si256(err, prev_inc);
        prev_inc = _mm256_setzero_si256();
        prev_in = v1;
      } else {
        err = _mm256_or_si256(err, avx2_check_utf8_block(v0, prev_in));
        err = _mm256_or_si256(err, avx2_check_utf8_block(v1, v0));
        prev_inc = avx2_is_incomplete(v1);
        prev_in = v1;
      }
      si += 64U;
      di += 64U;
      continue;
    }
    break;
  }

  // 32B fused loop with inline ASCII escape emission (no return/vzeroupper per
  // escape!).
  while (si + 32U <= _len && _dst_cap - di >= 32U) {
    const __m256i v =
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(_src + si));
    const std::uint32_t esc = avx2_json_escape_mask(v);
    if (esc == 0U) [[likely]] {
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(_dst + di), v);
      if (_mm256_movemask_epi8(v) == 0) {
        err = _mm256_or_si256(err, prev_inc);
        prev_inc = _mm256_setzero_si256();
        prev_in = v;
      } else {
        err = _mm256_or_si256(err, avx2_check_utf8_block(v, prev_in));
        prev_inc = avx2_is_incomplete(v);
        prev_in = v;
      }
      si += 32U;
      di += 32U;
      continue;
    }
    const std::size_t tz = static_cast<std::size_t>(std::countr_zero(esc));
    if (tz == 0U) {
      err = _mm256_or_si256(err, prev_inc);
    } else {
      const __m256i pm = _mm256_loadu_si256(
          reinterpret_cast<const __m256i*>(kPrefixMask64 + (32U - tz)));
      const __m256i vp = _mm256_and_si256(v, pm);
      if (_mm256_movemask_epi8(vp) == 0) {
        err = _mm256_or_si256(err, prev_inc);
      } else {
        err = _mm256_or_si256(err, avx2_check_utf8_block(vp, prev_in));
      }
      std::memcpy(_dst + di, _src + si, tz);
      si += tz;
      di += tz;
    }
    prev_in = _mm256_setzero_si256();
    prev_inc = _mm256_setzero_si256();
    do {
      const auto ch = static_cast<unsigned char>(_src[si]);
      const std::size_t wn =
          emit_json_escape_inline(_dst + di, _dst_cap - di, ch);
      if (wn == 0U) [[unlikely]] {
        const bool ok = !avx2_has_error(err);
        RFL_UTF8_VZEROUPPER();
        return ok ? FusedEscapeCopyResult{si, di, true}
                  : FusedEscapeCopyResult{0U, 0U, false};
      }
      di += wn;
      ++si;
    } while (si < _len && is_json_escape_byte(static_cast<unsigned char>(_src[si])));
  }

  // Handle incomplete multibyte tail across the SIMD -> scalar handoff.
  if (si < _len) {
    if (avx2_has_error(prev_inc)) {
      std::size_t back = 0U;
      while (back < 3U && back < si &&
             (static_cast<unsigned char>(_src[si - 1U - back]) & 0xC0U) == 0x80U) {
        ++back;
      }
      if (back < si) ++back;
      if (back <= di) {
        si -= back;
        di -= back;
        prev_inc = _mm256_setzero_si256();
      }
    }
  } else {
    err = _mm256_or_si256(err, prev_inc);
  }
  const bool ok = !avx2_has_error(err);
  RFL_UTF8_VZEROUPPER();
  if (!ok) [[unlikely]] return {0U, 0U, false};
  return copy_json_str_utf8_escaped_scalar_from(_dst, _dst_cap, _src, _len, si,
                                                di);
}
#endif  // RFL_UTF8_X86_64

// ============================================================================
// ARM64 NEON64 (16-byte) Lookup4 + Fused JSON Escape Kernel
// ============================================================================
#if RFL_UTF8_NEON64
inline uint8x16_t neon_load_u8(const std::uint8_t* _p) noexcept {
  return vld1q_u8(_p);
}

inline uint8x16_t neon_check_utf8_block(const uint8x16_t _v,
                                        const uint8x16_t _prev) noexcept {
  const uint8x16_t prev1 = vextq_u8(_prev, _v, 15);
  const uint8x16_t prev2 = vextq_u8(_prev, _v, 14);
  const uint8x16_t prev3 = vextq_u8(_prev, _v, 13);

  const uint8x16_t prev1_hi = vshrq_n_u8(prev1, 4);
  const uint8x16_t prev1_lo = vandq_u8(prev1, vdupq_n_u8(0x0F));
  const uint8x16_t cur_hi = vshrq_n_u8(_v, 4);

  alignas(16) static constexpr std::uint8_t kTblB1Hi[16] = {
      kTooLong,
      kTooLong,
      kTooLong,
      kTooLong,
      kTooLong,
      kTooLong,
      kTooLong,
      kTooLong,
      kTwoConts,
      kTwoConts,
      kTwoConts,
      kTwoConts,
      kTooShort | kOverlong2,
      kTooShort,
      kTooShort | kOverlong3 | kSurrogate,
      kTooShort | kTooLarge | kOverlong4,
  };
  alignas(16) static constexpr std::uint8_t kTblB1Lo[16] = {
      kCarry | kOverlong3 | kOverlong2 | kOverlong4,
      kCarry | kOverlong2,
      kCarry,
      kCarry,
      kCarry | kTooLarge,
      kCarry | kTooLarge | kOverlong4,
      kCarry | kTooLarge | kOverlong4,
      kCarry | kTooLarge | kOverlong4,
      kCarry | kTooLarge | kOverlong4,
      kCarry | kTooLarge | kOverlong4,
      kCarry | kTooLarge | kOverlong4,
      kCarry | kTooLarge | kOverlong4,
      kCarry | kTooLarge | kOverlong4,
      kCarry | kTooLarge | kOverlong4 | kSurrogate,
      kCarry | kTooLarge | kOverlong4,
      kCarry | kTooLarge | kOverlong4,
  };
  alignas(16) static constexpr std::uint8_t kTblB2Hi[16] = {
      kTooShort,
      kTooShort,
      kTooShort,
      kTooShort,
      kTooShort,
      kTooShort,
      kTooShort,
      kTooShort,
      kTooLong | kOverlong2 | kTwoConts | kOverlong3 | kOverlong4,
      kTooLong | kOverlong2 | kTwoConts | kOverlong3 | kTooLarge,
      kTooLong | kOverlong2 | kTwoConts | kSurrogate | kTooLarge,
      kTooLong | kOverlong2 | kTwoConts | kSurrogate | kTooLarge,
      kTooShort,
      kTooShort,
      kTooShort,
      kTooShort,
  };

  const uint8x16_t sc = vandq_u8(
      vandq_u8(vqtbl1q_u8(neon_load_u8(kTblB1Hi), prev1_hi),
               vqtbl1q_u8(neon_load_u8(kTblB1Lo), prev1_lo)),
      vqtbl1q_u8(neon_load_u8(kTblB2Hi), cur_hi));

  const uint8x16_t is_3rd = vqsubq_u8(prev2, vdupq_n_u8(0xDF));
  const uint8x16_t is_4th = vqsubq_u8(prev3, vdupq_n_u8(0xEF));
  const uint8x16_t must23 =
      vcgtq_u8(vorrq_u8(is_3rd, is_4th), vdupq_n_u8(0));
  const uint8x16_t must23_80 = vandq_u8(must23, vdupq_n_u8(0x80));
  return veorq_u8(must23_80, sc);
}

inline uint8x16_t neon_is_incomplete(const uint8x16_t _v) noexcept {
  alignas(16) static constexpr std::uint8_t kMax[16] = {
      0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
      0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xEF, 0xDF, 0xBF};
  return vqsubq_u8(_v, neon_load_u8(kMax));
}

inline bool neon_any_nonzero(const uint8x16_t _v) noexcept {
  return vmaxvq_u32(vreinterpretq_u32_u8(_v)) != 0U;
}

inline bool neon_is_ascii(const uint8x16_t _v) noexcept {
  return vmaxvq_u8(_v) < 0x80U;
}

// 4-bit-per-lane `vshrn_n_u16` NEON movemask extraction:
// Geoff Langdale, "Fitting My Head Through The ARM Holes" (Branch Free, 2019).
inline std::uint64_t neon_json_escape_mask_4bit(const uint8x16_t _v) noexcept {
  const uint8x16_t esc = vorrq_u8(
      vcltq_u8(_v, vdupq_n_u8(0x20)),
      vorrq_u8(vceqq_u8(_v, vdupq_n_u8('"')), vceqq_u8(_v, vdupq_n_u8('\\'))));
  const uint8x8_t narrowed = vshrn_n_u16(vreinterpretq_u16_u8(esc), 4);
  return vget_lane_u64(vreinterpret_u64_u8(narrowed), 0);
}

template <bool kCopy>
inline std::size_t neon_json_utf8_fused_impl(char* _dst, const char* _src,
                                             const std::size_t _len,
                                             bool& _valid_out) noexcept {
  if (_len < 16U) {
    if constexpr (kCopy) {
      const auto r = copy_json_str_utf8_scalar(_dst, _src, _len);
      _valid_out = r.valid;
      return r.consumed;
    } else {
      const auto r = scan_json_str_utf8_scalar(_src, _src + _len);
      _valid_out = r.valid;
      return r.valid ? static_cast<std::size_t>(r.stop - _src) : 0U;
    }
  }

  uint8x16_t err = vdupq_n_u8(0);
  uint8x16_t prev_in = vdupq_n_u8(0);
  uint8x16_t prev_inc = vdupq_n_u8(0);
  std::size_t i = 0U;

  while (i + 16U <= _len) {
    const uint8x16_t v =
        vld1q_u8(reinterpret_cast<const std::uint8_t*>(_src + i));
    const std::uint64_t esc = neon_json_escape_mask_4bit(v);
    if (esc == 0ULL) [[likely]] {
      if constexpr (kCopy) {
        vst1q_u8(reinterpret_cast<std::uint8_t*>(_dst + i), v);
      }
      if (neon_is_ascii(v)) {
        err = vorrq_u8(err, prev_inc);
        prev_inc = vdupq_n_u8(0);
        prev_in = v;
        if ((i == 16U || (i & 255U) == 0U) && neon_any_nonzero(err)) [[unlikely]] {
          _valid_out = false;
          return 0U;
        }
      } else {
        err = vorrq_u8(err, neon_check_utf8_block(v, prev_in));
        prev_inc = neon_is_incomplete(v);
        prev_in = v;
        if ((i == 0U || (i & 255U) == 0U) && neon_any_nonzero(err)) [[unlikely]] {
          _valid_out = false;
          return 0U;
        }
      }
      i += 16U;
      continue;
    }
    const std::size_t tz =
        static_cast<std::size_t>(std::countr_zero(esc)) >> 2;
    if (tz == 0U) {
      err = vorrq_u8(err, prev_inc);
    } else {
      const uint8x16_t pm = vld1q_u8(kPrefixMask64 + (32U - tz));
      const uint8x16_t vp = vandq_u8(v, pm);
      if (neon_is_ascii(vp)) {
        err = vorrq_u8(err, prev_inc);
      } else {
        err = vorrq_u8(err, neon_check_utf8_block(vp, prev_in));
      }
      if constexpr (kCopy) {
        std::memcpy(_dst + i, _src + i, tz);
      }
    }
    _valid_out = !neon_any_nonzero(err);
    return _valid_out ? (i + tz) : 0U;
  }

  const std::size_t rem = _len - i;
  if (rem == 0U) {
    err = vorrq_u8(err, prev_inc);
    _valid_out = !neon_any_nonzero(err);
    return _valid_out ? _len : 0U;
  }

  alignas(16) std::uint8_t tail[16]{};
  std::memcpy(tail, _src + i, rem);
  const uint8x16_t tv = vld1q_u8(tail);
  const std::uint64_t valid_nibbles =
      (rem == 16U) ? ~0ULL : ((1ULL << (rem * 4U)) - 1ULL);
  const std::uint64_t esc = neon_json_escape_mask_4bit(tv) & valid_nibbles;
  if (esc == 0ULL) {
    if (neon_is_ascii(tv)) {
      err = vorrq_u8(err, prev_inc);
    } else {
      err = vorrq_u8(err, neon_check_utf8_block(tv, prev_in));
    }
    if constexpr (kCopy) {
      std::memcpy(_dst + i, tail, rem);
    }
    _valid_out = !neon_any_nonzero(err);
    return _valid_out ? _len : 0U;
  }

  const std::size_t tz =
      static_cast<std::size_t>(std::countr_zero(esc)) >> 2;
  if (tz == 0U) {
    err = vorrq_u8(err, prev_inc);
  } else {
    const uint8x16_t pm = vld1q_u8(kPrefixMask64 + (32U - tz));
    const uint8x16_t vp = vandq_u8(tv, pm);
    if (neon_is_ascii(vp)) {
      err = vorrq_u8(err, prev_inc);
    } else {
      err = vorrq_u8(err, neon_check_utf8_block(vp, prev_in));
    }
    if constexpr (kCopy) {
      std::memcpy(_dst + i, tail, tz);
    }
  }
  _valid_out = !neon_any_nonzero(err);
  return _valid_out ? (i + tz) : 0U;
}

inline FusedEscapeCopyResult neon_json_utf8_escaped_impl(
    char* const _dst, const std::size_t _dst_cap, const char* const _src,
    const std::size_t _len) noexcept {
  if (_len < 16U || _dst_cap < 16U) {
    return copy_json_str_utf8_escaped_scalar_from(_dst, _dst_cap, _src, _len,
                                                  0U, 0U);
  }
  uint8x16_t err = vdupq_n_u8(0);
  uint8x16_t prev_in = vdupq_n_u8(0);
  uint8x16_t prev_inc = vdupq_n_u8(0);
  std::size_t si = 0U;
  std::size_t di = 0U;

  while (si + 16U <= _len && _dst_cap - di >= 16U) {
    const uint8x16_t v =
        vld1q_u8(reinterpret_cast<const std::uint8_t*>(_src + si));
    const std::uint64_t esc = neon_json_escape_mask_4bit(v);
    if (esc == 0ULL) [[likely]] {
      vst1q_u8(reinterpret_cast<std::uint8_t*>(_dst + di), v);
      if (neon_is_ascii(v)) {
        err = vorrq_u8(err, prev_inc);
        prev_inc = vdupq_n_u8(0);
        prev_in = v;
      } else {
        err = vorrq_u8(err, neon_check_utf8_block(v, prev_in));
        prev_inc = neon_is_incomplete(v);
        prev_in = v;
      }
      si += 16U;
      di += 16U;
      continue;
    }
    const std::size_t tz =
        static_cast<std::size_t>(std::countr_zero(esc)) >> 2;
    if (tz == 0U) {
      err = vorrq_u8(err, prev_inc);
    } else {
      const uint8x16_t pm = vld1q_u8(kPrefixMask64 + (32U - tz));
      const uint8x16_t vp = vandq_u8(v, pm);
      if (neon_is_ascii(vp)) {
        err = vorrq_u8(err, prev_inc);
      } else {
        err = vorrq_u8(err, neon_check_utf8_block(vp, prev_in));
      }
      std::memcpy(_dst + di, _src + si, tz);
      si += tz;
      di += tz;
    }
    prev_in = vdupq_n_u8(0);
    prev_inc = vdupq_n_u8(0);
    do {
      const auto ch = static_cast<unsigned char>(_src[si]);
      const std::size_t wn =
          emit_json_escape_inline(_dst + di, _dst_cap - di, ch);
      if (wn == 0U) [[unlikely]] {
        if (neon_any_nonzero(err)) return {0U, 0U, false};
        return {si, di, true};
      }
      di += wn;
      ++si;
    } while (si < _len && is_json_escape_byte(static_cast<unsigned char>(_src[si])));
  }

  if (si < _len) {
    if (neon_any_nonzero(prev_inc)) {
      std::size_t back = 0U;
      while (back < 3U && back < si &&
             (static_cast<unsigned char>(_src[si - 1U - back]) & 0xC0U) == 0x80U) {
        ++back;
      }
      if (back < si) ++back;
      if (back <= di) {
        si -= back;
        di -= back;
        prev_inc = vdupq_n_u8(0);
      }
    }
  } else {
    err = vorrq_u8(err, prev_inc);
  }
  if (neon_any_nonzero(err)) [[unlikely]] return {0U, 0U, false};
  return copy_json_str_utf8_escaped_scalar_from(_dst, _dst_cap, _src, _len, si,
                                                di);
}
#endif  // RFL_UTF8_NEON64

// ============================================================================
// Runtime Dispatch Table (Initialized Once, Zero Hot-Path Synchronization)
// ============================================================================
struct DispatchTable {
  IsaLevel isa;
  bool (*validate_fn)(const char*, std::size_t) noexcept;
  FusedScanResult (*scan_fn)(const char*, const char*) noexcept;
  FusedCopyResult (*copy_fn)(char*, const char*, std::size_t) noexcept;
  FusedEscapeCopyResult (*copy_esc_fn)(char*, std::size_t, const char*,
                                       std::size_t) noexcept;
};

DispatchTable init_dispatch() noexcept {
#if RFL_UTF8_X86_64
  const IsaLevel isa = detect_x86_isa();
  if (isa == IsaLevel::Avx2) {
    return {IsaLevel::Avx2, &validate_utf8_avx2, &scan_json_str_utf8_avx2,
            &copy_json_str_utf8_avx2, &copy_json_str_utf8_escaped_avx2};
  }
  if (isa == IsaLevel::Ssse3) {
    return {IsaLevel::Ssse3, &validate_utf8_ssse3, &scan_json_str_utf8_ssse3,
            &copy_json_str_utf8_ssse3, &copy_json_str_utf8_escaped_ssse3};
  }
  return {IsaLevel::Scalar, &validate_utf8_scalar, &scan_json_str_utf8_scalar,
          &copy_json_str_utf8_scalar, &copy_json_str_utf8_escaped_scalar};
#elif RFL_UTF8_NEON64
  return {
      IsaLevel::Neon64,
      [](const char* _d, const std::size_t _n) noexcept -> bool {
        // Pure validator (no escape stopping) using NEON64 lookup4.
        if (_n < 16U) return validate_utf8_scalar(_d, _n);
        uint8x16_t err = vdupq_n_u8(0);
        uint8x16_t prev_in = vdupq_n_u8(0);
        uint8x16_t prev_inc = vdupq_n_u8(0);
        std::size_t i = 0U;
        while (i + 16U <= _n) {
          const uint8x16_t v =
              vld1q_u8(reinterpret_cast<const std::uint8_t*>(_d + i));
          if (neon_is_ascii(v)) {
            err = vorrq_u8(err, prev_inc);
            prev_inc = vdupq_n_u8(0);
            prev_in = v;
          } else {
            err = vorrq_u8(err, neon_check_utf8_block(v, prev_in));
            prev_inc = neon_is_incomplete(v);
            prev_in = v;
          }
          i += 16U;
        }
        if (i < _n) {
          alignas(16) std::uint8_t tail[16]{};
          std::memcpy(tail, _d + i, _n - i);
          const uint8x16_t tv = vld1q_u8(tail);
          if (neon_is_ascii(tv)) {
            err = vorrq_u8(err, prev_inc);
          } else {
            err = vorrq_u8(err, neon_check_utf8_block(tv, prev_in));
          }
        } else {
          err = vorrq_u8(err, prev_inc);
        }
        return !neon_any_nonzero(err);
      },
      [](const char* _p, const char* _end) noexcept -> FusedScanResult {
        bool ok = false;
        const std::size_t n = neon_json_utf8_fused_impl<false>(
            nullptr, _p, static_cast<std::size_t>(_end - _p), ok);
        return ok ? FusedScanResult{_p + n, true}
                  : FusedScanResult{nullptr, false};
      },
      [](char* _dst, const char* _src,
         const std::size_t _len) noexcept -> FusedCopyResult {
        bool ok = false;
        const std::size_t n =
            neon_json_utf8_fused_impl<true>(_dst, _src, _len, ok);
        return ok ? FusedCopyResult{n, true} : FusedCopyResult{0U, false};
      },
      &neon_json_utf8_escaped_impl};
#else
  return {IsaLevel::Scalar, &validate_utf8_scalar, &scan_json_str_utf8_scalar,
          &copy_json_str_utf8_scalar, &copy_json_str_utf8_escaped_scalar};
#endif
}

inline const DispatchTable& dispatch_table() noexcept {
  static const DispatchTable kTable = init_dispatch();
  return kTable;
}

}  // namespace

// ============================================================================
// Scalar Implementations
// ============================================================================
bool validate_utf8_scalar(const char* _data, const std::size_t _len) noexcept {
  const char* p = _data;
  const char* const end = _data + _len;
  while (p < end) {
    const auto c = static_cast<unsigned char>(*p);
    if (c < 0x80U) {
      ++p;
      continue;
    }
    const std::size_t ulen = scalar_utf8_len(p, end);
    if (ulen == 0U) return false;
    p += ulen;
  }
  return true;
}

FusedScanResult scan_json_str_utf8_scalar(const char* _p,
                                          const char* const _end) noexcept {
  const char* p = _p;
  while (p < _end) {
    const auto c = static_cast<unsigned char>(*p);
    if (c < 0x80U) {
      if (is_json_escape_byte(c)) return {p, true};
      ++p;
      continue;
    }
    const std::size_t ulen = scalar_utf8_len(p, _end);
    if (ulen == 0U) return {nullptr, false};
    p += ulen;
  }
  return {p, true};
}

FusedCopyResult copy_json_str_utf8_scalar(char* _dst, const char* _src,
                                          const std::size_t _len) noexcept {
  const char* const end = _src + _len;
  const char* p = _src;
  while (p < end) {
    const auto c = static_cast<unsigned char>(*p);
    if (c < 0x80U) {
      if (is_json_escape_byte(c)) {
        const std::size_t n = static_cast<std::size_t>(p - _src);
        if (n > 0U) std::memcpy(_dst, _src, n);
        return {n, true};
      }
      ++p;
      continue;
    }
    const std::size_t ulen = scalar_utf8_len(p, end);
    if (ulen == 0U) return {0U, false};
    p += ulen;
  }
  if (_len > 0U) std::memcpy(_dst, _src, _len);
  return {_len, true};
}

FusedEscapeCopyResult copy_json_str_utf8_escaped_scalar(
    char* _dst, const std::size_t _dst_cap, const char* _src,
    const std::size_t _len) noexcept {
  return copy_json_str_utf8_escaped_scalar_from(_dst, _dst_cap, _src, _len, 0U,
                                                0U);
}

// ============================================================================
// x86-64 SSSE3 & AVX2 Entry Points
// ============================================================================
#if RFL_UTF8_X86_64
RFL_UTF8_TARGET_SSSE3
bool validate_utf8_ssse3(const char* _data, const std::size_t _len) noexcept {
  if (_len < 16U) return validate_utf8_scalar(_data, _len);
  __m128i err = _mm_setzero_si128();
  __m128i prev_in = _mm_setzero_si128();
  __m128i prev_inc = _mm_setzero_si128();
  std::size_t i = 0U;
  while (i + 16U <= _len) {
    const __m128i v =
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(_data + i));
    if (_mm_movemask_epi8(v) == 0) {
      err = _mm_or_si128(err, prev_inc);
      prev_inc = _mm_setzero_si128();
      prev_in = v;
    } else {
      err = _mm_or_si128(err, ssse3_check_utf8_block(v, prev_in));
      prev_inc = ssse3_is_incomplete(v);
      prev_in = v;
    }
    i += 16U;
  }
  if (i < _len) {
    alignas(16) unsigned char tail[16]{};
    std::memcpy(tail, _data + i, _len - i);
    const __m128i tv = _mm_load_si128(reinterpret_cast<const __m128i*>(tail));
    if (_mm_movemask_epi8(tv) == 0) {
      err = _mm_or_si128(err, prev_inc);
    } else {
      err = _mm_or_si128(err, ssse3_check_utf8_block(tv, prev_in));
    }
  } else {
    err = _mm_or_si128(err, prev_inc);
  }
  return !ssse3_has_error(err);
}

RFL_UTF8_TARGET_AVX2
bool validate_utf8_avx2(const char* _data, const std::size_t _len) noexcept {
  if (_len < 32U) {
    if (_len < 16U) return validate_utf8_scalar(_data, _len);
    alignas(32) unsigned char buf[32]{};
    std::memcpy(buf, _data, _len);
    const __m256i v = _mm256_load_si256(reinterpret_cast<const __m256i*>(buf));
    if (_mm256_movemask_epi8(v) == 0) {
      RFL_UTF8_VZEROUPPER();
      return true;
    }
    const __m256i err = avx2_check_utf8_block(v, _mm256_setzero_si256());
    const bool ok = !avx2_has_error(err);
    RFL_UTF8_VZEROUPPER();
    return ok;
  }
  __m256i err = _mm256_setzero_si256();
  __m256i prev_in = _mm256_setzero_si256();
  __m256i prev_inc = _mm256_setzero_si256();
  std::size_t i = 0U;
  while (i + 64U <= _len) {
    const __m256i v0 =
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(_data + i));
    const __m256i v1 =
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(_data + i + 32U));
    if (_mm256_movemask_epi8(_mm256_or_si256(v0, v1)) == 0) {
      err = _mm256_or_si256(err, prev_inc);
      prev_inc = _mm256_setzero_si256();
      prev_in = v1;
    } else {
      err = _mm256_or_si256(err, avx2_check_utf8_block(v0, prev_in));
      err = _mm256_or_si256(err, avx2_check_utf8_block(v1, v0));
      prev_inc = avx2_is_incomplete(v1);
      prev_in = v1;
    }
    i += 64U;
  }
  while (i + 32U <= _len) {
    const __m256i v =
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(_data + i));
    if (_mm256_movemask_epi8(v) == 0) {
      err = _mm256_or_si256(err, prev_inc);
      prev_inc = _mm256_setzero_si256();
      prev_in = v;
    } else {
      err = _mm256_or_si256(err, avx2_check_utf8_block(v, prev_in));
      prev_inc = avx2_is_incomplete(v);
      prev_in = v;
    }
    i += 32U;
  }
  if (i < _len) {
    alignas(32) unsigned char tail[32]{};
    std::memcpy(tail, _data + i, _len - i);
    const __m256i tv =
        _mm256_load_si256(reinterpret_cast<const __m256i*>(tail));
    if (_mm256_movemask_epi8(tv) == 0) {
      err = _mm256_or_si256(err, prev_inc);
    } else {
      err = _mm256_or_si256(err, avx2_check_utf8_block(tv, prev_in));
    }
  } else {
    err = _mm256_or_si256(err, prev_inc);
  }
  const bool ok = !avx2_has_error(err);
  RFL_UTF8_VZEROUPPER();
  return ok;
}

RFL_UTF8_TARGET_SSSE3
FusedScanResult scan_json_str_utf8_ssse3(const char* _p,
                                         const char* const _end) noexcept {
  bool ok = false;
  const std::size_t n = ssse3_json_utf8_fused_impl<false>(
      nullptr, _p, static_cast<std::size_t>(_end - _p), ok);
  return ok ? FusedScanResult{_p + n, true} : FusedScanResult{nullptr, false};
}

RFL_UTF8_TARGET_AVX2
FusedScanResult scan_json_str_utf8_avx2(const char* _p,
                                        const char* const _end) noexcept {
  bool ok = false;
  const std::size_t n = avx2_json_utf8_fused_impl<false>(
      nullptr, _p, static_cast<std::size_t>(_end - _p), ok);
  return ok ? FusedScanResult{_p + n, true} : FusedScanResult{nullptr, false};
}

RFL_UTF8_TARGET_SSSE3
FusedCopyResult copy_json_str_utf8_ssse3(char* _dst, const char* _src,
                                         const std::size_t _len) noexcept {
  bool ok = false;
  const std::size_t n = ssse3_json_utf8_fused_impl<true>(_dst, _src, _len, ok);
  return ok ? FusedCopyResult{n, true} : FusedCopyResult{0U, false};
}

RFL_UTF8_TARGET_AVX2
FusedCopyResult copy_json_str_utf8_avx2(char* _dst, const char* _src,
                                        const std::size_t _len) noexcept {
  bool ok = false;
  const std::size_t n = avx2_json_utf8_fused_impl<true>(_dst, _src, _len, ok);
  return ok ? FusedCopyResult{n, true} : FusedCopyResult{0U, false};
}

RFL_UTF8_TARGET_SSSE3
FusedEscapeCopyResult copy_json_str_utf8_escaped_ssse3(
    char* _dst, const std::size_t _dst_cap, const char* _src,
    const std::size_t _len) noexcept {
  return ssse3_json_utf8_escaped_impl(_dst, _dst_cap, _src, _len);
}

RFL_UTF8_TARGET_AVX2
FusedEscapeCopyResult copy_json_str_utf8_escaped_avx2(
    char* _dst, const std::size_t _dst_cap, const char* _src,
    const std::size_t _len) noexcept {
  return avx2_json_utf8_escaped_impl(_dst, _dst_cap, _src, _len);
}
#endif  // RFL_UTF8_X86_64

// ============================================================================
// Public Internal Dispatch Entry Points
// ============================================================================
IsaLevel active_isa() noexcept { return dispatch_table().isa; }

bool validate_utf8(const char* _data, const std::size_t _len) noexcept {
  return dispatch_table().validate_fn(_data, _len);
}

FusedScanResult scan_json_str_utf8_fused(const char* _p,
                                         const char* const _end) noexcept {
  return dispatch_table().scan_fn(_p, _end);
}

FusedCopyResult copy_json_str_utf8_fused(char* _dst, const char* _src,
                                         const std::size_t _len) noexcept {
  return dispatch_table().copy_fn(_dst, _src, _len);
}

FusedEscapeCopyResult copy_json_str_utf8_escaped(
    char* _dst, const std::size_t _dst_cap, const char* _src,
    const std::size_t _len) noexcept {
  return dispatch_table().copy_esc_fn(_dst, _dst_cap, _src, _len);
}

}  // namespace rfl::json::internal::utf8_simd
