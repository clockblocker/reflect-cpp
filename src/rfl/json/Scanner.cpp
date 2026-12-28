#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "json_escape_internal.hpp"
#include "numconv_internal.hpp"
#include "rfl/internal/always_inline.hpp"
#include "rfl/internal/cold.hpp"
#include "rfl/internal/exceptions.hpp"
#include "rfl/json/Reader.hpp"
#include "rfl/json/internal/DirectJsonUtf8.hpp"
#include "simd_utf8_internal.hpp"

#ifndef RFL_SCAN_X86_64
#define RFL_SCAN_X86_64 RFL_JSON_SIMD_X86_64
#endif

#if RFL_SCAN_X86_64
#define RFL_SCAN_TARGET_SSSE3 RFL_JSON_SIMD_TARGET_SSSE3
#define RFL_SCAN_TARGET_AVX2 RFL_JSON_SIMD_TARGET_AVX2
#define RFL_SCAN_TARGET_AVX2_PCLMUL RFL_JSON_SIMD_TARGET_AVX2_PCLMUL
#define RFL_SCAN_VZEROUPPER() RFL_JSON_SIMD_VZEROUPPER()
#endif

namespace rfl::json::detail {
namespace {

enum class ScanErrCode : std::uint8_t {
  Invalid = 0,
  BadFlags = 1,
  Empty = 2,
  UnterminatedComment = 3,
  ExpectedClose = 4,
  DepthExceeded = 5,
};

// Lookup table for JSON simple escape characters after '\\':
// 0 = invalid escape; otherwise the decoded byte (note '\\u' handled inline).
inline constexpr std::array<unsigned char, 256> kEscapeLut = []() consteval {
  std::array<unsigned char, 256> t{};
  t[static_cast<unsigned char>('"')] = '"';
  t[static_cast<unsigned char>('\\')] = '\\';
  t[static_cast<unsigned char>('/')] = '/';
  t[static_cast<unsigned char>('b')] = '\b';
  t[static_cast<unsigned char>('f')] = '\f';
  t[static_cast<unsigned char>('n')] = '\n';
  t[static_cast<unsigned char>('r')] = '\r';
  t[static_cast<unsigned char>('t')] = '\t';
  return t;
}();

// Lookup table for Pass-1 inline ASCII string classification:
// 0 = plain printable ASCII (0x20..0x7F excluding '"' and '\\')
// 1 = '"' (closing quote)
// 2 = '\\' (escape)
// 3 = control (< 0x20) -> invalid
// 4 = non-ASCII (>= 0x80) -> hand off to SIMD UTF-8 fused validator
inline constexpr std::array<std::uint8_t, 256> kStrCharClass = []() consteval {
  std::array<std::uint8_t, 256> t{};
  for (std::size_t i = 0; i < 0x20U; ++i) t[i] = 3U;
  t[static_cast<unsigned char>('"')] = 1U;
  t[static_cast<unsigned char>('\\')] = 2U;
  for (std::size_t i = 0x80U; i < 256U; ++i) t[i] = 4U;
  return t;
}();

#if RFL_SCAN_X86_64
// Exact RFC 8259 scalar token delimiter set: whitespace, structural operators,
// or opening quote. Matches `op_mask | ws_mask | real_quotes` 1-to-1.
inline constexpr std::array<std::uint8_t, 256> kJsonDelimLut = []() consteval {
  std::array<std::uint8_t, 256> t{};
  t[static_cast<unsigned char>(' ')] = 1U;
  t[static_cast<unsigned char>('\t')] = 1U;
  t[static_cast<unsigned char>('\n')] = 1U;
  t[static_cast<unsigned char>('\r')] = 1U;
  t[static_cast<unsigned char>(',')] = 1U;
  t[static_cast<unsigned char>(':')] = 1U;
  t[static_cast<unsigned char>('{')] = 1U;
  t[static_cast<unsigned char>('}')] = 1U;
  t[static_cast<unsigned char>('[')] = 1U;
  t[static_cast<unsigned char>(']')] = 1U;
  t[static_cast<unsigned char>('"')] = 1U;
  return t;
}();
#endif

// Bitmask for RFC 8259 whitespace bytes in [0, 32]:
// bits 9 ('\t'), 10 ('\n'), 13 ('\r'), 32 (' ').
inline constexpr std::uint64_t kRfcWsMask =
    (1ULL << 9) | (1ULL << 10) | (1ULL << 13) | (1ULL << 32);

RFL_ALWAYS_INLINE bool is_rfc_ws(const unsigned char _c) noexcept {
  return _c <= 32U && ((kRfcWsMask >> _c) & 1ULL) != 0ULL;
}

RFL_ALWAYS_INLINE void skip_rfc_ws(const char*& p,
                                   const char* const end) noexcept {
  if (p < end && static_cast<unsigned char>(*p) <= 32U) {
    while (p < end && is_rfc_ws(static_cast<unsigned char>(*p))) {
      ++p;
    }
  }
}

RFL_ALWAYS_INLINE char ascii_lower(const char _c) noexcept {
  return (_c >= 'A' && _c <= 'Z') ? static_cast<char>(_c + ('a' - 'A')) : _c;
}

bool ci_starts_with(const char* _p, const char* const _end,
                    const std::string_view _lower_lit) noexcept {
  if (static_cast<std::size_t>(_end - _p) < _lower_lit.size()) return false;
  for (std::size_t i = 0; i < _lower_lit.size(); ++i) {
    if (ascii_lower(_p[i]) != _lower_lit[i]) return false;
  }
  return true;
}

bool ci_equals(const std::string_view _sv,
               const std::string_view _lower_lit) noexcept {
  if (_sv.size() != _lower_lit.size()) return false;
  for (std::size_t i = 0; i < _sv.size(); ++i) {
    if (ascii_lower(_sv[i]) != _lower_lit[i]) return false;
  }
  return true;
}

// Accepted non-finite spellings under `allow_inf_and_nan`: case-insensitive
// `Infinity`, `Inf`, and `NaN` with optional leading `+` or `-` (JSON5/IEEE-754
// spelling set; leading `+` on finite numbers remains rejected per RFC 8259).
template <class FloatT>
bool try_parse_nonfinite_literal(std::string_view _bytes,
                                 FloatT& _out) noexcept {
  if (_bytes.empty()) return false;
  bool neg = false;
  if (_bytes.front() == '-') {
    neg = true;
    _bytes.remove_prefix(1);
  } else if (_bytes.front() == '+') {
    _bytes.remove_prefix(1);
  }
  if (ci_equals(_bytes, "infinity") || ci_equals(_bytes, "inf")) {
    _out = neg ? -std::numeric_limits<FloatT>::infinity()
               : std::numeric_limits<FloatT>::infinity();
    return true;
  }
  if (ci_equals(_bytes, "nan")) {
    _out = neg ? -std::numeric_limits<FloatT>::quiet_NaN()
               : std::numeric_limits<FloatT>::quiet_NaN();
    return true;
  }
  return false;
}

using detail::append_utf8_scalar;
using detail::parse_hex4;
using detail::parse_json_unicode_escape;

#if RFL_SCAN_X86_64
/// Validates a single escape sequence starting at `bs` (`*bs == '\\'`),
/// updating `validated_until` past the entire escape (including any paired
/// low surrogate `\uDC00..\uDFFF`).
RFL_ALWAYS_INLINE bool validate_escape_strict(
    const char* const bs, const char* const end,
    const char*& validated_until) noexcept {
  const char* p = bs + 1;
  if (p >= end) return false;
  const unsigned char c = static_cast<unsigned char>(*p++);
  if (c == 'u') {
    std::uint32_t cp = 0;
    if (!parse_json_unicode_escape(p, end, cp)) return false;
    validated_until = p;
    return true;
  }
  if (kEscapeLut[c] == 0U) return false;
  validated_until = p;
  return true;
}
#endif

RFL_ALWAYS_INLINE void append_scalar(std::string& out, std::uint32_t cp) {
  append_utf8_scalar(out, cp);
}

/// Unescapes an ALREADY-VALIDATED JSON string interior `[begin, end)` starting
/// at the first backslash `first_bs` into `out` (zero UTF-8 re-validation).
void unescape_trusted_into(const char* begin, const char* first_bs,
                           const char* const end, std::string& out) {
  out.clear();
  out.reserve(static_cast<std::size_t>(end - begin));
  const char* p = begin;
  const char* bs = first_bs;
  for (;;) {
    out.append(p, static_cast<std::size_t>(bs - p));
    p = bs + 1;
    const unsigned char c = static_cast<unsigned char>(*p++);
    if (c == 'u') {
      std::uint32_t cp = 0;
      parse_json_unicode_escape(p, end, cp);
      append_scalar(out, cp);
    } else {
      out.push_back(static_cast<char>(kEscapeLut[c]));
    }
    if (p >= end) return;
    const void* next = std::memchr(p, '\\', static_cast<std::size_t>(end - p));
    if (!next) {
      out.append(p, static_cast<std::size_t>(end - p));
      return;
    }
    bs = static_cast<const char*>(next);
  }
}

Result<std::string> decode_quoted_trusted(std::string_view bytes) {
  const char* const inner_begin = bytes.data() + 1U;
  const char* const inner_end = bytes.data() + bytes.size() - 1U;
  const void* bs =
      std::memchr(inner_begin, '\\',
                  static_cast<std::size_t>(inner_end - inner_begin));
  if (!bs) {
    return std::string(inner_begin,
                       static_cast<std::size_t>(inner_end - inner_begin));
  }
  std::string result;
  unescape_trusted_into(inner_begin, static_cast<const char*>(bs), inner_end,
                        result);
  return result;
}

Result<parsing::Integer> parse_uint64_tail(const char* const p,
                                           const char* const end,
                                           const bool negative,
                                           const bool allow_invalid_arg) {
  std::uint64_t magnitude = 0;
  const auto [ptr, ec] = std::from_chars(p, end, magnitude);
  if (allow_invalid_arg && (ptr != end || ec == std::errc::invalid_argument)) {
    return error("Could not cast to int.");
  }
  if (ec != std::errc{} || ptr != end) {
    return error("Integer is out of range for the target type.");
  }
  return parsing::Integer{magnitude, negative && magnitude != 0U};
}

#if RFL_SCAN_X86_64
/// Single strict RFC 8259 scalar validator (number, `true`, `false`, `null`)
/// starting at `tok_ptr`, verifying that it terminates cleanly at `end` or an
/// RFC 8259 delimiter (`kJsonDelimLut`). When `NeedOut` is true (root-level
/// scalar), also writes `scalar_stop` and `kind_out`.
template <bool NeedOut>
RFL_ALWAYS_INLINE bool validate_scalar_strict_impl(
    const char* const tok_ptr, const char* const end,
    const char** const scalar_stop_out, TokenKind* const kind_out) noexcept {
  const char* p = tok_ptr;
  const char c0 = *p;
  if (static_cast<unsigned char>(c0 - '0') <= 9U || c0 == '-') [[likely]] {
    const bool neg = (c0 == '-');
    if (neg) {
      ++p;
      if (p >= end) return false;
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
    bool is_float = false;
    if (p < end) {
      if (*p == '.') {
        if constexpr (NeedOut) is_float = true;
        ++p;
        const char* const fstart = p;
        while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) ++p;
        if (p == fstart) return false;
      }
      if (p < end && (*p == 'e' || *p == 'E')) [[unlikely]] {
        if constexpr (NeedOut) is_float = true;
        ++p;
        if (p < end && (*p == '+' || *p == '-')) ++p;
        const char* const estart = p;
        while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) ++p;
        if (p == estart) return false;
      }
      if (p < end && kJsonDelimLut[static_cast<unsigned char>(*p)] == 0U)
          [[unlikely]] {
        return false;
      }
    }
    if constexpr (NeedOut) {
      *scalar_stop_out = p;
      *kind_out = is_float ? TokenKind::Float
                           : (neg ? TokenKind::IntNeg : TokenKind::IntPos);
    }
    return true;
  }
  if (c0 == 't') {
    if (end - p < 4 || std::memcmp(p, "true", 4) != 0) return false;
    p += 4;
    if (p < end && kJsonDelimLut[static_cast<unsigned char>(*p)] == 0U) {
      return false;
    }
    if constexpr (NeedOut) {
      *scalar_stop_out = p;
      *kind_out = TokenKind::BoolTrue;
    }
    return true;
  }
  if (c0 == 'f') {
    if (end - p < 5 || std::memcmp(p, "false", 5) != 0) return false;
    p += 5;
    if (p < end && kJsonDelimLut[static_cast<unsigned char>(*p)] == 0U) {
      return false;
    }
    if constexpr (NeedOut) {
      *scalar_stop_out = p;
      *kind_out = TokenKind::BoolFalse;
    }
    return true;
  }
  if (c0 == 'n') {
    if (end - p < 4 || std::memcmp(p, "null", 4) != 0) return false;
    p += 4;
    if (p < end && kJsonDelimLut[static_cast<unsigned char>(*p)] == 0U) {
      return false;
    }
    if constexpr (NeedOut) {
      *scalar_stop_out = p;
      *kind_out = TokenKind::Null;
    }
    return true;
  }
  return false;
}

RFL_ALWAYS_INLINE bool validate_scalar_strict(const char* const tok_ptr,
                                              const char* const end) noexcept {
  return validate_scalar_strict_impl<false>(tok_ptr, end, nullptr, nullptr);
}

RFL_ALWAYS_INLINE bool validate_scalar_strict(const char* const tok_ptr,
                                              const char* const end,
                                              const char*& scalar_stop,
                                              TokenKind& kind_out) noexcept {
  return validate_scalar_strict_impl<true>(tok_ptr, end, &scalar_stop,
                                           &kind_out);
}
#endif

// ============================================================================
// Portable & General-Flag Scalar Scanner (handles all 16 ReadFlags, inputs
// < 64 B, documents >= 2 GiB, and non-SIMD architectures)
// ============================================================================
struct Scanner {
  const char* p;
  const char* end;
  ReadFlags flags = read_default;
  std::size_t max_depth = 1024U;
  char expected_close = 0;
  bool unterminated_comment = false;
  bool depth_exceeded = false;

  RFL_ALWAYS_INLINE bool allow_comments_on() const noexcept {
    return static_cast<bool>(flags & allow_comments);
  }
  RFL_ALWAYS_INLINE bool allow_trailing_commas_on() const noexcept {
    return static_cast<bool>(flags & allow_trailing_commas);
  }
  RFL_ALWAYS_INLINE bool allow_inf_and_nan_on() const noexcept {
    return static_cast<bool>(flags & allow_inf_and_nan);
  }

  RFL_ALWAYS_INLINE bool ws() noexcept {
    if (!allow_comments_on()) [[likely]] {
      skip_rfc_ws(p, end);
      return true;
    }
    return ws_with_comments();
  }

  bool ws_with_comments() noexcept {
    for (;;) {
      skip_rfc_ws(p, end);
      if (end - p >= 2 && p[0] == '/') {
        if (p[1] == '/') {
          p += 2;
          while (p != end && *p != '\n' && *p != '\r') ++p;
          continue;
        }
        if (p[1] == '*') {
          p += 2;
          bool closed = false;
          while (end - p >= 2) {
            if (p[0] == '*' && p[1] == '/') {
              p += 2;
              closed = true;
              break;
            }
            ++p;
          }
          if (!closed) {
            p = end;
            unterminated_comment = true;
            return false;
          }
          continue;
        }
      }
      return true;
    }
  }

  RFL_ALWAYS_INLINE void trusted_ws() noexcept {
    if (!allow_comments_on()) [[likely]] {
      while (p != end && static_cast<unsigned char>(*p) <= ' ') ++p;
    } else {
      (void)ws_with_comments();
    }
  }

  RFL_ALWAYS_INLINE bool take(char c) noexcept {
    if (p == end || *p != c) return false;
    ++p;
    return true;
  }
  RFL_ALWAYS_INLINE bool digits() noexcept {
    const auto start = p;
    while (p != end && static_cast<unsigned char>(*p - '0') <= 9U) ++p;
    return p != start;
  }
  bool nonfinite_literal(const bool already_signed) noexcept {
    const char* q = p;
    if (!already_signed && q != end && (*q == '-' || *q == '+')) {
      ++q;
    }
    if (ci_starts_with(q, end, "infinity")) {
      p = q + 8;
      return true;
    }
    if (ci_starts_with(q, end, "inf")) {
      p = q + 3;
      return true;
    }
    if (ci_starts_with(q, end, "nan")) {
      p = q + 3;
      return true;
    }
    return false;
  }

  bool quoted_validate(bool* had_escape_out = nullptr) noexcept {
    if (!take('"')) return false;
    bool had_escape = false;
    for (;;) {
      const char* const fast_lim = (end - p > 32) ? (p + 32) : end;
      while (p < fast_lim) {
        const std::uint8_t cls = kStrCharClass[static_cast<unsigned char>(*p)];
        if (cls == 0U) {
          ++p;
          continue;
        }
        if (cls == 1U) {
          ++p;
          if (had_escape_out) *had_escape_out = had_escape;
          return true;
        }
        if (cls == 3U) {
          return false;
        }
        break;
      }
      if (p == end) return false;
      if (*p != '\\') {
        const auto scan = internal::utf8_simd::scan_json_str_utf8_fused(p, end);
        if (!scan.valid || scan.stop == end) return false;
        p = scan.stop;
        if (*p == '"') {
          ++p;
          if (had_escape_out) *had_escape_out = had_escape;
          return true;
        }
        if (*p != '\\') return false;
      }
      had_escape = true;
      ++p;
      if (p == end) return false;
      const unsigned char c = static_cast<unsigned char>(*p++);
      if (c == 'u') {
        std::uint32_t cp = 0;
        if (!parse_json_unicode_escape(p, end, cp)) return false;
      } else if (kEscapeLut[c] == 0U) {
        return false;
      }
    }
  }

  RFL_ALWAYS_INLINE bool expect_object_key_colon() noexcept {
    return quoted_validate() && ws() && take(':') && ws();
  }

  bool scalar_validate(TokenKind* kind_out = nullptr) noexcept {
    if (p == end) return false;
    switch (*p) {
      case '"': {
        bool had_esc = false;
        if (!quoted_validate(&had_esc)) return false;
        if (kind_out) {
          *kind_out = had_esc ? TokenKind::EscStr : TokenKind::CleanStr;
        }
        return true;
      }
      case 'n':
        if (end - p >= 4 && std::memcmp(p, "null", 4) == 0) {
          p += 4;
          if (kind_out) *kind_out = TokenKind::Null;
          return true;
        }
        if (allow_inf_and_nan_on() && nonfinite_literal(false)) {
          if (kind_out) *kind_out = TokenKind::Float;
          return true;
        }
        return false;
      case 't':
        if (end - p >= 4 && std::memcmp(p, "true", 4) == 0) {
          p += 4;
          if (kind_out) *kind_out = TokenKind::BoolTrue;
          return true;
        }
        return false;
      case 'f':
        if (end - p >= 5 && std::memcmp(p, "false", 5) == 0) {
          p += 5;
          if (kind_out) *kind_out = TokenKind::BoolFalse;
          return true;
        }
        return false;
      case '+':
        if (allow_inf_and_nan_on() && nonfinite_literal(false)) {
          if (kind_out) *kind_out = TokenKind::Float;
          return true;
        }
        return false;
      case 'N':
      case 'I':
      case 'i':
        if (allow_inf_and_nan_on() && nonfinite_literal(false)) {
          if (kind_out) *kind_out = TokenKind::Float;
          return true;
        }
        return false;
      default: {
        const bool neg = take('-');
        if (neg && allow_inf_and_nan_on() && p != end &&
            static_cast<unsigned char>(*p - '0') > 9U) {
          if (!nonfinite_literal(true)) return false;
          if (kind_out) *kind_out = TokenKind::Float;
          return true;
        }
        if (!take('0') && !digits()) return false;
        bool is_fp = false;
        if (take('.')) {
          is_fp = true;
          if (!digits()) return false;
        }
        if (take('e') || take('E')) {
          is_fp = true;
          if (!take('+')) take('-');
          if (!digits()) return false;
        }
        if (kind_out) {
          *kind_out = is_fp ? TokenKind::Float
                            : (neg ? TokenKind::IntNeg : TokenKind::IntPos);
        }
        return true;
      }
    }
  }

  bool validate_document(BoundaryBuf& bounds, size_t& root_count,
                         const size_t reserve_hint, TokenKind& root_kind) {
    struct Frame {
      size_t bound_idx;
      size_t count;
      bool is_object;
    };
    static constexpr size_t kInlineFrames = 64U;
    Frame inline_frames[kInlineFrames];
    std::vector<Frame> overflow_frames;
    size_t stack_depth = 0;

    auto frame_at = [&](const size_t idx) noexcept -> Frame& {
      return idx < kInlineFrames ? inline_frames[idx]
                                 : overflow_frames[idx - kInlineFrames];
    };
    auto push_frame = [&](const Frame f) {
      if (stack_depth < kInlineFrames) {
        inline_frames[stack_depth++] = f;
      } else {
        overflow_frames.push_back(f);
        ++stack_depth;
      }
    };
    auto pop_frame = [&]() noexcept {
      --stack_depth;
      if (stack_depth >= kInlineFrames) {
        overflow_frames.pop_back();
      }
    };

    auto close_frame = [&](const size_t at, const size_t cnt) noexcept {
      pop_frame();
      if (stack_depth > 0U) {
        bounds[at] = {p, cnt, bounds.size() - at};
      } else {
        root_count = cnt;
      }
    };

    for (;;) {
      if (p == end) return false;
      const bool is_obj = (*p == '{');
      if (is_obj || *p == '[') {
        if (stack_depth == 0U) {
          root_kind = is_obj ? TokenKind::Object : TokenKind::Array;
        }
        ++p;
        if (stack_depth >= max_depth) {
          depth_exceeded = true;
          return false;
        }
        const size_t at =
            stack_depth > 0U ? bounds.push_placeholder(reserve_hint) : 0U;
        if (!ws()) return false;
        const char close = is_obj ? '}' : ']';
        if (take(close)) {
          if (stack_depth > 0U) {
            bounds[at] = {p, 0U, bounds.size() - at};
          } else {
            root_count = 0U;
          }
        } else {
          push_frame(Frame{at, 0U, is_obj});
          if (is_obj && !expect_object_key_colon()) return false;
          continue;
        }
      } else {
        if (!scalar_validate(stack_depth == 0U ? &root_kind : nullptr)) {
          return false;
        }
      }

      bool parse_next_value = false;
      while (stack_depth > 0U) {
        Frame& cur = frame_at(stack_depth - 1U);
        ++cur.count;
        if (!ws()) return false;
        const char close = cur.is_object ? '}' : ']';
        if (take(',')) {
          if (!ws()) return false;
          if (allow_trailing_commas_on() && take(close)) {
            close_frame(cur.bound_idx, cur.count);
            continue;
          }
          if (cur.is_object && !expect_object_key_colon()) return false;
          parse_next_value = true;
          break;
        }
        if (!take(close)) {
          expected_close = close;
          return false;
        }
        close_frame(cur.bound_idx, cur.count);
      }
      if (!parse_next_value) return true;
    }
  }

  RFL_ALWAYS_INLINE void trusted_key_comments(EscScratch& scratch,
                                              std::string_view& key) {
    const char* const begin = p + 1;
    const char* const stop = scan_trusted_str_stop(begin, end);
    if (*stop == '"') [[likely]] {
      key = {begin, static_cast<std::size_t>(stop - begin)};
      p = stop + 1;
      return;
    }
    p = finish_escaped_key_slow(begin, stop, end, scratch, key);
  }

  RFL_ALWAYS_INLINE void trusted_item_comments(Token& rest,
                                               Token& token) noexcept {
    trusted_ws();
    const char* const start = p;
    token.children = nullptr;
    token.count = 0;
    token.flags = rest.flags;
    token.scanned = rest.scanned;
    const char ch = *p;
    if (ch == '{' || ch == '[') {
      const auto& b = *rest.children;
      token.children = rest.children + 1;
      token.count = b.count;
      token.kind = (ch == '{') ? TokenKind::Object : TokenKind::Array;
      rest.children += b.subtree;
      p = b.end;
    } else if (ch == '"') {
      const char* const stop = scan_trusted_str_stop(p + 1, end);
      if (*stop == '"') [[likely]] {
        p = stop + 1;
        token.kind = TokenKind::CleanStr;
      } else {
        p = stop + 2;
        for (;;) {
          const char* const s2 = scan_trusted_str_stop(p, end);
          if (*s2 == '"') {
            p = s2 + 1;
            break;
          }
          p = s2 + 2;
        }
        token.kind = TokenKind::EscStr;
      }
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
      const bool is_neg = (ch == '-');
      bool is_float = false;
      if (is_neg) ++p;
      while (p != end) {
        const unsigned char c = static_cast<unsigned char>(*p);
        if (c == ',' || c == '}' || c == ']' || c <= ' ' || c == '/') {
          break;
        }
        if (static_cast<unsigned char>(c - '0') > 9U) {
          is_float = true;
        }
        ++p;
      }
      token.kind = is_float ? TokenKind::Float
                            : (is_neg ? TokenKind::IntNeg : TokenKind::IntPos);
    }
    token.bytes = {start, static_cast<std::size_t>(p - start)};
    trusted_ws();
    if (p != end && *p == ',') ++p;
    rest.bytes = {p, static_cast<std::size_t>(end - p)};
    --rest.count;
  }
};

bool scan_scalar_general(const char* const begin, const char* const end,
                         BoundaryBuf& bounds, const ReadFlags flags,
                         Token& out, ScanErrorInfo& err,
                         const std::size_t max_depth) {
  [[maybe_unused]] const std::size_t eff_depth =
      max_depth > 0U ? max_depth : 1024U;
  Scanner s{begin, end, flags, eff_depth};
  if (s.ws()) {
    const auto start = s.p;
    size_t count = 0;
    const size_t reserve_hint = static_cast<std::size_t>(end - begin) / 64U;
    TokenKind root_kind = TokenKind::Unknown;
    if (s.validate_document(bounds, count, reserve_hint, root_kind)) {
      const auto stop = s.p;
      if (s.ws() && s.p == s.end) {
        out = Token{{start, static_cast<std::size_t>(stop - start)},
                    bounds.size() ? bounds.data() : nullptr,
                    count,
                    flags,
                    root_kind,
                    true};
        return true;
      }
    }
  }
  if (s.depth_exceeded) {
    err = {s.p, 0, static_cast<std::uint8_t>(ScanErrCode::DepthExceeded),
           max_depth};
  } else if (s.unterminated_comment) {
    err = {s.p, 0, static_cast<std::uint8_t>(ScanErrCode::UnterminatedComment),
           0};
  } else if (s.expected_close) {
    err = {s.p, s.expected_close,
           static_cast<std::uint8_t>(ScanErrCode::ExpectedClose), 0};
  } else {
    err = {s.p, 0, static_cast<std::uint8_t>(ScanErrCode::Invalid), 0};
  }
  return false;
}

// ============================================================================
// Transient 64-Byte SIMD Structural Classification + Fused UTF-8 Validation
//
// Processes 64 bytes per iteration (with safe stack-copied padded tail for
// < 64 B remaining; zero reads past `end`), computing transient 64-bit masks
// for quotes, backslashes, structural operators ({ } [ ] : ,), RFC 8259
// whitespace, control bytes (< 0x20), and non-ASCII UTF-8 (>= 0x80).
// ============================================================================
#if RFL_SCAN_X86_64

struct SimdBlockMasks {
  std::uint64_t quotes;
  std::uint64_t backslashes;
  std::uint64_t op_mask;
  std::uint64_t ws_mask;
  std::uint64_t ctrl_mask;
  std::uint64_t non_ascii;
};

RFL_ALWAYS_INLINE std::uint64_t scan_prefix_xor_portable(
    std::uint64_t x) noexcept {
  x ^= x << 1;
  x ^= x << 2;
  x ^= x << 4;
  x ^= x << 8;
  x ^= x << 16;
  x ^= x << 32;
  return x;
}

/// Exact 64-bit odd-backslash-run escape classifier across 64-byte boundaries.
RFL_ALWAYS_INLINE void classify_backslashes(
    const std::uint64_t backslashes, std::uint64_t& prev_escaped,
    std::uint64_t& escaped_out, std::uint64_t& unescaped_bs_out) noexcept {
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

enum class ParseState : std::uint8_t {
  Value = 0,
  ObjFirstKey = 1,
  ObjKey = 2,
  ObjColon = 3,
  ArrFirst = 4,
  AfterValue = 5,
  Done = 6,
};

struct CompactFrame {
  std::uint32_t bound_idx;
  std::uint32_t count;
};

struct StrictSimdState {
  std::uint32_t stack_depth = 0U;
  std::uint32_t max_depth_limit = 256U;
  ParseState state = ParseState::Value;
  bool need_root_str_close = false;
  bool root_str_escaped = false;
  TokenKind root_kind = TokenKind::Unknown;
  std::size_t requested_max_depth = 0U;
  size_t root_count = 0U;
  const char* root_start = nullptr;
  const char* root_stop = nullptr;
  const char* validated_esc_until = nullptr;
  std::uint64_t prev_escaped = 0ULL;
  std::uint64_t prev_in_string = 0ULL;
  std::uint64_t prev_ended_in_scalar = 0ULL;
  std::uint64_t is_obj_bits[4]{};
  CompactFrame frames[256];

  RFL_ALWAYS_INLINE bool top_is_obj() const noexcept {
    const std::uint32_t idx = stack_depth - 1U;
    return ((is_obj_bits[idx >> 6] >> (idx & 63U)) & 1ULL) != 0ULL;
  }
  RFL_ALWAYS_INLINE void set_obj_bit(const std::uint32_t idx,
                                     const bool is_obj) noexcept {
    const std::uint64_t bit = 1ULL << (idx & 63U);
    if (is_obj) {
      is_obj_bits[idx >> 6] |= bit;
    } else {
      is_obj_bits[idx >> 6] &= ~bit;
    }
  }
};

/// Advances the iterative 7-state RFC 8259 grammar DFA over all tokens in one
/// 64-byte classified block, validates string controls/escapes/outside-ASCII,
/// and records nested container checkpoints into `bounds`.
RFL_ALWAYS_INLINE bool consume_simd_block(
    StrictSimdState& st, const SimdBlockMasks& m, const std::uint64_t in_string,
    const std::uint64_t real_quotes, const std::uint64_t unescaped_bs,
    const char* const p_blk, const char* const end,
    const std::uint64_t valid_mask, BoundaryBuf& bounds,
    const size_t reserve_hint, ScanErrorInfo& err) {
  const std::uint64_t open_quotes = real_quotes & in_string;
  const std::uint64_t close_quotes = real_quotes & ~in_string;
  const std::uint64_t struct_ops = m.op_mask & ~in_string;
  const std::uint64_t scalar_bytes =
      ~(in_string | close_quotes | m.op_mask | m.ws_mask);
  const std::uint64_t prev_scalar =
      (scalar_bytes << 1) | st.prev_ended_in_scalar;
  const std::uint64_t scalar_starts = scalar_bytes & ~prev_scalar;
  st.prev_ended_in_scalar = scalar_bytes >> 63;

  const std::uint64_t esc_in_str = (unescaped_bs & in_string) & valid_mask;

  if (st.need_root_str_close) [[unlikely]] {
    const std::uint64_t cq = close_quotes & valid_mask;
    if (cq != 0ULL) {
      const std::size_t close_tz = static_cast<std::size_t>(std::countr_zero(cq));
      const std::uint64_t prefix_mask =
          (close_tz == 0U) ? 0ULL : ((1ULL << close_tz) - 1ULL);
      if ((esc_in_str & prefix_mask) != 0ULL) st.root_str_escaped = true;
      st.root_stop = p_blk + close_tz + 1;
      st.need_root_str_close = false;
    } else if (esc_in_str != 0ULL) {
      st.root_str_escaped = true;
    }
  }

  std::uint64_t tokens =
      (open_quotes | struct_ops | scalar_starts) & valid_mask;

  while (tokens != 0ULL) {
    const std::size_t tz = static_cast<std::size_t>(std::countr_zero(tokens));
    const std::uint64_t bit = 1ULL << tz;
    tokens &= tokens - 1ULL;
    const char* const tok_ptr = p_blk + tz;
    const char ch = *tok_ptr;

    switch (st.state) {
      case ParseState::ObjFirstKey: {
        if ((bit & open_quotes) != 0ULL) [[likely]] {
          if (tokens != 0ULL) {
            const std::size_t ctz =
                static_cast<std::size_t>(std::countr_zero(tokens));
            if (p_blk[ctz] == ':') [[likely]] {
              tokens &= tokens - 1ULL;
              goto fast_obj_value;
            }
          }
          st.state = ParseState::ObjColon;
          break;
        }
        if (ch == '}') {
          const std::uint32_t at = st.frames[--st.stack_depth].bound_idx;
          if (st.stack_depth > 0U) {
            bounds[at] = {tok_ptr + 1, 0U, bounds.size() - at};
            ++st.frames[st.stack_depth - 1U].count;
            st.state = ParseState::AfterValue;
          } else {
            st.root_count = 0U;
            st.root_stop = tok_ptr + 1;
            st.state = ParseState::Done;
          }
          break;
        }
        err = {tok_ptr, 0, static_cast<std::uint8_t>(ScanErrCode::Invalid)};
        return false;
      }

      case ParseState::ObjKey: {
        if ((bit & open_quotes) != 0ULL) [[likely]] {
          if (tokens != 0ULL) {
            const std::size_t ctz =
                static_cast<std::size_t>(std::countr_zero(tokens));
            if (p_blk[ctz] == ':') [[likely]] {
              tokens &= tokens - 1ULL;
              goto fast_obj_value;
            }
          }
          st.state = ParseState::ObjColon;
          break;
        }
        err = {tok_ptr, 0, static_cast<std::uint8_t>(ScanErrCode::Invalid)};
        return false;
      }

      case ParseState::ObjColon: {
        if (ch == ':') [[likely]] {
          goto fast_obj_value;
        }
        err = {tok_ptr, 0, static_cast<std::uint8_t>(ScanErrCode::Invalid)};
        return false;
      }

      case ParseState::ArrFirst: {
        if (ch == ']') {
          const std::uint32_t at = st.frames[--st.stack_depth].bound_idx;
          if (st.stack_depth > 0U) {
            bounds[at] = {tok_ptr + 1, 0U, bounds.size() - at};
            ++st.frames[st.stack_depth - 1U].count;
            st.state = ParseState::AfterValue;
          } else {
            st.root_count = 0U;
            st.root_stop = tok_ptr + 1;
            st.state = ParseState::Done;
          }
          break;
        }
        [[fallthrough]];
      }

      case ParseState::Value: {
        if (st.root_start == nullptr) [[unlikely]] {
          st.root_start = tok_ptr;
        }
        if ((bit & open_quotes) != 0ULL) {
          if (st.stack_depth > 0U) [[likely]] {
            ++st.frames[st.stack_depth - 1U].count;
            st.state = ParseState::AfterValue;
          } else {
            const std::uint64_t after = (close_quotes & valid_mask) & (~0ULL << tz);
            if (after != 0ULL) {
              const std::size_t close_tz =
                  static_cast<std::size_t>(std::countr_zero(after));
              const std::uint64_t span_mask = (1ULL << close_tz) - bit;
              st.root_str_escaped = (esc_in_str & span_mask) != 0ULL;
              st.root_stop = p_blk + close_tz + 1;
            } else {
              st.need_root_str_close = true;
              st.root_str_escaped = (esc_in_str & (~0ULL << tz)) != 0ULL;
            }
            st.state = ParseState::Done;
          }
          break;
        }
        if (ch == '{' || ch == '[') {
          if (st.stack_depth >= st.max_depth_limit) [[unlikely]] {
            err = {tok_ptr, 0,
                   static_cast<std::uint8_t>(ScanErrCode::DepthExceeded),
                   st.requested_max_depth};
            return false;
          }
          const bool is_obj = (ch == '{');
          const std::uint32_t at =
              st.stack_depth > 0U
                  ? static_cast<std::uint32_t>(
                        bounds.push_placeholder(reserve_hint))
                  : 0U;
          if (st.stack_depth == 0U) [[unlikely]] {
            st.root_kind = is_obj ? TokenKind::Object : TokenKind::Array;
          }
          st.set_obj_bit(st.stack_depth, is_obj);
          st.frames[st.stack_depth++] = CompactFrame{at, 0U};
          st.state = is_obj ? ParseState::ObjFirstKey : ParseState::ArrFirst;
          break;
        }
        if (st.stack_depth > 0U) [[likely]] {
          if (!(static_cast<unsigned char>(ch - '0') <= 9U &&
                tok_ptr + 1 < end &&
                kJsonDelimLut[static_cast<unsigned char>(tok_ptr[1])] != 0U)) {
            if (!validate_scalar_strict(tok_ptr, end)) [[unlikely]] {
              err = {tok_ptr, 0,
                     static_cast<std::uint8_t>(ScanErrCode::Invalid)};
              return false;
            }
          }
          ++st.frames[st.stack_depth - 1U].count;
          st.state = ParseState::AfterValue;
        } else {
          const char* scalar_stop = nullptr;
          TokenKind skind = TokenKind::Unknown;
          if (!validate_scalar_strict(tok_ptr, end, scalar_stop, skind))
              [[unlikely]] {
            err = {tok_ptr, 0, static_cast<std::uint8_t>(ScanErrCode::Invalid)};
            return false;
          }
          st.root_kind = skind;
          st.root_stop = scalar_stop;
          st.state = ParseState::Done;
        }
        break;
      }

      case ParseState::AfterValue: {
        const bool cur_is_obj = st.top_is_obj();
        if (ch == ',') [[likely]] {
          if (cur_is_obj) {
            if (tokens != 0ULL) {
              const std::uint64_t lsb = tokens & (0ULL - tokens);
              if ((lsb & open_quotes) != 0ULL) [[likely]] {
                tokens ^= lsb;
                if (tokens != 0ULL) {
                  const std::size_t ctz =
                      static_cast<std::size_t>(std::countr_zero(tokens));
                  if (p_blk[ctz] == ':') [[likely]] {
                    tokens &= tokens - 1ULL;
                    goto fast_obj_value;
                  }
                }
                st.state = ParseState::ObjColon;
                break;
              }
            }
            st.state = ParseState::ObjKey;
          } else {
            st.state = ParseState::Value;
          }
          break;
        }
        const char close = cur_is_obj ? '}' : ']';
        if (ch == close) [[likely]] {
          const CompactFrame done = st.frames[--st.stack_depth];
          if (st.stack_depth > 0U) {
            bounds[done.bound_idx] = {tok_ptr + 1, done.count,
                                      bounds.size() - done.bound_idx};
            ++st.frames[st.stack_depth - 1U].count;
            st.state = ParseState::AfterValue;
          } else {
            st.root_count = done.count;
            st.root_stop = tok_ptr + 1;
            st.state = ParseState::Done;
          }
          break;
        }
        err = {tok_ptr, close,
               static_cast<std::uint8_t>(ScanErrCode::ExpectedClose)};
        return false;
      }

      case ParseState::Done: {
        err = {tok_ptr, 0, static_cast<std::uint8_t>(ScanErrCode::Invalid)};
        return false;
      }
    }
    continue;

    // Fast linear inner loop for consecutive object `"key":<leaf>,` pairs
    // within the current 64-byte block (avoids 2 `switch(st.state)` jump-table
    // dispatches per field; `st.stack_depth > 0` and top container is an
    // object are guaranteed invariants on entry).
  fast_obj_value:
    for (;;) {
      if (tokens == 0ULL) {
        st.state = ParseState::Value;
        break;
      }
      const std::size_t vtz =
          static_cast<std::size_t>(std::countr_zero(tokens));
      const std::uint64_t vbit = 1ULL << vtz;
      tokens &= tokens - 1ULL;
      const char* const vptr = p_blk + vtz;
      const char vch = *vptr;
      if ((vbit & open_quotes) != 0ULL) {
        ++st.frames[st.stack_depth - 1U].count;
      } else if (static_cast<unsigned char>(vch - '0') <= 9U &&
                 vptr + 1 < end &&
                 kJsonDelimLut[static_cast<unsigned char>(vptr[1])] != 0U) {
        ++st.frames[st.stack_depth - 1U].count;
      } else if (vch == '{' || vch == '[') {
        if (st.stack_depth >= st.max_depth_limit) [[unlikely]] {
          err = {vptr, 0,
                 static_cast<std::uint8_t>(ScanErrCode::DepthExceeded),
                 st.requested_max_depth};
          return false;
        }
        const bool is_obj = (vch == '{');
        const std::uint32_t at = static_cast<std::uint32_t>(
            bounds.push_placeholder(reserve_hint));
        st.set_obj_bit(st.stack_depth, is_obj);
        st.frames[st.stack_depth++] = CompactFrame{at, 0U};
        st.state = is_obj ? ParseState::ObjFirstKey : ParseState::ArrFirst;
        break;
      } else {
        if (!validate_scalar_strict(vptr, end)) [[unlikely]] {
          err = {vptr, 0, static_cast<std::uint8_t>(ScanErrCode::Invalid)};
          return false;
        }
        ++st.frames[st.stack_depth - 1U].count;
      }

      if (tokens == 0ULL) {
        st.state = ParseState::AfterValue;
        break;
      }
      const std::size_t ntz =
          static_cast<std::size_t>(std::countr_zero(tokens));
      const char nch = p_blk[ntz];
      if (nch == ',') [[likely]] {
        tokens &= tokens - 1ULL;
        if (tokens != 0ULL) {
          const std::uint64_t lsb = tokens & (0ULL - tokens);
          if ((lsb & open_quotes) != 0ULL) [[likely]] {
            tokens ^= lsb;
            if (tokens != 0ULL) {
              const std::size_t ctz =
                  static_cast<std::size_t>(std::countr_zero(tokens));
              if (p_blk[ctz] == ':') [[likely]] {
                tokens &= tokens - 1ULL;
                continue;
              }
            }
            st.state = ParseState::ObjColon;
            break;
          }
        }
        st.state = ParseState::ObjKey;
        break;
      }
      if (nch == '}') [[likely]] {
        tokens &= tokens - 1ULL;
        const CompactFrame done = st.frames[--st.stack_depth];
        if (st.stack_depth > 0U) {
          bounds[done.bound_idx] = {p_blk + ntz + 1, done.count,
                                    bounds.size() - done.bound_idx};
          ++st.frames[st.stack_depth - 1U].count;
          st.state = ParseState::AfterValue;
        } else {
          st.root_count = done.count;
          st.root_stop = p_blk + ntz + 1;
          st.state = ParseState::Done;
        }
        break;
      }
      err = {p_blk + ntz, '}',
             static_cast<std::uint8_t>(ScanErrCode::ExpectedClose)};
      return false;
    }
  }

  // Reject unescaped control bytes (< 0x20) inside strings and non-ASCII bytes
  // (>= 0x80) outside strings.
  const std::uint64_t bad_bytes =
      ((m.ctrl_mask & in_string) | (m.non_ascii & ~in_string)) & valid_mask;
  if (bad_bytes != 0ULL) [[unlikely]] {
    err = {p_blk + static_cast<std::size_t>(std::countr_zero(bad_bytes)), 0,
           static_cast<std::uint8_t>(ScanErrCode::Invalid)};
    return false;
  }

  // Validate all escape sequences starting inside strings in this block.
  if (esc_in_str != 0ULL) [[unlikely]] {
    std::uint64_t esc = esc_in_str;
    while (esc != 0ULL) {
      const std::size_t etz = static_cast<std::size_t>(std::countr_zero(esc));
      esc &= esc - 1ULL;
      const char* const ep = p_blk + etz;
      if (ep < st.validated_esc_until) continue;
      if (!validate_escape_strict(ep, end, st.validated_esc_until)) {
        err = {ep, 0, static_cast<std::uint8_t>(ScanErrCode::Invalid)};
        return false;
      }
    }
  }

  return true;
}

// ----------------------------------------------------------------------------
// AVX2 (2 x 32B) Classifier + Keiser-Lemire Lookup4 UTF-8
// ----------------------------------------------------------------------------
RFL_SCAN_TARGET_AVX2
RFL_ALWAYS_INLINE std::uint64_t avx2_pack_mask64(const __m256i v0,
                                                 const __m256i v1) noexcept {
  const std::uint64_t lo = static_cast<std::uint32_t>(_mm256_movemask_epi8(v0));
  const std::uint64_t hi = static_cast<std::uint32_t>(_mm256_movemask_epi8(v1));
  return lo | (hi << 32);
}

RFL_SCAN_TARGET_AVX2
RFL_ALWAYS_INLINE SimdBlockMasks avx2_classify_64(const __m256i v0,
                                                  const __m256i v1) noexcept {
  const __m256i zero = _mm256_setzero_si256();
  const __m256i mask0f = _mm256_set1_epi8(0x0F);
  const __m256i seven = _mm256_set1_epi8(7);
  const __m256i space = _mm256_set1_epi8(0x20);
  const __m256i quote = _mm256_set1_epi8('"');
  const __m256i slash = _mm256_set1_epi8('\\');

  // Nibble tables classifying exact RFC 8259 WS (0x08/0x10 > 7) and structural
  // operators { } [ ] : , (0x01/0x02/0x04 in 1..7), 0x00 for all other bytes.
  const __m256i lo_tbl = _mm256_setr_epi8(
      0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0x08, 0x0A, 0x04, 0x01, 0x0C, 0, 0,
      0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0x08, 0x0A, 0x04, 0x01, 0x0C, 0, 0);
  const __m256i hi_tbl = _mm256_setr_epi8(
      0x08, 0, 0x11, 0x02, 0, 0x04, 0, 0x04, 0, 0, 0, 0, 0, 0, 0, 0,
      0x08, 0, 0x11, 0x02, 0, 0x04, 0, 0x04, 0, 0, 0, 0, 0, 0, 0, 0);

  const __m256i hi0 = _mm256_and_si256(_mm256_srli_epi16(v0, 4), mask0f);
  const __m256i lo0 = _mm256_and_si256(v0, mask0f);
  const __m256i cls0 = _mm256_and_si256(_mm256_shuffle_epi8(lo_tbl, lo0),
                                        _mm256_shuffle_epi8(hi_tbl, hi0));

  const __m256i hi1 = _mm256_and_si256(_mm256_srli_epi16(v1, 4), mask0f);
  const __m256i lo1 = _mm256_and_si256(v1, mask0f);
  const __m256i cls1 = _mm256_and_si256(_mm256_shuffle_epi8(lo_tbl, lo1),
                                        _mm256_shuffle_epi8(hi_tbl, hi1));

  const std::uint64_t any_ws_op = avx2_pack_mask64(
      _mm256_cmpgt_epi8(cls0, zero), _mm256_cmpgt_epi8(cls1, zero));
  const std::uint64_t ws_mask = avx2_pack_mask64(
      _mm256_cmpgt_epi8(cls0, seven), _mm256_cmpgt_epi8(cls1, seven));
  const std::uint64_t op_mask = any_ws_op & ~ws_mask;

  const std::uint64_t quotes = avx2_pack_mask64(
      _mm256_cmpeq_epi8(v0, quote), _mm256_cmpeq_epi8(v1, quote));
  const std::uint64_t backslashes = avx2_pack_mask64(
      _mm256_cmpeq_epi8(v0, slash), _mm256_cmpeq_epi8(v1, slash));

  // Unsigned < 0x20: pandn(v, cmpgt(0x20, v)) ignores bytes >= 0x80.
  const std::uint64_t ctrl_mask = avx2_pack_mask64(
      _mm256_andnot_si256(v0, _mm256_cmpgt_epi8(space, v0)),
      _mm256_andnot_si256(v1, _mm256_cmpgt_epi8(space, v1)));
  const std::uint64_t non_ascii = avx2_pack_mask64(v0, v1);

  return {quotes, backslashes, op_mask, ws_mask, ctrl_mask, non_ascii};
}

RFL_ALWAYS_INLINE void init_strict_simd_state(StrictSimdState& st,
                                              const char* const begin,
                                              const std::size_t max_depth) noexcept {
  st.validated_esc_until = begin;
  st.requested_max_depth = max_depth;
  st.max_depth_limit =
      (max_depth > 0U && max_depth < 256U)
          ? static_cast<std::uint32_t>(max_depth)
          : 256U;
}

RFL_ALWAYS_INLINE bool finalize_strict_simd_scan(
    StrictSimdState& st, const bool utf8_ok, const char* const end,
    BoundaryBuf& bounds, const ReadFlags flags, Token& out,
    ScanErrorInfo& err) noexcept {
  if (!utf8_ok || st.state != ParseState::Done || st.stack_depth != 0U ||
      st.prev_in_string != 0ULL || st.need_root_str_close) [[unlikely]] {
    err = {end, 0, static_cast<std::uint8_t>(ScanErrCode::Invalid)};
    return false;
  }
  if (st.root_kind == TokenKind::Unknown && st.root_start < st.root_stop &&
      *st.root_start == '"') {
    st.root_kind =
        st.root_str_escaped ? TokenKind::EscStr : TokenKind::CleanStr;
  }
  out = Token{
      {st.root_start, static_cast<std::size_t>(st.root_stop - st.root_start)},
      bounds.size() ? bounds.data() : nullptr,
      st.root_count,
      flags,
      st.root_kind,
      true};
  return true;
}

RFL_SCAN_TARGET_AVX2_PCLMUL
RFL_ALWAYS_INLINE std::uint64_t scan_prefix_xor_pclmul(
    const std::uint64_t x) noexcept {
  return static_cast<std::uint64_t>(_mm_cvtsi128_si64(
      _mm_clmulepi64_si128(_mm_set_epi64x(0, static_cast<long long>(x)),
                           _mm_set1_epi8(-1), 0x00)));
}

RFL_COLD bool scan_depth_overflow_fallback(const char* const begin,
                                           const char* const end,
                                           BoundaryBuf& bounds,
                                           const ReadFlags flags, Token& out,
                                           ScanErrorInfo& err,
                                           const std::size_t max_depth) {
  bounds.clear();
  err = {};
  return scan_scalar_general(begin, end, bounds, flags, out, err, max_depth);
}

/// Copies `rem` bytes (`1 <= rem < 64`) from `src` into a 64-byte space-padded
/// stack buffer `tail` with zero PLT calls (`memcpy`/`memset`) and zero reads
/// past `src + rem`.
RFL_ALWAYS_INLINE void fill_padded_tail_64(char* const tail,
                                           const char* src,
                                           std::size_t rem) noexcept {
  const __m128i spaces = _mm_set1_epi8(' ');
  _mm_storeu_si128(reinterpret_cast<__m128i*>(tail), spaces);
  _mm_storeu_si128(reinterpret_cast<__m128i*>(tail + 16), spaces);
  _mm_storeu_si128(reinterpret_cast<__m128i*>(tail + 32), spaces);
  _mm_storeu_si128(reinterpret_cast<__m128i*>(tail + 48), spaces);
  char* dst = tail;
  if (rem >= 32U) {
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst),
                     _mm_loadu_si128(reinterpret_cast<const __m128i*>(src)));
    _mm_storeu_si128(
        reinterpret_cast<__m128i*>(dst + 16),
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + 16)));
    dst += 32;
    src += 32;
    rem -= 32U;
  }
  if (rem >= 16U) {
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst),
                     _mm_loadu_si128(reinterpret_cast<const __m128i*>(src)));
    dst += 16;
    src += 16;
    rem -= 16U;
  }
  if (rem >= 8U) {
    std::uint64_t tmp;
    std::memcpy(&tmp, src, 8U);
    std::memcpy(dst, &tmp, 8U);
    dst += 8;
    src += 8;
    rem -= 8U;
  }
  if (rem >= 4U) {
    std::uint32_t tmp;
    std::memcpy(&tmp, src, 4U);
    std::memcpy(dst, &tmp, 4U);
    dst += 4;
    src += 4;
    rem -= 4U;
  }
  if (rem >= 2U) {
    std::uint16_t tmp;
    std::memcpy(&tmp, src, 2U);
    std::memcpy(dst, &tmp, 2U);
    dst += 2;
    src += 2;
    rem -= 2U;
  }
  if (rem != 0U) {
    *dst = *src;
  }
}

/// AVX2 space-padded 64-byte stack buffer builder (`1 <= rem < 64`), using a
/// single 32-byte `_mm256_storeu_si256` on `rem >= 32U` to avoid 16B->32B STLF
/// stalls when subsequently loaded as 2 x 32B YMM vectors.
RFL_SCAN_TARGET_AVX2
RFL_ALWAYS_INLINE void fill_padded_tail_64_avx2(char* const tail,
                                                const char* src,
                                                std::size_t rem) noexcept {
  const __m256i spaces = _mm256_set1_epi8(' ');
  _mm256_storeu_si256(reinterpret_cast<__m256i*>(tail), spaces);
  _mm256_storeu_si256(reinterpret_cast<__m256i*>(tail + 32), spaces);
  char* dst = tail;
  if (rem >= 32U) {
    _mm256_storeu_si256(
        reinterpret_cast<__m256i*>(dst),
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src)));
    dst += 32;
    src += 32;
    rem -= 32U;
  }
  if (rem >= 16U) {
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst),
                     _mm_loadu_si128(reinterpret_cast<const __m128i*>(src)));
    dst += 16;
    src += 16;
    rem -= 16U;
  }
  if (rem >= 8U) {
    std::uint64_t tmp;
    std::memcpy(&tmp, src, 8U);
    std::memcpy(dst, &tmp, 8U);
    dst += 8;
    src += 8;
    rem -= 8U;
  }
  if (rem >= 4U) {
    std::uint32_t tmp;
    std::memcpy(&tmp, src, 4U);
    std::memcpy(dst, &tmp, 4U);
    dst += 4;
    src += 4;
    rem -= 4U;
  }
  if (rem >= 2U) {
    std::uint16_t tmp;
    std::memcpy(&tmp, src, 2U);
    std::memcpy(dst, &tmp, 2U);
    dst += 2;
    src += 2;
    rem -= 2U;
  }
  if (rem != 0U) {
    *dst = *src;
  }
}

struct alignas(32) Avx2Utf8State {
  __m256i err;
  __m256i prev_in;
  __m256i prev_inc;
};

/// Cold (out-of-line) Keiser-Lemire Lookup4 UTF-8 block validator so pure-ASCII
/// AVX2 scans never hoist UTF-8 LUTs (`ymm5`/`ymm6`) or spill vector state.
/// Called whenever `(m.non_ascii | prev_non_ascii) != 0ULL`:
/// - First non-ASCII block lazily initializes `utf8` to zero (mathematically
///   identical to any preceding pure-ASCII 32B vector because all bytes 0..0x7F
///   produce identical `kTooLong` / `is_3rd=0` / `is_4th=0` / `incomplete=0`).
/// - Pure-ASCII block following a non-ASCII block (`non_ascii == 0ULL`) folds
///   `utf8.prev_inc` into `utf8.err` (catching truncated multi-byte sequences
///   at block boundaries) and resets `prev_inc = prev_in = 0`.
/// - Non-ASCII `< 64 B` tail builds space-padded `tail[64]` so overlapped bytes
///   from `[end - 64, p_blk)` never corrupt UTF-8 state.
RFL_SCAN_TARGET_AVX2
RFL_COLD void avx2_update_utf8_slow(const char* const p_blk,
                                    const std::size_t rem,
                                    const std::uint64_t non_ascii,
                                    Avx2Utf8State& utf8,
                                    bool& utf8_active) noexcept {
  if (!utf8_active) {
    utf8.err = _mm256_setzero_si256();
    utf8.prev_in = _mm256_setzero_si256();
    utf8.prev_inc = _mm256_setzero_si256();
    utf8_active = true;
  }
  if (non_ascii == 0ULL) {
    utf8.err = _mm256_or_si256(utf8.err, utf8.prev_inc);
    utf8.prev_inc = _mm256_setzero_si256();
    utf8.prev_in = _mm256_setzero_si256();
    return;
  }
  __m256i v0;
  __m256i v1;
  if (rem >= 64U) {
    v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p_blk));
    v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p_blk + 32));
  } else {
    alignas(32) char tail[64];
    fill_padded_tail_64_avx2(tail, p_blk, rem);
    v0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(tail));
    v1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(tail + 32));
  }
  utf8.err = _mm256_or_si256(
      utf8.err, internal::simd_detail::avx2_check_utf8_block(v0, utf8.prev_in));
  utf8.err = _mm256_or_si256(
      utf8.err, internal::simd_detail::avx2_check_utf8_block(v1, v0));
  utf8.prev_inc = internal::simd_detail::avx2_is_incomplete(v1);
  utf8.prev_in = v1;
}

RFL_SCAN_TARGET_AVX2
RFL_COLD bool avx2_finish_utf8_slow(Avx2Utf8State& utf8) noexcept {
  const __m256i err = _mm256_or_si256(utf8.err, utf8.prev_inc);
  return _mm256_testz_si256(err, err) != 0;
}

RFL_SCAN_TARGET_AVX2
RFL_COLD SimdBlockMasks avx2_classify_short_tail_slow(
    const char* const p_blk, const std::size_t rem, Avx2Utf8State& utf8,
    bool& utf8_active) noexcept {
  alignas(32) char tail[64];
  fill_padded_tail_64_avx2(tail, p_blk, rem);
  const __m256i v0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(tail));
  const __m256i v1 =
      _mm256_load_si256(reinterpret_cast<const __m256i*>(tail + 32));
  const SimdBlockMasks m = avx2_classify_64(v0, v1);
  if (m.non_ascii != 0ULL) {
    const __m256i zero = _mm256_setzero_si256();
    utf8.err = _mm256_or_si256(
        internal::simd_detail::avx2_check_utf8_block(v0, zero),
        internal::simd_detail::avx2_check_utf8_block(v1, v0));
    utf8.prev_inc = internal::simd_detail::avx2_is_incomplete(v1);
    utf8.prev_in = v1;
    utf8_active = true;
  }
  return m;
}

// Single authoritative AVX2 strict-JSON scanner loop instantiated with exact
// per-ISA target attributes (`avx2,pclmul,bmi` vs `avx2`) so GCC/Clang emit
// optimal PCLMUL/BMI1 codegen on PCLMUL CPUs without ever leaking PCLMUL/BMI1
// instructions into the portable AVX2 shift fallback.
#define RFL_DEFINE_SCAN_STRICT_AVX2(FN_NAME, TARGET_ATTR, PREFIX_XOR_FN)       \
  TARGET_ATTR                                                                  \
  bool FN_NAME(const char* const begin, const char* const end,                 \
               BoundaryBuf& bounds, const ReadFlags flags, Token& out,         \
               ScanErrorInfo& err, const std::size_t max_depth) {              \
    StrictSimdState st;                                                        \
    init_strict_simd_state(st, begin, max_depth);                              \
    const size_t len = static_cast<std::size_t>(end - begin);                  \
    const size_t reserve_hint = len / 64U;                                     \
                                                                               \
    Avx2Utf8State utf8;                                                        \
    bool utf8_active = false;                                                  \
    std::uint64_t prev_non_ascii = 0ULL;                                       \
                                                                               \
    const char* p_blk = begin;                                                 \
    while (p_blk < end) {                                                      \
      const std::size_t rem = static_cast<std::size_t>(end - p_blk);           \
      SimdBlockMasks m;                                                        \
      std::uint64_t valid_mask = ~0ULL;                                        \
      if (len >= 64U) [[likely]] {                                             \
        const bool is_tail = (rem < 64U);                                      \
        const char* const load_ptr = is_tail ? (end - 64) : p_blk;             \
        const __m256i v0 =                                                     \
            _mm256_loadu_si256(reinterpret_cast<const __m256i*>(load_ptr));    \
        const __m256i v1 = _mm256_loadu_si256(                                 \
            reinterpret_cast<const __m256i*>(load_ptr + 32));                  \
        m = avx2_classify_64(v0, v1);                                          \
        if (is_tail) [[unlikely]] {                                            \
          const std::size_t shift = 64U - rem;                                 \
          valid_mask = (1ULL << rem) - 1ULL;                                   \
          m.quotes >>= shift;                                                  \
          m.backslashes >>= shift;                                             \
          m.op_mask >>= shift;                                                 \
          m.ws_mask = (m.ws_mask >> shift) | ~valid_mask;                      \
          m.ctrl_mask >>= shift;                                               \
          m.non_ascii >>= shift;                                               \
        }                                                                      \
        if ((m.non_ascii | prev_non_ascii) != 0ULL) [[unlikely]] {             \
          avx2_update_utf8_slow(p_blk, rem, m.non_ascii, utf8, utf8_active);   \
        }                                                                      \
      } else {                                                                 \
        valid_mask = (1ULL << rem) - 1ULL;                                     \
        m = avx2_classify_short_tail_slow(p_blk, rem, utf8, utf8_active);      \
      }                                                                        \
      prev_non_ascii = m.non_ascii;                                            \
      std::uint64_t escaped = 0ULL;                                            \
      std::uint64_t unescaped_bs = 0ULL;                                       \
      classify_backslashes(m.backslashes, st.prev_escaped, escaped,            \
                           unescaped_bs);                                      \
      const std::uint64_t real_quotes = m.quotes & ~escaped;                   \
      const std::uint64_t in_string =                                          \
          PREFIX_XOR_FN(real_quotes) ^ st.prev_in_string;                      \
      st.prev_in_string = static_cast<std::uint64_t>(                          \
          static_cast<std::int64_t>(in_string) >> 63);                         \
      if (!consume_simd_block(st, m, in_string, real_quotes, unescaped_bs,     \
                              p_blk, end, valid_mask, bounds, reserve_hint,    \
                              err)) [[unlikely]] {                             \
        RFL_SCAN_VZEROUPPER();                                                 \
        return false;                                                          \
      }                                                                        \
      if (rem <= 64U) break;                                                   \
      p_blk += 64;                                                             \
    }                                                                          \
                                                                               \
    const bool utf8_ok = !utf8_active || avx2_finish_utf8_slow(utf8);          \
    RFL_SCAN_VZEROUPPER();                                                     \
    return finalize_strict_simd_scan(st, utf8_ok, end, bounds, flags, out,     \
                                     err);                                     \
  }

RFL_DEFINE_SCAN_STRICT_AVX2(scan_strict_avx2_pclmul,
                            RFL_SCAN_TARGET_AVX2_PCLMUL, scan_prefix_xor_pclmul)
RFL_DEFINE_SCAN_STRICT_AVX2(scan_strict_avx2_shift, RFL_SCAN_TARGET_AVX2,
                            scan_prefix_xor_portable)
#undef RFL_DEFINE_SCAN_STRICT_AVX2

// ----------------------------------------------------------------------------
// SSSE3 (4 x 16B = 64B) Classifier + Keiser-Lemire Lookup4 UTF-8 Fallback
// ----------------------------------------------------------------------------
RFL_SCAN_TARGET_SSSE3
RFL_ALWAYS_INLINE std::uint64_t ssse3_pack_mask64(const __m128i v0,
                                                  const __m128i v1,
                                                  const __m128i v2,
                                                  const __m128i v3) noexcept {
  const std::uint64_t m0 = static_cast<std::uint32_t>(_mm_movemask_epi8(v0));
  const std::uint64_t m1 = static_cast<std::uint32_t>(_mm_movemask_epi8(v1));
  const std::uint64_t m2 = static_cast<std::uint32_t>(_mm_movemask_epi8(v2));
  const std::uint64_t m3 = static_cast<std::uint32_t>(_mm_movemask_epi8(v3));
  return m0 | (m1 << 16) | (m2 << 32) | (m3 << 48);
}

RFL_SCAN_TARGET_SSSE3
RFL_ALWAYS_INLINE __m128i ssse3_cls_one(const __m128i v, const __m128i mask0f,
                                        const __m128i lo_tbl,
                                        const __m128i hi_tbl) noexcept {
  const __m128i hi = _mm_and_si128(_mm_srli_epi16(v, 4), mask0f);
  const __m128i lo = _mm_and_si128(v, mask0f);
  return _mm_and_si128(_mm_shuffle_epi8(lo_tbl, lo),
                       _mm_shuffle_epi8(hi_tbl, hi));
}

RFL_SCAN_TARGET_SSSE3
RFL_ALWAYS_INLINE SimdBlockMasks ssse3_classify_64(const __m128i v0,
                                                   const __m128i v1,
                                                   const __m128i v2,
                                                   const __m128i v3) noexcept {
  const __m128i zero = _mm_setzero_si128();
  const __m128i mask0f = _mm_set1_epi8(0x0F);
  const __m128i seven = _mm_set1_epi8(7);
  const __m128i space = _mm_set1_epi8(0x20);
  const __m128i quote = _mm_set1_epi8('"');
  const __m128i slash = _mm_set1_epi8('\\');

  const __m128i lo_tbl = _mm_setr_epi8(0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0x08, 0x0A,
                                       0x04, 0x01, 0x0C, 0, 0);
  const __m128i hi_tbl =
      _mm_setr_epi8(0x08, 0, 0x11, 0x02, 0, 0x04, 0, 0x04, 0, 0, 0, 0, 0, 0, 0,
                    0);

  const __m128i c0 = ssse3_cls_one(v0, mask0f, lo_tbl, hi_tbl);
  const __m128i c1 = ssse3_cls_one(v1, mask0f, lo_tbl, hi_tbl);
  const __m128i c2 = ssse3_cls_one(v2, mask0f, lo_tbl, hi_tbl);
  const __m128i c3 = ssse3_cls_one(v3, mask0f, lo_tbl, hi_tbl);

  const std::uint64_t any_ws_op = ssse3_pack_mask64(
      _mm_cmpgt_epi8(c0, zero), _mm_cmpgt_epi8(c1, zero),
      _mm_cmpgt_epi8(c2, zero), _mm_cmpgt_epi8(c3, zero));
  const std::uint64_t ws_mask = ssse3_pack_mask64(
      _mm_cmpgt_epi8(c0, seven), _mm_cmpgt_epi8(c1, seven),
      _mm_cmpgt_epi8(c2, seven), _mm_cmpgt_epi8(c3, seven));
  const std::uint64_t op_mask = any_ws_op & ~ws_mask;

  const std::uint64_t quotes = ssse3_pack_mask64(
      _mm_cmpeq_epi8(v0, quote), _mm_cmpeq_epi8(v1, quote),
      _mm_cmpeq_epi8(v2, quote), _mm_cmpeq_epi8(v3, quote));
  const std::uint64_t backslashes = ssse3_pack_mask64(
      _mm_cmpeq_epi8(v0, slash), _mm_cmpeq_epi8(v1, slash),
      _mm_cmpeq_epi8(v2, slash), _mm_cmpeq_epi8(v3, slash));
  const std::uint64_t ctrl_mask = ssse3_pack_mask64(
      _mm_andnot_si128(v0, _mm_cmplt_epi8(v0, space)),
      _mm_andnot_si128(v1, _mm_cmplt_epi8(v1, space)),
      _mm_andnot_si128(v2, _mm_cmplt_epi8(v2, space)),
      _mm_andnot_si128(v3, _mm_cmplt_epi8(v3, space)));
  const std::uint64_t non_ascii = ssse3_pack_mask64(v0, v1, v2, v3);

  return {quotes, backslashes, op_mask, ws_mask, ctrl_mask, non_ascii};
}

struct alignas(16) Ssse3Utf8State {
  __m128i err;
  __m128i prev_in;
  __m128i prev_inc;
};

RFL_SCAN_TARGET_SSSE3
RFL_COLD void ssse3_update_utf8_slow(const char* const p_blk,
                                     const std::size_t rem,
                                     const std::uint64_t non_ascii,
                                     Ssse3Utf8State& utf8,
                                     bool& utf8_active) noexcept {
  if (!utf8_active) {
    utf8.err = _mm_setzero_si128();
    utf8.prev_in = _mm_setzero_si128();
    utf8.prev_inc = _mm_setzero_si128();
    utf8_active = true;
  }
  if (non_ascii == 0ULL) {
    utf8.err = _mm_or_si128(utf8.err, utf8.prev_inc);
    utf8.prev_inc = _mm_setzero_si128();
    utf8.prev_in = _mm_setzero_si128();
    return;
  }
  __m128i v0;
  __m128i v1;
  __m128i v2;
  __m128i v3;
  if (rem >= 64U) {
    v0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p_blk));
    v1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p_blk + 16));
    v2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p_blk + 32));
    v3 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p_blk + 48));
  } else {
    alignas(16) char tail[64];
    fill_padded_tail_64(tail, p_blk, rem);
    v0 = _mm_load_si128(reinterpret_cast<const __m128i*>(tail));
    v1 = _mm_load_si128(reinterpret_cast<const __m128i*>(tail + 16));
    v2 = _mm_load_si128(reinterpret_cast<const __m128i*>(tail + 32));
    v3 = _mm_load_si128(reinterpret_cast<const __m128i*>(tail + 48));
  }
  utf8.err = _mm_or_si128(
      utf8.err,
      internal::simd_detail::ssse3_check_utf8_block(v0, utf8.prev_in));
  utf8.err = _mm_or_si128(
      utf8.err, internal::simd_detail::ssse3_check_utf8_block(v1, v0));
  utf8.err = _mm_or_si128(
      utf8.err, internal::simd_detail::ssse3_check_utf8_block(v2, v1));
  utf8.err = _mm_or_si128(
      utf8.err, internal::simd_detail::ssse3_check_utf8_block(v3, v2));
  utf8.prev_inc = internal::simd_detail::ssse3_is_incomplete(v3);
  utf8.prev_in = v3;
}

RFL_SCAN_TARGET_SSSE3
RFL_COLD bool ssse3_finish_utf8_slow(Ssse3Utf8State& utf8) noexcept {
  const __m128i err = _mm_or_si128(utf8.err, utf8.prev_inc);
  return _mm_movemask_epi8(_mm_cmpeq_epi8(err, _mm_setzero_si128())) == 0xFFFF;
}

RFL_SCAN_TARGET_SSSE3
RFL_COLD SimdBlockMasks ssse3_classify_short_tail_slow(
    const char* const p_blk, const std::size_t rem, Ssse3Utf8State& utf8,
    bool& utf8_active) noexcept {
  alignas(16) char tail[64];
  fill_padded_tail_64(tail, p_blk, rem);
  const __m128i v0 = _mm_load_si128(reinterpret_cast<const __m128i*>(tail));
  const __m128i v1 =
      _mm_load_si128(reinterpret_cast<const __m128i*>(tail + 16));
  const __m128i v2 =
      _mm_load_si128(reinterpret_cast<const __m128i*>(tail + 32));
  const __m128i v3 =
      _mm_load_si128(reinterpret_cast<const __m128i*>(tail + 48));
  const SimdBlockMasks m = ssse3_classify_64(v0, v1, v2, v3);
  if (m.non_ascii != 0ULL) {
    const __m128i zero = _mm_setzero_si128();
    __m128i e = internal::simd_detail::ssse3_check_utf8_block(v0, zero);
    e = _mm_or_si128(e, internal::simd_detail::ssse3_check_utf8_block(v1, v0));
    e = _mm_or_si128(e, internal::simd_detail::ssse3_check_utf8_block(v2, v1));
    e = _mm_or_si128(e, internal::simd_detail::ssse3_check_utf8_block(v3, v2));
    utf8.err = e;
    utf8.prev_inc = internal::simd_detail::ssse3_is_incomplete(v3);
    utf8.prev_in = v3;
    utf8_active = true;
  }
  return m;
}

RFL_SCAN_TARGET_SSSE3
bool scan_strict_ssse3(const char* const begin, const char* const end,
                       BoundaryBuf& bounds, const ReadFlags flags, Token& out,
                       ScanErrorInfo& err, const std::size_t max_depth) {
  StrictSimdState st;
  init_strict_simd_state(st, begin, max_depth);
  const size_t len = static_cast<std::size_t>(end - begin);
  const size_t reserve_hint = len / 64U;

  Ssse3Utf8State utf8;
  bool utf8_active = false;
  std::uint64_t prev_non_ascii = 0ULL;

  const char* p_blk = begin;
  while (p_blk < end) {
    const std::size_t rem = static_cast<std::size_t>(end - p_blk);
    SimdBlockMasks m;
    std::uint64_t valid_mask = ~0ULL;
    if (len >= 64U) [[likely]] {
      const bool is_tail = (rem < 64U);
      const char* const load_ptr = is_tail ? (end - 64) : p_blk;
      const __m128i v0 =
          _mm_loadu_si128(reinterpret_cast<const __m128i*>(load_ptr));
      const __m128i v1 =
          _mm_loadu_si128(reinterpret_cast<const __m128i*>(load_ptr + 16));
      const __m128i v2 =
          _mm_loadu_si128(reinterpret_cast<const __m128i*>(load_ptr + 32));
      const __m128i v3 =
          _mm_loadu_si128(reinterpret_cast<const __m128i*>(load_ptr + 48));
      m = ssse3_classify_64(v0, v1, v2, v3);
      if (is_tail) [[unlikely]] {
        const std::size_t shift = 64U - rem;
        valid_mask = (1ULL << rem) - 1ULL;
        m.quotes >>= shift;
        m.backslashes >>= shift;
        m.op_mask >>= shift;
        m.ws_mask = (m.ws_mask >> shift) | ~valid_mask;
        m.ctrl_mask >>= shift;
        m.non_ascii >>= shift;
      }
      if ((m.non_ascii | prev_non_ascii) != 0ULL) [[unlikely]] {
        ssse3_update_utf8_slow(p_blk, rem, m.non_ascii, utf8, utf8_active);
      }
    } else {
      valid_mask = (1ULL << rem) - 1ULL;
      m = ssse3_classify_short_tail_slow(p_blk, rem, utf8, utf8_active);
    }
    prev_non_ascii = m.non_ascii;
    std::uint64_t escaped = 0ULL;
    std::uint64_t unescaped_bs = 0ULL;
    classify_backslashes(m.backslashes, st.prev_escaped, escaped, unescaped_bs);
    const std::uint64_t real_quotes = m.quotes & ~escaped;
    const std::uint64_t in_string =
        scan_prefix_xor_portable(real_quotes) ^ st.prev_in_string;
    st.prev_in_string =
        static_cast<std::uint64_t>(static_cast<std::int64_t>(in_string) >> 63);
    if (!consume_simd_block(st, m, in_string, real_quotes, unescaped_bs, p_blk,
                            end, valid_mask, bounds, reserve_hint, err))
        [[unlikely]] {
      return false;
    }
    if (rem <= 64U) break;
    p_blk += 64;
  }

  const bool utf8_ok = !utf8_active || ssse3_finish_utf8_slow(utf8);
  return finalize_strict_simd_scan(st, utf8_ok, end, bounds, flags, out, err);
}
#endif  // RFL_SCAN_X86_64

struct ScannerDispatch {
  using StrictFn = bool (*)(const char*, const char*, BoundaryBuf&, ReadFlags,
                            Token&, ScanErrorInfo&, std::size_t);
  ScannerIsa isa;
  StrictFn strict_fn;
};

ScannerDispatch init_scanner_dispatch() noexcept {
#if RFL_SCAN_X86_64
  const auto caps = internal::simd_detail::detect_x86_caps();
  if (caps.avx2 && caps.pclmul && caps.bmi1) {
    return {ScannerIsa::Avx2, &scan_strict_avx2_pclmul};
  }
  if (caps.avx2) {
    return {ScannerIsa::Avx2, &scan_strict_avx2_shift};
  }
  if (caps.ssse3) {
    return {ScannerIsa::Ssse3, &scan_strict_ssse3};
  }
#endif
  return {ScannerIsa::Scalar, &scan_scalar_general};
}

inline const ScannerDispatch& scanner_dispatch() noexcept {
  static const ScannerDispatch kDisp = init_scanner_dispatch();
  return kDisp;
}

bool scan_strict_dispatch_trampoline(const char* begin, const char* end,
                                     BoundaryBuf& bounds, ReadFlags flags,
                                     Token& out, ScanErrorInfo& err,
                                     std::size_t max_depth);

std::atomic<ScannerDispatch::StrictFn> g_strict_fn{
    &scan_strict_dispatch_trampoline};

RFL_COLD bool scan_strict_dispatch_trampoline(
    const char* const begin, const char* const end, BoundaryBuf& bounds,
    const ReadFlags flags, Token& out, ScanErrorInfo& err,
    const std::size_t max_depth) {
  const auto fn = scanner_dispatch().strict_fn;
  g_strict_fn.store(fn, std::memory_order_relaxed);
  return fn(begin, end, bounds, flags, out, err, max_depth);
}

// Single authoritative depth-overflow fallback (> 256 levels) shared by both
// `scan_fast` and `scan_with_isa`, updating `*actual_isa` when supplied.
RFL_ALWAYS_INLINE bool run_strict_with_depth_fallback(
    const ScannerDispatch::StrictFn fn, const char* const begin,
    const char* const end, BoundaryBuf& bounds, const ReadFlags flags,
    Token& out, ScanErrorInfo& err, const std::size_t max_depth,
    ScannerIsa* const actual_isa = nullptr) {
  if (fn(begin, end, bounds, flags, out, err, max_depth)) [[likely]] {
    return true;
  }
#if RFL_SCAN_X86_64
  if (static_cast<ScanErrCode>(err.code) == ScanErrCode::DepthExceeded &&
      (max_depth == 0U || max_depth > 256U) &&
      (actual_isa != nullptr ? (*actual_isa != ScannerIsa::Scalar)
                             : (scanner_dispatch().isa != ScannerIsa::Scalar)))
      [[unlikely]] {
    if (actual_isa != nullptr) *actual_isa = ScannerIsa::Scalar;
    return scan_depth_overflow_fallback(begin, end, bounds, flags, out, err,
                                        max_depth);
  }
#else
  (void)actual_isa;
#endif
  return false;
}

}  // namespace

ScannerIsa active_scanner_isa() noexcept { return scanner_dispatch().isa; }

RFL_COLD const char* finish_escaped_key_slow(const char* const begin,
                                             const char* const first_bs,
                                             const char* const end,
                                             EscScratch& scratch,
                                             std::string_view& key) {
  if (!scratch.ptr) {
    scratch.ptr = new std::string();
  }
  const char* q = first_bs + 2;
  for (;;) {
    const char* const stop = scan_trusted_str_stop(q, end);
    if (*stop == '"') {
      unescape_trusted_into(begin, first_bs, stop, *scratch.ptr);
      key = *scratch.ptr;
      return stop + 1;
    }
    q = stop + 2;
  }
}

RFL_COLD const char* finish_escaped_str_slow(const char* const first_bs,
                                             const char* const end) noexcept {
  const char* q = first_bs + 2;
  for (;;) {
    const char* const stop = scan_trusted_str_stop(q, end);
    if (*stop == '"') {
      return stop + 1;
    }
    q = stop + 2;
  }
}

RFL_COLD Error make_scan_error(const std::string_view bytes,
                               const ScanErrorInfo& err) {
  switch (static_cast<ScanErrCode>(err.code)) {
    case ScanErrCode::BadFlags:
      return Error("Unsupported JSON read flags.");
    case ScanErrCode::Empty:
      return Error("Could not parse document: empty input.");
    case ScanErrCode::UnterminatedComment:
      return Error("Could not parse document: unterminated comment.");
    case ScanErrCode::ExpectedClose:
      return Error(std::string("Could not parse document: unexpected "
                               "character, expected ',' or '") +
                   err.expected_close + "'");
    case ScanErrCode::DepthExceeded:
      if (err.max_depth > 0U) {
        return Error("Maximum nesting depth of " +
                     std::to_string(err.max_depth) + " exceeded.");
      }
      [[fallthrough]];
    case ScanErrCode::Invalid:
    default: {
      const std::ptrdiff_t ofs =
          (err.pos != nullptr && err.pos >= bytes.data() &&
           err.pos <= bytes.data() + bytes.size())
              ? (err.pos - bytes.data())
              : 0;
      return Error("Could not parse document: invalid JSON at byte " +
                   std::to_string(ofs) + ".");
    }
  }
}

bool scan_fast(const std::string_view bytes, BoundaryBuf& bounds,
               const ReadFlags flags, Token& out, ScanErrorInfo& err,
               const std::size_t max_depth) {
  bounds.clear();
  if ((flags.raw() & ~kValidReadFlagsMask) != 0U) [[unlikely]] {
    err = {nullptr, 0, static_cast<std::uint8_t>(ScanErrCode::BadFlags), 0};
    return false;
  }
  if (bytes.empty()) [[unlikely]] {
    err = {nullptr, 0, static_cast<std::uint8_t>(ScanErrCode::Empty), 0};
    return false;
  }
  const char* begin = bytes.data();
  const char* const end = begin + bytes.size();
  if ((flags & allow_bom) && bytes.size() >= 3U &&
      static_cast<unsigned char>(begin[0]) == 0xEFU &&
      static_cast<unsigned char>(begin[1]) == 0xBBU &&
      static_cast<unsigned char>(begin[2]) == 0xBFU) {
    begin += 3U;
  }
  const std::size_t rem_len = static_cast<std::size_t>(end - begin);
  // Strict RFC 8259 (no comments, trailing commas, or non-finite literals):
  // - < 64 B: zero-SIMD scalar fast path (zero AVX2 setup/tail padding)
  // - 64 B .. 2 GiB: 64-byte SIMD structural classifier + fused UTF-8
  if ((flags.raw() & ~allow_bom.raw()) == 0U && rem_len >= 64U &&
      rem_len <= 0x7FFFFFFFU) [[likely]] {
    return run_strict_with_depth_fallback(
        g_strict_fn.load(std::memory_order_relaxed), begin, end, bounds, flags,
        out, err, max_depth);
  }
  return scan_scalar_general(begin, end, bounds, flags, out, err, max_depth);
}

Result<Token> scan(std::string_view bytes, BoundaryBuf& bounds,
                   const ReadFlags flags, const std::size_t max_depth) {
  Token out;
  ScanErrorInfo err;
  if (scan_fast(bytes, bounds, flags, out, err, max_depth)) [[likely]] {
    return out;
  }
  return error(make_scan_error(bytes, err));
}

Result<Token> scan_with_depth(std::string_view bytes, BoundaryBuf& bounds,
                              const ReadFlags flags,
                              const std::size_t max_depth) {
  return scan(bytes, bounds, flags, max_depth);
}

Result<Token> scan_with_isa(const std::string_view bytes, BoundaryBuf& bounds,
                            const ScannerIsa isa, const ReadFlags flags,
                            ScannerIsa* const executed_isa,
                            const std::size_t max_depth) {
  bounds.clear();
  ScanErrorInfo err;
  if ((flags.raw() & ~kValidReadFlagsMask) != 0U) {
    if (executed_isa != nullptr) *executed_isa = ScannerIsa::Scalar;
    err = {nullptr, 0, static_cast<std::uint8_t>(ScanErrCode::BadFlags), 0};
    return error(make_scan_error(bytes, err));
  }
  if (bytes.empty()) {
    if (executed_isa != nullptr) *executed_isa = ScannerIsa::Scalar;
    err = {nullptr, 0, static_cast<std::uint8_t>(ScanErrCode::Empty), 0};
    return error(make_scan_error(bytes, err));
  }
  const char* begin = bytes.data();
  const char* const end = begin + bytes.size();
  if ((flags & allow_bom) && bytes.size() >= 3U &&
      static_cast<unsigned char>(begin[0]) == 0xEFU &&
      static_cast<unsigned char>(begin[1]) == 0xBBU &&
      static_cast<unsigned char>(begin[2]) == 0xBFU) {
    begin += 3U;
  }
  Token out;
  bool ok = false;
  ScannerIsa actual = ScannerIsa::Scalar;
  if ((flags.raw() & ~allow_bom.raw()) != 0U ||
      static_cast<std::size_t>(end - begin) > 0x7FFFFFFFU ||
      isa == ScannerIsa::Scalar) {
    actual = ScannerIsa::Scalar;
    ok = scan_scalar_general(begin, end, bounds, flags, out, err, max_depth);
  }
#if RFL_SCAN_X86_64
  else {
    ScannerDispatch::StrictFn fn = &scan_scalar_general;
    if (isa == ScannerIsa::Ssse3) {
      if (scanner_dispatch().isa >= ScannerIsa::Ssse3) {
        actual = ScannerIsa::Ssse3;
        fn = &scan_strict_ssse3;
      }
    } else if (isa == ScannerIsa::Avx2Shift) {
      if (scanner_dispatch().isa >= ScannerIsa::Avx2) {
        actual = ScannerIsa::Avx2Shift;
        fn = &scan_strict_avx2_shift;
      }
    } else {
      actual = scanner_dispatch().isa;
      fn = scanner_dispatch().strict_fn;
    }
    ok = run_strict_with_depth_fallback(fn, begin, end, bounds, flags, out, err,
                                        max_depth, &actual);
  }
#else
  else {
    actual = ScannerIsa::Scalar;
    ok = scan_scalar_general(begin, end, bounds, flags, out, err, max_depth);
  }
#endif
  if (executed_isa != nullptr) *executed_isa = actual;
  if (ok) return out;
  return error(make_scan_error(bytes, err));
}

bool ArrayCursor::next_with_comments(Token& token) {
  Scanner s{rest.bytes.data(), rest.bytes.data() + rest.bytes.size(),
            rest.flags};
  s.trusted_item_comments(rest, token);
  return true;
}

bool ObjectCursor::try_match_key_ws_slow(
    const std::string_view expected) noexcept {
  const char* p = rest.bytes.data();
  const char* const end = p + rest.bytes.size();
  p = skip_ws_fast(p, end);
  const std::size_t rem = static_cast<std::size_t>(end - p);
  const std::size_t len = expected.size();
  if (rem <= len + 2U || *p != '"' || p[len + 1U] != '"') {
    return false;
  }
  if (!::rfl::internal::name_index_detail::key_eq(
          std::string_view(p + 1, len), expected)) {
    return false;
  }
  p += len + 2U;
  if (p < end && *p == ':') [[likely]] {
    ++p;
  } else {
    p = skip_ws_fast(p, end);
    if (p >= end || *p != ':') {
      return false;
    }
    ++p;
  }
  p = skip_ws_fast(p, end);
  rest.bytes = {p, static_cast<std::size_t>(end - p)};
  return true;
}

bool ObjectCursor::try_consume_sci_float_slow(
    const bool is_f32, const bool neg, const std::uint64_t sig, int exp10,
    const char* p, const char* const end, float& f32_out,
    double& f64_out) noexcept {
#if !defined(FLT_EVAL_METHOD) || (FLT_EVAL_METHOD != 0) || \
    defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
  (void)is_f32;
  (void)neg;
  (void)sig;
  (void)exp10;
  (void)p;
  (void)end;
  (void)f32_out;
  (void)f64_out;
  return false;
#else
  if (p >= end || (*p != 'e' && *p != 'E')) {
    return false;
  }
  ++p;
  if (p >= end) return false;
  bool exp_neg = false;
  if (*p == '-') {
    exp_neg = true;
    ++p;
  } else if (*p == '+') {
    ++p;
  }
  const char* const exp_start = p;
  std::int32_t parsed_exp = 0;
  while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) {
    if (parsed_exp < 100000) {
      parsed_exp = parsed_exp * 10 + static_cast<std::int32_t>(*p - '0');
    }
    ++p;
  }
  if (p == exp_start || parsed_exp >= 100000) return false;
  if (p < end && *p != ',' && *p != '}' && *p != ']' &&
      static_cast<unsigned char>(*p) > ' ') {
    return false;
  }
  const std::int32_t total_exp =
      static_cast<std::int32_t>(exp10) + (exp_neg ? -parsed_exp : parsed_exp);
  if (is_f32) {
    if (!internal::numconv::convert_decimal_fp<float>(sig, total_exp, neg,
                                                      f32_out)) {
      return false;
    }
  } else {
    if (!internal::numconv::convert_decimal_fp<double>(sig, total_exp, neg,
                                                       f64_out)) {
      return false;
    }
  }
  finish_value_after(p, end);
  return true;
#endif
}

bool ObjectCursor::try_consume_eisel_lemire_slow(
    const bool is_f32, const bool neg, const std::uint64_t sig,
    const int exp10, const char* const p, const char* const end,
    float& f32_out, double& f64_out) noexcept {
#if !defined(FLT_EVAL_METHOD) || (FLT_EVAL_METHOD != 0) || \
    defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
  (void)is_f32;
  (void)neg;
  (void)sig;
  (void)exp10;
  (void)p;
  (void)end;
  (void)f32_out;
  (void)f64_out;
  return false;
#else
  const std::int32_t e10 = static_cast<std::int32_t>(exp10);
  if (is_f32) {
    if (sig == 0ULL) {
      f32_out = neg ? -0.0F : 0.0F;
    } else if (!internal::numconv::eisel_lemire_fp<float>(sig, e10, neg,
                                                          f32_out)) {
      return false;
    }
  } else {
    if (sig == 0ULL) {
      f64_out = neg ? -0.0 : 0.0;
    } else if (!internal::numconv::eisel_lemire_fp<double>(sig, e10, neg,
                                                           f64_out)) {
      return false;
    }
  }
  finish_value_after(p, end);
  return true;
#endif
}

void ObjectCursor::consume_escaped_string_into(const char* const first_bs,
                                               std::string& out) {
  const char* const str_begin = rest.bytes.data() + 1;
  const char* const end = rest.bytes.data() + rest.bytes.size();
#if RFL_HAS_EXCEPTIONS
  struct CursorSyncGuard {
    ObjectCursor* self;
    const char* bs;
    const char* limit;
    bool committed = false;
    ~CursorSyncGuard() noexcept {
      if (!committed) {
        const char* const after_quote = finish_escaped_str_slow(bs, limit);
        self->finish_value_after(after_quote, limit);
      }
    }
  } sync_guard{this, first_bs, end, false};
#endif
  out.clear();
  const std::size_t prefix_len = static_cast<std::size_t>(first_bs - str_begin);
  if (prefix_len >= 16U) {
    const std::size_t needed = prefix_len + 32U;
    if (out.capacity() < needed) {
      out.reserve(needed);
    }
  }
  const char* p = str_begin;
  const char* bs = first_bs;
  for (;;) {
    if (bs > p) {
      out.append(p, static_cast<std::size_t>(bs - p));
    }
    p = bs + 1;
    const unsigned char c = static_cast<unsigned char>(*p++);
    if (c == 'u') {
      std::uint32_t cp = 0;
      parse_json_unicode_escape(p, end, cp);
      append_scalar(out, cp);
    } else {
      out.push_back(static_cast<char>(kEscapeLut[c]));
    }
    const char* const stop = scan_trusted_str_stop(p, end);
    if (stop >= end) {
      finish_value_after(end, end);
#if RFL_HAS_EXCEPTIONS
      sync_guard.committed = true;
#endif
      return;
    }
    if (*stop == '"') {
      if (stop > p) {
        out.append(p, static_cast<std::size_t>(stop - p));
      }
      finish_value_after(stop + 1, end);
#if RFL_HAS_EXCEPTIONS
      sync_guard.committed = true;
#endif
      return;
    }
    bs = stop;
  }
}

bool ObjectCursor::next_with_comments(std::string_view& key, Token& token) {
  Scanner s{rest.bytes.data(), rest.bytes.data() + rest.bytes.size(),
            rest.flags};
  s.trusted_ws();
  s.trusted_key_comments(scratch, key);
  s.trusted_ws();
  ++s.p;  // trusted ':'
  s.trusted_item_comments(rest, token);
  return true;
}

Result<std::string> Token::string_slow() const {
  if (scanned) [[likely]] {
    if (kind == TokenKind::CleanStr) {
      std::string_view sv;
      if (try_clean_string_view(sv)) {
        return std::string(sv.data(), sv.size());
      }
      return error("Could not cast to string.");
    }
    if (kind == TokenKind::EscStr) {
      if (bytes.size() < 2U) return error("Could not cast to string.");
      return decode_quoted_trusted(bytes);
    }
    if (kind != TokenKind::Unknown) {
      return error("Could not cast to string.");
    }
  }
  // SIMP-156: Unscanned / manually constructed Tokens MUST pass full RFC 8259
  // string validation (quotes, escapes, control bytes, UTF-8) before decoding.
  if (bytes.size() < 2U || bytes.front() != '"' || bytes.back() != '"') {
    return error("Could not cast to string.");
  }
  Scanner s{bytes.data(), bytes.data() + bytes.size(), flags};
  if (!s.quoted_validate() || s.p != s.end) {
    return error("Could not cast to string.");
  }
  return decode_quoted_trusted(bytes);
}

Result<parsing::Integer> Token::integer_slow() const {
  if (scanned && (kind == TokenKind::IntPos || kind == TokenKind::IntNeg)) {
    const bool negative = (kind == TokenKind::IntNeg);
    const char* const p = bytes.data() + (negative ? 1U : 0U);
    const char* const end = bytes.data() + bytes.size();
    return parse_uint64_tail(p, end, negative, false);
  }
  if ((scanned && kind != TokenKind::Unknown) || bytes.empty()) {
    return error("Could not cast to int.");
  }
  const bool negative = bytes.starts_with('-');
  return parse_uint64_tail(bytes.data() + negative, bytes.data() + bytes.size(),
                           negative, true);
}

Result<double> Token::real_slow() const {
  double n = 0.0;
  if (flags & allow_inf_and_nan) {
    if (try_parse_nonfinite_literal(bytes, n)) {
      return n;
    }
  }
  const auto status = internal::numconv::parse_double(bytes, n);
  if (status == internal::numconv::ParseFpStatus::ok) {
    return n;
  }
  if (status == internal::numconv::ParseFpStatus::out_of_range) {
    return error("Number is out of range for the target type.");
  }
  return error("Could not cast to double.");
}

Result<float> Token::real_float_slow() const {
  float n = 0.0F;
  if (flags & allow_inf_and_nan) {
    if (try_parse_nonfinite_literal(bytes, n)) {
      return n;
    }
  }
  const auto status = internal::numconv::parse_float(bytes, n);
  if (status == internal::numconv::ParseFpStatus::ok) {
    return n;
  }
  if (status == internal::numconv::ParseFpStatus::out_of_range) {
    return error("Number is out of range for the target type.");
  }
  return error("Could not cast to float.");
}

}  // namespace rfl::json::detail
#undef RFL_SCAN_X86_64
#undef RFL_SCAN_TARGET_SSSE3
#undef RFL_SCAN_TARGET_AVX2
#undef RFL_SCAN_TARGET_AVX2_PCLMUL
#undef RFL_SCAN_VZEROUPPER
