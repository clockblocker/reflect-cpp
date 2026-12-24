#include <charconv>
#include <cmath>
#include <cstdint>

#include "rfl/internal/always_inline.hpp"
#include "rfl/json/Reader.hpp"
#include "rfl/json/internal/DirectJsonUtf8.hpp"

namespace rfl::json::detail {
namespace {
RFL_ALWAYS_INLINE int hex_digit_val(const unsigned char _c) noexcept {
  if (_c >= '0' && _c <= '9') return _c - '0';
  if (_c >= 'a' && _c <= 'f') return _c - 'a' + 10;
  if (_c >= 'A' && _c <= 'F') return _c - 'A' + 10;
  return -1;
}

RFL_ALWAYS_INLINE bool parse_hex4(const char* _p, const char* const _end,
                                  std::uint32_t& _out) noexcept {
  if (static_cast<std::size_t>(_end - _p) < 4) return false;
  const int d0 = hex_digit_val(static_cast<unsigned char>(_p[0]));
  const int d1 = hex_digit_val(static_cast<unsigned char>(_p[1]));
  const int d2 = hex_digit_val(static_cast<unsigned char>(_p[2]));
  const int d3 = hex_digit_val(static_cast<unsigned char>(_p[3]));
  if ((d0 | d1 | d2 | d3) < 0) return false;
  _out = (static_cast<std::uint32_t>(d0) << 12) |
         (static_cast<std::uint32_t>(d1) << 8) |
         (static_cast<std::uint32_t>(d2) << 4) | static_cast<std::uint32_t>(d3);
  return true;
}

/// Parses 4 hex digits + optional UTF-16 low surrogate pair after `\u`,
/// advancing `p` and storing the decoded Unicode scalar value in `_cp`.
bool parse_json_unicode_escape(const char*& p, const char* const _end,
                               std::uint32_t& _cp) noexcept {
  if (!parse_hex4(p, _end, _cp)) return false;
  p += 4;
  if (_cp >= 0xD800U && _cp <= 0xDBFFU) {
    if (static_cast<std::size_t>(_end - p) < 6 || p[0] != '\\' || p[1] != 'u') {
      return false;
    }
    std::uint32_t lo = 0;
    if (!parse_hex4(p + 2, _end, lo) || lo < 0xDC00U || lo > 0xDFFFU) {
      return false;
    }
    p += 6;
    _cp = 0x10000U + (((_cp - 0xD800U) << 10) | (lo - 0xDC00U));
  } else if (_cp >= 0xDC00U && _cp <= 0xDFFFU) {
    return false;
  }
  return true;
}

void append_scalar(std::string& out, std::uint32_t cp) {
  if (cp < 128) {
    out += static_cast<char>(cp);
    return;
  }
  const int shift = cp < 0x800 ? 6 : (cp < 0x10000 ? 12 : 18);
  const unsigned lead = shift == 6 ? 0xc0 : (shift == 12 ? 0xe0 : 0xf0);
  out += static_cast<char>(lead | (cp >> shift));
  for (int i = shift - 6; i >= 0; i -= 6)
    out += static_cast<char>(0x80 | ((cp >> i) & 63));
}

struct Scanner {
  const char* p;
  const char* end;
  char expected_close = 0;

  void ws() {
    while (p != end && (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r'))
      ++p;
  }
  bool take(char c) {
    if (p == end || *p != c) return false;
    ++p;
    return true;
  }
  bool digits() {
    const auto start = p;
    while (p != end && *p >= '0' && *p <= '9') ++p;
    return p != start;
  }
  bool literal(std::string_view text) {
    if (!std::string_view(p, end).starts_with(text)) return false;
    p += text.size();
    return true;
  }
  bool quoted(std::string* out = nullptr, std::string_view* key = nullptr) {
    if (!take('"')) return false;
    if (out) out->clear();
    bool escaped = false;
    for (;;) {
      const auto begin = p;
      const auto scan = internal::utf8_simd::scan_json_str_utf8_fused(p, end);
      if (!scan.valid || scan.stop == end) return false;
      p = scan.stop;
      if (key && !escaped && *p == '"') {
        *key = {begin, p};
        ++p;
        return true;
      }
      if (out) out->append(begin, p);
      if (take('"')) {
        if (key) *key = *out;
        return true;
      }
      if (!take('\\') || p == end) return false;
      escaped = true;
      const char c = *p++;
      if (c == 'u') {
        std::uint32_t cp;
        if (!parse_json_unicode_escape(p, end, cp)) return false;
        if (out) append_scalar(*out, cp);
      } else {
        constexpr std::string_view codes = "\"\\/bfnrt";
        constexpr std::string_view chars = "\"\\/\b\f\n\r\t";
        const auto i = codes.find(c);
        if (i == codes.npos) return false;
        if (out) *out += chars[i];
      }
    }
  }
  bool scalar() {
    if (p == end) return false;
    switch (*p) {
      case '"':
        return quoted();
      case 'n':
        return literal("null");
      case 't':
        return literal("true");
      case 'f':
        return literal("false");
      default:
        take('-');
        if (!take('0') && !digits()) return false;
        if (take('.') && !digits()) return false;
        if (take('e') || take('E')) {
          if (!take('+')) take('-');
          return digits();
        }
        return true;
    }
  }

  // RFC 8259 grammar only. Duplicate and unknown names are intentionally
  // invisible here. The executor receives the original input order.
  bool value(std::vector<Boundary>& bounds, size_t depth, size_t& count) {
    const bool object = take('{');
    if (!object && !take('[')) return scalar();
    if (depth >= 256) return false;
    const auto at = bounds.size();
    if (depth) bounds.emplace_back();
    ws();
    const char close = object ? '}' : ']';
    if (!take(close)) {
      do {
        ws();
        if (object) {
          if (!quoted()) return false;
          ws();
          if (!take(':')) return false;
          ws();
        }
        size_t nested = 0;
        if (!value(bounds, depth + 1, nested)) return false;
        ++count;
        ws();
      } while (take(','));
      if (!take(close)) {
        expected_close = close;
        return false;
      }
    }
    if (depth) bounds[at] = {p, count, bounds.size() - at};
    return true;
  }

  void item(Token& rest, Token& token) {
    ws();
    const auto start = p;
    token = {};
    if (*p == '[' || *p == '{') {
      const auto& b = *rest.children;
      token.children = rest.children + 1;
      token.count = b.count;
      rest.children += b.subtree;
      p = b.end;
    } else {
      scalar();
    }
    token.bytes = {start, p};
    ws();
    take(',');
    rest.bytes = {p, end};
    --rest.count;
  }
};
}  // namespace

Result<Token> scan(std::string_view bytes, std::vector<Boundary>& bounds) {
  if (bytes.empty()) return error("Could not parse document: empty input.");
  Scanner s{bytes.data(), bytes.data() + bytes.size()};
  s.ws();
  const auto start = s.p;
  size_t count = 0;
  if (s.value(bounds, 0, count)) {
    const auto stop = s.p;
    s.ws();
    if (s.p == s.end) return Token{{start, stop}, bounds.data(), count};
  }
  if (s.expected_close)
    return error(std::string("Could not parse document: unexpected character, "
                             "expected ',' or '") +
                 s.expected_close + "'");
  return error("Could not parse document: invalid JSON at byte " +
               std::to_string(s.p - bytes.data()) + ".");
}

bool ArrayCursor::next(Token& token) {
  if (!rest.count) return false;
  Scanner s{rest.bytes.data(), rest.bytes.data() + rest.bytes.size()};
  s.item(rest, token);
  return true;
}

bool ObjectCursor::next(std::string_view& key, Token& token) {
  if (!rest.count) return false;
  Scanner s{rest.bytes.data(), rest.bytes.data() + rest.bytes.size()};
  s.ws();
  s.quoted(&scratch, &key);
  s.ws();
  s.take(':');
  s.item(rest, token);
  return true;
}

Result<std::string> Token::string() const {
  std::string result;
  Scanner s{bytes.data(), bytes.data() + bytes.size()};
  if (!s.quoted(&result)) return error("Could not cast to string.");
  return result;
}
Result<bool> Token::boolean() const {
  if (bytes == "true") return true;
  if (bytes == "false") return false;
  return error("Could not cast to boolean.");
}
Result<parsing::Integer> Token::integer() const {
  const bool negative = bytes.starts_with('-');
  std::uint64_t magnitude;
  const auto end = bytes.data() + bytes.size();
  const auto [ptr, ec] =
      std::from_chars(bytes.data() + negative, end, magnitude);
  if (ptr != end || ec == std::errc::invalid_argument)
    return error("Could not cast to int.");
  if (ec != std::errc{})
    return error("Integer is out of range for the target type.");
  return parsing::Integer{magnitude, negative && magnitude != 0};
}
Result<double> Token::real() const {
  double n;
  const auto end = bytes.data() + bytes.size();
  const auto [ptr, ec] = std::from_chars(bytes.data(), end, n);
  if (ptr != end || ec != std::errc{} || !std::isfinite(n))
    return error("Could not cast to double.");
  return n;
}
}  // namespace rfl::json::detail
