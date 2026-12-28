// Out-of-line cold & shared helpers for D3 single-pass validating JSON stream
// reader (`rfl/json/internal/StreamReader.hpp`). Kept in `libreflectcpp` so
// header instantiations stay tiny and L1i-friendly across ordinary TUs.

#include "rfl/json/internal/StreamReader.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#if (defined(__SSE2__) || defined(_M_AMD64) || defined(_M_X64) || \
     (defined(_M_IX86_FP) && _M_IX86_FP >= 2)) &&                 \
    !defined(_M_ARM64EC)
#include <emmintrin.h>
#define RFL_STREAM_CPP_HAS_SSE2 1
#else
#define RFL_STREAM_CPP_HAS_SSE2 0
#endif

#include "rfl/json/internal/DirectJsonUtf8.hpp"
#include "numconv_internal.hpp"

namespace rfl::json::detail::stream_detail {

namespace {

inline constexpr std::array<unsigned char, 256> kEscLut = []() consteval {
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

inline bool parse_hex4(const char* q, std::uint32_t& out) noexcept {
  std::uint32_t v = 0;
  for (int i = 0; i < 4; ++i) {
    const unsigned char c = static_cast<unsigned char>(q[i]);
    std::uint32_t d = 0;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (c >= 'a' && c <= 'f') d = 10U + (c - 'a');
    else if (c >= 'A' && c <= 'F') d = 10U + (c - 'A');
    else return false;
    v = (v << 4U) | d;
  }
  out = v;
  return true;
}

inline std::size_t encode_utf8_cp(char* dst, const std::uint32_t cp) noexcept {
  if (cp <= 0x7FU) {
    dst[0] = static_cast<char>(cp);
    return 1U;
  }
  if (cp <= 0x7FFU) {
    dst[0] = static_cast<char>(0xC0U | (cp >> 6U));
    dst[1] = static_cast<char>(0x80U | (cp & 0x3FU));
    return 2U;
  }
  if (cp <= 0xFFFFU) {
    dst[0] = static_cast<char>(0xE0U | (cp >> 12U));
    dst[1] = static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU));
    dst[2] = static_cast<char>(0x80U | (cp & 0x3FU));
    return 3U;
  }
  dst[0] = static_cast<char>(0xF0U | (cp >> 18U));
  dst[1] = static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU));
  dst[2] = static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU));
  dst[3] = static_cast<char>(0x80U | (cp & 0x3FU));
  return 4U;
}

inline const char* scan_strict_utf8_str_end(const char* p,
                                            const char* const end) noexcept {
#if RFL_STREAM_CPP_HAS_SSE2
  const __m128i q = _mm_set1_epi8('"');
  const __m128i b = _mm_set1_epi8('\\');
  const __m128i sp = _mm_set1_epi8(0x20);
  const __m128i zero = _mm_setzero_si128();
  while (end - p >= 16) {
    const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
    const __m128i ctrl =
        _mm_andnot_si128(_mm_cmplt_epi8(v, zero), _mm_cmplt_epi8(v, sp));
    const __m128i bad = _mm_or_si128(
        _mm_or_si128(_mm_cmpeq_epi8(v, q), _mm_cmpeq_epi8(v, b)), ctrl);
    const unsigned mask = static_cast<unsigned>(_mm_movemask_epi8(bad));
    if (mask != 0U) {
      return p + static_cast<std::size_t>(std::countr_zero(mask));
    }
    p += 16;
  }
#endif
  while (p < end) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c == '"' || c == '\\' || c < 0x20U) return p;
    ++p;
  }
  return p;
}

inline bool skip_strict_string(const char*& p, const char* const end) noexcept {
  if (p >= end || *p != '"') return false;
  ++p;
  for (;;) {
    p = scan_strict_clean_ascii_str(p, end);
    if (p >= end) return false;
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c == '"') {
      ++p;
      return true;
    }
    if (c < 0x20U) return false;
    if (c == '\\') {
      ++p;
      if (p >= end) return false;
      const unsigned char e = static_cast<unsigned char>(*p++);
      if (e == 'u') {
        if (end - p < 4) return false;
        std::uint32_t cp = 0;
        if (!parse_hex4(p, cp)) return false;
        p += 4;
        if (cp >= 0xD800U && cp <= 0xDBFFU) {
          if (end - p < 6 || p[0] != '\\' || p[1] != 'u') return false;
          std::uint32_t lo = 0;
          if (!parse_hex4(p + 2, lo) || lo < 0xDC00U || lo > 0xDFFFU) {
            return false;
          }
          p += 6;
        } else if (cp >= 0xDC00U && cp <= 0xDFFFU) {
          return false;
        }
      } else if (kEscLut[e] == 0U) {
        return false;
      }
      continue;
    }
    const char* const ustart = p;
    const char* const uend = scan_strict_utf8_str_end(p + 1, end);
    if (uend >= end || static_cast<unsigned char>(*uend) < 0x20U) return false;
    if (!internal::utf8_simd::validate_utf8(
            ustart, static_cast<std::size_t>(uend - ustart))) {
      return false;
    }
    p = uend;
  }
}

inline bool skip_strict_number(const char*& p, const char* const end) noexcept {
  if (p >= end) return false;
  if (*p == '-') {
    ++p;
    if (p >= end) return false;
  }
  const unsigned char d0 = static_cast<unsigned char>(*p);
  if (static_cast<unsigned char>(d0 - '1') <= 8U) {
    ++p;
    while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) ++p;
  } else if (d0 == '0') {
    ++p;
    if (p < end && static_cast<unsigned char>(*p - '0') <= 9U) return false;
  } else {
    return false;
  }
  if (p < end && *p == '.') {
    ++p;
    const char* const fs = p;
    while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) ++p;
    if (p == fs) return false;
  }
  if (p < end && (*p == 'e' || *p == 'E')) {
    ++p;
    if (p < end && (*p == '+' || *p == '-')) ++p;
    const char* const es = p;
    while (p < end && static_cast<unsigned char>(*p - '0') <= 9U) ++p;
    if (p == es) return false;
  }
  return is_delim_or_end(p, end);
}

}  // namespace

const char* skip_rfc_ws_run_slow(const char* p,
                                 const char* const end) noexcept {
#if RFL_STREAM_CPP_HAS_SSE2
  const __m128i sp = _mm_set1_epi8(' ');
  const __m128i nl = _mm_set1_epi8('\n');
  const __m128i cr = _mm_set1_epi8('\r');
  const __m128i tb = _mm_set1_epi8('\t');
  while (end - p >= 16) {
    const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
    const __m128i m = _mm_or_si128(
        _mm_or_si128(_mm_cmpeq_epi8(v, sp), _mm_cmpeq_epi8(v, nl)),
        _mm_or_si128(_mm_cmpeq_epi8(v, cr), _mm_cmpeq_epi8(v, tb)));
    const unsigned non_ws =
        static_cast<unsigned>(_mm_movemask_epi8(m)) ^ 0xFFFFU;
    if (non_ws != 0U) {
      return p + static_cast<std::size_t>(std::countr_zero(non_ws));
    }
    p += 16;
  }
#endif
  while (p < end && is_rfc_ws(static_cast<unsigned char>(*p))) ++p;
  return p;
}

bool decode_string_slow(const char* const str_begin, const char* p,
                        const char* const end, std::string& out,
                        const char*& p_out) {
  if (p < end && static_cast<unsigned char>(*p) >= 0x80U) [[likely]] {
    const char* const q = scan_strict_utf8_str_end(p + 1, end);
    if (q < end && *q == '"') [[likely]] {
      if (!internal::utf8_simd::validate_utf8(
              p, static_cast<std::size_t>(q - p))) [[unlikely]] {
        return false;
      }
      out.assign(str_begin, static_cast<std::size_t>(q - str_begin));
      p_out = q + 1;
      return true;
    }
    if (q >= end || static_cast<unsigned char>(*q) < 0x20U) return false;
    if (!internal::utf8_simd::validate_utf8(
            p, static_cast<std::size_t>(q - p))) [[unlikely]] {
      return false;
    }
    p = q;
  }

  char tmp[2048];
  std::size_t tn = 0U;
  bool spilled = false;
  auto emit_bytes = [&](const char* src, const std::size_t len) {
    if (!spilled && tn + len <= sizeof(tmp)) [[likely]] {
      std::memcpy(tmp + tn, src, len);
      tn += len;
    } else {
      if (!spilled) {
        out.assign(tmp, tn);
        spilled = true;
      }
      out.append(src, len);
    }
  };

  if (p > str_begin) {
    emit_bytes(str_begin, static_cast<std::size_t>(p - str_begin));
  }

  while (p < end) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c == '"') {
      if (!spilled) {
        out.assign(tmp, tn);
      }
      p_out = p + 1;
      return true;
    }
    if (c < 0x20U) return false;
    if (c == '\\') {
      ++p;
      if (p >= end) return false;
      const unsigned char e = static_cast<unsigned char>(*p++);
      if (e == 'u') {
        if (end - p < 4) return false;
        std::uint32_t cp = 0;
        if (!parse_hex4(p, cp)) return false;
        p += 4;
        if (cp >= 0xD800U && cp <= 0xDBFFU) {
          if (end - p < 6 || p[0] != '\\' || p[1] != 'u') return false;
          std::uint32_t lo = 0;
          if (!parse_hex4(p + 2, lo) || lo < 0xDC00U || lo > 0xDFFFU) {
            return false;
          }
          p += 6;
          cp = 0x10000U + (((cp - 0xD800U) << 10U) | (lo - 0xDC00U));
        } else if (cp >= 0xDC00U && cp <= 0xDFFFU) {
          return false;
        }
        char u8[4];
        const std::size_t un = encode_utf8_cp(u8, cp);
        emit_bytes(u8, un);
      } else {
        const unsigned char dec = kEscLut[e];
        if (dec == 0U) return false;
        const char ch = static_cast<char>(dec);
        emit_bytes(&ch, 1U);
      }
      const char* const chunk_start = p;
      const char* const next_stop = scan_strict_clean_ascii_str(p, end);
      if (next_stop > chunk_start) {
        emit_bytes(chunk_start,
                   static_cast<std::size_t>(next_stop - chunk_start));
      }
      p = next_stop;
      continue;
    }
    const char* const ustart = p;
    const char* const uend = scan_strict_utf8_str_end(p + 1, end);
    if (uend >= end || static_cast<unsigned char>(*uend) < 0x20U) return false;
    if (!internal::utf8_simd::validate_utf8(
            ustart, static_cast<std::size_t>(uend - ustart))) {
      return false;
    }
    emit_bytes(ustart, static_cast<std::size_t>(uend - ustart));
    p = uend;
  }
  return false;
}

bool skip_strict_value(const char*& p, const char* const end, std::size_t depth,
                       const std::size_t max_depth) noexcept {
  p = skip_rfc_ws(p, end);
  if (p >= end) return false;
  const char c = *p;
  if (c == '"') return skip_strict_string(p, end);
  if (c == '{') {
    if (depth >= max_depth) return false;
    ++p;
    p = skip_rfc_ws(p, end);
    if (p < end && *p == '}') {
      ++p;
      return true;
    }
    for (;;) {
      p = skip_rfc_ws(p, end);
      if (!skip_strict_string(p, end)) return false;
      p = skip_rfc_ws(p, end);
      if (p >= end || *p != ':') return false;
      ++p;
      if (!skip_strict_value(p, end, depth + 1U, max_depth)) return false;
      p = skip_rfc_ws(p, end);
      if (p < end && *p == ',') {
        ++p;
        continue;
      }
      if (p >= end || *p != '}') return false;
      ++p;
      return true;
    }
  }
  if (c == '[') {
    if (depth >= max_depth) return false;
    ++p;
    p = skip_rfc_ws(p, end);
    if (p < end && *p == ']') {
      ++p;
      return true;
    }
    for (;;) {
      if (!skip_strict_value(p, end, depth + 1U, max_depth)) return false;
      p = skip_rfc_ws(p, end);
      if (p < end && *p == ',') {
        ++p;
        continue;
      }
      if (p >= end || *p != ']') return false;
      ++p;
      return true;
    }
  }
  if (c == 't') {
    if (end - p < 4 || std::memcmp(p, "true", 4) != 0 ||
        !is_delim_or_end(p + 4, end)) {
      return false;
    }
    p += 4;
    return true;
  }
  if (c == 'f') {
    if (end - p < 5 || std::memcmp(p, "false", 5) != 0 ||
        !is_delim_or_end(p + 5, end)) {
      return false;
    }
    p += 5;
    return true;
  }
  if (c == 'n') {
    if (end - p < 4 || std::memcmp(p, "null", 4) != 0 ||
        !is_delim_or_end(p + 4, end)) {
      return false;
    }
    p += 4;
    return true;
  }
  return skip_strict_number(p, end);
}

bool construct_string_stream(StreamState& st, std::string* out) {
  const char* const p = st.p;
  const char* const end = st.end;
  if (p >= end || *p != '"') [[unlikely]] return false;
  const char* const s = p + 1;
  const char* const stop = scan_strict_clean_ascii_str(s, end);
  if (stop < end && *stop == '"') [[likely]] {
    ::new (static_cast<void*>(out))
        std::string(s, static_cast<std::size_t>(stop - s));
    st.p = stop + 1;
    return true;
  }
  std::string* const live_out = ::new (static_cast<void*>(out)) std::string();
  struct StrGuard {
    std::string* ptr;
    ~StrGuard() noexcept {
      if (ptr) ptr->~basic_string();
    }
  } guard{live_out};
  const char* after = nullptr;
  if (!decode_string_slow(s, stop, end, *live_out, after)) [[unlikely]] {
    return false;
  }
  guard.ptr = nullptr;
  st.p = after;
  return true;
}

bool construct_opt_string_stream(StreamState& st,
                                 std::optional<std::string>* out) {
  const char* const p = st.p;
  const char* const end = st.end;
  if (p >= end) [[unlikely]] return false;
  if (*p == '"') [[likely]] {
    const char* const s = p + 1;
    const char* const stop = scan_strict_clean_ascii_str(s, end);
    if (stop < end && *stop == '"') [[likely]] {
      ::new (static_cast<void*>(out))
          std::optional<std::string>(std::in_place, s,
                                     static_cast<std::size_t>(stop - s));
      st.p = stop + 1;
      return true;
    }
    auto* const live_out = ::new (static_cast<void*>(out))
        std::optional<std::string>(std::in_place);
    struct OptStrGuard {
      std::optional<std::string>* ptr;
      ~OptStrGuard() noexcept {
        if (ptr) ptr->~optional();
      }
    } guard{live_out};
    const char* after = nullptr;
    if (!decode_string_slow(s, stop, end, **live_out, after)) [[unlikely]] {
      return false;
    }
    guard.ptr = nullptr;
    st.p = after;
    return true;
  }
  if (end - p >= 4 && std::memcmp(p, "null", 4) == 0 &&
      is_delim_or_end(p + 4, end)) {
    ::new (static_cast<void*>(out)) std::optional<std::string>();
    st.p = p + 4;
    return true;
  }
  return false;
}

bool read_object_key_direct(StreamState& st, KeyScratch& scratch,
                            std::string_view& key_out) {
  const char* p = st.p;
  const char* const end = st.end;
  if (p >= end || *p != '"') [[unlikely]] return false;
  const char* const s = p + 1;
  const char* const stop = scan_strict_clean_ascii_str(s, end);
  if (stop < end && *stop == '"') [[likely]] {
    key_out = {s, static_cast<std::size_t>(stop - s)};
    p = stop + 1;
  } else {
    const char* after = nullptr;
    auto& buf = scratch.get();
    if (!decode_string_slow(s, stop, end, buf, after)) [[unlikely]] {
      return false;
    }
    key_out = buf;
    p = after;
  }
  if (p < end && *p == ':') [[likely]] {
    ++p;
  } else {
    p = skip_rfc_ws(p, end);
    if (p >= end || *p != ':') [[unlikely]] return false;
    ++p;
  }
  if (p < end && static_cast<unsigned char>(*p) <= ' ') {
    p = skip_rfc_ws(p, end);
  }
  st.p = p;
  return true;
}

namespace {

template <class FloatT>
bool parse_strict_fp_bounded_impl(const char*& p, const char* const end,
                                  FloatT& out, const bool check_delim) noexcept {
  const char* const start = p;
  if (p >= end) [[unlikely]] return false;
  const bool neg = (*p == '-');
  if (neg) {
    ++p;
    if (p >= end) [[unlikely]] return false;
  }
  std::uint64_t sig = 0;
  std::size_t digits = 0;
  bool truncated = false;
  const unsigned char d0 = static_cast<unsigned char>(*p);
  if (static_cast<unsigned char>(d0 - '1') <= 8U) [[likely]] {
    sig = static_cast<std::uint64_t>(d0 - '0');
    digits = 1U;
    ++p;
    while (p < end) {
      const unsigned char d = static_cast<unsigned char>(*p - '0');
      if (d > 9U) break;
      if (digits < 19U) [[likely]] {
        sig = sig * 10ULL + d;
        ++digits;
      } else {
        truncated = true;
      }
      ++p;
    }
  } else if (d0 == '0') {
    ++p;
    if (p < end && static_cast<unsigned char>(*p - '0') <= 9U) [[unlikely]] {
      return false;
    }
  } else {
    return false;
  }

  int exp10 = 0;
  bool had_dot_or_exp = false;
  if (p < end && *p == '.') {
    had_dot_or_exp = true;
    ++p;
    const char* const fstart = p;
    while (p < end) {
      const unsigned char d = static_cast<unsigned char>(*p - '0');
      if (d > 9U) break;
      if (digits < 19U) {
        if (sig != 0ULL || d != 0U) {
          sig = sig * 10ULL + d;
          ++digits;
        }
        if (exp10 > -1000000) {
          --exp10;
        } else {
          truncated = true;
        }
      } else if (d != 0U) {
        truncated = true;
      }
      ++p;
    }
    if (p == fstart) return false;
  }

  if (p < end && (*p == 'e' || *p == 'E')) [[unlikely]] {
    had_dot_or_exp = true;
    ++p;
    if (p >= end) return false;
    bool eneg = false;
    if (*p == '-') {
      eneg = true;
      ++p;
    } else if (*p == '+') {
      ++p;
    }
    const char* const estart = p;
    int e = 0;
    while (p < end) {
      const unsigned char d = static_cast<unsigned char>(*p - '0');
      if (d > 9U) break;
      if (e < 10000) {
        e = e * 10 + d;
      } else {
        truncated = true;
      }
      ++p;
    }
    if (p == estart) return false;
    exp10 += eneg ? -e : e;
  }

  if (check_delim && p < end && *p != ',' && *p != ']' && *p != '}' &&
      !is_delim_or_end(p, end)) [[unlikely]] {
    return false;
  }

  if (!had_dot_or_exp) {
    if (truncated) return false;
    if (sig != 0ULL &&
        (std::bit_width(sig) - std::countr_zero(sig)) >
            std::numeric_limits<FloatT>::digits) {
      return false;
    }
    out = (sig == 0ULL) ? FloatT{0}
                        : (neg ? -static_cast<FloatT>(sig)
                               : static_cast<FloatT>(sig));
    return true;
  }

  if (!truncated &&
      internal::numconv::convert_decimal_fp<FloatT>(sig, exp10, neg, out))
      [[likely]] {
    return true;
  }
  const std::string_view tok(start, static_cast<std::size_t>(p - start));
  if constexpr (std::is_same_v<FloatT, double>) {
    return internal::numconv::parse_double(tok, out) ==
           internal::numconv::ParseFpStatus::ok;
  } else {
    return internal::numconv::parse_float(tok, out) ==
           internal::numconv::ParseFpStatus::ok;
  }
}

}  // namespace

bool parse_strict_fp_bounded_f64(const char*& p, const char* const end,
                                 double& out, const bool check_delim) noexcept {
  return parse_strict_fp_bounded_impl<double>(p, end, out, check_delim);
}

bool parse_strict_fp_bounded_f32(const char*& p, const char* const end,
                                 float& out, const bool check_delim) noexcept {
  return parse_strict_fp_bounded_impl<float>(p, end, out, check_delim);
}

bool parse_strict_fp_from_chars_f64(const char* start, const char* end,
                                    double& out) noexcept {
  return internal::numconv::parse_double(
             std::string_view(start, static_cast<std::size_t>(end - start)),
             out) == internal::numconv::ParseFpStatus::ok;
}

bool parse_strict_fp_from_chars_f32(const char* start, const char* end,
                                    float& out) noexcept {
  return internal::numconv::parse_float(
             std::string_view(start, static_cast<std::size_t>(end - start)),
             out) == internal::numconv::ParseFpStatus::ok;
}

}  // namespace rfl::json::detail::stream_detail
#undef RFL_STREAM_CPP_HAS_SSE2
