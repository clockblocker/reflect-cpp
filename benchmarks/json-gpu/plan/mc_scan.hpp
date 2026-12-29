#pragma once
// Experiment 1: CPU multicore single-document JSON scanner adapting the
// 3-state associative transition monoid (OUTSIDE, INSIDE, ESCAPED) to V3's
// AVX2+PCLMUL scanner. Strictly isolated under gpu-moonshot-20261228.

#include <immintrin.h>
#include <pthread.h>
#include <sched.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <string_view>
#include <thread>
#include <vector>

#include "json_escape_internal.hpp"
#include "rfl/json/Reader.hpp"
#include "simd_utf8_internal.hpp"

namespace moon::mc {

using Clock = std::chrono::steady_clock;
inline long long ns_since(Clock::time_point a, Clock::time_point b) noexcept {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(b - a).count();
}

// 3-state JSON string FSM from JSON Huang.
inline constexpr std::uint8_t kOut = 0;
inline constexpr std::uint8_t kIn = 1;
inline constexpr std::uint8_t kEsc = 2;

struct Trans {
  std::uint8_t to[3]{kOut, kIn, kEsc};
};

inline constexpr Trans kIdentityTrans{{kOut, kIn, kEsc}};

inline Trans compose(Trans earlier, Trans later) noexcept {
  return Trans{{later.to[earlier.to[0]], later.to[earlier.to[1]],
                later.to[earlier.to[2]]}};
}

// Packed structural token (3-bit kind + 29-bit byte offset; docs < 512 MiB).
enum TokTag : std::uint32_t {
  kLBrace = 0,
  kRBrace = 1,
  kLBrack = 2,
  kRBrack = 3,
  kColon = 4,
  kComma = 5,
  kQuote = 6,
  kScalar = 7,
};

inline constexpr std::uint32_t pack_tok(std::uint32_t off,
                                        TokTag tag) noexcept {
  return (off & 0x1FFFFFFFU) | (static_cast<std::uint32_t>(tag) << 29);
}
inline constexpr std::uint32_t tok_off(std::uint32_t v) noexcept {
  return v & 0x1FFFFFFFU;
}
inline constexpr TokTag tok_tag(std::uint32_t v) noexcept {
  return static_cast<TokTag>(v >> 29);
}

// Lookup tables mirroring V3 Scanner.cpp.
inline constexpr std::array<std::uint8_t, 256> kJsonDelimLut = []() consteval {
  std::array<std::uint8_t, 256> t{};
  t[' '] = t['\t'] = t['\n'] = t['\r'] = 1;
  t[','] = t[':'] = t['{'] = t['}'] = t['['] = t[']'] = t['"'] = 1;
  return t;
}();

inline constexpr std::array<std::uint8_t, 256> kEscapeLut = []() consteval {
  std::array<std::uint8_t, 256> t{};
  t['"'] = '"';
  t['\\'] = '\\';
  t['/'] = '/';
  t['b'] = '\b';
  t['f'] = '\f';
  t['n'] = '\n';
  t['r'] = '\r';
  t['t'] = '\t';
  return t;
}();

inline constexpr std::array<std::uint8_t, 256> kOpTagLut = []() consteval {
  std::array<std::uint8_t, 256> t{};
  t['{'] = kLBrace;
  t['}'] = kRBrace;
  t['['] = kLBrack;
  t[']'] = kRBrack;
  t[':'] = kColon;
  t[','] = kComma;
  return t;
}();

struct BlockMasks {
  std::uint64_t quotes;
  std::uint64_t slashes;
  std::uint64_t op_mask;
  std::uint64_t ws_mask;
  std::uint64_t ctrl_mask;
  std::uint64_t non_ascii;
};

__attribute__((target("avx2"))) inline std::uint64_t pack64(
    __m256i v0, __m256i v1) noexcept {
  return static_cast<std::uint32_t>(_mm256_movemask_epi8(v0)) |
         (static_cast<std::uint64_t>(
              static_cast<std::uint32_t>(_mm256_movemask_epi8(v1)))
          << 32);
}

__attribute__((target("avx2"))) inline BlockMasks classify64(
    __m256i v0, __m256i v1) noexcept {
  const __m256i zero = _mm256_setzero_si256();
  const __m256i mask0f = _mm256_set1_epi8(0x0F);
  const __m256i seven = _mm256_set1_epi8(7);
  const __m256i space = _mm256_set1_epi8(0x20);
  const __m256i quote = _mm256_set1_epi8('"');
  const __m256i slash = _mm256_set1_epi8('\\');

  const __m256i lo_tbl = _mm256_setr_epi8(
      0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0x08, 0x0A, 0x04, 0x01, 0x0C, 0, 0, 0x10,
      0, 0, 0, 0, 0, 0, 0, 0, 0x08, 0x0A, 0x04, 0x01, 0x0C, 0, 0);
  const __m256i hi_tbl = _mm256_setr_epi8(
      0x08, 0, 0x11, 0x02, 0, 0x04, 0, 0x04, 0, 0, 0, 0, 0, 0, 0, 0, 0x08, 0,
      0x11, 0x02, 0, 0x04, 0, 0x04, 0, 0, 0, 0, 0, 0, 0, 0);

  const __m256i cls0 = _mm256_and_si256(
      _mm256_shuffle_epi8(lo_tbl, _mm256_and_si256(v0, mask0f)),
      _mm256_shuffle_epi8(
          hi_tbl, _mm256_and_si256(_mm256_srli_epi16(v0, 4), mask0f)));
  const __m256i cls1 = _mm256_and_si256(
      _mm256_shuffle_epi8(lo_tbl, _mm256_and_si256(v1, mask0f)),
      _mm256_shuffle_epi8(
          hi_tbl, _mm256_and_si256(_mm256_srli_epi16(v1, 4), mask0f)));

  const std::uint64_t any_ws_op =
      pack64(_mm256_cmpgt_epi8(cls0, zero), _mm256_cmpgt_epi8(cls1, zero));
  const std::uint64_t ws_mask =
      pack64(_mm256_cmpgt_epi8(cls0, seven), _mm256_cmpgt_epi8(cls1, seven));
  const std::uint64_t op_mask = any_ws_op & ~ws_mask;

  const std::uint64_t quotes =
      pack64(_mm256_cmpeq_epi8(v0, quote), _mm256_cmpeq_epi8(v1, quote));
  const std::uint64_t slashes =
      pack64(_mm256_cmpeq_epi8(v0, slash), _mm256_cmpeq_epi8(v1, slash));
  const std::uint64_t ctrl_mask =
      pack64(_mm256_andnot_si256(v0, _mm256_cmpgt_epi8(space, v0)),
             _mm256_andnot_si256(v1, _mm256_cmpgt_epi8(space, v1)));
  const std::uint64_t non_ascii = pack64(v0, v1);
  return {quotes, slashes, op_mask, ws_mask, ctrl_mask, non_ascii};
}

__attribute__((target("avx2,pclmul,bmi"))) inline std::uint64_t
prefix_xor_pclmul(std::uint64_t x) noexcept {
  return static_cast<std::uint64_t>(_mm_cvtsi128_si64(
      _mm_clmulepi64_si128(_mm_set_epi64x(0, static_cast<long long>(x)),
                           _mm_set1_epi8(-1), 0x00)));
}

inline void classify_backslashes(std::uint64_t backslashes,
                                 std::uint64_t& prev_escaped,
                                 std::uint64_t& escaped_out,
                                 std::uint64_t& unescaped_bs_out) noexcept {
  if (backslashes == 0ULL) [[likely]] {
    escaped_out = prev_escaped;
    unescaped_bs_out = 0ULL;
    prev_escaped = 0ULL;
    return;
  }
  constexpr std::uint64_t kEvenBits = 0x5555555555555555ULL;
  constexpr std::uint64_t kOddBits = 0xAAAAAAAAAAAAAAAAULL;
  const std::uint64_t bs_eff = backslashes & ~prev_escaped;
  const std::uint64_t starts = bs_eff & ~(bs_eff << 1);
  const std::uint64_t even_starts = starts & kEvenBits;
  const std::uint64_t even_carries = bs_eff + even_starts;
  const std::uint64_t in_odd_run = even_carries & bs_eff;
  const std::uint64_t in_even_run = ~even_carries & bs_eff;
  const std::uint64_t unescaped_bs =
      (in_even_run & kEvenBits) | (in_odd_run & kOddBits);
  escaped_out = (unescaped_bs << 1) | prev_escaped;
  unescaped_bs_out = unescaped_bs;
  prev_escaped = unescaped_bs >> 63;
}

// Exact 3-state FSM evaluation over a 1..64 byte block (quotes & slashes
// already masked to [0, rem)). O(1) when quotes == 0 inside string (handles
// arbitrarily long backslash runs without stepping).
inline std::uint8_t eval_block_from(std::uint64_t quotes, std::uint64_t slashes,
                                    unsigned rem, std::uint8_t st) noexcept {
  unsigned pos = 0;
  if (st == kEsc) {
    pos = 1;
    st = kIn;
  }
  while (pos < rem) {
    const std::uint64_t mask = ~0ULL << pos;
    if (st == kOut) {
      const std::uint64_t q = quotes & mask;
      if (!q) return kOut;
      pos = static_cast<unsigned>(std::countr_zero(q)) + 1U;
      st = kIn;
    } else {
      const std::uint64_t q = quotes & mask;
      if (!q) {
        const std::uint64_t shifted = (slashes & mask) << (64U - rem);
        const unsigned run = static_cast<unsigned>(std::countl_one(shifted));
        return (run & 1U) ? kEsc : kIn;
      }
      const std::uint64_t qb = (quotes | slashes) & mask;
      const unsigned b = static_cast<unsigned>(std::countr_zero(qb));
      if ((quotes >> b) & 1ULL) {
        pos = b + 1U;
        st = kOut;
      } else {
        if (b + 1U == rem) return kEsc;
        pos = b + 2U;
      }
    }
  }
  return st;
}

// Exact bit-walker fallback used ONLY when a malformed backslash falls outside
// a string in a 64-byte block.
inline void resolve_block_exact(std::uint64_t quotes, std::uint64_t slashes,
                                unsigned rem, std::uint8_t& st,
                                std::uint64_t& in_string_out,
                                std::uint64_t& real_quotes_out,
                                std::uint64_t& unescaped_bs_out) noexcept {
  std::uint64_t in_str = 0, rq = 0, ubs = 0;
  for (unsigned i = 0; i < rem; ++i) {
    const std::uint64_t bit = 1ULL << i;
    if (st == kOut) {
      if (quotes & bit) {
        rq |= bit;
        in_str |= bit;
        st = kIn;
      }
    } else if (st == kIn) {
      if (quotes & bit) {
        rq |= bit;
        st = kOut;
      } else if (slashes & bit) {
        in_str |= bit;
        ubs |= bit;
        st = kEsc;
      } else {
        in_str |= bit;
      }
    } else {
      in_str |= bit;
      st = kIn;
    }
  }
  in_string_out = in_str;
  real_quotes_out = rq;
  unescaped_bs_out = ubs;
}

__attribute__((target("avx2,pclmul,bmi"))) inline void resolve_block(
    std::uint64_t quotes, std::uint64_t slashes, unsigned rem, std::uint8_t& st,
    std::uint64_t& in_string_out, std::uint64_t& real_quotes_out,
    std::uint64_t& unescaped_bs_out) noexcept {
  std::uint64_t prev_esc = (st == kEsc) ? 1ULL : 0ULL;
  const std::uint64_t prev_in = (st != kOut) ? ~0ULL : 0ULL;
  std::uint64_t escaped = 0, ubs = 0;
  classify_backslashes(slashes, prev_esc, escaped, ubs);
  const std::uint64_t rq = quotes & ~escaped;
  const std::uint64_t in_str = prefix_xor_pclmul(rq) ^ prev_in;
  const std::uint64_t valid = (rem == 64U) ? ~0ULL : ((1ULL << rem) - 1ULL);
  if ((slashes & ~in_str) == 0ULL) [[likely]] {
    in_string_out = in_str & valid;
    real_quotes_out = rq & valid;
    unescaped_bs_out = ubs & valid;
    const bool out_in = ((in_str >> (rem - 1U)) & 1ULL) != 0ULL;
    const bool out_esc = ((ubs >> (rem - 1U)) & 1ULL) != 0ULL;
    st = out_esc ? kEsc : (out_in ? kIn : kOut);
    return;
  }
  resolve_block_exact(quotes, slashes, rem, st, in_string_out, real_quotes_out,
                      unescaped_bs_out);
}

inline void advance_trans(Trans& t, std::uint64_t quotes, std::uint64_t slashes,
                          unsigned rem) noexcept {
  if (slashes == 0ULL) [[likely]] {
    const std::uint64_t p = static_cast<std::uint64_t>(std::popcount(quotes)) & 1ULL;
    const std::uint8_t blk[3] = {
        static_cast<std::uint8_t>(p),
        static_cast<std::uint8_t>(p ^ 1ULL),
        static_cast<std::uint8_t>((p ^ (quotes & 1ULL)) ^ 1ULL),
    };
    t.to[0] = blk[t.to[0]];
    t.to[1] = blk[t.to[1]];
    t.to[2] = blk[t.to[2]];
    return;
  }
  std::uint8_t blk[3];
  blk[0] = eval_block_from(quotes, slashes, rem, kOut);
  blk[1] = eval_block_from(quotes, slashes, rem, kIn);
  blk[2] = eval_block_from(quotes, slashes, rem, kEsc);
  t.to[0] = blk[t.to[0]];
  t.to[1] = blk[t.to[1]];
  t.to[2] = blk[t.to[2]];
}

// Phase 1 lightweight AVX2 summary: only compares '"' and '\\' per 64B.
__attribute__((target("avx2"))) inline Trans summarize_chunk(
    const char* begin, const char* end) noexcept {
  Trans t = kIdentityTrans;
  const __m256i qv = _mm256_set1_epi8('"');
  const __m256i sv = _mm256_set1_epi8('\\');
  const char* p = begin;
  while (p + 64 <= end) {
    const __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
    const __m256i v1 =
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 32));
    const std::uint64_t quotes =
        pack64(_mm256_cmpeq_epi8(v0, qv), _mm256_cmpeq_epi8(v1, qv));
    const std::uint64_t slashes =
        pack64(_mm256_cmpeq_epi8(v0, sv), _mm256_cmpeq_epi8(v1, sv));
    advance_trans(t, quotes, slashes, 64U);
    p += 64;
  }
  if (p < end) {
    const unsigned rem = static_cast<unsigned>(end - p);
    alignas(32) char tail[64];
    std::memset(tail, ' ', 64);
    std::memcpy(tail, p, rem);
    const __m256i v0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(tail));
    const __m256i v1 =
        _mm256_load_si256(reinterpret_cast<const __m256i*>(tail + 32));
    const std::uint64_t valid = (1ULL << rem) - 1ULL;
    const std::uint64_t quotes =
        pack64(_mm256_cmpeq_epi8(v0, qv), _mm256_cmpeq_epi8(v1, qv)) & valid;
    const std::uint64_t slashes =
        pack64(_mm256_cmpeq_epi8(v0, sv), _mm256_cmpeq_epi8(v1, sv)) & valid;
    advance_trans(t, quotes, slashes, rem);
  }
  return t;
}

inline bool validate_scalar_strict(const char* tok_ptr,
                                   const char* end) noexcept {
  const char* p = tok_ptr;
  const char c0 = *p;
  if (static_cast<unsigned char>(c0 - '0') <= 9U || c0 == '-') [[likely]] {
    if (c0 == '-') {
      if (++p >= end) return false;
    }
    const unsigned char d0 = static_cast<unsigned char>(*p);
    if (static_cast<unsigned char>(d0 - '1') <= 8U) [[likely]] {
      ++p;
      while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) ++p;
    } else if (d0 == '0') {
      ++p;
    } else {
      return false;
    }
    if (p < end) {
      if (*p == '.') {
        ++p;
        const char* const fs = p;
        while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) ++p;
        if (p == fs) return false;
      }
      if (p < end && (*p == 'e' || *p == 'E')) [[unlikely]] {
        ++p;
        if (p < end && (*p == '+' || *p == '-')) ++p;
        const char* const es = p;
        while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) ++p;
        if (p == es) return false;
      }
      if (p < end && kJsonDelimLut[static_cast<unsigned char>(*p)] == 0U)
          [[unlikely]] {
        return false;
      }
    }
    return true;
  }
  if (c0 == 't') {
    if (end - p < 4 || std::memcmp(p, "true", 4) != 0) return false;
    p += 4;
    return p == end || kJsonDelimLut[static_cast<unsigned char>(*p)] != 0U;
  }
  if (c0 == 'f') {
    if (end - p < 5 || std::memcmp(p, "false", 5) != 0) return false;
    p += 5;
    return p == end || kJsonDelimLut[static_cast<unsigned char>(*p)] != 0U;
  }
  if (c0 == 'n') {
    if (end - p < 4 || std::memcmp(p, "null", 4) != 0) return false;
    p += 4;
    return p == end || kJsonDelimLut[static_cast<unsigned char>(*p)] != 0U;
  }
  return false;
}

// Check if a low surrogate `\uDC00..\uDFFF` at `ep` near chunk start `L`
// was already paired with a valid unescaped high surrogate `\uD800..\uDBFF`
// starting at `ep - 6` in the preceding chunk.
inline bool is_split_low_surrogate_tail(const char* doc_begin,
                                        const char* chunk_begin,
                                        const char* ep,
                                        const char* doc_end) noexcept {
  if (ep - chunk_begin >= 6 || ep - doc_begin < 6 || doc_end - ep < 6) {
    return false;
  }
  if (ep[0] != '\\' || ep[1] != 'u') return false;
  std::uint32_t lo = 0;
  if (!rfl::json::detail::parse_hex4(ep + 2, doc_end, lo) || lo < 0xDC00U ||
      lo > 0xDFFFU) {
    return false;
  }
  const char* hi_bs = ep - 6;
  if (hi_bs[0] != '\\' || hi_bs[1] != 'u') return false;
  std::uint32_t hi = 0;
  if (!rfl::json::detail::parse_hex4(hi_bs + 2, ep, hi) || hi < 0xD800U ||
      hi > 0xDBFFU) {
    return false;
  }
  // Ensure `hi_bs` itself is not escaped by an odd number of preceding `\\`.
  std::size_t run = 0;
  for (const char* q = hi_bs; q > doc_begin && q[-1] == '\\'; --q) ++run;
  return (run & 1U) == 0U;
}

inline bool validate_escape_at(const char* doc_begin, const char* chunk_begin,
                               const char* bs, const char* doc_end,
                               const char*& validated_until) noexcept {
  const char* p = bs + 1;
  if (p >= doc_end) return false;
  const unsigned char c = static_cast<unsigned char>(*p++);
  if (c == 'u') {
    std::uint32_t cp = 0;
    if (rfl::json::detail::parse_json_unicode_escape(p, doc_end, cp)) {
      validated_until = p;
      return true;
    }
    if (is_split_low_surrogate_tail(doc_begin, chunk_begin, bs, doc_end)) {
      validated_until = bs + 6;
      return true;
    }
    return false;
  }
  if (kEscapeLut[c] == 0U) return false;
  validated_until = p;
  return true;
}

struct alignas(32) Utf8State {
  __m256i err;
  __m256i prev_in;
  __m256i prev_inc;
};

__attribute__((target("avx2"))) inline __m256i lane_mask_lt(
    unsigned rem) noexcept {
  alignas(32) std::uint8_t m[32]{};
  for (unsigned i = 0; i < rem && i < 32U; ++i) m[i] = 0xFFU;
  return _mm256_load_si256(reinterpret_cast<const __m256i*>(m));
}

__attribute__((target("avx2"))) inline void utf8_seed_boundary(
    const char* doc_begin, const char* chunk_begin, Utf8State& u, bool& active,
    std::uint64_t& prev_non_ascii) noexcept {
  u.err = _mm256_setzero_si256();
  u.prev_in = _mm256_setzero_si256();
  u.prev_inc = _mm256_setzero_si256();
  active = false;
  prev_non_ascii = 0ULL;
  const std::size_t before = static_cast<std::size_t>(chunk_begin - doc_begin);
  if (before == 0U) return;
  const std::size_t take = before < 3U ? before : 3U;
  bool any_hi = false;
  alignas(32) char seed[32]{};
  for (std::size_t i = 0; i < take; ++i) {
    const unsigned char c =
        static_cast<unsigned char>(chunk_begin[i - take]);
    seed[32U - take + i] = static_cast<char>(c);
    if (c >= 0x80U) any_hi = true;
  }
  if (any_hi) {
    const __m256i v = _mm256_load_si256(reinterpret_cast<const __m256i*>(seed));
    u.prev_in = v;
    u.prev_inc = rfl::json::internal::simd_detail::avx2_is_incomplete(v);
    active = true;
    prev_non_ascii = 1ULL;
  }
}

__attribute__((target("avx2"))) inline void utf8_update_block(
    const char* p_blk, unsigned rem, bool is_final_chunk,
    std::uint64_t non_ascii, Utf8State& u, bool& active) noexcept {
  if (!active) {
    u.err = _mm256_setzero_si256();
    u.prev_in = _mm256_setzero_si256();
    u.prev_inc = _mm256_setzero_si256();
    active = true;
  }
  if (non_ascii == 0ULL) {
    u.err = _mm256_or_si256(u.err, u.prev_inc);
    u.prev_inc = _mm256_setzero_si256();
    u.prev_in = _mm256_setzero_si256();
    return;
  }
  __m256i v0, v1;
  if (rem == 64U) {
    v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p_blk));
    v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p_blk + 32));
    u.err = _mm256_or_si256(
        u.err, rfl::json::internal::simd_detail::avx2_check_utf8_block(
                   v0, u.prev_in));
    u.err = _mm256_or_si256(
        u.err, rfl::json::internal::simd_detail::avx2_check_utf8_block(v1, v0));
    u.prev_inc = rfl::json::internal::simd_detail::avx2_is_incomplete(v1);
    u.prev_in = v1;
    return;
  }
  alignas(32) char tail[64];
  std::memset(tail, ' ', 64);
  std::memcpy(tail, p_blk, rem);
  v0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(tail));
  v1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(tail + 32));
  __m256i e0 =
      rfl::json::internal::simd_detail::avx2_check_utf8_block(v0, u.prev_in);
  __m256i e1 = rfl::json::internal::simd_detail::avx2_check_utf8_block(v1, v0);
  if (!is_final_chunk) {
    // Only lanes < rem belong to this chunk; continuation errors past rem
    // are checked by the next chunk via its 3-byte lookbehind seed.
    if (rem <= 32U) {
      e0 = _mm256_and_si256(e0, lane_mask_lt(rem));
      e1 = _mm256_setzero_si256();
    } else {
      e1 = _mm256_and_si256(e1, lane_mask_lt(rem - 32U));
    }
  }
  u.err = _mm256_or_si256(u.err, _mm256_or_si256(e0, e1));
  u.prev_inc = rfl::json::internal::simd_detail::avx2_is_incomplete(v1);
  u.prev_in = v1;
}

__attribute__((target("avx2"))) inline bool utf8_finish(
    const Utf8State& u, bool active, bool is_final_chunk) noexcept {
  if (!active) return true;
  const __m256i e = is_final_chunk ? _mm256_or_si256(u.err, u.prev_inc) : u.err;
  return _mm256_testz_si256(e, e) != 0;
}

// Per-chunk processing result.
struct ChunkResult {
  Trans trans = kIdentityTrans;  // Filled when ComputeTrans == true
  std::uint8_t out_state = kOut;
  bool lex_ok = true;
  std::size_t err_off = ~std::size_t{0};
  std::vector<std::uint32_t> tokens;
  std::vector<std::uint64_t> masks;  // Classification-only 64B word mask
};

// Mode of chunk processing:
// - ClassifyMasks: emits 64-bit structural+quote+scalar_start mask per 64B block
// - ClassifyTokens: emits packed uint32_t tokens (no scalar/escape/UTF-8 check)
// - ValidateTokens: emits packed uint32_t tokens + full UTF-8 + ctrl + escape
//                   + scalar validation!
enum class ChunkMode { ClassifyMasks, ClassifyTokens, ValidateTokens };

template <ChunkMode Mode, bool ComputeTrans>
__attribute__((target("avx2,pclmul,bmi"))) inline void process_chunk(
    const char* doc_begin, const char* doc_end, std::size_t chunk_off,
    std::size_t chunk_len, std::uint8_t init_state, ChunkResult& out) {
  out.trans = kIdentityTrans;
  out.lex_ok = true;
  out.err_off = ~std::size_t{0};
  if constexpr (Mode == ChunkMode::ClassifyMasks) {
    out.masks.resize((chunk_len + 63U) / 64U);
  } else {
    out.tokens.clear();
    if (out.tokens.capacity() < chunk_len / 16U) {
      out.tokens.reserve(chunk_len / 16U + 16U);
    }
  }
  if (chunk_len == 0U) {
    out.out_state = init_state;
    return;
  }

  const char* const chunk_begin = doc_begin + chunk_off;
  const char* const chunk_end = chunk_begin + chunk_len;
  const bool is_final_chunk = (chunk_end == doc_end);

  std::uint8_t st = init_state;
  std::uint64_t prev_ended_in_scalar = 0ULL;
  if (chunk_off > 0U && init_state == kOut &&
      kJsonDelimLut[static_cast<unsigned char>(chunk_begin[-1])] == 0U) {
    prev_ended_in_scalar = 1ULL;
  }

  Utf8State utf8{};
  bool utf8_active = false;
  std::uint64_t prev_non_ascii = 0ULL;
  if constexpr (Mode == ChunkMode::ValidateTokens) {
    utf8_seed_boundary(doc_begin, chunk_begin, utf8, utf8_active,
                       prev_non_ascii);
  }

  const char* validated_esc_until = chunk_begin;
  std::size_t word_idx = 0;

  for (const char* p = chunk_begin; p < chunk_end; p += 64, ++word_idx) {
    const unsigned rem =
        static_cast<unsigned>(std::min<std::size_t>(64U, chunk_end - p));
    const std::uint64_t valid = (rem == 64U) ? ~0ULL : ((1ULL << rem) - 1ULL);
    BlockMasks m;
    if (rem == 64U) [[likely]] {
      const __m256i v0 =
          _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
      const __m256i v1 =
          _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 32));
      m = classify64(v0, v1);
    } else {
      alignas(32) char tail[64];
      std::memset(tail, ' ', 64);
      std::memcpy(tail, p, rem);
      const __m256i v0 =
          _mm256_load_si256(reinterpret_cast<const __m256i*>(tail));
      const __m256i v1 =
          _mm256_load_si256(reinterpret_cast<const __m256i*>(tail + 32));
      m = classify64(v0, v1);
      m.quotes &= valid;
      m.slashes &= valid;
      m.op_mask &= valid;
      m.ws_mask |= ~valid;
      m.ctrl_mask &= valid;
      m.non_ascii &= valid;
    }

    if constexpr (ComputeTrans) {
      advance_trans(out.trans, m.quotes, m.slashes, rem);
    }

    if constexpr (Mode == ChunkMode::ValidateTokens) {
      if ((m.non_ascii | prev_non_ascii) != 0ULL) [[unlikely]] {
        utf8_update_block(p, rem, is_final_chunk, m.non_ascii, utf8,
                          utf8_active);
      }
      prev_non_ascii = m.non_ascii;
    }

    std::uint64_t in_str = 0, real_q = 0, ubs = 0;
    resolve_block(m.quotes, m.slashes, rem, st, in_str, real_q, ubs);

    const std::uint64_t open_q = real_q & in_str;
    const std::uint64_t close_q = real_q & ~in_str;
    const std::uint64_t struct_ops = m.op_mask & ~in_str;
    const std::uint64_t scalar_bytes =
        (~(in_str | close_q | m.op_mask | m.ws_mask)) & valid;
    const std::uint64_t prev_scalar =
        (scalar_bytes << 1) | prev_ended_in_scalar;
    const std::uint64_t scalar_starts = scalar_bytes & ~prev_scalar;
    prev_ended_in_scalar = (scalar_bytes >> (rem - 1U)) & 1ULL;

    const std::uint64_t tok_bits = (open_q | struct_ops | scalar_starts) & valid;

    if constexpr (Mode == ChunkMode::ClassifyMasks) {
      out.masks[word_idx] = tok_bits;
    } else {
      const std::uint32_t base_off = static_cast<std::uint32_t>(p - doc_begin);
      std::uint64_t bits = tok_bits;
      while (bits != 0ULL) {
        const unsigned tz = static_cast<unsigned>(std::countr_zero(bits));
        const std::uint64_t b = 1ULL << tz;
        bits &= bits - 1ULL;
        TokTag tag;
        if (b & struct_ops) {
          tag = static_cast<TokTag>(
              kOpTagLut[static_cast<unsigned char>(p[tz])]);
        } else if (b & open_q) {
          tag = kQuote;
        } else {
          tag = kScalar;
          if constexpr (Mode == ChunkMode::ValidateTokens) {
            const char* tp = p + tz;
            const char ch = *tp;
            if (!(static_cast<unsigned char>(ch - '0') <= 9U &&
                  tp + 1 < doc_end &&
                  kJsonDelimLut[static_cast<unsigned char>(tp[1])] != 0U)) {
              if (!validate_scalar_strict(tp, doc_end)) [[unlikely]] {
                if (out.lex_ok) {
                  out.lex_ok = false;
                  out.err_off = base_off + tz;
                }
              }
            }
          }
        }
        out.tokens.push_back(pack_tok(base_off + tz, tag));
      }

      if constexpr (Mode == ChunkMode::ValidateTokens) {
        const std::uint64_t bad =
            ((m.ctrl_mask & in_str) | (m.non_ascii & ~in_str)) & valid;
        if (bad != 0ULL) [[unlikely]] {
          const std::size_t off =
              base_off + static_cast<unsigned>(std::countr_zero(bad));
          if (out.lex_ok || off < out.err_off) {
            out.lex_ok = false;
            out.err_off = off;
          }
        }
        std::uint64_t esc = (ubs & in_str) & valid;
        if (esc != 0ULL) [[unlikely]] {
          while (esc != 0ULL) {
            const unsigned etz = static_cast<unsigned>(std::countr_zero(esc));
            esc &= esc - 1ULL;
            const char* ep = p + etz;
            if (ep < validated_esc_until) continue;
            if (!validate_escape_at(doc_begin, chunk_begin, ep, doc_end,
                                    validated_esc_until)) {
              const std::size_t off = base_off + etz;
              if (out.lex_ok || off < out.err_off) {
                out.lex_ok = false;
                out.err_off = off;
              }
            }
          }
        }
      }
    }
  }

  out.out_state = st;
  if constexpr (Mode == ChunkMode::ValidateTokens) {
    if (!utf8_finish(utf8, utf8_active, is_final_chunk)) [[unlikely]] {
      if (out.lex_ok) {
        out.lex_ok = false;
        out.err_off = chunk_off;
      }
    }
  }
}

// Sequential 7-state RFC 8259 grammar DFA operating purely on the compact
// packed uint32_t token streams produced by workers (zero raw-byte re-reads).
inline bool run_grammar_dfa(const std::vector<ChunkResult>& chunks,
                            std::size_t max_depth = 256U) noexcept {
  enum State : std::uint8_t {
    Value = 0,
    ObjFirstKey = 1,
    ObjKey = 2,
    ObjColon = 3,
    ArrFirst = 4,
    AfterValue = 5,
    Done = 6,
  };
  const std::uint32_t limit =
      (max_depth > 0U && max_depth < 256U) ? static_cast<std::uint32_t>(max_depth) : 256U;
  std::uint64_t is_obj_bits[4]{};
  std::uint32_t depth = 0;
  State st = Value;

  auto set_obj = [&](std::uint32_t idx, bool obj) noexcept {
    const std::uint64_t bit = 1ULL << (idx & 63U);
    if (obj) is_obj_bits[idx >> 6] |= bit;
    else is_obj_bits[idx >> 6] &= ~bit;
  };
  auto top_is_obj = [&]() noexcept {
    const std::uint32_t idx = depth - 1U;
    return ((is_obj_bits[idx >> 6] >> (idx & 63U)) & 1ULL) != 0ULL;
  };

  for (const auto& ch : chunks) {
    const std::uint32_t* data = ch.tokens.data();
    const std::size_t n = ch.tokens.size();
    for (std::size_t i = 0; i < n; ++i) {
      const TokTag tag = tok_tag(data[i]);
      switch (st) {
        case ObjFirstKey:
          if (tag == kQuote) [[likely]] {
            st = ObjColon;
          } else if (tag == kRBrace) {
            --depth;
            st = (depth > 0U) ? AfterValue : Done;
          } else {
            return false;
          }
          break;
        case ObjKey:
          if (tag == kQuote) [[likely]] {
            st = ObjColon;
          } else {
            return false;
          }
          break;
        case ObjColon:
          if (tag == kColon) [[likely]] {
            st = Value;
          } else {
            return false;
          }
          break;
        case ArrFirst:
          if (tag == kRBrack) {
            --depth;
            st = (depth > 0U) ? AfterValue : Done;
            break;
          }
          [[fallthrough]];
        case Value:
          if (tag == kQuote || tag == kScalar) [[likely]] {
            st = (depth > 0U) ? AfterValue : Done;
          } else if (tag == kLBrace || tag == kLBrack) {
            if (depth >= limit) [[unlikely]] return false;
            const bool is_obj = (tag == kLBrace);
            set_obj(depth++, is_obj);
            st = is_obj ? ObjFirstKey : ArrFirst;
          } else {
            return false;
          }
          break;
        case AfterValue: {
          const bool obj = top_is_obj();
          if (tag == kComma) [[likely]] {
            st = obj ? ObjKey : Value;
          } else if (tag == (obj ? kRBrace : kRBrack)) [[likely]] {
            --depth;
            st = (depth > 0U) ? AfterValue : Done;
          } else {
            return false;
          }
          break;
        }
        case Done:
          return false;
      }
    }
  }
  return st == Done && depth == 0U;
}

// Reusable warm worker pool with optional core pinning (e.g. physical cores
// 0,2,4,6 on 4C/8T Ryzen 5600X vs all 8 logical CPUs 0..7).
class WarmPool {
 public:
  explicit WarmPool(unsigned threads, std::vector<int> cpus = {})
      : n_(threads < 1U ? 1U : threads), cpus_(std::move(cpus)) {
    if (n_ <= 1U) return;
    workers_.reserve(n_ - 1U);
    for (unsigned i = 1; i < n_; ++i) {
      workers_.emplace_back([this, i] { worker_loop(i); });
    }
    if (!cpus_.empty()) pin_current(cpus_[0]);
  }
  ~WarmPool() {
    if (workers_.empty()) return;
    {
      std::lock_guard<std::mutex> lk(mu_);
      stop_ = true;
      ++gen_;
    }
    cv_.notify_all();
    for (auto& t : workers_) t.join();
  }
  WarmPool(const WarmPool&) = delete;
  WarmPool& operator=(const WarmPool&) = delete;

  unsigned size() const noexcept { return n_; }

  template <class Fn>
  void run(Fn&& fn) {
    if (n_ <= 1U) {
      fn(0U);
      return;
    }
    fn_ = [&](unsigned tid) { fn(tid); };
    done_.store(0U, std::memory_order_relaxed);
    {
      std::lock_guard<std::mutex> lk(mu_);
      ++gen_;
    }
    cv_.notify_all();
    fn(0U);
    const unsigned waiters = n_ - 1U;
    while (done_.load(std::memory_order_acquire) < waiters) {
      _mm_pause();
    }
  }

  static void pin_current(int cpu) noexcept {
    if (cpu < 0) return;
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    (void)pthread_setaffinity_np(pthread_self(), sizeof(set), &set);
  }

 private:
  void worker_loop(unsigned tid) {
    if (tid < cpus_.size()) pin_current(cpus_[tid]);
    std::uint64_t seen = 0;
    for (;;) {
      {
        std::unique_lock<std::mutex> lk(mu_);
        cv_.wait(lk, [&] { return gen_ != seen; });
        seen = gen_;
        if (stop_) return;
      }
      fn_(tid);
      done_.fetch_add(1U, std::memory_order_release);
    }
  }

  unsigned n_;
  std::vector<int> cpus_;
  std::vector<std::thread> workers_;
  std::mutex mu_;
  std::condition_variable cv_;
  std::uint64_t gen_ = 0;
  bool stop_ = false;
  std::atomic<unsigned> done_{0};
  std::function<void(unsigned)> fn_;
};

// Cold-spawn runner (measures full thread creation + join per call).
template <class Fn>
inline void run_cold(unsigned n, const std::vector<int>& cpus, Fn&& fn) {
  if (n <= 1U) {
    if (!cpus.empty()) WarmPool::pin_current(cpus[0]);
    fn(0U);
    return;
  }
  std::vector<std::thread> ts;
  ts.reserve(n - 1U);
  for (unsigned i = 1; i < n; ++i) {
    ts.emplace_back([&, i] {
      if (i < cpus.size()) WarmPool::pin_current(cpus[i]);
      fn(i);
    });
  }
  if (!cpus.empty()) WarmPool::pin_current(cpus[0]);
  fn(0U);
  for (auto& t : ts) t.join();
}

struct StageTimings {
  long long pass1_ns = 0;
  long long prefix_ns = 0;
  long long pass2_ns = 0;
  long long grammar_ns = 0;
  long long total_ns = 0;
  std::size_t rescanned_chunks = 0;
  std::size_t scratch_bytes = 0;
  std::size_t total_tokens = 0;
};

struct ChunkSpan {
  std::size_t off;
  std::size_t len;
};

inline std::vector<ChunkSpan> partition_64(std::size_t bytes,
                                           unsigned chunks) {
  std::vector<ChunkSpan> out;
  if (bytes == 0U) return out;
  const std::size_t blocks = (bytes + 63U) / 64U;
  const unsigned k = static_cast<unsigned>(
      std::min<std::size_t>(chunks < 1U ? 1U : chunks, blocks));
  out.reserve(k);
  for (unsigned i = 0; i < k; ++i) {
    const std::size_t b0 = (blocks * i) / k;
    const std::size_t b1 = (blocks * (i + 1U)) / k;
    const std::size_t o0 = b0 * 64U;
    const std::size_t o1 = std::min<std::size_t>(b1 * 64U, bytes);
    out.push_back({o0, o1 - o0});
  }
  return out;
}

struct Workspace {
  std::vector<Trans> summaries;
  std::vector<std::uint8_t> in_states;
  std::vector<ChunkResult> chunks;
};

// 2-pass associative scan: Pass 1 computes 3-state chunk summaries -> prefix
// scan -> Pass 2 resolves all chunks in parallel.
template <ChunkMode Mode, class Runner>
inline bool run_two_pass(std::string_view doc, unsigned num_chunks,
                         Runner&& run_parallel, Workspace& ws,
                         StageTimings& tm, std::size_t max_depth = 256U,
                         const std::vector<ChunkSpan>* custom_spans = nullptr) {
  const auto t0 = Clock::now();
  const auto spans_storage =
      custom_spans ? std::vector<ChunkSpan>{} : partition_64(doc.size(), num_chunks);
  const auto& spans = custom_spans ? *custom_spans : spans_storage;
  const std::size_t k = spans.size();
  ws.summaries.resize(k);
  ws.in_states.resize(k + 1U);
  ws.chunks.resize(k);

  const auto p1a = Clock::now();
  run_parallel([&](unsigned tid) {
    for (std::size_t c = tid; c < k; c += num_chunks) {
      ws.summaries[c] = summarize_chunk(doc.data() + spans[c].off,
                                        doc.data() + spans[c].off + spans[c].len);
    }
  });
  const auto p1b = Clock::now();

  ws.in_states[0] = kOut;
  for (std::size_t c = 0; c < k; ++c) {
    ws.in_states[c + 1U] = ws.summaries[c].to[ws.in_states[c]];
  }
  const auto pref_end = Clock::now();

  run_parallel([&](unsigned tid) {
    for (std::size_t c = tid; c < k; c += num_chunks) {
      process_chunk<Mode, false>(doc.data(), doc.data() + doc.size(),
                                 spans[c].off, spans[c].len, ws.in_states[c],
                                 ws.chunks[c]);
    }
  });
  const auto p2b = Clock::now();

  bool ok = true;
  if constexpr (Mode == ChunkMode::ValidateTokens) {
    if (ws.in_states[k] != kOut) ok = false;
    for (std::size_t c = 0; ok && c < k; ++c) {
      if (!ws.chunks[c].lex_ok) ok = false;
    }
    if (ok) ok = run_grammar_dfa(ws.chunks, max_depth);
  }
  const auto end = Clock::now();

  tm.pass1_ns = ns_since(p1a, p1b);
  tm.prefix_ns = ns_since(p1b, pref_end);
  tm.pass2_ns = ns_since(pref_end, p2b);
  tm.grammar_ns = ns_since(p2b, end);
  tm.total_ns = ns_since(t0, end);
  tm.rescanned_chunks = k;
  tm.scratch_bytes = ws.summaries.size() * sizeof(Trans) + ws.in_states.size();
  tm.total_tokens = 0;
  for (std::size_t c = 0; c < k; ++c) {
    tm.total_tokens += ws.chunks[c].tokens.size();
    tm.scratch_bytes += ws.chunks[c].tokens.capacity() * sizeof(std::uint32_t) +
                        ws.chunks[c].masks.capacity() * sizeof(std::uint64_t);
  }
  return ok;
}

// Speculative 1-pass associative scan: Pass 1 speculates `init_state = kOut`
// while simultaneously computing `Trans`. Prefix scan resolves true incoming
// states. Pass 2 ONLY re-scans chunks whose true incoming state != kOut.
template <ChunkMode Mode, class Runner>
inline bool run_speculative(
    std::string_view doc, unsigned num_chunks, Runner&& run_parallel,
    Workspace& ws, StageTimings& tm, std::size_t max_depth = 256U,
    const std::vector<ChunkSpan>* custom_spans = nullptr) {
  const auto t0 = Clock::now();
  const auto spans_storage =
      custom_spans ? std::vector<ChunkSpan>{} : partition_64(doc.size(), num_chunks);
  const auto& spans = custom_spans ? *custom_spans : spans_storage;
  const std::size_t k = spans.size();
  ws.in_states.resize(k + 1U);
  ws.chunks.resize(k);

  const auto p1a = Clock::now();
  run_parallel([&](unsigned tid) {
    for (std::size_t c = tid; c < k; c += num_chunks) {
      process_chunk<Mode, true>(doc.data(), doc.data() + doc.size(),
                                spans[c].off, spans[c].len, kOut, ws.chunks[c]);
    }
  });
  const auto p1b = Clock::now();

  ws.in_states[0] = kOut;
  std::size_t mismatches = 0;
  for (std::size_t c = 0; c < k; ++c) {
    ws.in_states[c + 1U] = ws.chunks[c].trans.to[ws.in_states[c]];
    if (c > 0U && ws.in_states[c] != kOut) ++mismatches;
  }
  const auto pref_end = Clock::now();

  if (mismatches > 0U) {
    run_parallel([&](unsigned tid) {
      for (std::size_t c = tid; c < k; c += num_chunks) {
        if (c > 0U && ws.in_states[c] != kOut) {
          process_chunk<Mode, false>(doc.data(), doc.data() + doc.size(),
                                     spans[c].off, spans[c].len,
                                     ws.in_states[c], ws.chunks[c]);
        }
      }
    });
  }
  const auto p2b = Clock::now();

  bool ok = true;
  if constexpr (Mode == ChunkMode::ValidateTokens) {
    if (ws.in_states[k] != kOut) ok = false;
    for (std::size_t c = 0; ok && c < k; ++c) {
      if (!ws.chunks[c].lex_ok) ok = false;
    }
    if (ok) ok = run_grammar_dfa(ws.chunks, max_depth);
  }
  const auto end = Clock::now();

  tm.pass1_ns = ns_since(p1a, p1b);
  tm.prefix_ns = ns_since(p1b, pref_end);
  tm.pass2_ns = ns_since(pref_end, p2b);
  tm.grammar_ns = ns_since(p2b, end);
  tm.total_ns = ns_since(t0, end);
  tm.rescanned_chunks = mismatches;
  tm.scratch_bytes = ws.in_states.size();
  tm.total_tokens = 0;
  for (std::size_t c = 0; c < k; ++c) {
    tm.total_tokens += ws.chunks[c].tokens.size();
    tm.scratch_bytes += ws.chunks[c].tokens.capacity() * sizeof(std::uint32_t) +
                        ws.chunks[c].masks.capacity() * sizeof(std::uint64_t);
  }
  return ok;
}

// Single-thread fused reference producing the identical output for Mode.
template <ChunkMode Mode>
inline bool run_fused_1t(std::string_view doc, Workspace& ws, StageTimings& tm,
                         std::size_t max_depth = 256U) {
  const auto t0 = Clock::now();
  ws.chunks.resize(1);
  process_chunk<Mode, false>(doc.data(), doc.data() + doc.size(), 0U,
                             doc.size(), kOut, ws.chunks[0]);
  const auto p1 = Clock::now();
  bool ok = true;
  if constexpr (Mode == ChunkMode::ValidateTokens) {
    ok = (ws.chunks[0].out_state == kOut) && ws.chunks[0].lex_ok &&
         run_grammar_dfa(ws.chunks, max_depth);
  }
  const auto end = Clock::now();
  tm.pass1_ns = ns_since(t0, p1);
  tm.prefix_ns = 0;
  tm.pass2_ns = 0;
  tm.grammar_ns = ns_since(p1, end);
  tm.total_ns = ns_since(t0, end);
  tm.rescanned_chunks = 0;
  tm.total_tokens = ws.chunks[0].tokens.size();
  tm.scratch_bytes =
      ws.chunks[0].tokens.capacity() * sizeof(std::uint32_t) +
      ws.chunks[0].masks.capacity() * sizeof(std::uint64_t);
  return ok;
}

}  // namespace moon::mc
