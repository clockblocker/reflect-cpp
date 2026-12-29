#ifndef RFL_JSON_READER_HPP_
#define RFL_JSON_READER_HPP_

#include <array>
#include <bit>
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#if (defined(__SSE2__) || defined(_M_AMD64) || defined(_M_X64) || \
     (defined(_M_IX86_FP) && _M_IX86_FP >= 2)) &&                 \
    !defined(_M_ARM64EC)
#include <emmintrin.h>
#define RFL_JSON_HAS_SSE2 1
#else
#define RFL_JSON_HAS_SSE2 0
#endif

#include "../common.hpp"
#include "../internal/NameIndex.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/max_depth.hpp"
#include "../parsing/Parser_base.hpp"
#include "../parsing/PullReader.hpp"
#include "Flags.hpp"
#include "internal/numconv.hpp"

namespace rfl {
template <class...>
class Tuple;
}  // namespace rfl

namespace rfl::json::detail {

#ifdef RFL_JSON_PROTO_COUNTERS
inline thread_local std::uint64_t g_effect_barrier_fires = 0U;
inline thread_local std::uint64_t g_scan_calls = 0U;
inline thread_local std::uint64_t g_scan_bytes = 0U;
inline thread_local std::uint64_t g_fast_vec_commits = 0U;
inline thread_local std::uint64_t g_fast_leaf_commits = 0U;
inline thread_local std::uint64_t g_cursor_o1_advances = 0U;
inline thread_local std::uint64_t g_cursor_skip_fallbacks = 0U;
inline thread_local std::uint64_t g_declines = 0U;
inline thread_local std::uint64_t g_bytes_revisited = 0U;

inline void reset_proto_counters() noexcept {
  g_effect_barrier_fires = g_scan_calls = g_scan_bytes = 0U;
  g_fast_vec_commits = g_fast_leaf_commits = g_cursor_o1_advances = 0U;
  g_cursor_skip_fallbacks = g_declines = g_bytes_revisited = 0U;
}
#endif

// Whole-frame validated-slice boundary checkpoints shared by production
// revisitable-slice consumers (`rfl::rpc::internal::JsonFrame`,
// `rfl::msgpack::native`, `rfl::json::Raw`, `ValidatedFrame`, `scan()` /
// `scan_fast()` / `scan_with_depth()`). Streaming `rfl::json::read` never
// allocates `BoundaryBuf`.
struct Boundary {
  const char* end;
  size_t count;
  size_t subtree;
};

struct BoundaryBuf {
  static constexpr std::size_t kInlineCap = 32U;
  static constexpr std::size_t kMaxInitialReserve = 4096U;
  Boundary inline_buf[kInlineCap];
  std::size_t inline_size = 0U;
  std::vector<Boundary> heap_buf;
  bool using_heap = false;

  BoundaryBuf() noexcept = default;
  BoundaryBuf(const BoundaryBuf&) = delete;
  BoundaryBuf& operator=(const BoundaryBuf&) = delete;
  void clear() noexcept {
    inline_size = 0U;
    if (using_heap) [[unlikely]] {
      heap_buf.clear();
      using_heap = false;
    }
  }
  RFL_ALWAYS_INLINE std::size_t size() const noexcept {
    return using_heap ? heap_buf.size() : inline_size;
  }
  RFL_ALWAYS_INLINE const Boundary* data() const noexcept {
    return using_heap ? heap_buf.data() : inline_buf;
  }
  RFL_ALWAYS_INLINE Boundary& operator[](const std::size_t idx) noexcept {
    return using_heap ? heap_buf[idx] : inline_buf[idx];
  }
  RFL_ALWAYS_INLINE std::size_t push_placeholder(
      const std::size_t reserve_hint) {
    if (!using_heap && inline_size < kInlineCap) [[likely]] {
      inline_buf[inline_size] = {nullptr, 0U, 0U};
      return inline_size++;
    }
    return push_placeholder_heap(reserve_hint);
  }

 private:
  std::size_t push_placeholder_heap(const std::size_t reserve_hint) {
    if (!using_heap) {
      std::size_t cap =
          reserve_hint > kMaxInitialReserve ? kMaxInitialReserve : reserve_hint;
      if (cap < kInlineCap * 2U) cap = kInlineCap * 2U;
      if (heap_buf.capacity() < cap) heap_buf.reserve(cap);
      heap_buf.assign(inline_buf, inline_buf + inline_size);
      using_heap = true;
    }
    const std::size_t idx = heap_buf.size();
    heap_buf.push_back({nullptr, 0U, 0U});
    return idx;
  }
};

enum class TokenKind : std::uint8_t {
  Unknown = 0,
  Null,
  BoolTrue,
  BoolFalse,
  IntPos,
  IntNeg,
  Float,
  CleanStr,
  EscStr,
  Array,
  Object,
};

struct ScanErrorInfo {
  const char* pos = nullptr;
  char expected_close = 0;
  std::uint8_t code = 0;
  std::size_t max_depth = 0;
};

enum class ScannerIsa : std::uint8_t {
  Scalar = 0,
  Ssse3 = 1,
  Avx2 = 2,
  Avx2Shift = 3,
};

/// Exact RFC 8259 grammar expectation at `StreamSession::proven_pos` for
/// sound suffix-only late-effect validation resumption.
enum class ProvenExpect : std::uint8_t {
  Value = 0,
  AfterValue = 1,
  ObjKey = 2,
};

/// Shared per-document streaming session tracking document bounds, O(1) last
/// child handoff, deferred Effect Barrier state, proven-prefix resume state,
/// and sticky syntax errors.
struct RFL_API StreamSession {
  static constexpr std::uint32_t kMaxResumeDepth = 64U;

  const char* doc_begin = nullptr;
  const char* doc_end = nullptr;
  const char* last_child_start = nullptr;
  const char* last_child_end = nullptr;
  std::size_t max_depth = 1024U;
  std::size_t requested_max_depth = 0U;
  ReadFlags flags = read_default;
  bool syntax_validated = false;
  bool syntax_error = false;
  bool prefix_clean = false;
  ProvenExpect proven_expect = ProvenExpect::Value;
  std::uint32_t open_depth = 0U;
  std::uint64_t open_is_obj_mask = 0ULL;
  const char* proven_pos = nullptr;
  std::size_t precount_bytes_used = 0U;
  ScanErrorInfo err_info{};

  RFL_ALWAYS_INLINE void init_prefix_proof(
      const char* const root_start) noexcept {
#if !defined(RFL_JSON_V5_DISABLE_PREFIX_RESUME)
    proven_pos = root_start;
    open_depth = 0U;
    open_is_obj_mask = 0ULL;
    proven_expect = ProvenExpect::Value;
    prefix_clean = (flags.raw() == 0U);
#else
    (void)root_start;
#endif
  }

  RFL_ALWAYS_INLINE void invalidate_prefix_proof() noexcept {
    prefix_clean = false;
  }

  RFL_ALWAYS_INLINE void record_consumed(const char* const start,
                                         const char* const stop) noexcept {
    last_child_start = start;
    last_child_end = stop;
#if !defined(RFL_JSON_V5_DISABLE_PREFIX_RESUME)
    if (prefix_clean) {
      if (proven_pos == start &&
          proven_expect == ProvenExpect::Value) [[likely]] {
        proven_pos = stop;
        proven_expect = ProvenExpect::AfterValue;
      } else {
        prefix_clean = false;
      }
    }
#endif
  }

  RFL_ALWAYS_INLINE void record_container_opened(
      const char* const container_start, const char* const first_inner,
      const std::uint32_t container_depth, const bool is_obj) noexcept {
#if !defined(RFL_JSON_V5_DISABLE_PREFIX_RESUME)
    if (prefix_clean) {
      if (proven_pos == container_start &&
          proven_expect == ProvenExpect::Value &&
          open_depth == container_depth &&
          container_depth < kMaxResumeDepth) [[likely]] {
        if (is_obj) {
          open_is_obj_mask |= (std::uint64_t{1} << container_depth);
        } else {
          open_is_obj_mask &= ~(std::uint64_t{1} << container_depth);
        }
        open_depth = container_depth + 1U;
        proven_pos = first_inner;
        proven_expect = is_obj ? ProvenExpect::ObjKey : ProvenExpect::Value;
      } else {
        prefix_clean = false;
      }
    }
#else
    (void)container_start;
    (void)first_inner;
    (void)container_depth;
    (void)is_obj;
#endif
  }

  RFL_ALWAYS_INLINE void sync_proven_child_start(
      const char* const child_start,
      const std::uint32_t container_depth) noexcept {
#if !defined(RFL_JSON_V5_DISABLE_PREFIX_RESUME)
    if (prefix_clean) {
      if (open_depth == container_depth + 1U &&
          child_start >= proven_pos) [[likely]] {
        proven_pos = child_start;
        proven_expect = ProvenExpect::Value;
      } else {
        prefix_clean = false;
      }
    }
#else
    (void)child_start;
    (void)container_depth;
#endif
  }

  RFL_ALWAYS_INLINE void record_container_closed(
      const char* const container_start, const char* const close_end,
      const std::uint32_t container_depth, const bool is_obj) noexcept {
    last_child_start = container_start;
    last_child_end = close_end;
#if !defined(RFL_JSON_V5_DISABLE_PREFIX_RESUME)
    if (prefix_clean) {
      if (open_depth == container_depth + 1U &&
          ((open_is_obj_mask >> container_depth) & 1ULL) ==
              static_cast<std::uint64_t>(is_obj) &&
          close_end > proven_pos) [[likely]] {
        --open_depth;
        open_is_obj_mask &= ~(std::uint64_t{1} << open_depth);
        proven_pos = close_end;
        proven_expect = ProvenExpect::AfterValue;
      } else {
        prefix_clean = false;
      }
    }
#else
    (void)container_depth;
    (void)is_obj;
#endif
  }

  RFL_ALWAYS_INLINE void set_syntax_error(
      const char* const pos, const std::uint8_t code = 0U,
      const char expected_close = 0, const std::size_t depth = 0U) noexcept {
    prefix_clean = false;
    if (!syntax_error) {
      syntax_error = true;
      err_info = {pos, expected_close, code, depth};
    }
  }
  RFL_ALWAYS_INLINE bool ensure_syntax_validated() noexcept {
    if (syntax_validated) [[likely]] return true;
    if (syntax_error) [[unlikely]] return false;
    return run_effect_barrier_slow();
  }
  RFL_COLD bool run_effect_barrier_slow() noexcept;
};

RFL_API bool scan_syntax_only(std::string_view bytes, ReadFlags flags,
                              ScanErrorInfo& err, std::size_t max_depth = 0);
RFL_API bool init_stream_session_slow(std::string_view bytes, ReadFlags flags,
                                      std::size_t req_depth,
                                      StreamSession& sess,
                                      const char*& root_start,
                                      ScanErrorInfo& err_out) noexcept;
RFL_API RFL_COLD Error finalize_stream_error_slow(std::string_view bytes,
                                                  ReadFlags flags,
                                                  std::size_t req_depth,
                                                  StreamSession& sess,
                                                  Error* sem_err);
RFL_API RFL_COLD std::optional<Error> verify_stream_root_eof_slow(
    std::string_view bytes, const char* root_start, std::size_t req_depth,
    StreamSession& sess);
RFL_API const char* skip_rfc_ws_run_slow(const char* p,
                                         const char* end) noexcept;
RFL_API bool skip_stream_ws_comments_slow(const char*& p, const char* end,
                                          StreamSession& session) noexcept;
RFL_API bool skip_strict_value_stream(const char* start, const char* end,
                                      std::uint32_t depth,
                                      StreamSession& session,
                                      const char*& end_out) noexcept;
RFL_API bool try_parse_stream_f64_bounded(const char*& p, const char* end,
                                          double& out,
                                          bool check_delim) noexcept;
RFL_API bool try_parse_stream_f32_bounded(const char*& p, const char* end,
                                          float& out,
                                          bool check_delim) noexcept;
RFL_API bool parse_stream_string_slow_into(const char* str_begin,
                                           const char* stop, const char* end,
                                           std::string& out,
                                           const char*& next_p_out);

// Exact RFC 8259 whitespace bitmask in [0, 32]: '\t'(9), '\n'(10), '\r'(13),
// ' '(32). Rejects control bytes 0x00..0x08, 0x0B, 0x0C, 0x0E..0x1F.
inline constexpr std::uint64_t kRfcWsBitmask =
    (1ULL << 9) | (1ULL << 10) | (1ULL << 13) | (1ULL << 32);

inline constexpr std::uint64_t kSmallPow10[9] = {
    1ULL,      10ULL,      100ULL,      1000ULL,     10000ULL,
    100000ULL, 1000000ULL, 10000000ULL, 100000000ULL};

RFL_ALWAYS_INLINE bool is_rfc_ws_inline(const char ch) noexcept {
  const unsigned char c = static_cast<unsigned char>(ch);
  return c <= 32U && ((kRfcWsBitmask >> c) & 1ULL) != 0ULL;
}

/// Compact RFC 8259 whitespace skipper (0..1 WS byte inline, out-of-line SSE2
/// loop for longer runs) so cold/heavily-instantiated call sites stay lean.
RFL_ALWAYS_INLINE const char* skip_rfc_ws_fast(const char* p,
                                               const char* const end) noexcept {
  if (p >= end || static_cast<unsigned char>(*p) > 32U) [[likely]] return p;
  if (!is_rfc_ws_inline(*p)) [[unlikely]] return p;
  ++p;
  if (p >= end || static_cast<unsigned char>(*p) > 32U) [[likely]] return p;
  if (!is_rfc_ws_inline(*p)) [[unlikely]] return p;
  return skip_rfc_ws_run_slow(p + 1, end);
}

/// Hot-loop RFC 8259 whitespace skipper: 1-branch compact path, 2-shot 16B
/// SSE2 space-indent check (handles up to 32-space indents inline), out-of-line
/// SSE2 loop for longer runs. Reserved for the few hot object/record loops.
RFL_ALWAYS_INLINE const char* skip_rfc_ws_sse2_inline(
    const char* p, const char* const end) noexcept {
  if (p >= end || static_cast<unsigned char>(*p) > 32U) [[likely]] return p;
  if (!is_rfc_ws_inline(*p)) [[unlikely]] return p;
  ++p;
  if (p >= end || static_cast<unsigned char>(*p) > 32U) [[likely]] return p;
#if RFL_JSON_HAS_SSE2
  if (*p == ' ' && end - p >= 16) [[likely]] {
    const __m128i sp = _mm_set1_epi8(' ');
    const unsigned m0 =
        static_cast<unsigned>(_mm_movemask_epi8(_mm_cmpeq_epi8(
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(p)), sp))) ^
        0xFFFFU;
    if (m0 != 0U) [[likely]] {
      p += static_cast<std::size_t>(std::countr_zero(m0));
      if (static_cast<unsigned char>(*p) > 32U) [[likely]] return p;
    } else {
      p += 16;
      if (end - p >= 16) [[likely]] {
        const unsigned m1 =
            static_cast<unsigned>(_mm_movemask_epi8(_mm_cmpeq_epi8(
                _mm_loadu_si128(reinterpret_cast<const __m128i*>(p)), sp))) ^
            0xFFFFU;
        if (m1 != 0U) [[likely]] {
          p += static_cast<std::size_t>(std::countr_zero(m1));
          if (static_cast<unsigned char>(*p) > 32U) [[likely]] return p;
        } else {
          p += 16;
        }
      }
    }
  }
#endif
  if (p >= end || !is_rfc_ws_inline(*p)) [[likely]] return p;
  return skip_rfc_ws_run_slow(p + 1, end);
}

RFL_ALWAYS_INLINE void skip_rfc_ws_inline(const char*& p,
                                          const char* const end) noexcept {
  p = skip_rfc_ws_fast(p, end);
}

RFL_ALWAYS_INLINE bool is_rfc_delim_inline(const char ch) noexcept {
  return ch == ',' || ch == '}' || ch == ']' || is_rfc_ws_inline(ch);
}

RFL_ALWAYS_INLINE bool is_stream_delim_inline(const char ch,
                                              const ReadFlags flags) noexcept {
  return is_rfc_delim_inline(ch) ||
         (ch == '/' && static_cast<bool>(flags & allow_comments));
}

/// Inline short-key byte equality (<= 48B overlapping 4B/8B/16B loads).
RFL_ALWAYS_INLINE bool fast_bytes_eq(const char* const a, const char* const b,
                                     const std::size_t len) noexcept {
  if constexpr (std::endian::native == std::endian::little) {
    if (len <= 8U) {
      if (len >= 4U) [[likely]] {
        std::uint32_t a0 = 0, b0 = 0, a1 = 0, b1 = 0;
        std::memcpy(&a0, a, 4U);
        std::memcpy(&b0, b, 4U);
        std::memcpy(&a1, a + len - 4U, 4U);
        std::memcpy(&b1, b + len - 4U, 4U);
        return ((a0 ^ b0) | (a1 ^ b1)) == 0U;
      }
      for (std::size_t i = 0U; i < len; ++i) {
        if (a[i] != b[i]) return false;
      }
      return true;
    }
    if (len <= 16U) {
      std::uint64_t a0 = 0, b0 = 0, a1 = 0, b1 = 0;
      std::memcpy(&a0, a, 8U);
      std::memcpy(&b0, b, 8U);
      std::memcpy(&a1, a + len - 8U, 8U);
      std::memcpy(&b1, b + len - 8U, 8U);
      return ((a0 ^ b0) | (a1 ^ b1)) == 0ULL;
    }
#if RFL_JSON_HAS_SSE2
    if (len <= 32U) {
      const __m128i d0 =
          _mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a)),
                        _mm_loadu_si128(reinterpret_cast<const __m128i*>(b)));
      const __m128i d1 = _mm_xor_si128(
          _mm_loadu_si128(reinterpret_cast<const __m128i*>(a + len - 16U)),
          _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + len - 16U)));
      return _mm_movemask_epi8(
                 _mm_cmpeq_epi8(_mm_or_si128(d0, d1), _mm_setzero_si128())) ==
             0xFFFF;
    }
    if (len <= 48U) {
      const __m128i d0 =
          _mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a)),
                        _mm_loadu_si128(reinterpret_cast<const __m128i*>(b)));
      const __m128i d1 = _mm_xor_si128(
          _mm_loadu_si128(reinterpret_cast<const __m128i*>(a + 16U)),
          _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + 16U)));
      const __m128i d2 = _mm_xor_si128(
          _mm_loadu_si128(reinterpret_cast<const __m128i*>(a + len - 16U)),
          _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + len - 16U)));
      return _mm_movemask_epi8(
                 _mm_cmpeq_epi8(_mm_or_si128(_mm_or_si128(d0, d1), d2),
                                _mm_setzero_si128())) == 0xFFFF;
    }
#endif
  }
  return std::memcmp(a, b, len) == 0;
}

/// Strict RFC 8259 clean-ASCII string scanner: stops at `'"'`, `'\\'`,
/// control (`< 0x20`), non-ASCII (`>= 0x80`), or `end`.
RFL_ALWAYS_INLINE const char* scan_strict_clean_ascii_stop(
    const char* p, const char* const end) noexcept {
#if RFL_JSON_HAS_SSE2
  const __m128i q = _mm_set1_epi8('"');
  const __m128i b = _mm_set1_epi8('\\');
  const __m128i sp = _mm_set1_epi8(0x20);
  while (end - p >= 16) {
    const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
    const unsigned mask = static_cast<unsigned>(_mm_movemask_epi8(_mm_or_si128(
        _mm_or_si128(_mm_cmpeq_epi8(v, q), _mm_cmpeq_epi8(v, b)),
        _mm_cmplt_epi8(v, sp))));
    if (mask != 0U) return p + static_cast<std::size_t>(std::countr_zero(mask));
    p += 16;
  }
#else
  if constexpr (std::endian::native == std::endian::little) {
    constexpr std::uint64_t kLo = 0x0101010101010101ULL;
    constexpr std::uint64_t kHi = 0x8080808080808080ULL;
    constexpr std::uint64_t kQuote = 0x2222222222222222ULL;
    constexpr std::uint64_t kSlash = 0x5C5C5C5C5C5C5C5CULL;
    constexpr std::uint64_t kSpace = 0x2020202020202020ULL;
    while (end - p >= 8) {
      std::uint64_t w;
      std::memcpy(&w, p, 8U);
      const std::uint64_t xq = w ^ kQuote, xs = w ^ kSlash;
      const std::uint64_t hit = ((xq - kLo) & ~xq & kHi) |
                                ((xs - kLo) & ~xs & kHi) |
                                ((w | ((w & ~kHi) - kSpace)) & kHi);
      if (hit != 0ULL) {
        return p + (static_cast<std::size_t>(std::countr_zero(hit)) >> 3U);
      }
      p += 8;
    }
  }
#endif
  while (p < end) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c < 0x20U || c >= 0x80U || c == '"' || c == '\\') break;
    ++p;
  }
  return p;
}

/// Shared strict RFC 8259 SWAR-8 integer digit parser (<= 18 digits, strict
/// delimiter check) used by `try_parse_stream_int_fast` and `ObjectCursor`.
RFL_ALWAYS_INLINE bool try_parse_stream_int_digits(
    const char* p, const char* const end, const bool allow_neg, bool& neg_out,
    std::uint64_t& mag_out, const char*& next_p) noexcept {
  if (p >= end) [[unlikely]] return false;
  bool neg = false;
  if (*p == '-') {
    if (!allow_neg) return false;
    neg = true;
    ++p;
    if (p >= end) [[unlikely]] return false;
  }
  const unsigned d0 = static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                      static_cast<unsigned>('0');
  if (d0 > 9U) [[unlikely]] return false;
  const char* const dstart = p;
  std::uint64_t mag = d0;
  ++p;
  if (d0 == 0U) {
    if (p < end && static_cast<unsigned char>(*p - '0') <= 9U) [[unlikely]] {
      return false;
    }
  } else {
    bool done = false;
    if constexpr (std::endian::native == std::endian::little) {
      if (static_cast<std::size_t>(end - p) >= 8U) [[likely]] {
        std::uint64_t w = 0;
        std::memcpy(&w, p, 8U);
        const std::uint64_t a = w ^ 0x3030303030303030ULL;
        const std::uint64_t nd =
            (a | (a + 0x0606060606060606ULL)) & 0xF0F0F0F0F0F0F0F0ULL;
        if (nd != 0ULL) [[likely]] {
          const unsigned sb =
              static_cast<unsigned>(std::countr_zero(nd)) & ~7U;
          if (sb != 0U) {
            const unsigned k = sb >> 3;
            mag = mag * kSmallPow10[k] +
                  internal::numconv::parse_8_digits_swar_vals(a << (64U - sb));
            p += k;
          }
          done = true;
        } else {
          mag = mag * 100000000ULL +
                internal::numconv::parse_8_digits_swar_vals(a);
          p += 8;
          if (p >= end ||
              static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                      static_cast<unsigned>('0') >
                  9U) [[likely]] {
            done = true;
          } else if (static_cast<std::size_t>(end - p) >= 8U) {
            std::memcpy(&w, p, 8U);
            const std::uint64_t a2 = w ^ 0x3030303030303030ULL;
            if (internal::numconv::is_8_digits_swar_vals(a2)) {
              mag = mag * 100000000ULL +
                    internal::numconv::parse_8_digits_swar_vals(a2);
              p += 8;
            }
          }
        }
      }
    }
    if (!done) {
#if !defined(RFL_JSON_V5_DISABLE_FAST_RECORDS)
      while (p < end) {
        const unsigned d =
            static_cast<unsigned>(static_cast<unsigned char>(*p)) -
            static_cast<unsigned>('0');
        if (d > 9U) break;
        const std::size_t len = static_cast<std::size_t>(p - dstart);
        if (len < 19U) [[likely]] {
          mag = mag * 10ULL + d;
          ++p;
        } else if (len == 19U && !neg &&
                   (mag < 1844674407370955161ULL ||
                    (mag == 1844674407370955161ULL && d <= 5U))) {
          mag = mag * 10ULL + d;
          ++p;
          if (p < end &&
              static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                      static_cast<unsigned>('0') <= 9U) [[unlikely]] {
            return false;
          }
          break;
        } else {
          return false;
        }
      }
#else
      while (p < end) {
        const unsigned d =
            static_cast<unsigned>(static_cast<unsigned char>(*p)) -
            static_cast<unsigned>('0');
        if (d > 9U) break;
        if (static_cast<std::size_t>(p - dstart) >= 18U) return false;
        mag = mag * 10ULL + d;
        ++p;
      }
#endif
    }
  }
#if defined(RFL_JSON_V5_DISABLE_FAST_RECORDS)
  if (static_cast<std::size_t>(p - dstart) > 18U) [[unlikely]] return false;
#endif
  if (p < end && !is_rfc_delim_inline(*p)) [[unlikely]] return false;
  neg_out = neg;
  mag_out = mag;
  next_p = p;
  return true;
}

template <class T>
RFL_ALWAYS_INLINE bool try_parse_stream_int_fast(const char*& p_io,
                                                 const char* const end,
                                                 T& out) noexcept {
  static_assert(std::is_integral_v<T> && !std::is_same_v<T, bool>);
  bool neg = false;
  std::uint64_t mag = 0U;
  const char* next_p = nullptr;
  if (!try_parse_stream_int_digits(p_io, end, std::is_signed_v<T>, neg, mag,
                                   next_p)) {
    return false;
  }
  constexpr std::uint64_t kMaxPos =
      static_cast<std::uint64_t>((std::numeric_limits<T>::max)());
  if (!neg) {
    if (mag > kMaxPos) [[unlikely]] return false;
    out = static_cast<T>(mag);
  } else {
    if constexpr (std::is_signed_v<T>) {
      if (mag > kMaxPos + 1ULL) [[unlikely]] return false;
      out = static_cast<T>(0ULL - mag);
    } else {
      return false;
    }
  }
  p_io = next_p;
  return true;
}

#if !defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
/// Branchless 64-bit SWAR hoisted-slack decimal-to-double parser (caller
/// guarantees `end - p >= 36U` and checks delimiter).
/// - 1..7 fractional digits: exact 2-instruction Clinger (`sig / kPow10D[k]`,
///   handles dyadic fractions like `45.25`, `-73.125`, `-65.625`, `-0.0`).
/// - 8..16 fractional digits: Eisel-Lemire with zero/Clinger fallback.
/// - Pure integers: single authoritative D3 owner
///   `parsing::pull_detail::convert_integer_to_float`.
/// Declines (`-1`) on >= 4 int digits (so `10^19` reaches bounded ->
/// `PullReader::convert_integer_to_float`), `e`/`E`, > 16 frac digits,
/// subnormals, overflow, ties, or `convert_integer_to_float` rejection.
#if !defined(RFL_JSON_V5_DISABLE_FAST_RECORDS)
/// Parses strict RFC 8259 `[eE][+-]?[0-9]{1,3}` inside the 36B slack window.
/// Returns: 1 = parsed into `exp_delta_out`, 0 = syntax error (missing digit),
/// -1 = >= 4 exponent digits (caller restores `p = start` and declines).
RFL_ALWAYS_INLINE int parse_slack_exp3(const char*& p,
                                       int& exp_delta_out) noexcept {
  ++p;
  const bool exp_neg = (*p == '-');
  if (exp_neg || *p == '+') ++p;
  const unsigned e0 =
      static_cast<unsigned>(static_cast<unsigned char>(*p)) -
      static_cast<unsigned>('0');
  if (e0 > 9U) [[unlikely]] return 0;
  int pe = static_cast<int>(e0);
  ++p;
  unsigned ed =
      static_cast<unsigned>(static_cast<unsigned char>(*p)) -
      static_cast<unsigned>('0');
  if (ed <= 9U) {
    pe = pe * 10 + static_cast<int>(ed);
    ++p;
    ed = static_cast<unsigned>(static_cast<unsigned char>(*p)) -
         static_cast<unsigned>('0');
    if (ed <= 9U) {
      pe = pe * 10 + static_cast<int>(ed);
      ++p;
      if (static_cast<unsigned>(static_cast<unsigned char>(*p)) -
              static_cast<unsigned>('0') <= 9U) [[unlikely]] {
        return -1;
      }
    }
  }
  exp_delta_out = exp_neg ? -pe : pe;
  return 1;
}
#endif

RFL_ALWAYS_INLINE int try_parse_stream_f64_slack(const char*& p,
                                                 double& out) noexcept {
  const char* const start = p;
  if constexpr (std::endian::native == std::endian::little &&
                internal::numconv::is_ieee754_bin_fp_v<double>) {
    const bool neg = (*p == '-');
    p += neg;
    const unsigned d0 = static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                        static_cast<unsigned>('0');
    if (d0 > 9U) [[unlikely]] return 0;
    ++p;
    std::uint64_t sig = d0;
    if (d0 == 0U) {
      if (static_cast<unsigned>(static_cast<unsigned char>(*p)) -
              static_cast<unsigned>('0') <= 9U) [[unlikely]] {
        return 0;
      }
    } else {
      unsigned d = static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                   static_cast<unsigned>('0');
      if (d <= 9U) {
        sig = sig * 10ULL + d;
        ++p;
        d = static_cast<unsigned>(static_cast<unsigned char>(*p)) -
            static_cast<unsigned>('0');
        if (d <= 9U) {
          sig = sig * 10ULL + d;
          ++p;
          if (static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                  static_cast<unsigned>('0') <= 9U) [[unlikely]] {
#if !defined(RFL_JSON_V5_DISABLE_FAST_RECORDS)
            // 4..6 integer digits (e.g. simulation `4294.967295`): consume up
            // to 6 int digits and at most 12 frac digits (<= 18 total digits,
            // zero uint64 overflow; `10^19` still declines to bounded).
            int int_digits = 3;
            while (int_digits < 6) {
              const unsigned dx =
                  static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                  static_cast<unsigned>('0');
              if (dx > 9U) break;
              sig = sig * 10ULL + dx;
              ++p;
              ++int_digits;
            }
            if (static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                    static_cast<unsigned>('0') <= 9U) [[unlikely]] {
              p = start;
              return -1;
            }
            int exp10_46 = 0;
            bool had_dot_46 = false;
            if (*p == '.') {
              had_dot_46 = true;
              ++p;
              if (static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                      static_cast<unsigned>('0') > 9U) [[unlikely]] {
                return 0;
              }
              std::uint64_t w = 0;
              std::memcpy(&w, p, 8U);
              const std::uint64_t a = w ^ 0x3030303030303030ULL;
              const std::uint64_t nd =
                  (a | (a + 0x0606060606060606ULL)) & 0xF0F0F0F0F0F0F0F0ULL;
              if (nd != 0ULL) [[likely]] {
                const unsigned sb =
                    static_cast<unsigned>(std::countr_zero(nd)) & ~7U;
                const unsigned k = sb >> 3;
                sig = sig * kSmallPow10[k] +
                      internal::numconv::parse_8_digits_swar_vals(
                          a << (64U - sb));
                exp10_46 = -static_cast<int>(k);
                p += k;
              } else {
                sig = sig * 100000000ULL +
                      internal::numconv::parse_8_digits_swar_vals(a);
                exp10_46 = -8;
                p += 8;
                for (int rem = 0; rem < 4; ++rem) {
                  const unsigned df =
                      static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                      static_cast<unsigned>('0');
                  if (df > 9U) break;
                  sig = sig * 10ULL + df;
                  --exp10_46;
                  ++p;
                }
                if (static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                        static_cast<unsigned>('0') <= 9U) [[unlikely]] {
                  p = start;
                  return -1;
                }
              }
            }
            if (*p == 'e' || *p == 'E') {
              int edelta = 0;
              const int erc = parse_slack_exp3(p, edelta);
              if (erc != 1) [[unlikely]] {
                if (erc < 0) p = start;
                return erc;
              }
              exp10_46 += edelta;
              if (sig == 0ULL) {
                out = neg ? -0.0 : 0.0;
                return 1;
              }
              if (internal::numconv::eisel_lemire_fp<double>(
                      sig, exp10_46, neg, out)) [[likely]] {
                return 1;
              }
              p = start;
              return -1;
            }
            if (!had_dot_46) {
              if (parsing::pull_detail::convert_integer_to_float(
                      parsing::Integer{sig, neg && sig != 0ULL}, out)) [[likely]] {
                return 1;
              }
              p = start;
              return -1;
            }
            if (internal::numconv::eisel_lemire_fp<double>(
                    sig, exp10_46, neg, out)) [[likely]] {
              return 1;
            }
#if defined(FLT_EVAL_METHOD) && (FLT_EVAL_METHOD == 0)
            if (internal::numconv::clinger_fp<double>(sig, exp10_46, neg, out)) {
              return 1;
            }
#endif
            p = start;
            return -1;
#else
            p = start;
            return -1;
#endif
          }
        }
      }
    }
    if (*p == '.') [[likely]] {
      ++p;
      if (static_cast<unsigned>(static_cast<unsigned char>(*p)) -
              static_cast<unsigned>('0') > 9U) [[unlikely]] {
        return 0;
      }
      std::uint64_t w = 0;
      std::memcpy(&w, p, 8U);
      const std::uint64_t a = w ^ 0x3030303030303030ULL;
      const std::uint64_t nd =
          (a | (a + 0x0606060606060606ULL)) & 0xF0F0F0F0F0F0F0F0ULL;
      if (nd == 0ULL) [[likely]] {
        sig = sig * 100000000ULL +
              internal::numconv::parse_8_digits_swar_vals(a);
        int exp10 = -8;
        p += 8;
        std::memcpy(&w, p, 8U);
        const std::uint64_t a2 = w ^ 0x3030303030303030ULL;
        const std::uint64_t nd2 =
            (a2 | (a2 + 0x0606060606060606ULL)) & 0xF0F0F0F0F0F0F0F0ULL;
        if (nd2 != 0ULL) [[likely]] {
          const unsigned sb =
              static_cast<unsigned>(std::countr_zero(nd2)) & ~7U;
          const unsigned k = sb >> 3;
          const std::uint64_t aligned =
              (a2 << ((64U - sb) & 63U)) &
              (std::uint64_t{0} - std::uint64_t{sb != 0U});
          sig = sig * kSmallPow10[k] +
                internal::numconv::parse_8_digits_swar_vals(aligned);
          exp10 -= static_cast<int>(k);
          p += k;
        } else {
          sig = sig * 100000000ULL +
                internal::numconv::parse_8_digits_swar_vals(a2);
          exp10 = -16;
          p += 8;
          if (static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                  static_cast<unsigned>('0') <= 9U) [[unlikely]] {
            p = start;
            return -1;
          }
        }
        if (*p == 'e' || *p == 'E') [[unlikely]] {
#if !defined(RFL_JSON_V5_DISABLE_FAST_RECORDS)
          int edelta = 0;
          const int erc = parse_slack_exp3(p, edelta);
          if (erc != 1) [[unlikely]] {
            if (erc < 0) p = start;
            return erc;
          }
          exp10 += edelta;
#else
          p = start;
          return -1;
#endif
        }
        if (internal::numconv::eisel_lemire_fp<double>(sig, exp10, neg, out))
            [[likely]] {
          return 1;
        }
        if (sig == 0ULL) {
          out = neg ? -0.0 : 0.0;
          return 1;
        }
#if defined(FLT_EVAL_METHOD) && (FLT_EVAL_METHOD == 0)
        if (internal::numconv::clinger_fp<double>(sig, exp10, neg, out)) {
          return 1;
        }
#endif
        p = start;
        return -1;
      } else {
        const unsigned sb = static_cast<unsigned>(std::countr_zero(nd)) & ~7U;
        const unsigned k = sb >> 3;
        sig = sig * kSmallPow10[k] +
              internal::numconv::parse_8_digits_swar_vals(a << (64U - sb));
        p += k;
        if (*p == 'e' || *p == 'E') [[unlikely]] {
#if !defined(RFL_JSON_V5_DISABLE_FAST_RECORDS)
          int edelta = 0;
          const int erc = parse_slack_exp3(p, edelta);
          if (erc != 1) [[unlikely]] {
            if (erc < 0) p = start;
            return erc;
          }
          const int exp10 = -static_cast<int>(k) + edelta;
          if (sig == 0ULL) {
            out = neg ? -0.0 : 0.0;
            return 1;
          }
          if (internal::numconv::eisel_lemire_fp<double>(sig, exp10, neg, out))
              [[likely]] {
            return 1;
          }
          p = start;
          return -1;
#else
          p = start;
          return -1;
#endif
        }
#if defined(FLT_EVAL_METHOD) && (FLT_EVAL_METHOD == 0)
        // <= 3 int digits + 1..7 frac digits => sig <= 9,999,999,999 < 2^53
        // and 1 <= k <= 7 <= 22: single-rounding Clinger is exact IEEE-754.
        const double val =
            static_cast<double>(sig) / internal::numconv::kPow10D[k];
        out = neg ? -val : val;
        return 1;
#else
        if (sig == 0ULL) {
          out = neg ? -0.0 : 0.0;
          return 1;
        }
        if (internal::numconv::eisel_lemire_fp<double>(
                sig, -static_cast<int>(k), neg, out)) [[likely]] {
          return 1;
        }
        p = start;
        return -1;
#endif
      }
    }
    if (*p != 'e' && *p != 'E') [[likely]] {
      // Single authoritative D3 integer-to-float policy (`PullReader.hpp`).
      if (parsing::pull_detail::convert_integer_to_float(
              parsing::Integer{sig, neg && sig != 0ULL}, out)) [[likely]] {
        return 1;
      }
      p = start;
      return -1;
    }
#if !defined(RFL_JSON_V5_DISABLE_FAST_RECORDS)
    int edelta = 0;
    const int erc = parse_slack_exp3(p, edelta);
    if (erc != 1) [[unlikely]] {
      if (erc < 0) p = start;
      return erc;
    }
    if (sig == 0ULL) {
      out = neg ? -0.0 : 0.0;
      return 1;
    }
    if (internal::numconv::eisel_lemire_fp<double>(sig, edelta, neg, out))
        [[likely]] {
      return 1;
    }
#endif
    p = start;
  }
  return -1;
}

/// Inline strict RFC 8259 double parser using hoisted slack SWAR/Eisel-Lemire
/// when >= 36 bytes remain and falling back to `try_parse_stream_f64_bounded`.
RFL_ALWAYS_INLINE bool try_parse_stream_f64_inline(
    const char*& p, const char* const end, double& out,
    const bool check_delim) noexcept {
  if (static_cast<std::size_t>(end - p) >= 36U) [[likely]] {
    const char* q = p;
    const int rc = try_parse_stream_f64_slack(q, out);
    if (rc == 1) [[likely]] {
      if (!check_delim || is_rfc_delim_inline(*q)) [[likely]] {
        p = q;
        return true;
      }
      return false;
    }
    if (rc == 0) return false;
  }
  return try_parse_stream_f64_bounded(p, end, out, check_delim);
}
#endif

struct EscScratch {
  std::string* ptr = nullptr;
  EscScratch() noexcept = default;
  EscScratch(const EscScratch&) noexcept : ptr(nullptr) {}
  EscScratch& operator=(const EscScratch&) noexcept {
    delete ptr;
    ptr = nullptr;
    return *this;
  }
  EscScratch(EscScratch&& o) noexcept : ptr(o.ptr) { o.ptr = nullptr; }
  EscScratch& operator=(EscScratch&& o) noexcept {
    if (this != &o) {
      delete ptr;
      ptr = o.ptr;
      o.ptr = nullptr;
    }
    return *this;
  }
  ~EscScratch() noexcept { delete ptr; }
};

RFL_API RFL_COLD const char* finish_escaped_key_slow(const char* begin,
                                                     const char* first_bs,
                                                     const char* end,
                                                     EscScratch& scratch,
                                                     std::string_view& key);
RFL_API RFL_COLD const char* finish_escaped_str_slow(
    const char* first_bs, const char* end) noexcept;

struct RFL_API Token {
  std::string_view bytes;
  const Boundary* children = nullptr;
  size_t count = 0;
  ReadFlags flags = read_default;
  TokenKind kind = TokenKind::Unknown;
  bool scanned = false;
  StreamSession* session = nullptr;
  std::uint32_t depth = 0U;
  const char* known_end = nullptr;
  std::size_t validated_max_depth = 0U;

  RFL_ALWAYS_INLINE bool is_streaming() const noexcept {
    return session != nullptr;
  }
  RFL_ALWAYS_INLINE bool is_bounded_scanned() const noexcept {
    return scanned && session == nullptr;
  }
  /// True iff this token carries an explicit whole-frame or session-level
  /// syntax proof (`session->syntax_validated` for streaming tokens, or
  /// `scanned` for whole-frame bounded slices). An unvalidated `known_end`
  /// offset alone NEVER implies syntax proof.
  RFL_ALWAYS_INLINE bool has_syntax_proof() const noexcept {
    return session != nullptr ? session->syntax_validated : scanned;
  }
  RFL_ALWAYS_INLINE std::size_t effective_validated_max_depth() const noexcept {
    if (session != nullptr) {
      return session->syntax_validated ? session->max_depth : 0U;
    }
    return scanned ? (validated_max_depth > 0U ? validated_max_depth : 1024U)
                   : 0U;
  }
  std::string_view raw_json_slice() const noexcept {
    if (session == nullptr) return bytes;
    if (known_end != nullptr) {
      return {bytes.data(), static_cast<std::size_t>(known_end - bytes.data())};
    }
    return raw_json_slice_stream_slow();
  }
  std::uint8_t token_kind_mask() const noexcept;

  bool is_null() const noexcept {
    if (session != nullptr) {
      const char* const p = bytes.data();
      const char* const end = p + bytes.size();
      if (p >= end || *p != 'n') return false;
      if (end - p >= 4 && std::memcmp(p, "null", 4) == 0 &&
          (p + 4 == end || is_stream_delim_inline(p[4], flags))) {
        session->record_consumed(p, p + 4);
        return true;
      }
      if (!((flags & allow_inf_and_nan) && end - p >= 3 &&
            (p[1] == 'a' || p[1] == 'A') && (p[2] == 'n' || p[2] == 'N'))) {
        session->set_syntax_error(p);
      }
      return false;
    }
    return kind != TokenKind::Unknown ? (kind == TokenKind::Null)
                                      : (bytes == "null");
  }
  bool is_array() const noexcept {
    if (session != nullptr) return !bytes.empty() && bytes.front() == '[';
    return kind != TokenKind::Unknown ? (kind == TokenKind::Array)
                                      : bytes.starts_with('[');
  }
  bool is_object() const noexcept {
    if (session != nullptr) return !bytes.empty() && bytes.front() == '{';
    return kind != TokenKind::Unknown ? (kind == TokenKind::Object)
                                      : bytes.starts_with('{');
  }

  RFL_ALWAYS_INLINE bool try_clean_string_view(
      std::string_view& out) const noexcept {
    if (session != nullptr) [[likely]] {
      const char* const p = bytes.data();
      const char* const end = p + bytes.size();
      if (p >= end || *p != '"') return false;
      const char* const str_begin = p + 1;
      const char* const stop = scan_strict_clean_ascii_stop(str_begin, end);
      if (stop < end && *stop == '"') [[likely]] {
        out = {str_begin, static_cast<std::size_t>(stop - str_begin)};
        session->record_consumed(p, stop + 1);
        return true;
      }
      if (stop < end) {
        if (*stop == '\\') return false;
        if (static_cast<unsigned char>(*stop) >= 0x80U) {
          return try_clean_utf8_stream_slow(str_begin, stop, end, out);
        }
      }
      session->set_syntax_error(stop);
      return false;
    }
    if (scanned && kind == TokenKind::CleanStr && bytes.size() >= 2U)
        [[likely]] {
      out = std::string_view(bytes.data() + 1U, bytes.size() - 2U);
      return true;
    }
    return false;
  }

  template <class T>
  inline bool read_streaming_basic(T& out,
                                   std::optional<Error>& err_out) const {
    if constexpr (std::is_same_v<T, std::string>) {
      std::string_view sv;
      if (try_clean_string_view(sv)) [[likely]] {
        out.assign(sv.data(), sv.size());
        return true;
      }
      return read_streaming_string_slow(out, err_out);
    } else if constexpr (std::is_same_v<T, bool>) {
      const char* const p = bytes.data();
      const char* const end = p + bytes.size();
      if (p < end) {
        if (*p == 't' && end - p >= 4 && std::memcmp(p, "true", 4) == 0 &&
            (p + 4 == end || is_stream_delim_inline(p[4], flags))) [[likely]] {
          out = true;
          session->record_consumed(p, p + 4);
          return true;
        }
        if (*p == 'f' && end - p >= 5 && std::memcmp(p, "false", 5) == 0 &&
            (p + 5 == end || is_stream_delim_inline(p[5], flags))) [[likely]] {
          out = false;
          session->record_consumed(p, p + 5);
          return true;
        }
      }
      return read_streaming_bool_slow(out, err_out);
    } else if constexpr (std::is_floating_point_v<T>) {
      if (flags.raw() == 0U) [[likely]] {
        const char* p = bytes.data();
        const char* const end = p + bytes.size();
        if constexpr (std::is_same_v<T, float>) {
          if (try_parse_stream_f32_bounded(p, end, out, true)) [[likely]] {
            session->record_consumed(bytes.data(), p);
            return true;
          }
        } else if constexpr (std::is_same_v<T, double>) {
          if (try_parse_stream_f64_bounded(p, end, out, true)) [[likely]] {
            session->record_consumed(bytes.data(), p);
            return true;
          }
        }
      }
      if constexpr (std::is_same_v<T, float>) {
        return read_streaming_float_slow(out, err_out);
      } else {
        double d = 0.0;
        if (!read_streaming_double_slow(d, err_out)) [[unlikely]] return false;
        out = static_cast<T>(d);
        return true;
      }
    } else {
      static_assert(std::is_integral_v<T>);
      if (flags.raw() == 0U) [[likely]] {
        const char* p = bytes.data();
        if (try_parse_stream_int_fast<T>(p, p + bytes.size(), out)) [[likely]] {
          session->record_consumed(bytes.data(), p);
          return true;
        }
      }
      std::uint64_t bits = 0U;
      constexpr std::uint64_t kMaxPos =
          static_cast<std::uint64_t>((std::numeric_limits<T>::max)());
      if (!read_streaming_int_slow(std::is_signed_v<T>, kMaxPos, bits, err_out))
          [[unlikely]] {
        return false;
      }
      out = static_cast<T>(bits);
      return true;
    }
  }

  Result<std::string> string() const {
    std::string_view sv;
    if (try_clean_string_view(sv)) [[likely]] {
      return std::string(sv.data(), sv.size());
    }
    return string_slow();
  }
  Result<bool> boolean() const {
    if (session != nullptr) {
      bool b = false;
      std::optional<Error> err;
      return read_streaming_basic<bool>(b, err) ? Result<bool>(b)
                                                : error(std::move(*err));
    }
    if (scanned) [[likely]] {
      if (kind == TokenKind::BoolTrue) return true;
      if (kind == TokenKind::BoolFalse) return false;
      if (kind != TokenKind::Unknown) return error("Could not cast to boolean.");
    }
    if (bytes == "true") return true;
    if (bytes == "false") return false;
    return error("Could not cast to boolean.");
  }
  Result<parsing::Integer> integer() const {
    if (session == nullptr && scanned &&
        (kind == TokenKind::IntPos || kind == TokenKind::IntNeg)) [[likely]] {
      const bool negative = (kind == TokenKind::IntNeg);
      const char* const p = bytes.data() + (negative ? 1U : 0U);
      const std::size_t len = bytes.size() - (negative ? 1U : 0U);
      if (len >= 1U && len <= 19U) [[likely]] {
        std::uint64_t mag = 0U;
        for (std::size_t i = 0U; i < len; ++i) {
          mag = mag * 10U + static_cast<std::uint64_t>(p[i] - '0');
        }
        return parsing::Integer{mag, negative && mag != 0U};
      }
    }
    return integer_slow();
  }
  bool is_integer() const noexcept {
    if (session != nullptr) return is_integer_stream_slow();
    if (scanned && kind != TokenKind::Unknown) {
      return kind == TokenKind::IntPos || kind == TokenKind::IntNeg;
    }
    if (bytes.empty()) return false;
    const size_t start = bytes.front() == '-' ? 1 : 0;
    return start < bytes.size() && bytes[start] >= '0' && bytes[start] <= '9' &&
           bytes.find_first_of(".eE", start) == bytes.npos;
  }
  template <class FloatT>
  RFL_ALWAYS_INLINE bool try_real_fast(FloatT& out) const noexcept {
    return session == nullptr && scanned && kind == TokenKind::Float &&
           internal::numconv::try_parse_fp_fast<FloatT>(bytes, out);
  }
  Result<double> real() const {
    if (session != nullptr) {
      double d = 0.0;
      std::optional<Error> err;
      return read_streaming_basic<double>(d, err) ? Result<double>(d)
                                                  : error(std::move(*err));
    }
    if (double n = 0.0; try_real_fast(n)) [[likely]] return n;
    return real_slow();
  }
  Result<float> real_float() const {
    if (session != nullptr) {
      float f = 0.0F;
      std::optional<Error> err;
      return read_streaming_basic<float>(f, err) ? Result<float>(f)
                                                 : error(std::move(*err));
    }
    if (float n = 0.0F; try_real_fast(n)) [[likely]] return n;
    return real_float_slow();
  }

  std::string_view raw_json_slice_stream_slow() const noexcept;
  bool try_clean_utf8_stream_slow(const char* str_begin, const char* non_ascii,
                                  const char* end,
                                  std::string_view& out) const noexcept;
  bool read_streaming_string_slow(std::string& out,
                                  std::optional<Error>& err_out) const;
  bool read_streaming_bool_slow(bool& out,
                                std::optional<Error>& err_out) const;
  bool read_streaming_int_slow(bool is_signed, std::uint64_t max_pos,
                               std::uint64_t& bits_out,
                               std::optional<Error>& err_out) const;
  bool read_streaming_double_slow(double& out,
                                  std::optional<Error>& err_out) const;
  bool read_streaming_float_slow(float& out,
                                 std::optional<Error>& err_out) const;
  bool is_integer_stream_slow() const noexcept;
  Result<std::string> string_slow() const;
  Result<parsing::Integer> integer_slow() const;
  Result<double> real_slow() const;
  Result<float> real_float_slow() const;
};

struct RFL_API ArrayCursor {
  RFL_ALWAYS_INLINE explicit ArrayCursor(const Token& value) noexcept {
    if (value.is_bounded_scanned() && !value.bytes.empty()) {
      rest = value;
      rest.bytes.remove_prefix(1);
      cur_p = rest.bytes.data();
      cur_end = cur_p + rest.bytes.size();
      return;
    }
#if !defined(RFL_JSON_V3_DISABLE_CURSOR_FAST_INIT)
    if (value.session != nullptr && value.flags.raw() == 0U &&
        value.depth < value.session->max_depth) [[likely]] {
      rest.flags = value.flags;
      rest.session = value.session;
      rest.depth = value.depth;
      container_start = value.bytes.data();
      const char* const end = container_start + value.bytes.size();
      cur_end = end;
      const char* p = skip_rfc_ws_fast(container_start + 1, end);
      if (p < end) [[likely]] {
        if (*p == ']') {
          value.session->record_consumed(container_start, p + 1);
          finished = true;
          cur_p = p + 1;
        } else {
          value.session->record_container_opened(container_start, p,
                                                 value.depth, false);
          cur_p = p;
        }
        return;
      }
    }
#endif
    init_stream_cursor_slow(value, ']');
  }
  RFL_ALWAYS_INLINE ~ArrayCursor() noexcept {
    if (!finished && rest.session != nullptr) [[unlikely]] {
      rest.session->invalidate_prefix_proof();
    }
  }
  RFL_ALWAYS_INLINE ArrayCursor(ArrayCursor&& o) noexcept
      : rest(o.rest),
        cur_p(o.cur_p),
        cur_end(o.cur_end),
        container_start(o.container_start),
        pending_child(o.pending_child),
        finished(o.finished) {
    o.finished = true;
    o.rest.session = nullptr;
  }
  RFL_ALWAYS_INLINE ArrayCursor& operator=(ArrayCursor&& o) noexcept {
    if (this != &o) {
      if (!finished && rest.session != nullptr) [[unlikely]] {
        rest.session->invalidate_prefix_proof();
      }
      rest = o.rest;
      cur_p = o.cur_p;
      cur_end = o.cur_end;
      container_start = o.container_start;
      pending_child = o.pending_child;
      finished = o.finished;
      o.finished = true;
      o.rest.session = nullptr;
    }
    return *this;
  }
  ArrayCursor(const ArrayCursor& o) noexcept
      : rest(o.rest),
        cur_p(o.cur_p),
        cur_end(o.cur_end),
        container_start(o.container_start),
        pending_child(o.pending_child),
        finished(o.finished) {
    if (rest.session != nullptr) rest.session->invalidate_prefix_proof();
  }
  ArrayCursor& operator=(const ArrayCursor& o) noexcept {
    if (this != &o) {
      if (rest.session != nullptr) rest.session->invalidate_prefix_proof();
      rest = o.rest;
      cur_p = o.cur_p;
      cur_end = o.cur_end;
      container_start = o.container_start;
      pending_child = o.pending_child;
      finished = o.finished;
      if (rest.session != nullptr) rest.session->invalidate_prefix_proof();
    }
    return *this;
  }
  RFL_ALWAYS_INLINE bool has_exact_size() const noexcept {
    return rest.session == nullptr;
  }
  size_t size() const noexcept { return rest.count; }
  RFL_ALWAYS_INLINE std::size_t stream_remaining_bytes() const noexcept {
    return (rest.session != nullptr && !finished)
               ? static_cast<std::size_t>(cur_end - cur_p)
               : 0U;
  }
  RFL_ALWAYS_INLINE std::uint32_t stream_depth() const noexcept {
    return rest.depth;
  }
  std::optional<std::size_t> try_count_stream_elements() const noexcept;

  RFL_ALWAYS_INLINE bool advance_pending_stream() noexcept {
    StreamSession* const sess = rest.session;
    const char* const start = pending_child;
    pending_child = nullptr;
    if (rest.flags.raw() == 0U && !sess->syntax_error &&
        sess->last_child_start == start && sess->last_child_end != nullptr)
        [[likely]] {
      const char* p = sess->last_child_end;
      const char* const end = cur_end;
      if (p < end && *p == ',') [[likely]] {
        ++p;
        if (p < end && static_cast<unsigned char>(*p) <= 32U) {
          p = skip_rfc_ws_fast(p, end);
        }
        if (p < end && *p != ']') [[likely]] {
#ifdef RFL_JSON_PROTO_COUNTERS
          ++g_cursor_o1_advances;
#endif
          cur_p = p;
          return true;
        }
      }
    }
    return advance_pending_stream_slow(start);
  }

  RFL_ALWAYS_INLINE bool next(Token& token) {
    if (rest.session != nullptr) [[likely]] {
      if (finished || rest.session->syntax_error) return false;
      if (pending_child != nullptr && !advance_pending_stream()) return false;
      const char* const p = cur_p;
      rest.session->sync_proven_child_start(p, rest.depth);
      token = {{p, static_cast<std::size_t>(cur_end - p)}, nullptr, 0U,
               rest.flags, TokenKind::Unknown, false, rest.session,
               rest.depth + 1U, nullptr};
      pending_child = p;
      return true;
    }
    return next_slice(token);
  }

  RFL_COLD void init_stream_cursor_slow(const Token& value,
                                        char close_ch) noexcept;
  bool advance_pending_stream_slow(const char* start) noexcept;
  bool next_slice(Token& token);
  RFL_COLD bool next_with_comments(Token& token);

  Token rest{};
  const char* cur_p = nullptr;
  const char* cur_end = nullptr;
  const char* container_start = nullptr;
  const char* pending_child = nullptr;
  bool finished = false;
};

struct RFL_API ObjectCursor {
  RFL_ALWAYS_INLINE explicit ObjectCursor(const Token& value) noexcept {
    if (value.is_bounded_scanned() && !value.bytes.empty()) {
      rest = value;
      rest.bytes.remove_prefix(1);
      cur_p = rest.bytes.data();
      cur_end = cur_p + rest.bytes.size();
      return;
    }
#if !defined(RFL_JSON_V3_DISABLE_CURSOR_FAST_INIT)
    if (value.session != nullptr && !value.session->syntax_error &&
        value.flags.raw() == 0U && value.depth < value.session->max_depth)
        [[likely]] {
      rest.flags = value.flags;
      rest.session = value.session;
      rest.depth = value.depth;
      container_start = value.bytes.data();
      const char* const end = container_start + value.bytes.size();
      cur_end = end;
      const char* p = skip_rfc_ws_sse2_inline(container_start + 1, end);
      if (p < end) [[likely]] {
        if (*p == '}') [[unlikely]] {
          value.session->record_consumed(container_start, p + 1);
          finished = true;
          cur_p = p + 1;
        } else {
          value.session->record_container_opened(container_start, p,
                                                 value.depth, true);
          cur_p = p;
        }
        return;
      }
    }
#endif
    init_stream_cursor_slow(value, '}');
  }
  RFL_ALWAYS_INLINE ~ObjectCursor() noexcept {
    if (!finished && rest.session != nullptr) [[unlikely]] {
      rest.session->invalidate_prefix_proof();
    }
  }
  RFL_ALWAYS_INLINE ObjectCursor(ObjectCursor&& o) noexcept
      : rest(o.rest),
        cur_p(o.cur_p),
        cur_end(o.cur_end),
        scratch(std::move(o.scratch)),
        container_start(o.container_start),
        pending_child(o.pending_child),
        finished(o.finished) {
    o.finished = true;
    o.rest.session = nullptr;
  }
  RFL_ALWAYS_INLINE ObjectCursor& operator=(ObjectCursor&& o) noexcept {
    if (this != &o) {
      if (!finished && rest.session != nullptr) [[unlikely]] {
        rest.session->invalidate_prefix_proof();
      }
      rest = o.rest;
      cur_p = o.cur_p;
      cur_end = o.cur_end;
      scratch = std::move(o.scratch);
      container_start = o.container_start;
      pending_child = o.pending_child;
      finished = o.finished;
      o.finished = true;
      o.rest.session = nullptr;
    }
    return *this;
  }
  ObjectCursor(const ObjectCursor& o) noexcept
      : rest(o.rest),
        cur_p(o.cur_p),
        cur_end(o.cur_end),
        scratch(o.scratch),
        container_start(o.container_start),
        pending_child(o.pending_child),
        finished(o.finished) {
    if (rest.session != nullptr) rest.session->invalidate_prefix_proof();
  }
  ObjectCursor& operator=(const ObjectCursor& o) noexcept {
    if (this != &o) {
      if (rest.session != nullptr) rest.session->invalidate_prefix_proof();
      rest = o.rest;
      cur_p = o.cur_p;
      cur_end = o.cur_end;
      scratch = o.scratch;
      container_start = o.container_start;
      pending_child = o.pending_child;
      finished = o.finished;
      if (rest.session != nullptr) rest.session->invalidate_prefix_proof();
    }
    return *this;
  }
  RFL_ALWAYS_INLINE bool has_exact_size() const noexcept {
    return rest.session == nullptr;
  }
  RFL_ALWAYS_INLINE bool is_streaming() const noexcept {
    return rest.session != nullptr;
  }
  RFL_ALWAYS_INLINE bool has_syntax_error() const noexcept {
    return rest.session != nullptr && rest.session->syntax_error;
  }
  RFL_ALWAYS_INLINE bool peek_is_n() const noexcept {
    return cur_p < cur_end && *cur_p == 'n';
  }
  RFL_ALWAYS_INLINE void note_fast_leaf_commit() noexcept {
#ifdef RFL_JSON_PROTO_COUNTERS
    ++g_fast_leaf_commits;
#endif
  }
  RFL_ALWAYS_INLINE void note_fast_decline() noexcept {
#ifdef RFL_JSON_PROTO_COUNTERS
    ++g_declines;
#endif
  }
  RFL_ALWAYS_INLINE bool can_stream_fast() const noexcept {
    return rest.session != nullptr &&
           (rest.flags.raw() & ~allow_bom.raw()) == 0U;
  }
  RFL_ALWAYS_INLINE bool has_more_stream() const noexcept { return !finished; }
  RFL_ALWAYS_INLINE bool has_more() const noexcept {
    return rest.session != nullptr ? (!finished && !rest.session->syntax_error)
                                   : (rest.count != 0U);
  }

  RFL_ALWAYS_INLINE bool try_match_quoted_key_stream(
      const char* const quoted, const std::size_t quoted_len) noexcept {
    const char* p = cur_p;
    const char* const end = cur_end;
    const std::size_t rem = static_cast<std::size_t>(end - p);
    if (rem > quoted_len && fast_bytes_eq(p, quoted, quoted_len)) [[likely]] {
      p += quoted_len;
      if (static_cast<unsigned char>(*p) <= 32U) {
        if (*p == ' ' && p + 1 < end &&
            static_cast<unsigned char>(p[1]) > 32U) [[likely]] {
          ++p;
        } else {
          p = skip_rfc_ws_fast(p, end);
          if (p >= end) [[unlikely]] {
            rest.session->set_syntax_error(end);
            finished = true;
            return false;
          }
        }
      }
      cur_p = p;
      return true;
    }
    if (rem > 0U &&
        (static_cast<unsigned char>(*p) <= 32U ||
         (rem > quoted_len && *p == '"' && p[quoted_len - 2U] == '"' &&
          static_cast<unsigned char>(p[quoted_len - 1U]) <= 32U))) [[unlikely]] {
      return try_match_quoted_key_ws_slow(quoted, quoted_len);
    }
    return false;
  }

  RFL_ALWAYS_INLINE bool try_match_quoted_key(
      const char* const quoted, const std::size_t quoted_len) noexcept {
    const char* p = cur_p;
    const char* const end = cur_end;
    const std::size_t rem = static_cast<std::size_t>(end - p);
    if (rem > quoted_len && fast_bytes_eq(p, quoted, quoted_len)) [[likely]] {
      p += quoted_len;
      if (*p == ' ' && p + 1 < end &&
          static_cast<unsigned char>(p[1]) > 32U) [[likely]] {
        ++p;
      } else if (static_cast<unsigned char>(*p) <= 32U) [[unlikely]] {
        p = skip_rfc_ws_fast(p, end);
        if (rest.session != nullptr && p >= end) [[unlikely]] {
          rest.session->set_syntax_error(end);
          finished = true;
          return false;
        }
      }
      cur_p = p;
      return true;
    }
    if (rem > 0U &&
        (static_cast<unsigned char>(*p) <= 32U ||
         (rem > quoted_len && *p == '"' && p[quoted_len - 2U] == '"' &&
          static_cast<unsigned char>(p[quoted_len - 1U]) <= 32U))) [[unlikely]] {
      return try_match_quoted_key_ws_slow(quoted, quoted_len);
    }
    return false;
  }

  RFL_ALWAYS_INLINE bool try_match_key_fast(
      const std::string_view expected) noexcept {
    const char* p = cur_p;
    const char* const end = cur_end;
    const std::size_t rem = static_cast<std::size_t>(end - p);
    const std::size_t len = expected.size();
    if (rem <= len + 3U || *p != '"' || p[len + 1U] != '"' ||
        p[len + 2U] != ':') [[unlikely]] {
      return rem > 0U &&
             (static_cast<unsigned char>(*p) <= ' ' ||
              (rem > len + 2U && *p == '"' && p[len + 1U] == '"' &&
               static_cast<unsigned char>(p[len + 2U]) <= ' ')) &&
             try_match_key_ws_slow(expected);
    }
    if (!fast_bytes_eq(p + 1, expected.data(), len)) [[unlikely]] return false;
    p = skip_rfc_ws_fast(p + len + 3U, end);
    if (rest.session != nullptr && p >= end) [[unlikely]] {
      rest.session->set_syntax_error(end);
      finished = true;
      return false;
    }
    cur_p = p;
    return true;
  }

  RFL_COLD void init_stream_cursor_slow(const Token& value,
                                        char close_ch) noexcept;
  bool try_match_key_ws_slow(std::string_view expected) noexcept;
  bool try_match_quoted_key_ws_slow(const char* quoted,
                                    std::size_t quoted_len) noexcept;
  bool next_key_stream_slow(const char* key_begin, const char* stop,
                            const char* end, std::string_view& key);
  bool next_key_slice(std::string_view& key);

  RFL_ALWAYS_INLINE bool next_key_stream(std::string_view& key) {
    const char* p = cur_p;
    const char* const end = cur_end;
    if (p < end && static_cast<unsigned char>(*p) <= 32U) [[unlikely]] {
      p = skip_rfc_ws_fast(p, end);
    }
    if (p >= end || *p != '"') [[unlikely]] {
      rest.session->set_syntax_error(p);
      finished = true;
      return false;
    }
    const char* const key_begin = p + 1;
    const char* const stop = scan_strict_clean_ascii_stop(key_begin, end);
    if (stop < end && *stop == '"') [[likely]] {
      key = {key_begin, static_cast<std::size_t>(stop - key_begin)};
      p = stop + 1;
    } else {
      return next_key_stream_slow(key_begin, stop, end, key);
    }
    if (p < end && *p == ':') [[likely]] {
      ++p;
    } else {
      p = skip_rfc_ws_fast(p, end);
      if (p >= end || *p != ':') [[unlikely]] {
        rest.session->set_syntax_error(p);
        finished = true;
        return false;
      }
      ++p;
    }
    if (p < end && static_cast<unsigned char>(*p) <= 32U) {
      if (*p == ' ' && p + 1 < end &&
          static_cast<unsigned char>(p[1]) > 32U) [[likely]] {
        ++p;
      } else {
        p = skip_rfc_ws_fast(p, end);
      }
    }
    if (p >= end) [[unlikely]] {
      rest.session->set_syntax_error(end);
      finished = true;
      return false;
    }
    cur_p = p;
    return true;
  }

  RFL_ALWAYS_INLINE bool next_key_fast(std::string_view& key) {
    if (rest.session == nullptr) return next_key_slice(key);
    if (finished || rest.session->syntax_error) return false;
    return next_key_stream(key);
  }

  void finish_value_after_ws_slow(const char* p, const char* end) noexcept;
  void finish_value_after_slice(const char* p, const char* end) noexcept;

  RFL_ALWAYS_INLINE void finish_value_after_stream(const char* p) noexcept {
    const char* const end = cur_end;
    const char* const orig_p = p;
    if (end - p >= 2 && *p == ',') [[likely]] {
      ++p;
      if (*p == '"') [[likely]] {
        cur_p = p;
        return;
      }
      if (static_cast<unsigned char>(*p) <= 32U) [[likely]] {
        p = skip_rfc_ws_sse2_inline(p, end);
        if (p < end && *p == '"') [[likely]] {
          cur_p = p;
          return;
        }
      }
      finish_value_after_ws_slow(orig_p, end);
      return;
    }
    if (p < end && *p == '}') [[likely]] {
      rest.session->record_container_closed(container_start, p + 1, rest.depth,
                                            true);
      finished = true;
      cur_p = p + 1;
      return;
    }
    if (p < end && static_cast<unsigned char>(*p) <= 32U) {
      p = skip_rfc_ws_sse2_inline(p, end);
      if (p < end && *p == '}') [[likely]] {
        rest.session->record_container_closed(container_start, p + 1,
                                              rest.depth, true);
        finished = true;
        cur_p = p + 1;
        return;
      }
    }
    finish_value_after_ws_slow(p, end);
  }

  RFL_ALWAYS_INLINE void finish_value_after(const char* p) noexcept {
    if (rest.session == nullptr) {
      finish_value_after_slice(p, cur_end);
      return;
    }
    finish_value_after_stream(p);
  }

  RFL_ALWAYS_INLINE void commit_fast_value_stream(
      const char* const next_p) noexcept {
    finish_value_after_stream(next_p);
  }

  RFL_ALWAYS_INLINE void commit_fast_value(const char* const next_p) noexcept {
    finish_value_after(next_p);
  }

  void read_value_slice(Token& token) noexcept;
  RFL_COLD void end_value_token_skip_slow(const char* start) noexcept;

  RFL_ALWAYS_INLINE void begin_value_token_stream(Token& token) noexcept {
    const char* const p = cur_p;
    rest.session->sync_proven_child_start(p, rest.depth);
    token = {{p, static_cast<std::size_t>(cur_end - p)}, nullptr, 0U,
             rest.flags, TokenKind::Unknown, false, rest.session,
             rest.depth + 1U, nullptr};
    pending_child = p;
  }
  RFL_ALWAYS_INLINE void end_value_token_stream(const Token&) noexcept {
    if (rest.session->syntax_error) [[unlikely]] {
      pending_child = nullptr;
      finished = true;
      return;
    }
    const char* const start = pending_child;
    pending_child = nullptr;
    if (rest.session->last_child_start == start &&
        rest.session->last_child_end != nullptr) [[likely]] {
#ifdef RFL_JSON_PROTO_COUNTERS
      ++g_cursor_o1_advances;
#endif
      finish_value_after_stream(rest.session->last_child_end);
      return;
    }
    end_value_token_skip_slow(start);
  }
  RFL_ALWAYS_INLINE void begin_value_token(Token& token) noexcept {
    if (rest.session != nullptr) {
      begin_value_token_stream(token);
      return;
    }
    read_value_slice(token);
  }
  RFL_ALWAYS_INLINE void end_value_token(const Token& tok) noexcept {
    if (rest.session == nullptr) return;
    end_value_token_stream(tok);
  }
  RFL_ALWAYS_INLINE void read_value_fast(Token& token) noexcept {
    read_value_slice(token);
  }
  void skip_value_fast() noexcept {
    if (rest.session != nullptr) {
      skip_value_stream_slow();
      return;
    }
    Token discarded;
    read_value_slice(discarded);
  }
  void skip_value_stream_slow() noexcept;

  RFL_ALWAYS_INLINE bool try_consume_null_raw_stream(
      const char*& next_p) const noexcept {
    const char* const p = cur_p;
    const char* const end = cur_end;
    if (end - p < 4 || std::memcmp(p, "null", 4) != 0 ||
        (p + 4 < end && !is_rfc_delim_inline(p[4]))) {
      return false;
    }
    next_p = p + 4;
    return true;
  }

  RFL_ALWAYS_INLINE bool try_consume_null_raw(
      const char*& next_p) const noexcept {
    const char* const p = cur_p;
    const char* const end = cur_end;
    if (end - p < 4 || std::memcmp(p, "null", 4) != 0) return false;
    if (rest.session != nullptr && p + 4 < end && !is_rfc_delim_inline(p[4])) {
      return false;
    }
    next_p = p + 4;
    return true;
  }

  RFL_ALWAYS_INLINE bool try_consume_null() noexcept {
    const char* next_p = nullptr;
    if (!try_consume_null_raw(next_p)) return false;
    finish_value_after(next_p);
    return true;
  }

  RFL_ALWAYS_INLINE bool try_consume_empty_array_raw_stream(
      const char*& next_p) const noexcept {
    const char* p = cur_p;
    const char* const end = cur_end;
    if (p >= end || *p != '[' || rest.depth + 1U >= rest.session->max_depth) {
      return false;
    }
    ++p;
    if (p < end && *p == ']') [[likely]] {
      next_p = p + 1;
      return true;
    }
    if (p < end && static_cast<unsigned char>(*p) <= 32U) {
      p = skip_rfc_ws_fast(p, end);
      if (p < end && *p == ']') {
        next_p = p + 1;
        return true;
      }
    }
    return false;
  }

  RFL_ALWAYS_INLINE bool try_consume_empty_array_raw(
      const char*& next_p) const noexcept {
    return rest.session != nullptr && try_consume_empty_array_raw_stream(next_p);
  }

  RFL_ALWAYS_INLINE bool try_consume_empty_array() noexcept {
    const char* next_p = nullptr;
    if (!try_consume_empty_array_raw(next_p)) return false;
    finish_value_after(next_p);
    return true;
  }

  RFL_ALWAYS_INLINE bool try_consume_bool_raw_stream(
      bool& out, const char*& next_p) const noexcept {
    const char* const p = cur_p;
    const char* const end = cur_end;
    if (p >= end) return false;
    if (*p == 'f') {
      if (end - p < 5 || std::memcmp(p, "false", 5) != 0 ||
          (p + 5 < end && !is_rfc_delim_inline(p[5]))) {
        return false;
      }
      out = false;
      next_p = p + 5;
      return true;
    }
    if (*p == 't') {
      if (end - p < 4 || std::memcmp(p, "true", 4) != 0 ||
          (p + 4 < end && !is_rfc_delim_inline(p[4]))) {
        return false;
      }
      out = true;
      next_p = p + 4;
      return true;
    }
    return false;
  }

  RFL_ALWAYS_INLINE bool try_consume_bool_raw(
      bool& out, const char*& next_p) const noexcept {
    if (rest.session != nullptr) [[likely]] {
      return try_consume_bool_raw_stream(out, next_p);
    }
    const char* const p = cur_p;
    const char* const end = cur_end;
    if (p >= end) return false;
    if (*p == 'f') { out = false; next_p = p + 5; return true; }
    if (*p == 't') { out = true; next_p = p + 4; return true; }
    return false;
  }

  RFL_ALWAYS_INLINE bool try_consume_bool(bool& out) noexcept {
    const char* next_p = nullptr;
    if (!try_consume_bool_raw(out, next_p)) return false;
    finish_value_after(next_p);
    return true;
  }

  RFL_ALWAYS_INLINE bool try_consume_i64_raw(
      std::int64_t& out, const char*& next_p) const noexcept {
    const char* p = cur_p;
    if (!try_parse_stream_int_fast<std::int64_t>(p, cur_end, out)) return false;
    next_p = p;
    return true;
  }

#if !defined(RFL_JSON_V5_DISABLE_FAST_RECORDS)
  RFL_ALWAYS_INLINE bool try_consume_u64_raw(
      std::uint64_t& out, const char*& next_p) const noexcept {
    const char* p = cur_p;
    if (!try_parse_stream_int_fast<std::uint64_t>(p, cur_end, out)) {
      return false;
    }
    next_p = p;
    return true;
  }
#endif

  RFL_ALWAYS_INLINE bool try_consume_i64_arr2_raw_stream(
      std::int64_t (&out)[2], const char*& next_p) const noexcept {
    const char* p = cur_p;
    const char* const end = cur_end;
    if (p >= end || *p != '[' || rest.depth + 1U >= rest.session->max_depth) {
      return false;
    }
    p = skip_rfc_ws_fast(p + 1, end);
    std::int64_t v0 = 0;
    if (!try_parse_stream_int_fast<std::int64_t>(p, end, v0)) return false;
    if (p < end && static_cast<unsigned char>(*p) <= 32U) {
      p = skip_rfc_ws_fast(p, end);
    }
    if (p >= end || *p != ',') return false;
    p = skip_rfc_ws_fast(p + 1, end);
    std::int64_t v1 = 0;
    if (!try_parse_stream_int_fast<std::int64_t>(p, end, v1)) return false;
    if (p < end && static_cast<unsigned char>(*p) <= 32U) {
      p = skip_rfc_ws_fast(p, end);
    }
    if (p >= end || *p != ']') return false;
    out[0] = v0;
    out[1] = v1;
    next_p = p + 1;
    return true;
  }

  RFL_ALWAYS_INLINE bool try_consume_i64_arr2_raw(
      std::int64_t (&out)[2], const char*& next_p) const noexcept {
    return rest.session != nullptr &&
           try_consume_i64_arr2_raw_stream(out, next_p);
  }

  RFL_ALWAYS_INLINE bool try_consume_int_digits(const bool allow_neg,
                                                bool& neg_out,
                                                std::uint64_t& mag_out,
                                                const char*& next_p) const
      noexcept {
    return try_parse_stream_int_digits(cur_p, cur_end, allow_neg, neg_out,
                                       mag_out, next_p);
  }
  RFL_ALWAYS_INLINE void commit_int_digits(const char* const next_p) noexcept {
    finish_value_after(next_p);
  }

 private:
  bool try_consume_utf8_string_slow(const char* str_begin,
                                    const char* non_ascii, const char* end,
                                    std::string_view& out,
                                    const char*& first_bs_out) noexcept;
  bool try_consume_clean_string_slice(
      std::string_view& out, const char*& first_bs_out) noexcept;

 public:
  RFL_ALWAYS_INLINE bool try_consume_float_raw(const bool is_f32,
                                               float& f32_out,
                                               double& f64_out,
                                               const char*& next_p) const
      noexcept {
    const char* p = cur_p;
    const char* const end = cur_end;
#if !defined(RFL_JSON_V5_DISABLE_FAST_RECORDS) &&     !defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
    const bool ok = is_f32
                        ? try_parse_stream_f32_bounded(p, end, f32_out, true)
                        : try_parse_stream_f64_inline(p, end, f64_out, true);
#else
    const bool ok = is_f32
                        ? try_parse_stream_f32_bounded(p, end, f32_out, true)
                        : try_parse_stream_f64_bounded(p, end, f64_out, true);
#endif
    if (!ok) return false;
    next_p = p;
    return true;
  }
  RFL_ALWAYS_INLINE bool try_consume_float_into(const bool is_f32,
                                                float& f32_out,
                                                double& f64_out) noexcept {
    const char* next_p = nullptr;
    if (!try_consume_float_raw(is_f32, f32_out, f64_out, next_p)) return false;
    finish_value_after(next_p);
    return true;
  }
  RFL_ALWAYS_INLINE bool try_consume_clean_string_view(
      std::string_view& out) noexcept {
    const char* unused_bs = nullptr;
    return try_consume_clean_string_view(out, unused_bs);
  }
  RFL_ALWAYS_INLINE bool try_consume_clean_string_view_stream(
      std::string_view& out, const char*& first_bs_out) noexcept {
    const char* const p = cur_p;
    const char* const end = cur_end;
    if (p >= end || *p != '"') {
      first_bs_out = nullptr;
      return false;
    }
    const char* const str_begin = p + 1;
    const char* const stop = scan_strict_clean_ascii_stop(str_begin, end);
    if (stop < end && *stop == '"') [[likely]] {
      out = {str_begin, static_cast<std::size_t>(stop - str_begin)};
      finish_value_after_stream(stop + 1);
      return true;
    }
    if (stop < end) {
      if (*stop == '\\') {
        first_bs_out = stop;
        return false;
      }
      if (static_cast<unsigned char>(*stop) >= 0x80U) {
        return try_consume_utf8_string_slow(str_begin, stop, end, out,
                                            first_bs_out);
      }
    }
    rest.session->set_syntax_error(stop);
    finished = true;
    first_bs_out = nullptr;
    return false;
  }

  RFL_ALWAYS_INLINE bool try_consume_clean_string_view(
      std::string_view& out, const char*& first_bs_out) noexcept {
    if (rest.session == nullptr) {
      return try_consume_clean_string_slice(out, first_bs_out);
    }
    return try_consume_clean_string_view_stream(out, first_bs_out);
  }

  void consume_escaped_string_into(const char* first_bs, std::string& out);
  RFL_ALWAYS_INLINE bool next(std::string_view& key, Token& token) {
    return rest.session != nullptr ? next_stream_slow(key, token)
                                   : next_slice(key, token);
  }
  bool next_stream_slow(std::string_view& key, Token& token);
  bool next_slice(std::string_view& key, Token& token);
  RFL_COLD bool next_with_comments(std::string_view& key, Token& token);
  RFL_ALWAYS_INLINE size_t size() const noexcept { return rest.count; }

  Token rest{};
  const char* cur_p = nullptr;
  const char* cur_end = nullptr;
  EscScratch scratch;
  const char* container_start = nullptr;
  const char* pending_child = nullptr;
  bool finished = false;
};

namespace bytes_detail {

template <class T>
struct DoubleVecElemTraits {
  static constexpr bool eligible = false;
  static constexpr std::size_t arity = 0U;
  static constexpr bool is_pair = false;
};
template <>
struct DoubleVecElemTraits<double> {
  static constexpr bool eligible = true;
  static constexpr std::size_t arity = 0U;
  static constexpr bool is_pair = false;
};
template <std::size_t K>
  requires(K >= 1U && K <= 4U)
struct DoubleVecElemTraits<std::array<double, K>> {
  static constexpr bool eligible = true;
  static constexpr std::size_t arity = K;
  static constexpr bool is_pair = false;
};
template <class... Ts>
  requires(sizeof...(Ts) >= 1U && sizeof...(Ts) <= 4U &&
           (std::is_same_v<Ts, double> && ...))
struct DoubleVecElemTraits<std::tuple<Ts...>> {
  static constexpr bool eligible = true;
  static constexpr std::size_t arity = sizeof...(Ts);
  static constexpr bool is_pair = false;
};
template <class... Ts>
  requires(sizeof...(Ts) >= 1U && sizeof...(Ts) <= 4U &&
           (std::is_same_v<Ts, double> && ...))
struct DoubleVecElemTraits<rfl::Tuple<Ts...>> {
  static constexpr bool eligible = true;
  static constexpr std::size_t arity = sizeof...(Ts);
  static constexpr bool is_pair = false;
};
template <>
struct DoubleVecElemTraits<std::pair<double, double>> {
  static constexpr bool eligible = true;
  static constexpr std::size_t arity = 2U;
  static constexpr bool is_pair = true;
};

template <class T>
inline constexpr bool is_fast_int_elem_v =
    std::is_integral_v<T> && !std::is_same_v<T, bool> &&
    !std::is_same_v<T, char> && !std::is_same_v<T, wchar_t> &&
    !std::is_same_v<T, char8_t> && !std::is_same_v<T, char16_t> &&
    !std::is_same_v<T, char32_t> && sizeof(T) <= sizeof(std::uint64_t);

template <class Elem, std::size_t K>
RFL_ALWAYS_INLINE Elem make_double_tuple_row(
    const std::array<double, K>& vals) noexcept {
  if constexpr (std::is_same_v<Elem, std::array<double, K>>) {
    return vals;
  } else if constexpr (std::is_same_v<Elem, std::pair<double, double>>) {
    return std::pair<double, double>{vals[0], vals[1]};
  } else {
    return [&vals]<std::size_t... Is>(std::index_sequence<Is...>) noexcept {
      return Elem(double(vals[Is])...);
    }(std::make_index_sequence<K>{});
  }
}

template <class Elem, std::size_t K>
RFL_ALWAYS_INLINE void commit_double_tuple_row(
    std::vector<Elem>& out, std::array<double, K>& vals) {
  out.emplace_back(bytes_detail::make_double_tuple_row<Elem>(vals));
}

RFL_ALWAYS_INLINE std::size_t estimate_vec_init_cap(
    const char* const p, const char* const end,
    const std::size_t min_elem_bytes, const std::size_t max_cap) noexcept {
  const std::size_t rem = static_cast<std::size_t>(end - p);
  if (rem < min_elem_bytes * 8U) return 8U;
  const std::size_t est = (rem < 4096U ? rem : 4096U) / (min_elem_bytes * 4U);
  const std::size_t pow2 = std::bit_ceil(est < 16U ? std::size_t{16U} : est);
  return pow2 > max_cap ? max_cap : pow2;
}

/// Small-array-aware initial reserve for integer vectors: probes first 64 B
/// for `]` so 1-2 element vectors (e.g. CITM `subTopicIds`/`topicIds`) reserve
/// 2-4 elements instead of 64.
RFL_ALWAYS_INLINE std::size_t estimate_int_vec_init_cap(
    const char* const p, const char* const end) noexcept {
  const std::size_t rem = static_cast<std::size_t>(end - p);
  const std::size_t probe = rem < 64U ? rem : 64U;
  if (const void* rb = std::memchr(p, ']', probe)) {
    const std::size_t span =
        static_cast<std::size_t>(static_cast<const char*>(rb) - p);
    const std::size_t est = span / 6U + 1U;
    return est < 2U ? 2U : (est > 16U ? 16U : est);
  }
  return estimate_vec_init_cap(p, end, 4U, 64U);
}

RFL_ALWAYS_INLINE std::size_t estimate_tuple_vec_cap(
    const char* const p, const char* const end) noexcept {
  const std::size_t rem = static_cast<std::size_t>(end - p);
  const std::size_t probe = rem < 2048U ? rem : 2048U;
  std::size_t q = 0U;
  while (q + 1U < probe) {
    const char* const rb =
        static_cast<const char*>(std::memchr(p + q, ']', probe - q));
    if (!rb) return 64U;
    q = static_cast<std::size_t>(rb - p) + 1U;
    if (q < probe && p[q] == ']') {
      const std::size_t est = q / 24U + 4U;
      return est < 16U ? 16U : (est > 128U ? 128U : est);
    }
  }
  return 128U;
}

/// Shared streaming array prologue used by `Bytes` bulk loops and
/// `CompactRecordArrayReader`.
RFL_ALWAYS_INLINE parsing::FastReadStatus open_stream_array(
    const Token& value, const char*& container_start, const char*& p,
    const char*& end, StreamSession*& sess, bool& empty_out,
    std::optional<Error>& err_out) noexcept {
  if (!value.is_streaming() || value.flags.raw() != 0U ||
      value.bytes.empty() || value.bytes.front() != '[') [[unlikely]] {
    return parsing::FastReadStatus::decline;
  }
  sess = value.session;
  if (sess->syntax_error) [[unlikely]] {
    err_out.emplace("Could not parse document.");
    return parsing::FastReadStatus::mismatch;
  }
  container_start = value.bytes.data();
  end = container_start + value.bytes.size();
  if (value.depth >= sess->max_depth) [[unlikely]] {
    sess->set_syntax_error(container_start, 5U /*DepthExceeded*/, 0,
                           sess->requested_max_depth);
    err_out.emplace("Could not parse document.");
    return parsing::FastReadStatus::mismatch;
  }
  p = skip_rfc_ws_fast(container_start + 1, end);
  if (p >= end) [[unlikely]] {
    sess->set_syntax_error(end);
    err_out.emplace("Could not parse document.");
    return parsing::FastReadStatus::mismatch;
  }
  if (*p == ']') {
    sess->record_consumed(container_start, p + 1);
#ifdef RFL_JSON_PROTO_COUNTERS
    ++g_fast_vec_commits;
#endif
    empty_out = true;
    return parsing::FastReadStatus::success;
  }
  empty_out = false;
  return parsing::FastReadStatus::success;
}

/// Shared streaming array separator/close consumer for outer bulk loops.
template <bool HotWs = false>
RFL_ALWAYS_INLINE parsing::FastReadStatus advance_stream_array_sep(
    const char*& p, const char* const end, const char* const container_start,
    StreamSession* const sess, std::optional<Error>& err_out,
    bool& done_out) noexcept {
  if (p < end && static_cast<unsigned char>(*p) <= 32U) {
    if constexpr (HotWs) {
      p = skip_rfc_ws_sse2_inline(p, end);
    } else {
      p = skip_rfc_ws_fast(p, end);
    }
  }
  if (p < end && *p == ',') [[likely]] {
    if constexpr (HotWs) {
      p = skip_rfc_ws_sse2_inline(p + 1, end);
    } else {
      p = skip_rfc_ws_fast(p + 1, end);
    }
    if (p >= end || *p == ']') [[unlikely]] {
      sess->set_syntax_error(p);
      err_out.emplace("Could not parse document.");
      return parsing::FastReadStatus::mismatch;
    }
    done_out = false;
    return parsing::FastReadStatus::success;
  }
  if (p < end && *p == ']') {
    sess->record_consumed(container_start, p + 1);
#ifdef RFL_JSON_PROTO_COUNTERS
    ++g_fast_vec_commits;
#endif
    done_out = true;
    return parsing::FastReadStatus::success;
  }
  sess->set_syntax_error(p, 4U /*ExpectedClose*/, ']');
  err_out.emplace("Could not parse document.");
  return parsing::FastReadStatus::mismatch;
}

RFL_ALWAYS_INLINE bool advance_after_fallback_elem(
    const char* const elem_start, const char*& p, const char* const end,
    const std::uint32_t elem_depth, StreamSession* const sess,
    std::optional<Error>& err_out) noexcept {
  if (sess->last_child_start == elem_start &&
      sess->last_child_end != nullptr) [[likely]] {
    p = sess->last_child_end;
    return true;
  }
  sess->invalidate_prefix_proof();
  if (!skip_strict_value_stream(elem_start, end, elem_depth, *sess, p))
      [[unlikely]] {
    err_out.emplace("Could not parse document.");
    return false;
  }
  return true;
}

}  // namespace bytes_detail

struct Bytes {
  using Session = StreamSession;
  static constexpr bool supports_no_duplicate_keys = true;
  static constexpr bool has_bounded_container_sizes = false;
  static constexpr bool has_bounded_slices = false;
  static constexpr bool supports_rewind = true;
  static constexpr bool supports_deferred_validation = true;

  template <class T>
  static constexpr bool obsolete_hook = requires(Token t) {
    T::from_json_obj(t);
  } || requires { &T::from_json_obj; };

  using Value = Token;
  using Array = ArrayCursor;
  using Object = ObjectCursor;

 private:
  template <class Elem>
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static parsing::FastReadStatus try_read_scalar_vec(
      const parsing::PullReader<Bytes>& r, const Token& value,
      std::vector<Elem>& out, std::optional<Error>& err_out) {
    const char *container_start = nullptr, *p = nullptr, *end = nullptr;
    StreamSession* sess = nullptr;
    bool empty = false;
    const auto open_st = bytes_detail::open_stream_array(
        value, container_start, p, end, sess, empty, err_out);
    if (open_st != parsing::FastReadStatus::success || empty) return open_st;
    if (static_cast<std::size_t>(end - p) >= 16U) {
      if constexpr (std::is_same_v<Elem, double>) {
        if (static_cast<std::size_t>(end - p) >= 32U) {
          out.reserve(bytes_detail::estimate_vec_init_cap(p, end, 4U, 128U));
        }
      } else {
        out.reserve(bytes_detail::estimate_int_vec_init_cap(p, end));
      }
    }
    const std::uint32_t elem_depth = value.depth + 1U;
    for (;;) {
      Elem val{};
      const char* q = p;
      bool got = false;
      if constexpr (std::is_same_v<Elem, double>) {
#if !defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
        if (static_cast<std::size_t>(end - p) >= 36U) [[likely]] {
          const int rc = try_parse_stream_f64_slack(q, val);
          if (rc == 1) [[likely]] {
            got = is_rfc_delim_inline(*q);
          } else if (rc == -1) {
            got = try_parse_stream_f64_bounded(q, end, val, true);
          }
        } else {
          got = try_parse_stream_f64_bounded(q, end, val, true);
        }
#endif
      } else {
        got = try_parse_stream_int_fast<Elem>(q, end, val);
      }
      if (got) [[likely]] {
        out.push_back(val);
        p = q;
      } else {
        sess->invalidate_prefix_proof();
#ifdef RFL_JSON_PROTO_COUNTERS
        ++g_declines;
#endif
        const char* const elem_start = p;
        const Token elem_tok{{elem_start, static_cast<std::size_t>(end - p)},
                             nullptr, 0U, value.flags, TokenKind::Unknown,
                             false, sess, elem_depth, nullptr};
        std::optional<Error> elem_err;
        if (!r.template read_basic_into<Elem>(elem_tok, val, elem_err))
            [[unlikely]] {
          err_out.emplace(sess->syntax_error
                              ? Error("Could not parse document.")
                              : parsing::wrap_error("", out.size(),
                                                    std::move(*elem_err)));
          return parsing::FastReadStatus::mismatch;
        }
        out.push_back(val);
        if (!bytes_detail::advance_after_fallback_elem(
                elem_start, p, end, elem_depth, sess, err_out)) [[unlikely]] {
          return parsing::FastReadStatus::mismatch;
        }
      }
      bool done = false;
      const auto sep_st = bytes_detail::advance_stream_array_sep(
          p, end, container_start, sess, err_out, done);
      if (sep_st != parsing::FastReadStatus::success || done) return sep_st;
    }
  }

#if !defined(RFL_JSON_FORCE_STRTOD_FALLBACK)

  template <class Elem, std::size_t K>
#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static parsing::FastReadStatus try_read_double_tuple_vec_impl(
      const parsing::PullReader<Bytes>& r, const Token& value,
      std::vector<Elem>& out, std::optional<Error>& err_out,
      Result<Elem> (*fallback_read)(const parsing::PullReader<Bytes>&,
                                    const Token&)) {
    const char *container_start = nullptr, *p = nullptr, *end = nullptr;
    StreamSession* sess = nullptr;
    bool empty = false;
    const auto open_st = bytes_detail::open_stream_array(
        value, container_start, p, end, sess, empty, err_out);
    if (open_st != parsing::FastReadStatus::success || empty) return open_st;
    if (static_cast<std::size_t>(end - p) >= 64U) {
      out.reserve(bytes_detail::estimate_tuple_vec_cap(p, end));
    }
    const std::uint32_t elem_depth = value.depth + 1U;
    auto fallback_one_row =
        [&](const char* const row_start) -> parsing::FastReadStatus {
      sess->invalidate_prefix_proof();
#ifdef RFL_JSON_PROTO_COUNTERS
      ++g_declines;
#endif
      const Token row_tok{{row_start, static_cast<std::size_t>(end - row_start)},
                          nullptr, 0U, value.flags, TokenKind::Unknown, false,
                          sess, elem_depth, nullptr};
      auto row_res = fallback_read(r, row_tok);
      if (!row_res) [[unlikely]] {
        err_out.emplace(sess->syntax_error
                            ? Error("Could not parse document.")
                            : parsing::wrap_error("", out.size(),
                                                  std::move(row_res).error()));
        return parsing::FastReadStatus::mismatch;
      }
      out.emplace_back(std::move(*row_res));
      return bytes_detail::advance_after_fallback_elem(
                 row_start, p, end, elem_depth, sess, err_out)
                 ? parsing::FastReadStatus::success
                 : parsing::FastReadStatus::mismatch;
    };

    // Hoisted inductive slack loop (`end - p >= (K - j) * 36U + 12U`) with
    // loop-invariant depth check hoisted once outside the hot loop.
    constexpr std::size_t kSlack = K * 36U + 12U;
    if (elem_depth < sess->max_depth) [[likely]] {
      while (static_cast<std::size_t>(end - p) >= kSlack) [[likely]] {
        const char* const row_start = p;
        bool row_ok = (*p == '[');
        std::array<double, K> vals{};
        const char* q = p + 1;
        if (row_ok) [[likely]] {
          for (std::size_t j = 0U; j < K; ++j) {
            if (j > 0U) {
              if (q[0] == ',' && static_cast<unsigned char>(q[1]) > 0x20U)
                  [[likely]] {
                ++q;
              } else {
                q = skip_rfc_ws_fast(q, end);
                if (q >= end || *q != ',') {
                  row_ok = false;
                  break;
                }
                q = skip_rfc_ws_fast(q + 1, end);
                if (static_cast<std::size_t>(end - q) < (K - j) * 36U + 12U) {
                  row_ok = false;
                  break;
                }
              }
            } else if (static_cast<unsigned char>(*q) <= 0x20U) [[unlikely]] {
              q = skip_rfc_ws_fast(q, end);
              if (static_cast<std::size_t>(end - q) < kSlack) {
                row_ok = false;
                break;
              }
            }
            const int rc = try_parse_stream_f64_slack(q, vals[j]);
            if (rc != 1) [[unlikely]] {
              if (rc == 0 ||
                  !try_parse_stream_f64_bounded(q, end, vals[j], false) ||
                  static_cast<std::size_t>(end - q) <
                      (K - j - 1U) * 36U + 12U) {
                row_ok = false;
                break;
              }
            }
          }
        }
        if (row_ok) [[likely]] {
          if constexpr (std::endian::native == std::endian::little) {
            std::uint32_t sep4 = 0;
            std::memcpy(&sep4, q, 4U);
            if ((sep4 & 0x00FFFFFFU) == 0x005B2C5DU) [[likely]] {
              bytes_detail::commit_double_tuple_row<Elem, K>(out, vals);
              p = q + 2;
              continue;
            }
          } else if (q[0] == ']' && q[1] == ',' && q[2] == '[') [[likely]] {
            bytes_detail::commit_double_tuple_row<Elem, K>(out, vals);
            p = q + 2;
            continue;
          }
          q = skip_rfc_ws_fast(q, end);
          if (q < end && *q == ']') [[likely]] {
            bytes_detail::commit_double_tuple_row<Elem, K>(out, vals);
            p = q + 1;
            bool done = false;
            const auto sep_st = bytes_detail::advance_stream_array_sep(
                p, end, container_start, sess, err_out, done);
            if (sep_st != parsing::FastReadStatus::success || done)
              return sep_st;
            continue;
          }
        }
        if (const auto fb = fallback_one_row(row_start);
            fb != parsing::FastReadStatus::success) [[unlikely]] {
          return fb;
        }
        bool done = false;
        const auto sep_st = bytes_detail::advance_stream_array_sep(
            p, end, container_start, sess, err_out, done);
        if (sep_st != parsing::FastReadStatus::success || done) return sep_st;
      }
    }

    // Cold tail loop (< kSlack bytes remaining near EOF or depth reached).
    for (;;) {
      const char* const row_start = p;
      bool row_ok = (*p == '[') && (elem_depth < sess->max_depth);
      std::array<double, K> vals{};
      const char* q = p + 1;
      if (row_ok) [[likely]] {
        q = skip_rfc_ws_fast(q, end);
        for (std::size_t j = 0U; j < K; ++j) {
          if (!try_parse_stream_f64_bounded(q, end, vals[j], true)) {
            row_ok = false;
            break;
          }
          q = skip_rfc_ws_fast(q, end);
          const char want = (j + 1U < K) ? ',' : ']';
          if (q >= end || *q != want) {
            row_ok = false;
            break;
          }
          q = (j + 1U < K) ? skip_rfc_ws_fast(q + 1, end) : (q + 1);
        }
      }
      if (row_ok) [[likely]] {
        bytes_detail::commit_double_tuple_row<Elem, K>(out, vals);
        p = q;
      } else if (const auto fb = fallback_one_row(row_start);
                 fb != parsing::FastReadStatus::success) [[unlikely]] {
        return fb;
      }
      bool done = false;
      const auto sep_st = bytes_detail::advance_stream_array_sep(
          p, end, container_start, sess, err_out, done);
      if (sep_st != parsing::FastReadStatus::success || done) return sep_st;
    }
  }
#endif

 public:
  template <class VecType, class W, class ProcessorsType>
  static parsing::FastReadStatus try_read_vector_fast(
      const parsing::PullReader<Bytes>& r, const Token& value, VecType& out,
      std::optional<Error>& err_out) {
    using CleanVec = std::remove_cvref_t<VecType>;
    constexpr bool kIsStdVec = []() consteval {
      if constexpr (requires { typename CleanVec::value_type; }) {
        return std::is_same_v<CleanVec,
                              std::vector<typename CleanVec::value_type>>;
      } else {
        return false;
      }
    }();
    if constexpr (!kIsStdVec) {
      (void)r; (void)value; (void)out; (void)err_out;
      return parsing::FastReadStatus::decline;
    } else {
      using Elem = std::remove_cvref_t<typename CleanVec::value_type>;
      using Traits = bytes_detail::DoubleVecElemTraits<Elem>;
      using ReaderT = parsing::PullReader<Bytes>;
      constexpr bool kDoubleEligible =
          Traits::eligible &&
          parsing::is_default_parser_v<ReaderT, W, Elem, ProcessorsType> &&
          parsing::is_default_parser_v<ReaderT, W, double, ProcessorsType> &&
          !::rfl::internal::has_read_reflector<Elem> &&
          !::rfl::internal::has_read_reflector<double> &&
          (!Traits::is_pair ||
           parsing::is_default_parser_v<ReaderT, W, std::tuple<double, double>,
                                        ProcessorsType>) &&
          !(Traits::arity > 0U &&
            ::rfl::internal::max_depth_v<ProcessorsType> > 0U);
      constexpr bool kIntEligible =
          !kDoubleEligible && bytes_detail::is_fast_int_elem_v<Elem> &&
          parsing::is_default_parser_v<ReaderT, W, Elem, ProcessorsType> &&
          !::rfl::internal::has_read_reflector<Elem>;
      if constexpr (kDoubleEligible) {
#if defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
        (void)r; (void)value; (void)out; (void)err_out;
        return parsing::FastReadStatus::decline;
#else
        if constexpr (Traits::arity == 0U) {
          return try_read_scalar_vec<double>(r, value, out, err_out);
        } else {
          return try_read_double_tuple_vec_impl<Elem, Traits::arity>(
              r, value, out, err_out,
              &parsing::Parser<ReaderT, W, Elem, ProcessorsType>::read);
        }
#endif
      } else if constexpr (kIntEligible) {
        return try_read_scalar_vec<Elem>(r, value, out, err_out);
      } else {
        (void)r; (void)value; (void)out; (void)err_out;
        return parsing::FastReadStatus::decline;
      }
    }
  }
};

RFL_API ScannerIsa active_scanner_isa() noexcept;
RFL_API bool scan_fast(std::string_view bytes, BoundaryBuf& bounds,
                       ReadFlags flags, Token& out, ScanErrorInfo& err,
                       std::size_t max_depth = 0);
RFL_API Error make_scan_error(std::string_view bytes,
                              const ScanErrorInfo& err);
RFL_API Result<Token> scan(std::string_view bytes, BoundaryBuf& bounds,
                           ReadFlags flags = read_default,
                           std::size_t max_depth = 0);
RFL_API Result<Token> scan_with_depth(std::string_view bytes,
                                      BoundaryBuf& bounds, ReadFlags flags,
                                      std::size_t max_depth);
RFL_API Result<Token> scan_with_isa(std::string_view bytes, BoundaryBuf& bounds,
                                    ScannerIsa isa,
                                    ReadFlags flags = read_default,
                                    ScannerIsa* executed_isa = nullptr,
                                    std::size_t max_depth = 0);

/// Narrow whole-frame validated-slice owner carrying explicit
/// `(syntax_validated proof, flags, max_depth, private BoundaryBuf lifetime)`.
///
/// Borrowed child `Token`s remain valid only while both the input
/// `std::string_view` and this `ValidatedFrame` stay alive; copy/move are
/// deleted so internal `Boundary*` pointers can never dangle.
class ValidatedFrame {
 public:
  ValidatedFrame() noexcept = default;
  ValidatedFrame(const ValidatedFrame&) = delete;
  ValidatedFrame& operator=(const ValidatedFrame&) = delete;
  ValidatedFrame(ValidatedFrame&&) = delete;
  ValidatedFrame& operator=(ValidatedFrame&&) = delete;

  std::optional<Error> validate(std::string_view bytes,
                                ReadFlags flags = read_default,
                                std::size_t max_depth = 0U) {
    validated_ = false;
    root_ = Token{};
    flags_ = flags;
    max_depth_ = max_depth;
    ScanErrorInfo err{};
    if (!scan_fast(bytes, bounds_, flags, root_, err, max_depth)) [[unlikely]] {
      return make_scan_error(bytes, err);
    }
    validated_ = root_.has_syntax_proof();
    return std::nullopt;
  }

  bool is_validated() const noexcept { return validated_; }
  ReadFlags flags() const noexcept { return flags_; }
  std::size_t max_depth() const noexcept { return max_depth_; }
  const Token& root() const noexcept { return root_; }

 private:
  BoundaryBuf bounds_{};
  Token root_{};
  ReadFlags flags_ = read_default;
  std::size_t max_depth_ = 0U;
  bool validated_ = false;
};

}  // namespace rfl::json::detail

namespace rfl::json {
using Reader = parsing::PullReader<detail::Bytes>;
}  // namespace rfl::json

#endif
