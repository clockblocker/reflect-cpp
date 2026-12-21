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

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rfl/internal/exceptions.hpp"
#include "rfl/json/internal/DirectGeneric.hpp"
#include "rfl/json/internal/DirectJsonBuf.hpp"
#define RFL_JSON_DIAG_IMPL_ONLY
#include "rfl/json/internal/DirectJsonDiag.hpp"
#undef RFL_JSON_DIAG_IMPL_ONLY
#include "rfl/json/internal/DirectJsonPrimitives.hpp"
#include "rfl/json/internal/JsonDom.hpp"

namespace rfl::json {

namespace internal {

namespace {

inline constexpr int kMaxRawFastDepth = 1024;

const char* scan_raw_canonical_string(const char* p,
                                      const char* const _end) noexcept {
  if (p >= _end || *p != '"') return nullptr;
  ++p;
  while (p < _end) {
    p = find_json_str_special(p, _end);
    if (p >= _end) return nullptr;
    if (*p == '"') return p + 1;
    if (*p == '\\') {
      ++p;
      if (p >= _end) return nullptr;
      switch (*p) {
        case '"':
        case '\\':
        case 'b':
        case 'f':
        case 'n':
        case 'r':
        case 't':
          ++p;
          continue;
        default:
          // `\/` and `\uXXXX` are canonicalized by `read_raw_json_slow`.
          return nullptr;
      }
    }
    // Control (< 0x20) or non-ASCII (>= 0x80): validate UTF-8 in slow path.
    return nullptr;
  }
  return nullptr;
}

const char* scan_raw_canonical_fast(const char* p, const char* const _end,
                                    const int _depth) noexcept {
  if (p >= _end || _depth >= kMaxRawFastDepth) return nullptr;
  const char c = *p;
  if (c == '"') {
    return scan_raw_canonical_string(p, _end);
  }
  if (c == '{') {
    ++p;
    if (p < _end && *p == '}') return p + 1;
    while (p < _end) {
      p = scan_raw_canonical_string(p, _end);
      if (!p || p >= _end || *p != ':') return nullptr;
      p = scan_raw_canonical_fast(p + 1, _end, _depth + 1);
      if (!p || p >= _end) return nullptr;
      if (*p == ',') {
        ++p;
        continue;
      }
      return *p == '}' ? p + 1 : nullptr;
    }
    return nullptr;
  }
  if (c == '[') {
    ++p;
    if (p < _end && *p == ']') return p + 1;
    while (p < _end) {
      p = scan_raw_canonical_fast(p, _end, _depth + 1);
      if (!p || p >= _end) return nullptr;
      if (*p == ',') {
        ++p;
        continue;
      }
      return *p == ']' ? p + 1 : nullptr;
    }
    return nullptr;
  }
  if ((c >= '0' && c <= '9') || c == '-') {
    const char* q = p;
    const bool neg = (*q == '-');
    if (neg) {
      ++q;
      if (q >= _end) return nullptr;
    }
    if (*q == '0') {
      if (neg) return nullptr;  // `-0` canonicalized by `read_raw_json_slow`
      ++q;
      if (q < _end && *q >= '0' && *q <= '9') return nullptr;
    } else if (*q >= '1' && *q <= '9') {
      const char* const digits = q++;
      while (q < _end && *q >= '0' && *q <= '9') ++q;
      if (static_cast<std::size_t>(q - digits) > 300U) return nullptr;
    } else {
      return nullptr;
    }
    if (q < _end && (*q == '.' || *q == 'e' || *q == 'E')) return nullptr;
    return q;
  }
  if (c == 't') {
    return (static_cast<std::size_t>(_end - p) >= 4 &&
            std::memcmp(p, "true", 4) == 0)
               ? p + 4
               : nullptr;
  }
  if (c == 'f') {
    return (static_cast<std::size_t>(_end - p) >= 5 &&
            std::memcmp(p, "false", 5) == 0)
               ? p + 5
               : nullptr;
  }
  if (c == 'n') {
    return (static_cast<std::size_t>(_end - p) >= 4 &&
            std::memcmp(p, "null", 4) == 0)
               ? p + 4
               : nullptr;
  }
  return nullptr;
}

}  // namespace

RFL_API const char* read_raw_json_slow(const char* p, const char* const _end,
                                       std::string& _out);

RFL_API const char* read_raw_json_fast(const char* const _p,
                                       const char* const _end,
                                       const int _depth, std::string& _out) {
  if (const char* const q = scan_raw_canonical_fast(_p, _end, _depth))
      [[likely]] {
    _out.assign(_p, static_cast<std::size_t>(q - _p));
    return q;
  }
  return read_raw_json_slow(_p, _end, _out);
}

RFL_API const char* read_raw_json_slow(const char* p, const char* const _end,
                                       std::string& _out) {
  if (!p || p >= _end) return nullptr;
  DirectJsonBuf buf;
  buf.allow_inf_and_nan = false;

  // 0 = array, 1 = object
  constexpr std::size_t kMaxRawDepth = 1024U;
  std::vector<std::uint8_t> stack;
  stack.reserve(32);
  std::string str_tmp;

  auto emit_string = [&](const char* _sp) -> const char* {
    const char* const nxt = scan_string_into_fast(_sp, _end, str_tmp);
    if (!nxt) return nullptr;
    buf.write_string(str_tmp.data(), str_tmp.size());
    return nxt;
  };

  auto emit_key_colon = [&]() -> bool {
    if (p >= _end || *p != '"') return false;
    p = emit_string(p);
    if (!p) return false;
    p = skip_ws_fast(p, _end);
    if (p >= _end || *p != ':') return false;
    buf.put(':');
    p = skip_ws_fast(p + 1, _end);
    return true;
  };

  for (;;) {
    if (p >= _end) return nullptr;
    const char c = *p;
    if (c == '{') {
      buf.put('{');
      p = skip_ws_fast(p + 1, _end);
      if (p >= _end) return nullptr;
      if (*p == '}') {
        buf.put('}');
        ++p;
      } else {
        if (stack.size() >= kMaxRawDepth) return nullptr;
        stack.push_back(1U);
        if (!emit_key_colon()) return nullptr;
        continue;
      }
    } else if (c == '[') {
      buf.put('[');
      p = skip_ws_fast(p + 1, _end);
      if (p >= _end) return nullptr;
      if (*p == ']') {
        buf.put(']');
        ++p;
      } else {
        if (stack.size() >= kMaxRawDepth) return nullptr;
        stack.push_back(0U);
        continue;
      }
    } else if (c == '"') {
      p = emit_string(p);
      if (!p) return nullptr;
    } else if (c == 't') {
      if (static_cast<std::size_t>(_end - p) < 4U ||
          std::memcmp(p, "true", 4U) != 0) {
        return nullptr;
      }
      buf.append("true", 4U);
      p += 4;
    } else if (c == 'f') {
      if (static_cast<std::size_t>(_end - p) < 5U ||
          std::memcmp(p, "false", 5U) != 0) {
        return nullptr;
      }
      buf.append("false", 5U);
      p += 5;
    } else if (c == 'n') {
      if (static_cast<std::size_t>(_end - p) < 4U ||
          std::memcmp(p, "null", 4U) != 0) {
        return nullptr;
      }
      buf.append("null", 4U);
      p += 4;
    } else if ((c >= '0' && c <= '9') || c == '-') {
      const char* const num_start = p;
      const bool neg = (*p == '-');
      const char* q = p + (neg ? 1 : 0);
      if (q >= _end) return nullptr;
      bool is_float = false;
      bool is_neg_zero = false;
      if (*q == '0') {
        ++q;
        if (q < _end && *q >= '0' && *q <= '9') return nullptr;
        if (q < _end && (*q == '.' || *q == 'e' || *q == 'E')) {
          is_float = true;
        } else if (neg) {
          is_neg_zero = true;
        }
      } else if (*q >= '1' && *q <= '9') {
        const char* const digits = q++;
        while (q < _end && *q >= '0' && *q <= '9') ++q;
        if (static_cast<std::size_t>(q - digits) > 300U ||
            (q < _end && (*q == '.' || *q == 'e' || *q == 'E'))) {
          is_float = true;
        }
      } else {
        // Non-digit after `-` (e.g. `-Infinity`): strictly rejected in Raw.
        return nullptr;
      }
      if (is_float) {
        double dv = 0.0;
        const char* const nxt = scan_f64_hot(num_start, _end, dv);
        if (!nxt || !std::isfinite(dv)) return nullptr;
        buf.write_double(dv);
        p = nxt;
      } else if (is_neg_zero) {
        buf.put('0');
        p = q;
      } else {
        buf.append(num_start, static_cast<std::size_t>(q - num_start));
        p = q;
      }
    } else {
      // Unexpected token (including non-standard `NaN`/`Infinity` even when
      // allow_inf_and_nan is enabled): strictly rejected in Raw.
      return nullptr;
    }

    while (!stack.empty()) {
      p = skip_ws_fast(p, _end);
      if (p >= _end) return nullptr;
      if (stack.back() == 1U) {
        if (*p == '}') {
          buf.put('}');
          ++p;
          stack.pop_back();
          continue;
        }
        if (*p != ',') return nullptr;
        buf.put(',');
        p = skip_ws_fast(p + 1, _end);
        if (!emit_key_colon()) return nullptr;
        break;
      } else {
        if (*p == ']') {
          buf.put(']');
          ++p;
          stack.pop_back();
          continue;
        }
        if (*p != ',') return nullptr;
        buf.put(',');
        p = skip_ws_fast(p + 1, _end);
        break;
      }
    }
    if (stack.empty()) {
      buf.to_string_into(_out);
      return p;
    }
  }
}

RFL_API RFL_COLD const char* diag_raw_cold(const char* _p, const char* _end,
                                           DirectDiagCtx&, const int _depth,
                                           std::optional<Error>& _err_out) {
  if (_depth < 1024) {
    std::string tmp;
    if (const char* const nxt = read_raw_json_slow(_p, _end, tmp)) {
      return nxt;
    }
  }
  _err_out.emplace(Error(
      "Could not serialize JSON value into rfl::json::Raw: invalid RFC 8259 "
      "JSON."));
  return skip_json_value_cold(_p, _end, _depth);
}

}  // namespace internal

Result<Raw> Raw::from_string(const std::string_view _str) {
  if (_str.empty()) {
    return error("Invalid raw JSON: input is empty.");
  }
  std::string err_msg;
  if (!internal::validate_json_syntax_cold(_str, err_msg, 0)) {
    return error("Invalid raw JSON: " + err_msg);
  }
  return Raw(std::string(_str));
}

Result<Raw> Raw::from_json_obj(const Reader::InputVarType& _var) {
  if (!_var.val_) {
    return error("Cannot construct rfl::json::Raw from null JSON value.");
  }
#if RFL_HAS_EXCEPTIONS
  try {
#endif
    return Raw(internal::write_dom_node_to_string(_var.val_, 0));
#if RFL_HAS_EXCEPTIONS
  } catch (const std::exception& _e) {
    return error(
        std::string("Could not serialize JSON value into rfl::json::Raw: ") +
        _e.what());
  } catch (...) {
    return error("Could not serialize JSON value into rfl::json::Raw.");
  }
#endif
}

Result<Generic> Raw::to_generic() const {
  if (value_.empty()) {
    return Generic();
  }
  return internal::read_generic_direct_result(value_, 0);
}

Result<Raw> Raw::from_generic(const Generic& _g) noexcept {
#if RFL_HAS_EXCEPTIONS
  try {
#endif
    return Raw(internal::write_generic_direct_str(_g));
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
