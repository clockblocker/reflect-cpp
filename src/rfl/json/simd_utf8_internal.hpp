#ifndef RFL_JSON_SIMD_UTF8_INTERNAL_HPP_
#define RFL_JSON_SIMD_UTF8_INTERNAL_HPP_

// Private shared SIMD UTF-8 Lookup4 & x86-64 CPUID/XGETBV helpers used by both
// `src/rfl/json/DirectJsonUtf8.cpp` and `src/rfl/json/Scanner.cpp`.
// Header-safe for both separate-TU builds (CMake) and unity builds
// (`src/reflectcpp_json.cpp`).

#include <cstdint>

#include "rfl/internal/always_inline.hpp"

#if (defined(__x86_64__) || defined(_M_AMD64)) && !defined(_M_ARM64EC)
#define RFL_JSON_SIMD_X86_64 1
#if defined(_MSC_VER)
#include <immintrin.h>
#include <intrin.h>
#else
#include <cpuid.h>
#include <immintrin.h>
#endif
#if defined(__clang__) || defined(__GNUC__)
#define RFL_JSON_SIMD_TARGET_SSSE3 __attribute__((target("ssse3")))
#define RFL_JSON_SIMD_TARGET_AVX2 __attribute__((target("avx2")))
#define RFL_JSON_SIMD_TARGET_AVX2_PCLMUL \
  __attribute__((target("avx2,pclmul,bmi")))
#else
#define RFL_JSON_SIMD_TARGET_SSSE3
#define RFL_JSON_SIMD_TARGET_AVX2
#define RFL_JSON_SIMD_TARGET_AVX2_PCLMUL
#endif
#if defined(__GNUC__) && !defined(__clang__)
// GCC with -fipa-ra may omit vzeroupper on exit to baseline SSE code.
#define RFL_JSON_SIMD_VZEROUPPER() _mm256_zeroupper()
#else
#define RFL_JSON_SIMD_VZEROUPPER() ((void)0)
#endif
#else
#define RFL_JSON_SIMD_X86_64 0
#endif

#if ((defined(__aarch64__) && defined(__ARM_NEON)) || defined(_M_ARM64) || \
     defined(_M_ARM64EC)) &&                                               \
    !defined(__AARCH64EB__) && !defined(__ARMEB__)
#define RFL_JSON_SIMD_NEON64 1
#if defined(_MSC_VER) && !defined(__clang__)
#include <arm64_neon.h>
#else
#include <arm_neon.h>
#endif
#else
#define RFL_JSON_SIMD_NEON64 0
#endif

namespace rfl::json::internal::simd_detail {

// Keiser-Lemire (SPE 2021 §3) UTF-8 Lookup4 error bitmask definitions.
inline constexpr std::uint8_t kTooShort =
    1U << 0;  // 11______ 0_______ | 11______ 11______
inline constexpr std::uint8_t kTooLong = 1U << 1;    // 0_______ 10______
inline constexpr std::uint8_t kOverlong3 = 1U << 2;  // E0 80..9F
inline constexpr std::uint8_t kTooLarge =
    1U << 3;  // F4 90..BF | F5..FF 90..BF
inline constexpr std::uint8_t kSurrogate = 1U << 4;  // ED A0..BF
inline constexpr std::uint8_t kOverlong2 = 1U << 5;  // C0..C1 80..BF
inline constexpr std::uint8_t kOverlong4 = 1U << 6;  // F0 80..8F | F5..FF 80..8F
inline constexpr std::uint8_t kTwoConts = 1U << 7;   // 10______ 10______
inline constexpr std::uint8_t kCarry = kTooShort | kTooLong | kTwoConts;

#if RFL_JSON_SIMD_X86_64

struct X86IsaCaps {
  bool ssse3 = false;
  bool avx2 = false;
  bool pclmul = false;
  bool bmi1 = false;
};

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

inline X86IsaCaps detect_x86_caps() noexcept {
  X86IsaCaps caps{};
  std::uint32_t eax = 0, ebx = 0, ecx = 0, edx = 0;
  x86_cpuid(0, 0, eax, ebx, ecx, edx);
  const std::uint32_t max_leaf = eax;
  if (max_leaf < 1U) {
    return caps;
  }

  x86_cpuid(1, 0, eax, ebx, ecx, edx);
  caps.pclmul = (ecx & (1U << 1)) != 0U;
  caps.ssse3 = (ecx & (1U << 9)) != 0U;
  const bool has_osxsave = (ecx & (1U << 27)) != 0U;
  const bool has_avx = (ecx & (1U << 28)) != 0U;

  if (has_osxsave && has_avx && max_leaf >= 7U &&
      (x86_xgetbv0() & 0x6ULL) == 0x6ULL) {
    // Both XMM (bit 1) and YMM (bit 2) OS state saving are enabled.
    x86_cpuid(7, 0, eax, ebx, ecx, edx);
    caps.bmi1 = (ebx & (1U << 3)) != 0U;
    caps.avx2 = (ebx & (1U << 5)) != 0U;
  }
  return caps;
}

RFL_JSON_SIMD_TARGET_SSSE3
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

RFL_JSON_SIMD_TARGET_SSSE3
RFL_ALWAYS_INLINE __m128i ssse3_is_incomplete(const __m128i _v) noexcept {
  const __m128i max_vals = _mm_setr_epi8(
      -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
      static_cast<char>(0xEF), static_cast<char>(0xDF),
      static_cast<char>(0xBF));
  return _mm_subs_epu8(_v, max_vals);
}

RFL_JSON_SIMD_TARGET_AVX2
inline __m256i avx2_check_utf8_block(const __m256i _v,
                                     const __m256i _prev) noexcept {
  const __m256i sh = _mm256_permute2x128_si256(_prev, _v, 0x21);
  const __m256i prev1 = _mm256_alignr_epi8(_v, sh, 15);
  const __m256i prev2 = _mm256_alignr_epi8(_v, sh, 14);
  const __m256i prev3 = _mm256_alignr_epi8(_v, sh, 13);

  const __m256i mask0f = _mm256_set1_epi8(0x0F);
  const __m256i prev1_hi =
      _mm256_and_si256(_mm256_srli_epi16(prev1, 4), mask0f);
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
  const __m256i must23 = _mm256_cmpgt_epi8(_mm256_or_si256(is_3rd, is_4th),
                                           _mm256_setzero_si256());
  const __m256i must23_80 =
      _mm256_and_si256(must23, _mm256_set1_epi8(static_cast<char>(0x80)));
  return _mm256_xor_si256(must23_80, sc);
}

RFL_JSON_SIMD_TARGET_AVX2
RFL_ALWAYS_INLINE __m256i avx2_is_incomplete(const __m256i _v) noexcept {
  const __m256i max_vals = _mm256_setr_epi8(
      -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
      -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, static_cast<char>(0xEF),
      static_cast<char>(0xDF), static_cast<char>(0xBF));
  return _mm256_subs_epu8(_v, max_vals);
}

#endif  // RFL_JSON_SIMD_X86_64

}  // namespace rfl::json::internal::simd_detail

#endif  // RFL_JSON_SIMD_UTF8_INTERNAL_HPP_
