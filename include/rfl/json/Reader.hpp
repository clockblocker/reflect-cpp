#ifndef RFL_JSON_READER_HPP_
#define RFL_JSON_READER_HPP_

#include <bit>
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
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
#include "../parsing/PullReader.hpp"
#include "Flags.hpp"

namespace rfl::json::detail {

// Only nested containers need a checkpoint. No nodes, copied keys or
// converted values. Independent cursors may retry an untagged choice.
struct Boundary {
  const char* end;
  size_t count;
  size_t subtree;
};

/// Stack-inline boundary buffer avoiding heap allocation for typical payloads
/// (<= 32 nested containers) while spilling with a capped initial reservation
/// for large documents (e.g. Twitter/CITM). Non-copyable and non-movable
/// because scanned Tokens borrow pointers into this buffer's storage.
struct BoundaryBuf {
  static constexpr std::size_t kInlineCap = 32U;
  static constexpr std::size_t kMaxInitialReserve = 4096U;
  Boundary inline_buf[kInlineCap];
  std::size_t inline_size = 0U;
  std::vector<Boundary> heap_buf;
  bool using_heap = false;

  BoundaryBuf() = default;
  BoundaryBuf(const BoundaryBuf&) = delete;
  BoundaryBuf& operator=(const BoundaryBuf&) = delete;
  BoundaryBuf(BoundaryBuf&&) = delete;
  BoundaryBuf& operator=(BoundaryBuf&&) = delete;

  /// Resets logical size for reuse while retaining any already-allocated heap
  /// capacity (SIMP-111 / F-2). Invalidates Tokens from prior scans.
  void clear() noexcept {
    inline_size = 0U;
    if (using_heap) [[unlikely]] {
      heap_buf.clear();
      using_heap = false;
    }
  }

  const Boundary* data() const noexcept {
    return using_heap ? heap_buf.data() : inline_buf;
  }
  std::size_t size() const noexcept {
    return using_heap ? heap_buf.size() : inline_size;
  }
  Boundary& operator[](const std::size_t i) noexcept {
    return using_heap ? heap_buf[i] : inline_buf[i];
  }
  RFL_ALWAYS_INLINE std::size_t push_placeholder(
      const std::size_t reserve_hint) {
    if (!using_heap) {
      if (inline_size < kInlineCap) [[likely]] {
        inline_buf[inline_size] = {};
        return inline_size++;
      }
      return push_placeholder_spill(reserve_hint);
    }
    const std::size_t idx = heap_buf.size();
    heap_buf.emplace_back();
    return idx;
  }

 private:
  std::size_t push_placeholder_spill(const std::size_t reserve_hint) {
    std::size_t cap =
        reserve_hint > kMaxInitialReserve ? kMaxInitialReserve : reserve_hint;
    if (cap < kInlineCap * 2U) cap = kInlineCap * 2U;
    // Commit `using_heap = true` only after allocation and copy succeed so
    // an allocation failure cannot leave `using_heap` true with empty heap.
    if (heap_buf.capacity() < cap) {
      heap_buf.reserve(cap);
    }
    heap_buf.assign(inline_buf, inline_buf + inline_size);
    using_heap = true;
    const std::size_t idx = heap_buf.size();
    heap_buf.emplace_back();
    return idx;
  }
};

enum class TokenKind : std::uint8_t {
  Unknown = 0,
  Null,
  BoolFalse,
  BoolTrue,
  CleanStr,
  EscStr,
  IntPos,
  IntNeg,
  Float,
  Array,
  Object,
};

#if defined(FLT_EVAL_METHOD) && (FLT_EVAL_METHOD == 0) && \
    !defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
#if (defined(__GNUC__) || defined(__clang__)) && !defined(_WIN32) && \
    !defined(__CYGWIN__)
[[gnu::visibility("hidden")]]
#endif
inline constexpr float kPow10F[11] = {
    1e0f, 1e1f, 1e2f, 1e3f, 1e4f, 1e5f, 1e6f, 1e7f, 1e8f, 1e9f, 1e10f};
#if (defined(__GNUC__) || defined(__clang__)) && !defined(_WIN32) && \
    !defined(__CYGWIN__)
[[gnu::visibility("hidden")]]
#endif
inline constexpr double kPow10D[23] = {
    1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
    1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
#endif

/// Exact single-rounding IEEE-754 Clinger fast path (under default FE_TONEAREST
/// rounding mode) for pre-validated finite decimal tokens within exact
/// significand and exact power-of-10 bounds. Returns false for any token
/// outside the exact box so caller falls back to full `std::from_chars` /
/// C-locale `strtod_l` with 0 ULP divergence.
template <class FloatT>
inline bool try_parse_clinger_fp(const std::string_view _bytes,
                                 FloatT& _out) noexcept {
#if !defined(FLT_EVAL_METHOD) || (FLT_EVAL_METHOD != 0) || \
    defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
  (void)_bytes;
  (void)_out;
  return false;
#else
  static_assert(std::is_same_v<FloatT, float> ||
                std::is_same_v<FloatT, double>);
  if constexpr (!std::numeric_limits<FloatT>::is_iec559) {
    return false;
  }
  const char* p = _bytes.data();
  const char* const end = p + _bytes.size();
  if (p == end) return false;
  const bool neg = (*p == '-');
  if (neg) {
    ++p;
    if (p == end) return false;
  }
  constexpr std::uint64_t kMaxSig =
      std::is_same_v<FloatT, float> ? 16777215ULL : 9007199254740991ULL;
  constexpr int kMaxExp = std::is_same_v<FloatT, float> ? 10 : 22;

  const char* const int_start = p;
  if (*p == '0') {
    ++p;
    if (p < end && *p != '.' && *p != 'e' && *p != 'E') return false;
  }
  std::uint64_t sig = 0;
  while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) {
    sig = sig * 10ULL + static_cast<std::uint64_t>(*p - '0');
    ++p;
    if (sig > kMaxSig) return false;
  }
  if (p == int_start) return false;

  int exp10 = 0;
  if (p < end && *p == '.') {
    ++p;
    const char* const frac_start = p;
    while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) {
      sig = sig * 10ULL + static_cast<std::uint64_t>(*p - '0');
      ++p;
      if (sig > kMaxSig) return false;
    }
    if (p == frac_start) return false;
    const std::size_t frac_len = static_cast<std::size_t>(p - frac_start);
    if (frac_len > 64U) return false;
    exp10 = -static_cast<int>(frac_len);
  }

  if (p < end && (*p == 'e' || *p == 'E')) {
    ++p;
    if (p == end) return false;
    bool exp_neg = false;
    if (*p == '-') {
      exp_neg = true;
      ++p;
    } else if (*p == '+') {
      ++p;
    }
    const char* const exp_start = p;
    int parsed_exp = 0;
    while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) {
      if (parsed_exp < 1000) {
        parsed_exp = parsed_exp * 10 + (*p - '0');
      }
      ++p;
    }
    if (p == exp_start) return false;
    exp10 += exp_neg ? -parsed_exp : parsed_exp;
  }

  if (p != end || exp10 < -kMaxExp || exp10 > kMaxExp) return false;

  if (sig == 0ULL) {
    _out = neg ? -FloatT{0} : FloatT{0};
    return true;
  }

  FloatT val = static_cast<FloatT>(sig);
  if constexpr (std::is_same_v<FloatT, float>) {
    if (exp10 > 0) {
      val *= kPow10F[exp10];
    } else if (exp10 < 0) {
      val /= kPow10F[-exp10];
    }
  } else {
    if (exp10 > 0) {
      val *= kPow10D[exp10];
    } else if (exp10 < 0) {
      val /= kPow10D[-exp10];
    }
  }
  _out = neg ? -val : val;
  return true;
#endif
}

/// Fast Pass-2 trusted quote/backslash scan (Pass 1 already proved a matching
/// closing `'"'` exists before `end`). Strictly bounded (`end - p >= 16` for
/// SSE2, `end - p >= 8` for SWAR) so zero bytes at or past `end` are ever read.
RFL_ALWAYS_INLINE const char* scan_trusted_str_stop(
    const char* p, const char* const end) noexcept {
#if RFL_JSON_HAS_SSE2
  const __m128i q = _mm_set1_epi8('"');
  const __m128i b = _mm_set1_epi8('\\');
  while (end - p >= 16) {
    const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
    const unsigned mask = static_cast<unsigned>(_mm_movemask_epi8(
        _mm_or_si128(_mm_cmpeq_epi8(v, q), _mm_cmpeq_epi8(v, b))));
    if (mask != 0U) {
      return p + static_cast<std::size_t>(std::countr_zero(mask));
    }
    p += 16;
  }
#else
  if constexpr (std::endian::native == std::endian::little) {
    constexpr std::uint64_t kLo = 0x0101010101010101ULL;
    constexpr std::uint64_t kHi = 0x8080808080808080ULL;
    constexpr std::uint64_t kQuote = 0x2222222222222222ULL;
    constexpr std::uint64_t kSlash = 0x5C5C5C5C5C5C5C5CULL;
    while (end - p >= 8) {
      std::uint64_t w;
      std::memcpy(&w, p, 8U);
      const std::uint64_t xq = w ^ kQuote;
      const std::uint64_t xs = w ^ kSlash;
      const std::uint64_t hit =
          ((xq - kLo) & ~xq & kHi) | ((xs - kLo) & ~xs & kHi);
      if (hit != 0ULL) {
        return p + (static_cast<std::size_t>(std::countr_zero(hit)) >> 3U);
      }
      p += 8;
    }
  }
#endif
  while (p < end && *p != '"' && *p != '\\') ++p;
  return p;
}

RFL_ALWAYS_INLINE const char* skip_ws_fast(const char* p,
                                           const char* const end) noexcept {
  if (p < end && static_cast<unsigned char>(*p) <= ' ') [[unlikely]] {
    do {
      ++p;
    } while (p < end && static_cast<unsigned char>(*p) <= ' ');
  }
  return p;
}

/// Lazy heap-allocated escape scratch for `ObjectCursor` so clean-key objects
/// (99.9%+ of JSON) avoid constructing, copying, and destroying a 32-byte
/// `std::string` on every `to_object` -> `read_object` handoff.
struct EscScratch {
  std::string* ptr = nullptr;
  EscScratch() noexcept = default;
  EscScratch(const EscScratch& o)
      : ptr(o.ptr ? new std::string(*o.ptr) : nullptr) {}
  EscScratch(EscScratch&& o) noexcept : ptr(o.ptr) { o.ptr = nullptr; }
  EscScratch& operator=(const EscScratch& o) {
    if (this != &o) {
      std::string* copy = o.ptr ? new std::string(*o.ptr) : nullptr;
      delete ptr;
      ptr = copy;
    }
    return *this;
  }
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

/// Out-of-line slow helper for unescaping a Pass-1-validated object key
/// containing at least one backslash. Returns the pointer right past the
/// closing `'"'` (taking `p` by value keeps the hot cursor pointer in a
/// register instead of spilling it to the stack).
RFL_API RFL_COLD const char* finish_escaped_key_slow(const char* begin,
                                                     const char* first_bs,
                                                     const char* end,
                                                     EscScratch& scratch,
                                                     std::string_view& key);

/// Out-of-line slow helper for advancing past a Pass-1-validated escaped JSON
/// string value after its first backslash.
RFL_API RFL_COLD const char* finish_escaped_str_slow(
    const char* first_bs, const char* end) noexcept;

struct RFL_API Token {
  std::string_view bytes;
  const Boundary* children = nullptr;
  size_t count = 0;
  ReadFlags flags = read_default;
  TokenKind kind = TokenKind::Unknown;
  bool scanned = false;

  std::string_view raw_json_slice() const noexcept { return bytes; }
  bool is_null() const noexcept {
    if (kind != TokenKind::Unknown) return kind == TokenKind::Null;
    return bytes == "null";
  }
  bool is_array() const noexcept {
    if (kind != TokenKind::Unknown) return kind == TokenKind::Array;
    return bytes.starts_with('[');
  }
  bool is_object() const noexcept {
    if (kind != TokenKind::Unknown) return kind == TokenKind::Object;
    return bytes.starts_with('{');
  }
  RFL_ALWAYS_INLINE bool try_clean_string_view(
      std::string_view& out) const noexcept {
    if (scanned && kind == TokenKind::CleanStr && bytes.size() >= 2U)
        [[likely]] {
      out = std::string_view(bytes.data() + 1U, bytes.size() - 2U);
      return true;
    }
    return false;
  }
  Result<std::string> string() const {
    std::string_view sv;
    if (try_clean_string_view(sv)) [[likely]] {
      return std::string(sv.data(), sv.size());
    }
    return string_slow();
  }
  Result<bool> boolean() const {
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
    if (scanned && (kind == TokenKind::IntPos || kind == TokenKind::IntNeg))
        [[likely]] {
      const bool negative = (kind == TokenKind::IntNeg);
      const char* const p = bytes.data() + (negative ? 1U : 0U);
      const std::size_t len = bytes.size() - (negative ? 1U : 0U);
      if (len <= 18U) [[likely]] {
        std::uint64_t magnitude = 0;
        for (std::size_t i = 0; i < len; ++i) {
          magnitude = magnitude * 10U + static_cast<std::uint64_t>(p[i] - '0');
        }
        return parsing::Integer{magnitude, negative && magnitude != 0U};
      }
    }
    return integer_slow();
  }
  bool is_integer() const noexcept {
    if (scanned && kind != TokenKind::Unknown) {
      return kind == TokenKind::IntPos || kind == TokenKind::IntNeg;
    }
    if (bytes.empty()) return false;
    const size_t start = bytes.front() == '-' ? 1U : 0U;
    if (start >= bytes.size() || bytes[start] < '0' || bytes[start] > '9') {
      return false;
    }
    return bytes.find_first_of(".eE", start) == bytes.npos;
  }
  template <class FloatT>
  RFL_ALWAYS_INLINE bool try_real_fast(FloatT& out) const noexcept {
    return scanned && kind == TokenKind::Float &&
           try_parse_clinger_fp<FloatT>(bytes, out);
  }
  Result<double> real() const {
    if (double n = 0.0; try_real_fast(n)) [[likely]] {
      return n;
    }
    return real_slow();
  }
  Result<float> real_float() const {
    if (float n = 0.0F; try_real_fast(n)) [[likely]] {
      return n;
    }
    return real_float_slow();
  }

  Result<std::string> string_slow() const;
  Result<parsing::Integer> integer_slow() const;
  Result<double> real_slow() const;
  Result<float> real_float_slow() const;
};

/// Inline Pass-2 trusted value slicer for comment-free JSON (99.9%+ case).
RFL_ALWAYS_INLINE void trusted_item_inline(Token& rest, Token& token,
                                           const char* p,
                                           const char* const end) noexcept {
  p = skip_ws_fast(p, end);
  const char* const start = p;
  token.children = nullptr;
  token.count = 0;
  token.flags = rest.flags;
  token.scanned = rest.scanned;
  const char ch = *p;
  if (ch == '"') {
    const char* const stop = scan_trusted_str_stop(p + 1, end);
    if (*stop == '"') [[likely]] {
      p = stop + 1;
      token.kind = TokenKind::CleanStr;
    } else {
      p = finish_escaped_str_slow(stop, end);
      token.kind = TokenKind::EscStr;
    }
  } else if (static_cast<unsigned char>(ch - '0') <= 9U || ch == '-') {
    const bool is_neg = (ch == '-');
    p += is_neg ? 1U : 0U;
    const char* const digits_start = p;
    while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) ++p;
    if (p == end || *p == ',' || *p == '}' || *p == ']' ||
        static_cast<unsigned char>(*p) <= ' ') [[likely]] {
      token.kind = (p > digits_start)
                       ? (is_neg ? TokenKind::IntNeg : TokenKind::IntPos)
                       : TokenKind::Float;
    } else if (*p == '.') {
      ++p;
      while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) ++p;
      if (p < end && (*p == 'e' || *p == 'E')) [[unlikely]] {
        ++p;
        if (p < end && (*p == '+' || *p == '-')) ++p;
        while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) ++p;
      }
      token.kind = TokenKind::Float;
    } else {
      ++p;
      while (p < end && *p != ',' && *p != '}' && *p != ']' &&
             static_cast<unsigned char>(*p) > ' ') {
        ++p;
      }
      token.kind = TokenKind::Float;
    }
  } else if (ch == '{' || ch == '[') {
    const auto& b = *rest.children;
    token.children = rest.children + 1;
    token.count = b.count;
    token.kind = (ch == '{') ? TokenKind::Object : TokenKind::Array;
    rest.children += b.subtree;
    p = b.end;
  } else if (ch == 't') {
    p += 4;
    token.kind = TokenKind::BoolTrue;
  } else if (ch == 'f') {
    p += 5;
    token.kind = TokenKind::BoolFalse;
  } else if (ch == 'n' && p + 1 < end && p[1] == 'u') {
    p += 4;
    token.kind = TokenKind::Null;
  } else {
    while (p < end && *p != ',' && *p != '}' && *p != ']' &&
           static_cast<unsigned char>(*p) > ' ') {
      ++p;
    }
    token.kind = TokenKind::Float;
  }
  token.bytes = {start, static_cast<std::size_t>(p - start)};
  if (p < end && *p == ',') [[likely]] {
    ++p;
  } else {
    p = skip_ws_fast(p, end);
    if (p < end && *p == ',') ++p;
  }
  rest.bytes = {p, static_cast<std::size_t>(end - p)};
  --rest.count;
}

struct RFL_API ArrayCursor {
  explicit ArrayCursor(Token value) : rest(value) {
    rest.bytes.remove_prefix(1);
  }
  size_t size() const noexcept { return rest.count; }
  RFL_ALWAYS_INLINE bool next(Token& token) {
    if (!rest.count) return false;
    if (rest.flags & allow_comments) [[unlikely]] {
      return next_with_comments(token);
    }
    const char* const p = rest.bytes.data();
    trusted_item_inline(rest, token, p, p + rest.bytes.size());
    return true;
  }
  RFL_COLD bool next_with_comments(Token& token);
  Token rest;
};

struct RFL_API ObjectCursor {
  explicit ObjectCursor(Token value) : rest(value) {
    rest.bytes.remove_prefix(1);
  }
  RFL_ALWAYS_INLINE bool can_stream_fast() const noexcept {
    return rest.scanned && !(rest.flags & allow_comments);
  }
  RFL_ALWAYS_INLINE bool has_more() const noexcept { return rest.count != 0U; }
  /// Fast predicted-key match for compact in-order JSON objects when the
  /// expected key is known escape-free (`Field::clean_key`). Avoids running
  /// SSE2 string scan + separate `key_eq` on in-order fields. Whitespace
  /// before `"` or `:` (pretty-printed / space-after-comma JSON) is handled
  /// out-of-line only on the already-existing `*p != '"'` / `p[len+2] != ':'`
  /// failure paths so compact JSON adds zero instructions or branches.
  RFL_ALWAYS_INLINE bool try_match_key_fast(
      const std::string_view expected) noexcept {
    const char* p = rest.bytes.data();
    const std::size_t rem = rest.bytes.size();
    const std::size_t len = expected.size();
    if (rem <= len + 2U) [[unlikely]] {
      return false;
    }
    if (*p != '"') [[unlikely]] {
      return try_match_key_ws_slow(expected);
    }
    if (p[len + 1U] != '"') [[unlikely]] {
      return false;
    }
    if (p[len + 2U] != ':') [[unlikely]] {
      return try_match_key_ws_slow(expected);
    }
    if (!::rfl::internal::name_index_detail::key_eq(
            std::string_view(p + 1, len), expected)) {
      return false;
    }
    const char* const end = p + rem;
    p += len + 3U;
    p = skip_ws_fast(p, end);
    rest.bytes = {p, static_cast<std::size_t>(end - p)};
    return true;
  }
  bool try_match_key_ws_slow(std::string_view expected) noexcept;
  RFL_ALWAYS_INLINE bool next_key_fast(std::string_view& key) {
    if (!rest.count) return false;
    const char* p = rest.bytes.data();
    const char* const end = p + rest.bytes.size();
    p = skip_ws_fast(p, end);
    const char* const key_begin = p + 1;
    const char* const stop = scan_trusted_str_stop(key_begin, end);
    if (*stop == '"') [[likely]] {
      key = {key_begin, static_cast<std::size_t>(stop - key_begin)};
      p = stop + 1;
    } else {
      p = finish_escaped_key_slow(key_begin, stop, end, scratch, key);
    }
    if (p < end && *p == ':') [[likely]] {
      ++p;
    } else {
      p = skip_ws_fast(p, end);
      if (p < end) ++p;  // trusted ':'
    }
    p = skip_ws_fast(p, end);
    rest.bytes = {p, static_cast<std::size_t>(end - p)};
    return true;
  }
  RFL_ALWAYS_INLINE void finish_value_after(const char* p,
                                            const char* const end) noexcept {
    if (p < end && *p == ',') [[likely]] {
      ++p;
    } else {
      p = skip_ws_fast(p, end);
      if (p < end && *p == ',') ++p;
    }
    rest.bytes = {p, static_cast<std::size_t>(end - p)};
    --rest.count;
  }
  RFL_ALWAYS_INLINE void read_value_fast(Token& token) noexcept {
    const char* const p = rest.bytes.data();
    trusted_item_inline(rest, token, p, p + rest.bytes.size());
  }
  RFL_COLD void skip_value_fast() noexcept {
    Token discarded;
    read_value_fast(discarded);
  }
  RFL_ALWAYS_INLINE bool try_consume_bool(bool& out) noexcept {
    const char* p = rest.bytes.data();
    const char* const end = p + rest.bytes.size();
    if (p >= end) return false;
    if (*p == 't') {
      out = true;
      finish_value_after(p + 4, end);
      return true;
    }
    if (*p == 'f') {
      out = false;
      finish_value_after(p + 5, end);
      return true;
    }
    return false;
  }
  RFL_ALWAYS_INLINE bool try_consume_int_digits(const bool allow_neg, bool& neg_out,
                                     std::uint64_t& mag_out,
                                     const char*& next_p) const noexcept {
    const char* p = rest.bytes.data();
    const char* const end = p + rest.bytes.size();
    if (p >= end) return false;
    const unsigned char d0 = static_cast<unsigned char>(*p - '0');
    if (d0 <= 9U && p + 1 < end && (p[1] == ',' || p[1] == '}')) [[likely]] {
      neg_out = false;
      mag_out = d0;
      next_p = p + 1;
      return true;
    }
    bool neg = false;
    if (allow_neg && *p == '-') {
      neg = true;
      ++p;
      if (p >= end) return false;
    }
    const unsigned char c0 = static_cast<unsigned char>(*p - '0');
    if (c0 > 9U) return false;
    const char* const start = p;
    std::uint64_t mag = c0;
    ++p;
    while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) {
      mag = mag * 10ULL + static_cast<std::uint64_t>(*p - '0');
      ++p;
    }
    if (static_cast<std::size_t>(p - start) > 18U) return false;
    if (p < end && *p != ',' && *p != '}' && *p != ']' &&
        static_cast<unsigned char>(*p) > ' ') {
      return false;
    }
    neg_out = neg;
    mag_out = mag;
    next_p = p;
    return true;
  }
  RFL_ALWAYS_INLINE void commit_int_digits(const char* const next_p) noexcept {
    finish_value_after(next_p, rest.bytes.data() + rest.bytes.size());
  }
 private:
  /// Out-of-line scientific-notation Clinger tail (`e`/`E` exponent after
  /// validated `[int][.frac]` significand). Kept out-of-line in `.text` (not
  /// `RFL_COLD`) so compact fixed-point floats add zero instructions, branches,
  /// or inline code bloat to `RecordReader::read_object_direct`.
  bool try_consume_sci_float_slow(bool is_f32, bool neg, std::uint64_t sig,
                                  int exp10, const char* p, const char* end,
                                  float& f32_out, double& f64_out) noexcept;
 public:
  /// Shared `float`/`double` streaming consumer inside the JSON format
  /// boundary: preserves exact IEC 559, Clinger bounds, and `-0`/`-0.0`/`-0e0`
  /// semantics while routing `e`/`E` exponents out-of-line on the existing
  /// non-delimiter failure branch.
  RFL_ALWAYS_INLINE bool try_consume_float_into(const bool is_f32,
                                                float& f32_out,
                                                double& f64_out) noexcept {
#if !defined(FLT_EVAL_METHOD) || (FLT_EVAL_METHOD != 0) || \
    defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
    (void)is_f32;
    (void)f32_out;
    (void)f64_out;
    return false;
#else
    if constexpr (!std::numeric_limits<float>::is_iec559 ||
                  !std::numeric_limits<double>::is_iec559) {
      if (is_f32 ? !std::numeric_limits<float>::is_iec559
                 : !std::numeric_limits<double>::is_iec559) {
        return false;
      }
    }
    const char* p = rest.bytes.data();
    const char* const end = p + rest.bytes.size();
    if (p >= end) return false;
    const bool neg = (*p == '-');
    if (neg) {
      ++p;
      if (p >= end) return false;
    }
    const unsigned char c0 = static_cast<unsigned char>(*p - '0');
    if (c0 > 9U) return false;
    const char* const int_start = p;
    std::uint64_t sig = c0;
    ++p;
    while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) {
      sig = sig * 10ULL + static_cast<std::uint64_t>(*p - '0');
      ++p;
    }
    const std::size_t int_len = static_cast<std::size_t>(p - int_start);
    if (int_len > 18U) return false;
    int exp10 = 0;
    bool had_dot = false;
    bool at_delim = false;
    if (p < end && *p == '.') {
      had_dot = true;
      if (p + 1 < end && p[1] == '0' &&
          (p + 2 == end || p[2] == ',' || p[2] == '}' || p[2] == ']' ||
           static_cast<unsigned char>(p[2]) <= ' ')) [[likely]] {
        p += 2;
        at_delim = true;
        // Exact `.0`: exp10 stays 0, skipping kPow10 lookup and FP division
        // while preserving `-0.0` sign bit via `had_dot == true`.
      } else {
        ++p;
        const char* const frac_start = p;
        while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) {
          sig = sig * 10ULL + static_cast<std::uint64_t>(*p - '0');
          ++p;
        }
        const std::size_t frac_len = static_cast<std::size_t>(p - frac_start);
        const std::size_t max_exp = is_f32 ? 10U : 22U;
        if (frac_len == 0U || frac_len > max_exp || int_len + frac_len > 18U) {
          return false;
        }
        exp10 = -static_cast<int>(frac_len);
      }
    }
    if (!at_delim && p < end && *p != ',' && *p != '}' && *p != ']' &&
        static_cast<unsigned char>(*p) > ' ') [[unlikely]] {
      const std::uint64_t max_sig = is_f32 ? 16777215ULL : 9007199254740991ULL;
      if (sig > max_sig) return false;
      float sf = 0.0F;
      double sd = 0.0;
      if (!try_consume_sci_float_slow(is_f32, neg, sig, exp10, p, end, sf,
                                      sd)) {
        return false;
      }
      if (is_f32) {
        f32_out = sf;
      } else {
        f64_out = sd;
      }
      return true;
    }
    if (is_f32) {
      if (sig > 16777215ULL) return false;
      if (sig == 0ULL) {
        // Preserve existing PullReader semantics: integer `-0` -> +0.0,
        // floating `-0.0` -> -0.0.
        f32_out = (neg && had_dot) ? -0.0F : 0.0F;
      } else {
        float val = static_cast<float>(sig);
        if (exp10 < 0) val /= kPow10F[-exp10];
        f32_out = neg ? -val : val;
      }
    } else {
      if (sig > 9007199254740991ULL) return false;
      if (sig == 0ULL) {
        f64_out = (neg && had_dot) ? -0.0 : 0.0;
      } else {
        double val = static_cast<double>(sig);
        if (exp10 < 0) val /= kPow10D[-exp10];
        f64_out = neg ? -val : val;
      }
    }
    finish_value_after(p, end);
    return true;
#endif
  }
  RFL_ALWAYS_INLINE bool try_consume_clean_string_view(
      std::string_view& out) noexcept {
    const char* const p = rest.bytes.data();
    const char* const end = p + rest.bytes.size();
    if (p >= end || *p != '"') return false;
    const char* const str_begin = p + 1;
    const char* const stop = scan_trusted_str_stop(str_begin, end);
    if (stop >= end || *stop != '"') return false;
    out = {str_begin, static_cast<std::size_t>(stop - str_begin)};
    finish_value_after(stop + 1, end);
    return true;
  }
  /// Overload preserving the first-backslash pointer on escaped-string stop so
  /// callers can decode directly into the destination string in a single pass
  /// without rescanning `[str_begin, first_bs)`. Adds zero instructions on the
  /// clean-string fast path.
  RFL_ALWAYS_INLINE bool try_consume_clean_string_view(
      std::string_view& out, const char*& first_bs_out) noexcept {
    const char* const p = rest.bytes.data();
    const char* const end = p + rest.bytes.size();
    if (p >= end || *p != '"') [[unlikely]] {
      first_bs_out = nullptr;
      return false;
    }
    const char* const str_begin = p + 1;
    const char* const stop = scan_trusted_str_stop(str_begin, end);
    if (stop >= end || *stop != '"') [[unlikely]] {
      first_bs_out = (stop < end) ? stop : nullptr;
      return false;
    }
    out = {str_begin, static_cast<std::size_t>(stop - str_begin)};
    finish_value_after(stop + 1, end);
    return true;
  }
  /// Single-pass Pass-2 decoder for a Pass-1-validated escaped JSON string
  /// starting at `rest.bytes.data() + 1` with known first backslash `first_bs`.
  /// Writes directly into `out` and advances `rest` past the closing `"` and
  /// trailing comma.
  void consume_escaped_string_into(const char* first_bs, std::string& out);
  RFL_ALWAYS_INLINE bool next(std::string_view& key, Token& token) {
    if (!rest.count) return false;
    if (rest.flags & allow_comments) [[unlikely]] {
      return next_with_comments(key, token);
    }
    if (!next_key_fast(key)) return false;
    read_value_fast(token);
    return true;
  }
  RFL_COLD bool next_with_comments(std::string_view& key, Token& token);
  RFL_ALWAYS_INLINE size_t size() const noexcept { return rest.count; }
  Token rest;
  EscScratch scratch;
};

struct Bytes {
  static constexpr bool supports_no_duplicate_keys = true;
  static constexpr bool has_bounded_container_sizes = true;
  template <class T>
  static constexpr bool obsolete_hook = requires(Token t) {
    T::from_json_obj(t);
  } || requires { &T::from_json_obj; };
  using Value = Token;
  using Array = ArrayCursor;
  using Object = ObjectCursor;
};

/// Lightweight non-owning failure descriptor returned by `scan_fast` so the
/// hot path in `rfl::json::read` avoids constructing/destroying `Result<Token>`.
struct ScanErrorInfo {
  const char* pos = nullptr;
  char expected_close = 0;
  std::uint8_t code = 0;
  std::size_t max_depth = 0;
};

/// Runtime ISA backend used by the Pass-1 structural classifier.
enum class ScannerIsa : std::uint8_t {
  Scalar = 0,
  Ssse3 = 1,
  Avx2 = 2,
  Avx2Shift = 3,
};

RFL_API ScannerIsa active_scanner_isa() noexcept;

RFL_API bool scan_fast(std::string_view bytes, BoundaryBuf& bounds,
                       ReadFlags flags, Token& out, ScanErrorInfo& err,
                       std::size_t max_depth = 0);

RFL_API Error make_scan_error(std::string_view bytes,
                              const ScanErrorInfo& err);

/// Validates `bytes` and records nested container checkpoints into `bounds`
/// (resetting any previous contents of `bounds`). The returned `Token` borrows
/// both `bytes` and `bounds` until the next `scan` or destruction of either.
RFL_API Result<Token> scan(std::string_view bytes, BoundaryBuf& bounds,
                           ReadFlags flags = read_default,
                           std::size_t max_depth = 0);

RFL_API Result<Token> scan_with_depth(std::string_view bytes,
                                      BoundaryBuf& bounds, ReadFlags flags,
                                      std::size_t max_depth);

/// Internal ISA-forced hook for differential testing across Scalar/SSSE3/AVX2.
/// When `executed_isa` is non-null, writes the actual kernel ISA executed.
RFL_API Result<Token> scan_with_isa(std::string_view bytes, BoundaryBuf& bounds,
                                    ScannerIsa isa,
                                    ReadFlags flags = read_default,
                                    ScannerIsa* executed_isa = nullptr,
                                    std::size_t max_depth = 0);
}  // namespace rfl::json::detail

namespace rfl::json {
using Reader = parsing::PullReader<detail::Bytes>;
}
#undef RFL_JSON_HAS_SSE2
#endif
