/*

MIT License

Copyright (c) 2023-2024 Code17 GmbH

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

*/

#include "rfl/json/Raw.hpp"
#include "trusted_string_internal.hpp"

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef RFL_JSON_RAW_HAS_SSE2
#if (defined(__SSE2__) || defined(_M_AMD64) || defined(_M_X64) || \
     (defined(_M_IX86_FP) && _M_IX86_FP >= 2)) &&                 \
    !defined(_M_ARM64EC)
#define RFL_JSON_RAW_HAS_SSE2 1
#else
#define RFL_JSON_RAW_HAS_SSE2 0
#endif
#endif
#if RFL_JSON_RAW_HAS_SSE2
#include <emmintrin.h>
#endif

#include "json_escape_internal.hpp"
#include "numconv_internal.hpp"
#include "rfl/Generic.hpp"
#include "rfl/json/read.hpp"
#include "rfl/json/write.hpp"

namespace rfl::json {

namespace {

inline constexpr std::size_t kMaxRawDepth = 1024U;

/// Canonicalizes a validated RFC-8259 float token (`_num_sv`) into `_out_sv`
/// (backed by `_fbuf` when rewritten, or `_num_sv` verbatim for valid
/// out-of-range decimals such as `1e400`/`1e-400`). Returns `false` on invalid
/// syntax or non-finite values.
inline bool canonicalize_float_token(const std::string_view _num_sv,
                                     char (&_fbuf)[64],
                                     std::string_view& _out_sv) noexcept {
  double dv = 0.0;
  const auto st = internal::numconv::parse_double(_num_sv, dv);
  if (st == internal::numconv::ParseFpStatus::ok && std::isfinite(dv)) {
    char* const fend = internal::numconv::write_f64_raw(_fbuf, dv);
    if (!fend) return false;
    _out_sv =
        std::string_view(_fbuf, static_cast<std::size_t>(fend - _fbuf));
    return true;
  }
  if (st == internal::numconv::ParseFpStatus::out_of_range) {
    // Valid RFC 8259 decimal outside IEEE-754 double range (e.g. 1e400,
    // 1e-400): preserve verbatim for round-trip parity.
    _out_sv = _num_sv;
    return true;
  }
  return false;
}

#if RFL_JSON_RAW_HAS_SSE2
inline std::uint32_t prefix_xor_u16(std::uint32_t m) noexcept {
  m ^= m << 1;
  m ^= m << 2;
  m ^= m << 4;
  m ^= m << 8;
  return m & 0xFFFFU;
}

inline bool is_token_cont_byte(const char _c) noexcept {
  return (_c >= '0' && _c <= '9') || (_c >= 'a' && _c <= 'z') ||
         (_c >= 'A' && _c <= 'Z') || _c == '-' || _c == '+' || _c == '.';
}
#endif

/// Pure integer/byte check for RFC-8259-validated `[-]<I>.<F>` tokens with no
/// exponent whose IEEE-754 binary64 round-trip (`write_f64_raw(parse_double)`)
/// is mathematically guaranteed to equal the input bytes verbatim:
/// - `0.0` / `-0.0` -> `"0.0"` / `"-0.0"`.
/// - `[-]<I>.0` with `I[0] != '0'` and `int_len <= 15` -> exact integer in
///   `[1, 10^15 - 1] < 2^53`.
/// - `[-]0.<F>` with trailing non-zero digit, `lz <= 5` (`|x| >= 1e-6`, fixed
///   `dot_ofs` in `[-5, 0]`, strictly inside `(-6, 21]`), and
///   `frac_len - lz <= 15`.
/// - `[-]<I>.<F>` with `I[0] != '0'`, trailing non-zero digit, and
///   `int_len + frac_len <= 15` (`dot_ofs` in `[1, 14]`, inside `(-6, 21]`).
/// Every accepted non-zero value has <= 15 significant digits (`m < 10^15`),
/// so its binary64 rounding interval width is `< 0.22205 * 10^-q < 10^-q`,
/// making the input the unique shortest round-trip decimal emitted by
/// Schubfach. Zero FP operations (immune to `FLT_EVAL_METHOD` and `fesetround`).
[[maybe_unused]] inline bool is_canonical_short_fixed_decimal(
    const char* const _int_beg, const std::size_t _int_len,
    const char* const _frac_beg, const std::size_t _frac_len) noexcept {
  if (_int_len == 0U || _frac_len == 0U) return false;
  if (_int_len == 1U && _int_beg[0] == '0') {
    if (_frac_len == 1U && _frac_beg[0] == '0') return true;
    if (_frac_beg[_frac_len - 1U] == '0') return false;
    std::size_t lz = 0U;
    while (lz < _frac_len && _frac_beg[lz] == '0') ++lz;
    return lz <= 5U && (_frac_len - lz) <= 15U;
  }
  if (_frac_len == 1U && _frac_beg[0] == '0') {
    return _int_len <= 15U;
  }
  return _frac_beg[_frac_len - 1U] != '0' && _int_len <= 14U &&
         (_int_len + _frac_len) <= 15U;
}

/// Single-pass zero-DOM streaming canonicalizer for Pass-1-validated RFC 8259
/// byte slices (`_tok.scanned == true` under default flags, so UTF-8 validity,
/// grammar, string termination, and nesting depth <= `kMaxRawDepth` are already
/// verified). Copies clean spans verbatim without per-token string allocations;
/// if the entire slice is already canonical compact, `_out` remains empty and
/// the caller copies `_bytes` once.
bool canonicalize_default_scanned(const std::string_view _bytes,
                                  std::string& _out,
                                  bool& _materialized) {
  if (_bytes.empty()) return false;
  const char* const begin = _bytes.data();
  const char* const end = begin + _bytes.size();
  const char* p = begin;
  const char* span_start = begin;
  bool materialized = false;

  auto flush_to = [&](const char* const _pos) {
    if (!materialized) {
      _out.reserve(_bytes.size());
      materialized = true;
    }
    if (_pos > span_start) {
      _out.append(span_start, static_cast<std::size_t>(_pos - span_start));
    }
  };

  auto scan_string_interior = [&]() -> bool {
    while (true) {
      p = detail::scan_trusted_str_stop(p, end);
      if (p >= end) return false;
      if (*p == '"') {
        ++p;
        return true;
      }
      // `*p == '\\'`
      if (p + 1 >= end) return false;
      const char esc = p[1];
      if (esc == '"' || esc == '\\' || esc == 'b' || esc == 'f' || esc == 'n' ||
          esc == 'r' || esc == 't') {
        p += 2;
        continue;
      }
      if (esc == '/') {
        flush_to(p);
        _out.push_back('/');
        p += 2;
        span_start = p;
        continue;
      }
      if (esc == 'u') {
        if (static_cast<std::size_t>(end - p) < 6U) return false;
        std::uint32_t cp = 0U;
        if (!detail::parse_hex4(p + 2, end, cp)) return false;
        if (cp < 0x20U && cp != '\b' && cp != '\f' && cp != '\n' &&
            cp != '\r' && cp != '\t') {
          const char d3 = p[5];
          const bool upper_hex =
              (d3 >= '0' && d3 <= '9') || (d3 >= 'A' && d3 <= 'F');
          if (upper_hex) {
            p += 6;
            continue;
          }
        }
        flush_to(p);
        p += 2;
        if (!detail::parse_json_unicode_escape(p, end, cp)) return false;
        detail::append_canonical_escaped_cp(_out, cp);
        span_start = p;
        continue;
      }
      return false;
    }
  };

#if RFL_JSON_RAW_HAS_SSE2
  const __m128i kQ = _mm_set1_epi8('"');
  const __m128i kBs = _mm_set1_epi8('\\');
  const __m128i kSp1 = _mm_set1_epi8(0x21);
  const __m128i kDot = _mm_set1_epi8('.');
  const __m128i kElo = _mm_set1_epi8('e');
  const __m128i kEhi = _mm_set1_epi8('E');
  const __m128i kMin = _mm_set1_epi8('-');
  const __m128i kZero = _mm_set1_epi8('0');
  const __m128i kDigLo = _mm_set1_epi8('0' - 1);
  const __m128i kDigHi = _mm_set1_epi8('9' + 1);
  const char* simd_resume_at = begin;
#endif

  while (p < end) {
#if RFL_JSON_RAW_HAS_SSE2
    // Fast 16-byte SIMD skip over clean compact RFC 8259 spans (zero branches
    // per token). Stops whenever a chunk contains a backslash, outside-string
    // whitespace/non-ASCII, float `.` or digit-preceded `e`/`E`, or `-0`.
    if (p >= simd_resume_at && end - p >= 16) {
      bool in_str = false;
      bool prev_digit = false;
      bool prev_minus = false;
      const char* const simd_start = p;
      while (end - p >= 16) {
        const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
        const std::uint32_t bs_m =
            static_cast<std::uint32_t>(_mm_movemask_epi8(_mm_cmpeq_epi8(v, kBs)));
        if (bs_m != 0U) break;
        const std::uint32_t q_m =
            static_cast<std::uint32_t>(_mm_movemask_epi8(_mm_cmpeq_epi8(v, kQ)));
        const std::uint32_t in_m =
            prefix_xor_u16(q_m) ^ (in_str ? 0xFFFFU : 0U);
        const std::uint32_t out_m = ~(in_m | q_m) & 0xFFFFU;
        const std::uint32_t ws_m =
            out_m &
            static_cast<std::uint32_t>(_mm_movemask_epi8(_mm_cmpgt_epi8(kSp1, v)));
        const std::uint32_t dot_m =
            out_m &
            static_cast<std::uint32_t>(_mm_movemask_epi8(_mm_cmpeq_epi8(v, kDot)));
        const std::uint32_t e_m =
            out_m & static_cast<std::uint32_t>(_mm_movemask_epi8(
                        _mm_or_si128(_mm_cmpeq_epi8(v, kElo),
                                     _mm_cmpeq_epi8(v, kEhi))));
        const std::uint32_t dig_m =
            out_m & static_cast<std::uint32_t>(_mm_movemask_epi8(
                        _mm_and_si128(_mm_cmpgt_epi8(v, kDigLo),
                                      _mm_cmpgt_epi8(kDigHi, v))));
        const std::uint32_t exp_m =
            e_m & ((dig_m << 1) | (prev_digit ? 1U : 0U));
        const std::uint32_t min_m =
            out_m &
            static_cast<std::uint32_t>(_mm_movemask_epi8(_mm_cmpeq_epi8(v, kMin)));
        const std::uint32_t zero_m =
            out_m & static_cast<std::uint32_t>(
                        _mm_movemask_epi8(_mm_cmpeq_epi8(v, kZero)));
        const std::uint32_t neg0_m =
            (min_m & (zero_m >> 1)) | (prev_minus ? (zero_m & 1U) : 0U);
        if ((ws_m | dot_m | exp_m | neg0_m) != 0U) break;
        in_str = ((in_m >> 15) & 1U) != 0U;
        prev_digit = ((dig_m >> 15) & 1U) != 0U;
        prev_minus = ((min_m >> 15) & 1U) != 0U;
        p += 16;
      }
      if (in_str) {
        if (!scan_string_interior()) return false;
        simd_resume_at = p;
        continue;
      }
      simd_resume_at = (end - p >= 16) ? (p + 16) : end;
      if (p > simd_start && p < end && is_token_cont_byte(p[-1])) {
        while (p > simd_start && is_token_cont_byte(p[-1])) --p;
      }
      if (p >= end) break;
    }
#endif
    const char c = *p;
    if (c == '"') {
      ++p;
      if (!scan_string_interior()) return false;
      continue;
    }
    if (c == '{' || c == '}' || c == '[' || c == ']' || c == ':' || c == ',') {
      ++p;
      continue;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
      const char* const num_start = p;
      if (c == '-') ++p;
      if (p >= end) return false;
      const char* const int_beg = p;
      if (*p == '0') {
        ++p;
      } else if (*p >= '1' && *p <= '9') {
        ++p;
        while (p < end && *p >= '0' && *p <= '9') ++p;
      } else {
        return false;
      }
      const std::size_t int_len = static_cast<std::size_t>(p - int_beg);
      bool is_float = false;
      const char* frac_beg = nullptr;
      std::size_t frac_len = 0U;
      if (p < end && *p == '.') {
        is_float = true;
        ++p;
        if (p >= end || *p < '0' || *p > '9') return false;
        frac_beg = p;
        while (p < end && *p >= '0' && *p <= '9') ++p;
        frac_len = static_cast<std::size_t>(p - frac_beg);
      }
      bool has_exp = false;
      if (p < end && (*p == 'e' || *p == 'E')) {
        is_float = true;
        has_exp = true;
        ++p;
        if (p < end && (*p == '+' || *p == '-')) ++p;
        if (p >= end || *p < '0' || *p > '9') return false;
        while (p < end && *p >= '0' && *p <= '9') ++p;
      }
      const std::string_view num_sv(num_start,
                                    static_cast<std::size_t>(p - num_start));
      if (!is_float) {
        if (num_sv == "-0") {
          flush_to(num_start);
          _out.push_back('0');
          span_start = p;
        }
        continue;
      }
      if constexpr (sizeof(double) == 8U &&
                    std::numeric_limits<double>::is_iec559) {
        if (!has_exp &&
            is_canonical_short_fixed_decimal(int_beg, int_len, frac_beg,
                                             frac_len)) [[likely]] {
          continue;
        }
      }
      char fbuf[64];
      std::string_view canon;
      if (!canonicalize_float_token(num_sv, fbuf, canon)) return false;
      if (canon != num_sv) {
        flush_to(num_start);
        _out.append(canon.data(), canon.size());
        span_start = p;
      }
      continue;
    }
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
      flush_to(p);
      do {
        ++p;
      } while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'));
      span_start = p;
      continue;
    }
    if (c == 't' && static_cast<std::size_t>(end - p) >= 4U &&
        std::memcmp(p, "true", 4U) == 0) {
      p += 4;
      continue;
    }
    if (c == 'f' && static_cast<std::size_t>(end - p) >= 5U &&
        std::memcmp(p, "false", 5U) == 0) {
      p += 5;
      continue;
    }
    if (c == 'n' && static_cast<std::size_t>(end - p) >= 4U &&
        std::memcmp(p, "null", 4U) == 0) {
      p += 4;
      continue;
    }
    return false;
  }

  if (materialized && end > span_start) {
    _out.append(span_start, static_cast<std::size_t>(end - span_start));
  }
  _materialized = materialized;
  return !materialized || !_out.empty();
}

/// Iterative zero-DOM canonicalizer projecting a Pass-1-validated
/// `rfl::json::detail::Token` directly into `rfl::json::Writer` via
/// `ObjectCursor` / `ArrayCursor` + `Token::string()`, reusing `Scanner.cpp`'s
/// UTF-8/surrogate decoder and `Writer.cpp`'s canonical string escaper.
bool canonicalize_token_to_writer(const detail::Token& _root,
                                  std::string& _out) {
  struct Frame {
    bool is_object = false;
    std::optional<detail::ObjectCursor> obj_cur;
    std::optional<detail::ArrayCursor> arr_cur;
    Writer::OutputObjectType w_obj{};
    Writer::OutputArrayType w_arr{};

    Frame(const detail::Token& _tok, Writer::OutputObjectType _wo)
        : is_object(true), obj_cur(_tok), w_obj(_wo) {}
    Frame(const detail::Token& _tok, Writer::OutputArrayType _wa)
        : is_object(false), arr_cur(_tok), w_arr(_wa) {}
  };

  Writer w(write_default);
  std::vector<Frame> stack;
  stack.reserve(32U);

  auto emit_scalar = [&](const detail::Token& _tok,
                         const std::string_view* _key) -> bool {
    if (_tok.bytes.empty()) return false;
    auto write_raw_num = [&](const std::string_view _sv) {
      if (stack.empty()) {
        w.raw_json_as_root(_sv);
      } else if (stack.back().is_object) {
        w.add_raw_json_to_object(*_key, _sv, &stack.back().w_obj);
      } else {
        w.add_raw_json_to_array(_sv, &stack.back().w_arr);
      }
    };

    const char c = _tok.bytes.front();
    if (c == '"') {
      auto emit_sv = [&](const std::string_view _sv) {
        if (stack.empty()) {
          w.value_as_root(_sv);
        } else if (stack.back().is_object) {
          w.add_value_to_object(*_key, _sv, &stack.back().w_obj);
        } else {
          w.add_value_to_array(_sv, &stack.back().w_arr);
        }
      };
      std::string_view clean_sv;
      if (_tok.try_clean_string_view(clean_sv)) [[likely]] {
        emit_sv(clean_sv);
        return true;
      }
      auto s = _tok.string();
      if (!s) return false;
      emit_sv(*s);
      return true;
    }
    if (c == 't' && _tok.bytes == "true") {
      if (stack.empty()) {
        w.value_as_root(true);
      } else if (stack.back().is_object) {
        w.add_value_to_object(*_key, true, &stack.back().w_obj);
      } else {
        w.add_value_to_array(true, &stack.back().w_arr);
      }
      return true;
    }
    if (c == 'f' && _tok.bytes == "false") {
      if (stack.empty()) {
        w.value_as_root(false);
      } else if (stack.back().is_object) {
        w.add_value_to_object(*_key, false, &stack.back().w_obj);
      } else {
        w.add_value_to_array(false, &stack.back().w_arr);
      }
      return true;
    }
    if (c == 'n' && _tok.bytes == "null") {
      if (stack.empty()) {
        w.null_as_root();
      } else if (stack.back().is_object) {
        w.add_null_to_object(*_key, &stack.back().w_obj);
      } else {
        w.add_null_to_array(&stack.back().w_arr);
      }
      return true;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
      const std::size_t dig_pos = (c == '-') ? 1U : 0U;
      if (dig_pos >= _tok.bytes.size() || _tok.bytes[dig_pos] < '0' ||
          _tok.bytes[dig_pos] > '9') {
        // Strictly reject `-Infinity` / `-NaN` in Raw.
        return false;
      }
      const bool is_float =
          _tok.bytes.find_first_of(".eE") != std::string_view::npos;
      if (!is_float) {
        if (_tok.bytes == "-0") {
          write_raw_num("0");
        } else {
          write_raw_num(_tok.bytes);
        }
        return true;
      }
      char fbuf[64];
      std::string_view canon;
      if (!canonicalize_float_token(_tok.bytes, fbuf, canon)) return false;
      write_raw_num(canon);
      return true;
    }
    // Strictly reject non-standard literals (`NaN`, `Infinity`, `+...`).
    return false;
  };

  auto push_value = [&](const detail::Token& _tok,
                        const std::string_view* _key) -> bool {
    if (_tok.is_object()) {
      Writer::OutputObjectType wo{};
      if (stack.empty()) {
        wo = w.object_as_root(_tok.count);
      } else if (stack.back().is_object) {
        wo = w.add_object_to_object(*_key, _tok.count, &stack.back().w_obj);
      } else {
        wo = w.add_object_to_array(_tok.count, &stack.back().w_arr);
      }
      stack.emplace_back(_tok, wo);
      return true;
    }
    if (_tok.is_array()) {
      Writer::OutputArrayType wa{};
      if (stack.empty()) {
        wa = w.array_as_root(_tok.count);
      } else if (stack.back().is_object) {
        wa = w.add_array_to_object(*_key, _tok.count, &stack.back().w_obj);
      } else {
        wa = w.add_array_to_array(_tok.count, &stack.back().w_arr);
      }
      stack.emplace_back(_tok, wa);
      return true;
    }
    return emit_scalar(_tok, _key);
  };

  if (!push_value(_root, nullptr)) return false;

  while (!stack.empty()) {
    auto& top = stack.back();
    if (top.is_object) {
      std::string_view key;
      detail::Token val;
      if (top.obj_cur->next(key, val)) {
        if (!push_value(val, &key)) return false;
      } else {
        w.end_object(&top.w_obj);
        stack.pop_back();
      }
    } else {
      detail::Token item;
      if (top.arr_cur->next(item)) {
        if (!push_value(item, nullptr)) return false;
      } else {
        w.end_array(&top.w_arr);
        stack.pop_back();
      }
    }
  }

  _out = std::move(w).finish();
  return true;
}

Result<Raw> canonicalize_scanned_token(const Reader::InputVarType& _tok) {
  if ((_tok.flags.raw() & ~allow_bom.raw()) == read_default.raw()) [[likely]] {
    std::string canonical;
    bool materialized = false;
    if (canonicalize_default_scanned(_tok.bytes, canonical, materialized))
        [[likely]] {
      if (!materialized) {
        return Raw::from_trusted_string(std::string(_tok.bytes));
      }
      return Raw::from_trusted_string(std::move(canonical));
    }
    return error(
        "Could not serialize JSON value into rfl::json::Raw: invalid RFC 8259 "
        "JSON.");
  }
  std::string canonical;
  if (!canonicalize_token_to_writer(_tok, canonical)) {
    return error(
        "Could not serialize JSON value into rfl::json::Raw: invalid RFC 8259 "
        "JSON.");
  }
  return Raw::from_trusted_string(std::move(canonical));
}

}  // namespace

Result<Raw> Raw::from_string(const std::string_view _str) {
  if (_str.empty()) {
    return error("Invalid raw JSON: input is empty.");
  }
  detail::BoundaryBuf bounds;
  auto parsed = detail::scan_with_depth(_str, bounds, read_default, kMaxRawDepth);
  if (!parsed) {
    return error("Invalid raw JSON: " + parsed.error().what());
  }
  return Raw(std::string(_str));
}

Result<Raw> Raw::from_json_obj(const Reader::InputVarType& _var) {
  if (_var.bytes.empty()) {
    return error("Cannot construct rfl::json::Raw from null JSON value.");
  }
  // SIMP-133: Trust scanner-produced Tokens directly (zero redundant Pass-1
  // rescan on valid flat root objects/arrays), and ALWAYS validate manually
  // constructed public Tokens (`!_var.scanned`) via scan_with_depth.
  if (_var.scanned) [[likely]] {
    return canonicalize_scanned_token(_var);
  }
  detail::BoundaryBuf bounds;
  auto parsed =
      detail::scan_with_depth(_var.bytes, bounds, _var.flags, kMaxRawDepth);
  if (!parsed) {
    return error(
        "Could not serialize JSON value into rfl::json::Raw: invalid RFC "
        "8259 JSON.");
  }
  return canonicalize_scanned_token(*parsed);
}

Result<Generic> Raw::to_generic() const {
  if (value_.empty()) {
    return Generic();
  }
  return rfl::json::read<Generic>(value_);
}

Result<Raw> Raw::from_generic(const Generic& _g) {
#if RFL_HAS_EXCEPTIONS
  try {
#endif
    return Raw(rfl::json::write(_g));
#if RFL_HAS_EXCEPTIONS
  } catch (const std::exception& _e) {
    return error(
        std::string("Could not serialize rfl::Generic into rfl::json::Raw: ") +
        _e.what());
  } catch (...) {
    return error("Could not serialize rfl::Generic into rfl::json::Raw.");
  }
#endif
}

}  // namespace rfl::json
#undef RFL_JSON_RAW_HAS_SSE2
