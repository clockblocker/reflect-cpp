#ifndef RFL_JSON_WRITER_HPP_
#define RFL_JSON_WRITER_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iosfwd>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#if (defined(__SSE2__) || defined(_M_AMD64) || defined(_M_X64) || \
     (defined(_M_IX86_FP) && _M_IX86_FP >= 2)) &&                 \
    !defined(_M_ARM64EC)
#include <emmintrin.h>
#define RFL_JSON_WRITER_HAS_SSE2 1
#else
#define RFL_JSON_WRITER_HAS_SSE2 0
#endif

#include "../Bytestring.hpp"
#include "../Vectorstring.hpp"
#include "../common.hpp"
#include "../internal/CleanAsciiStringView.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "Flags.hpp"

namespace rfl::json {

namespace detail {

/// Strictly validates and decodes a single multi-byte UTF-8 sequence per
/// RFC 3629 (rejecting overlong encodings, UTF-16 surrogates U+D800..U+DFFF,
/// code points > U+10FFFF, stray continuations, and truncated sequences).
/// Returns sequence length (2..4) on success, or 0 on invalid UTF-8.
constexpr std::size_t decode_utf8_strict(const char* const _p,
                                         const std::size_t _rem,
                                         std::uint32_t& _cp) noexcept {
  const auto b0 = static_cast<unsigned char>(_p[0]);
  if (b0 >= 0xC2U && b0 <= 0xDFU) {
    if (_rem < 2U) return 0U;
    const auto b1 = static_cast<unsigned char>(_p[1]);
    if ((b1 & 0xC0U) != 0x80U) return 0U;
    _cp = (static_cast<std::uint32_t>(b0 & 0x1FU) << 6) |
          static_cast<std::uint32_t>(b1 & 0x3FU);
    return 2U;
  }
  if (b0 >= 0xE0U && b0 <= 0xEFU) {
    if (_rem < 3U) return 0U;
    const auto b1 = static_cast<unsigned char>(_p[1]);
    const auto b2 = static_cast<unsigned char>(_p[2]);
    if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U) return 0U;
    if (b0 == 0xE0U && b1 < 0xA0U) return 0U;
    if (b0 == 0xEDU && b1 >= 0xA0U) return 0U;
    _cp = (static_cast<std::uint32_t>(b0 & 0x0FU) << 12) |
          (static_cast<std::uint32_t>(b1 & 0x3FU) << 6) |
          static_cast<std::uint32_t>(b2 & 0x3FU);
    return 3U;
  }
  if (b0 >= 0xF0U && b0 <= 0xF4U) {
    if (_rem < 4U) return 0U;
    const auto b1 = static_cast<unsigned char>(_p[1]);
    const auto b2 = static_cast<unsigned char>(_p[2]);
    const auto b3 = static_cast<unsigned char>(_p[3]);
    if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U ||
        (b3 & 0xC0U) != 0x80U)
      return 0U;
    if (b0 == 0xF0U && b1 < 0x90U) return 0U;
    if (b0 == 0xF4U && b1 >= 0x90U) return 0U;
    _cp = (static_cast<std::uint32_t>(b0 & 0x07U) << 18) |
          (static_cast<std::uint32_t>(b1 & 0x3FU) << 12) |
          (static_cast<std::uint32_t>(b2 & 0x3FU) << 6) |
          static_cast<std::uint32_t>(b3 & 0x3FU);
    return 4U;
  }
  return 0U;
}

consteval bool is_valid_utf8(const std::string_view s) noexcept {
  std::size_t i = 0;
  while (i < s.size()) {
    const auto b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80U) {
      ++i;
      continue;
    }
    std::uint32_t cp = 0;
    const std::size_t step = decode_utf8_strict(s.data() + i, s.size() - i, cp);
    if (step == 0U) return false;
    i += step;
  }
  return true;
}

inline constexpr std::uint8_t kKeyHasSlash = 1U << 0;
inline constexpr std::uint8_t kKeyHasNonAscii = 1U << 1;
inline constexpr std::uint8_t kKeyInvalidUtf8 = 1U << 2;

consteval std::uint8_t prepared_key_escape_mask(
    const std::string_view s) noexcept {
  std::uint8_t mask = 0U;
  for (const char ch : s) {
    const auto c = static_cast<unsigned char>(ch);
    if (c == '/') mask |= kKeyHasSlash;
    if (c >= 0x80U) mask |= kKeyHasNonAscii;
  }
  return mask;
}

consteval std::size_t escaped_json_key_size(const std::string_view s) noexcept {
  // Leading ',"', escaped body, trailing '": ' (compact skips trailing space,
  // first field skips leading comma).
  std::size_t n = 5U;
  for (const char ch : s) {
    const auto c = static_cast<unsigned char>(ch);
    if (c == '"' || c == '\\' || c == '\b' || c == '\f' || c == '\n' ||
        c == '\r' || c == '\t') {
      n += 2U;
    } else if (c < 0x20U) {
      n += 6U;
    } else {
      n += 1U;
    }
  }
  return n;
}

template <rfl::internal::StringLiteral Name>
struct PreparedJsonKeyStorage {
  static constexpr std::string_view raw = Name.string_view();
  static constexpr bool utf8_ok = is_valid_utf8(raw);
  static constexpr std::uint8_t escape_mask = prepared_key_escape_mask(raw);
  static constexpr std::size_t size =
      utf8_ok ? escaped_json_key_size(raw) : std::size_t{0};

  static constexpr std::array<char, size> bytes = []() consteval {
    std::array<char, size> out{};
    if constexpr (utf8_ok) {
      constexpr char kHex[] = "0123456789ABCDEF";
      std::size_t pos = 0;
      out[pos++] = ',';
      out[pos++] = '"';
      for (const char ch : raw) {
        const auto c = static_cast<unsigned char>(ch);
        switch (c) {
          case '"':
            out[pos++] = '\\';
            out[pos++] = '"';
            break;
          case '\\':
            out[pos++] = '\\';
            out[pos++] = '\\';
            break;
          case '\b':
            out[pos++] = '\\';
            out[pos++] = 'b';
            break;
          case '\f':
            out[pos++] = '\\';
            out[pos++] = 'f';
            break;
          case '\n':
            out[pos++] = '\\';
            out[pos++] = 'n';
            break;
          case '\r':
            out[pos++] = '\\';
            out[pos++] = 'r';
            break;
          case '\t':
            out[pos++] = '\\';
            out[pos++] = 't';
            break;
          default:
            if (c < 0x20U) {
              out[pos++] = '\\';
              out[pos++] = 'u';
              out[pos++] = '0';
              out[pos++] = '0';
              out[pos++] = kHex[(c >> 4) & 0x0FU];
              out[pos++] = kHex[c & 0x0FU];
            } else {
              out[pos++] = ch;
            }
            break;
        }
      }
      out[pos++] = '"';
      out[pos++] = ':';
      out[pos++] = ' ';
    }
    return out;
  }();
};

/// Fast unsigned/signed 64-bit decimal formatters.
/// Caller MUST provide >= 20 bytes (`write_u64_fast`) / >= 21 bytes
/// (`write_i64_fast`) of writable buffer slack at `dst` (at least 2 bytes even
/// for single-digit values because the digit-pair LUT copies 2 bytes).
RFL_API char* write_u64_fast(char* dst, std::uint64_t v) noexcept;
RFL_API char* write_i64_fast(char* dst, std::int64_t v) noexcept;
RFL_API char* write_f64_fast(char* dst, double value) noexcept;

alignas(64) inline constexpr char kWriterDigits200[200] = {
    '0','0','0','1','0','2','0','3','0','4','0','5','0','6','0','7','0','8','0','9',
    '1','0','1','1','1','2','1','3','1','4','1','5','1','6','1','7','1','8','1','9',
    '2','0','2','1','2','2','2','3','2','4','2','5','2','6','2','7','2','8','2','9',
    '3','0','3','1','3','2','3','3','3','4','3','5','3','6','3','7','3','8','3','9',
    '4','0','4','1','4','2','4','3','4','4','4','5','4','6','4','7','4','8','4','9',
    '5','0','5','1','5','2','5','3','5','4','5','5','5','6','5','7','5','8','5','9',
    '6','0','6','1','6','2','6','3','6','4','6','5','6','6','6','7','6','8','6','9',
    '7','0','7','1','7','2','7','3','7','4','7','5','7','6','7','7','7','8','7','9',
    '8','0','8','1','8','2','8','3','8','4','8','5','8','6','8','7','8','8','8','9',
    '9','0','9','1','9','2','9','3','9','4','9','5','9','6','9','7','9','8','9','9',
};

RFL_ALWAYS_INLINE void write_4_digits_w(char* p, const std::uint32_t v) noexcept {
  const std::uint32_t hi = (v * 5243U) >> 19;
  const std::uint32_t lo = v - hi * 100U;
  std::memcpy(p, kWriterDigits200 + static_cast<std::size_t>(hi) * 2U, 2U);
  std::memcpy(p + 2, kWriterDigits200 + static_cast<std::size_t>(lo) * 2U, 2U);
}

RFL_ALWAYS_INLINE char* write_8_digits_w(char* p, const std::uint32_t v) noexcept {
  const std::uint32_t hi = static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(v) * 109951163ULL) >> 40);
  const std::uint32_t lo = v - hi * 10000U;
  write_4_digits_w(p, hi);
  write_4_digits_w(p + 4, lo);
  return p + 8;
}

// Forward branchless u32 formatter (0..4,294,967,295 — covers 100% of 9-digit
// CITM IDs with zero loops, zero stack temp, zero dynamic memcpy!).
RFL_ALWAYS_INLINE char* write_u64_fwd_hdr(char* p, const std::uint64_t v) noexcept {
  if (v < 100ULL) {
    const std::size_t lz = v < 10ULL;
    std::memcpy(p, kWriterDigits200 + ((static_cast<std::size_t>(v) * 2U) | lz), 2U);
    return p + 2U - lz;
  }
  if (v < 10000ULL) {
    const std::uint32_t x = static_cast<std::uint32_t>(v);
    const std::uint32_t hi = (x * 5243U) >> 19;
    const std::size_t lz = x < 1000U;
    std::memcpy(p, kWriterDigits200 + ((static_cast<std::size_t>(hi) * 2U) | lz), 2U);
    std::memcpy(p + 2U - lz, kWriterDigits200 + (x - hi * 100U) * 2U, 2U);
    return p + 4U - lz;
  }
  if (v >= 100000000ULL && v <= 0xFFFFFFFFULL) [[likely]] {
    const std::uint32_t x = static_cast<std::uint32_t>(v);
    const std::uint32_t hi = x / 100000000U;
    const std::uint32_t lo = x - hi * 100000000U;
    const std::size_t lz = hi < 10U;
    std::memcpy(p, kWriterDigits200 + ((static_cast<std::size_t>(hi) * 2U) | lz), 2U);
    return write_8_digits_w(p + 2U - lz, lo);
  }
  return write_u64_fast(p, v);
}

RFL_ALWAYS_INLINE char* write_i64_fwd_hdr(char* p, const std::int64_t v) noexcept {
  std::uint64_t u;
  if (v < 0) [[unlikely]] {
    *p++ = '-';
    u = std::uint64_t{0} - static_cast<std::uint64_t>(v);
  } else {
    u = static_cast<std::uint64_t>(v);
  }
  return write_u64_fwd_hdr(p, u);
}


inline bool swar_word_clean_ascii_json(const std::uint64_t w) noexcept {
  constexpr std::uint64_t kHigh = 0x8080808080808080ULL;
  constexpr std::uint64_t kOnes = 0x0101010101010101ULL;
  const std::uint64_t lo_or_hi = ((w - 0x2020202020202020ULL) | w) & kHigh;
  const std::uint64_t xq = w ^ 0x2222222222222222ULL;
  const std::uint64_t has_q = (xq - kOnes) & ~xq & kHigh;
  const std::uint64_t xb = w ^ 0x5C5C5C5C5C5C5C5CULL;
  const std::uint64_t has_b = (xb - kOnes) & ~xb & kHigh;
  return (lo_or_hi | has_q | has_b) == 0ULL;
}

inline std::size_t copy_clean_ascii_json_swar(char* const dst,
                                              const char* const src,
                                              const std::size_t n) noexcept {
  std::size_t i = 0U;
#if RFL_JSON_WRITER_HAS_SSE2
  const __m128i kSp1f = _mm_set1_epi8(0x1F);
  const __m128i kQuote = _mm_set1_epi8('"');
  const __m128i kSlash = _mm_set1_epi8('\\');
  while (i + 16U <= n) {
    const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
    const __m128i ok = _mm_andnot_si128(
        _mm_or_si128(_mm_cmpeq_epi8(v, kQuote), _mm_cmpeq_epi8(v, kSlash)),
        _mm_cmpgt_epi8(v, kSp1f));
    if (_mm_movemask_epi8(ok) != 0xFFFF) [[unlikely]] {
      break;
    }
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), v);
    i += 16U;
  }
#endif
  while (i + 8U <= n) {
    std::uint64_t w;
    std::memcpy(&w, src + i, 8U);
    if (!swar_word_clean_ascii_json(w)) [[unlikely]] {
      break;
    }
    std::memcpy(dst + i, &w, 8U);
    i += 8U;
  }
  while (i < n) {
    const unsigned char c = static_cast<unsigned char>(src[i]);
    if (c < 0x20U || c >= 0x80U || c == '"' || c == '\\') [[unlikely]] {
      break;
    }
    dst[i] = static_cast<char>(c);
    ++i;
  }
  return i;
}

}  // namespace detail

/// Append-only direct syntax sink with a contiguous 4 KiB stack-inline buffer
/// and reentrancy-safe bounded TLS spill scratch. The shared parser decides
/// when a field is emitted; no placeholder or speculative key is published for
/// an omission.
class RFL_API Writer {
 public:
  static constexpr bool kDirectStringViewWrite = true;
  static constexpr bool kDirectCleanAsciiWrite = true;

  struct OutputArrayType {
    bool empty = true;
  };
  struct OutputObjectType {
    bool empty = true;
  };
  struct OutputVarType {};

  /// Compact 16-byte format-local compile-time pre-escaped JSON key
  /// (`,"<escaped>": `). Compact mode slices `size - 1` (and skips leading `,`
  /// for first field). `escape_mask` bypasses pre-escaped bytes only when
  /// `escape_slashes` or `escape_unicode` affects this key or the compile-time
  /// key is invalid UTF-8 (raw key name is already held by `Parent::Object`).
  struct PreparedKeyType {
    const char* data = nullptr;
    std::uint32_t size = 0U;
    std::uint8_t escape_mask = detail::kKeyInvalidUtf8;

    constexpr bool valid() const noexcept { return size >= 5U; }
    constexpr std::string_view pretty() const noexcept {
      return valid() ? std::string_view(data + 1U, size - 1U)
                     : std::string_view{};
    }
  };

  template <rfl::internal::StringLiteral Name>
  static constexpr PreparedKeyType prepare_key() noexcept {
    using S = detail::PreparedJsonKeyStorage<Name>;
    if constexpr (!S::utf8_ok ||
                  S::size > static_cast<std::size_t>(
                                (std::numeric_limits<std::uint32_t>::max)())) {
      return PreparedKeyType{nullptr, 0U, detail::kKeyInvalidUtf8};
    } else {
      return PreparedKeyType{
          S::bytes.data(),
          static_cast<std::uint32_t>(S::size),
          S::escape_mask,
      };
    }
  }

  RFL_ALWAYS_INLINE std::size_t current_size() const noexcept {
    return static_cast<std::size_t>(ptr_ - data_);
  }

  /// Advisory capacity reservation for large container writes (adaptive
  /// sampling in `MapParser`/`VectorParser`). Zero-cost when sufficient slack
  /// is already available; avoids repeated reallocations and power-of-2
  /// overshoot above the 4 MiB TLS scratch cap.
  RFL_ALWAYS_INLINE void reserve_hint(const std::size_t _extra) const {
    if (_extra > static_cast<std::size_t>(end_ - ptr_)) [[unlikely]] {
      grow_hint(_extra);
    }
  }

  explicit Writer(WriteFlags flags = write_default);
  ~Writer() noexcept;

  Writer(const Writer&) = delete;
  Writer& operator=(const Writer&) = delete;
  Writer(Writer&&) = delete;
  Writer& operator=(Writer&&) = delete;

  std::string finish() && {
    if (newline_at_end_) put('\n');
    const std::size_t n = static_cast<std::size_t>(ptr_ - data_);
    if (n >= 2048U) {
      return finish_large(n);
    }
    return std::string(data_, n);
  }

  /// Commits into caller-owned `out` AFTER serialization succeeds, preserving
  /// `out`'s allocated capacity (0 steady-state allocs) while guaranteeing
  /// unconditional self-aliasing safety and strong exception safety.
  void finish_into(std::string& _out) && {
    if (newline_at_end_) put('\n');
    const std::size_t n = static_cast<std::size_t>(ptr_ - data_);
    if (n >= 2048U) {
      finish_into_large(_out, n);
      return;
    }
    _out.assign(data_, n);
  }

  /// Writes the finished buffer directly to `_stream` without an intermediate
  /// `std::string` allocation.
  void finish_stream(std::ostream& _stream) &&;

  OutputArrayType array_as_root(std::size_t) const {
    open('[');
    return {};
  }
  OutputObjectType object_as_root(std::size_t) const {
    open('{');
    return {};
  }
  OutputVarType null_as_root() const {
    append_raw("null", 4U);
    return {};
  }
  OutputVarType raw_json_as_root(std::string_view raw) const {
    write_raw(raw);
    return {};
  }
  template <class T>
  RFL_ALWAYS_INLINE OutputVarType value_as_root(const T& value) const {
    if constexpr (std::is_same_v<T, Bytestring>) {
      write_bytestring(value);
    } else if constexpr (std::is_same_v<T, Vectorstring>) {
      quote(std::string_view(value.data(), value.size()));
    } else if constexpr (std::is_same_v<T, bool>) {
      if (value) {
        append_raw("true", 4U);
      } else {
        append_raw("false", 5U);
      }
    } else if constexpr (std::is_integral_v<T>) {
      static_assert(sizeof(T) <= sizeof(std::uint64_t),
                    "Unsupported integral width > 64 bits.");
      ensure(24U);
      if constexpr (std::is_signed_v<T>) {
        ptr_ = detail::write_i64_fwd_hdr(ptr_, static_cast<std::int64_t>(value));
      } else {
        ptr_ = detail::write_u64_fwd_hdr(ptr_, static_cast<std::uint64_t>(value));
      }
    } else if constexpr (std::is_floating_point_v<T>) {
      write_f64(static_cast<double>(value));
    } else if constexpr (std::is_same_v<T, rfl::internal::CleanAsciiStringView>) {
      write_clean_ascii(value.sv);
    } else {
      const std::string_view sv(value);
      if (sv.empty()) {
        append_raw("\"\"", 2U);
      } else {
        quote(sv);
      }
    }
    return {};
  }

  RFL_ALWAYS_INLINE OutputArrayType add_array_to_array(
      std::size_t n, OutputArrayType* p) const {
    separate(p->empty);
    return array_as_root(n);
  }
  RFL_ALWAYS_INLINE OutputObjectType add_object_to_array(
      std::size_t, OutputArrayType* p) const {
    if (spaces_ == 0U) [[likely]] {
      ensure(2U);
      char* dst = ptr_;
      if (!p->empty) {
        *dst++ = ',';
      } else {
        p->empty = false;
      }
      *dst++ = '{';
      ptr_ = dst;
      return {};
    }
    separate(p->empty);
    return object_as_root(0U);
  }
  RFL_ALWAYS_INLINE void empty_array_as_root() const { append_raw("[]", 2U); }
  RFL_ALWAYS_INLINE void add_empty_array_to_array(OutputArrayType* p) const {
    separate(p->empty);
    append_raw("[]", 2U);
  }
  RFL_ALWAYS_INLINE void add_empty_array_to_object(std::string_view k,
                                                   OutputObjectType* p) const {
    key_inline(k, p);
    append_raw("[]", 2U);
  }
  RFL_ALWAYS_INLINE void add_empty_array_to_object(std::string_view raw,
                                                   const PreparedKeyType& k,
                                                   OutputObjectType* p) const {
    key_prepared<2U>(raw, k, p);
    std::memcpy(ptr_, "[]", 2U);
    ptr_ += 2U;
  }
  RFL_ALWAYS_INLINE void empty_object_as_root() const { append_raw("{}", 2U); }
  RFL_ALWAYS_INLINE void add_empty_object_to_array(OutputArrayType* p) const {
    separate(p->empty);
    append_raw("{}", 2U);
  }
  RFL_ALWAYS_INLINE void add_empty_object_to_object(std::string_view k,
                                                    OutputObjectType* p) const {
    key_inline(k, p);
    append_raw("{}", 2U);
  }
  RFL_ALWAYS_INLINE void add_empty_object_to_object(std::string_view raw,
                                                    const PreparedKeyType& k,
                                                    OutputObjectType* p) const {
    key_prepared<2U>(raw, k, p);
    std::memcpy(ptr_, "{}", 2U);
    ptr_ += 2U;
  }
  RFL_ALWAYS_INLINE OutputArrayType add_array_to_object(
      std::string_view k, std::size_t n, OutputObjectType* p) const {
    key_inline(k, p);
    return array_as_root(n);
  }
  RFL_ALWAYS_INLINE OutputArrayType add_array_to_object(
      std::string_view raw, const PreparedKeyType& k, std::size_t n,
      OutputObjectType* p) const {
    key_prepared(raw, k, p);
    return array_as_root(n);
  }
  RFL_ALWAYS_INLINE OutputObjectType add_object_to_object(
      std::string_view k, std::size_t n, OutputObjectType* p) const {
    key_inline(k, p);
    return object_as_root(n);
  }
  RFL_ALWAYS_INLINE OutputObjectType add_object_to_object(
      std::string_view raw, const PreparedKeyType& k, std::size_t n,
      OutputObjectType* p) const {
    key_prepared(raw, k, p);
    return object_as_root(n);
  }
  RFL_ALWAYS_INLINE OutputVarType add_null_to_object(
      std::string_view k, OutputObjectType* p) const {
    key_inline(k, p);
    return null_as_root();
  }
  RFL_ALWAYS_INLINE OutputVarType add_null_to_object(
      std::string_view raw, const PreparedKeyType& k,
      OutputObjectType* p) const {
    key_prepared<4U>(raw, k, p);
    std::memcpy(ptr_, "null", 4U);
    ptr_ += 4U;
    return {};
  }
  RFL_ALWAYS_INLINE OutputVarType add_null_to_array(OutputArrayType* p) const {
    separate(p->empty);
    return null_as_root();
  }
  template <class T>
  RFL_ALWAYS_INLINE OutputVarType add_value_to_array(
      const T& v, OutputArrayType* p) const {
    separate(p->empty);
    return value_as_root(v);
  }
  RFL_ALWAYS_INLINE void write_kv_clean_pair(const std::string_view k,
                                             const std::string_view sv,
                                             OutputObjectType* const p) const {
    if ((spaces_ != 0U) | escape_unicode_ | escape_slashes_) [[unlikely]] {
      key(k, p);
      quote_flagged(sv);
      return;
    }
    const std::size_t kn = k.size();
    const std::size_t vn = sv.size();
    if (kn > (std::size_t{1} << 30) || vn > (std::size_t{1} << 30)) [[unlikely]] {
      key(k, p);
      quote(sv);
      return;
    }
    ensure(kn + vn + 6U);
    char* dst = ptr_;
    if (!p->empty) {
      *dst++ = ',';
    } else {
      p->empty = false;
    }
    *dst++ = '"';
    const std::size_t ki = detail::copy_clean_ascii_json_swar(dst, k.data(), kn);
    if (ki == kn) [[likely]] {
      dst[kn] = '"';
      dst[kn + 1U] = ':';
      dst[kn + 2U] = '"';
      char* const vdst = dst + kn + 3U;
      const std::size_t vi = detail::copy_clean_ascii_json_swar(vdst, sv.data(), vn);
      if (vi == vn) [[likely]] {
        vdst[vn] = '"';
        ptr_ = vdst + vn + 1U;
        return;
      }
      ptr_ = vdst + vi;
      quote_tail_slow(sv.substr(vi));
      return;
    }
    ptr_ = dst + ki;
    quote_tail_slow(k.substr(ki));
    put(':');
    quote(sv);
  }
  template <class T>
  RFL_ALWAYS_INLINE OutputVarType add_value_to_object(
      std::string_view k, const T& v, OutputObjectType* p) const {
    if constexpr (std::is_same_v<T, std::string> ||
                  std::is_same_v<T, std::string_view>) {
      write_kv_clean_pair(k, std::string_view(v), p);
      return {};
    }
    key_inline(k, p);
    return value_as_root(v);
  }
  template <class T>
  RFL_ALWAYS_INLINE OutputVarType add_value_to_object(
      std::string_view raw, const PreparedKeyType& k, const T& v,
      OutputObjectType* p) const {
    if constexpr (std::is_same_v<T, bool>) {
      key_prepared<5U>(raw, k, p);
      if (v) {
        std::memcpy(ptr_, "true", 4U);
        ptr_ += 4U;
      } else {
        std::memcpy(ptr_, "false", 5U);
        ptr_ += 5U;
      }
      return {};
    } else if constexpr (std::is_integral_v<T>) {
      static_assert(sizeof(T) <= sizeof(std::uint64_t),
                    "Unsupported integral width > 64 bits.");
      key_prepared<24U>(raw, k, p);
      if constexpr (std::is_signed_v<T>) {
        ptr_ = detail::write_i64_fwd_hdr(ptr_, static_cast<std::int64_t>(v));
      } else {
        ptr_ = detail::write_u64_fwd_hdr(ptr_, static_cast<std::uint64_t>(v));
      }
      return {};
    } else if constexpr (std::is_floating_point_v<T>) {
      key_prepared<64U>(raw, k, p);
      const double dv = static_cast<double>(v);
      if (char* const end = detail::write_f64_fast(ptr_, dv)) [[likely]] {
        ptr_ = end;
      } else {
        write_f64_nonfinite(dv);
      }
      return {};
    } else if constexpr (std::is_same_v<T, rfl::internal::CleanAsciiStringView>) {
      key_prepared<0U>(raw, k, p);
      write_clean_ascii(v.sv);
      return {};
    } else {
      key_prepared<0U>(raw, k, p);
      return value_as_root(v);
    }
  }
  RFL_ALWAYS_INLINE OutputVarType add_raw_json_to_array(
      std::string_view raw, OutputArrayType* p) const {
    separate(p->empty);
    write_raw(raw);
    return {};
  }
  RFL_ALWAYS_INLINE OutputVarType add_raw_json_to_object(
      std::string_view k, std::string_view raw, OutputObjectType* p) const {
    key_inline(k, p);
    write_raw(raw);
    return {};
  }
  RFL_ALWAYS_INLINE OutputVarType add_raw_json_to_object(
      std::string_view raw_k, const PreparedKeyType& k, std::string_view raw,
      OutputObjectType* p) const {
    key_prepared(raw_k, k, p);
    write_raw(raw);
    return {};
  }
  RFL_ALWAYS_INLINE void end_object(OutputObjectType* p) const {
    if (spaces_ == 0U) [[likely]] {
      ensure(1U);
      *ptr_++ = '}';
      return;
    }
    close('}', p->empty);
  }
  RFL_ALWAYS_INLINE void end_array(OutputArrayType* p) const {
    if (spaces_ == 0U) [[likely]] {
      ensure(1U);
      *ptr_++ = ']';
      return;
    }
    close(']', p->empty);
  }


  template <rfl::internal::StringLiteral Name, int PriorState,
            std::size_t ValueSlack = 0U>
  RFL_ALWAYS_INLINE char* key_static_ptr(OutputObjectType* const _p) const {
    using S = detail::PreparedJsonKeyStorage<Name>;
    if constexpr (!S::utf8_ok ||
                  S::size > static_cast<std::size_t>(
                                (std::numeric_limits<std::uint32_t>::max)())) {
      key_inline(S::raw, _p);
      if constexpr (ValueSlack != 0U) ensure(ValueSlack);
      return ptr_;
    } else {
      bool was_empty;
      if constexpr (PriorState == 0) {
        was_empty = true;
        _p->empty = false;
      } else if constexpr (PriorState == 1) {
        was_empty = false;
      } else {
        was_empty = _p->empty;
        _p->empty = false;
      }
      if constexpr (S::escape_mask != 0U) {
        if ((S::escape_mask & key_escape_mask_) != 0U) [[unlikely]] {
          key_prepared_escape_slow(S::raw.data(), S::raw.size(), was_empty,
                                   ValueSlack);
          return ptr_;
        }
      }
      if (spaces_ != 0U) [[unlikely]] {
        key_prepared_pretty_slow(S::bytes.data(),
                                 static_cast<std::uint32_t>(S::size), was_empty,
                                 ValueSlack);
        return ptr_;
      }
      if constexpr (PriorState == 0) {
        constexpr std::size_t kLen = S::size - 2U;
        ensure(kLen + ValueSlack);
        char* const dst = ptr_;
        std::memcpy(dst, S::bytes.data() + 1U, kLen);
        return dst + kLen;
      } else if constexpr (PriorState == 1) {
        constexpr std::size_t kLen = S::size - 1U;
        ensure(kLen + ValueSlack);
        char* const dst = ptr_;
        std::memcpy(dst, S::bytes.data(), kLen);
        return dst + kLen;
      } else {
        const std::size_t skip = was_empty ? 1U : 0U;
        constexpr std::size_t kCopy = S::size - 1U;
        ensure(kCopy + ValueSlack);
        char* const dst = ptr_;
        std::memcpy(dst, S::bytes.data() + skip, kCopy);
        return dst + (kCopy - skip);
      }
    }
  }

  template <rfl::internal::StringLiteral Name, int PriorState, class T>
  RFL_ALWAYS_INLINE OutputVarType add_value_to_object_static(
      const T& v, OutputObjectType* p) const {
    if constexpr (std::is_same_v<T, bool>) {
      char* const dst = key_static_ptr<Name, PriorState, 5U>(p);
      static constexpr char kBoolLit[2][5] = {
          {'f', 'a', 'l', 's', 'e'}, {'t', 'r', 'u', 'e', char{0}}};
      std::memcpy(dst, kBoolLit[static_cast<std::size_t>(v)], 5U);
      ptr_ = dst + (5U - static_cast<std::size_t>(v));
      return {};
    } else if constexpr (std::is_integral_v<T>) {
      static_assert(sizeof(T) <= sizeof(std::uint64_t),
                    "Unsupported integral width > 64 bits.");
      char* const dst = key_static_ptr<Name, PriorState, 24U>(p);
      if constexpr (std::is_signed_v<T>) {
        ptr_ = detail::write_i64_fwd_hdr(dst, static_cast<std::int64_t>(v));
      } else {
        ptr_ = detail::write_u64_fwd_hdr(dst, static_cast<std::uint64_t>(v));
      }
      return {};
    } else if constexpr (std::is_floating_point_v<T>) {
      char* const dst = key_static_ptr<Name, PriorState, 64U>(p);
      ptr_ = dst;
      const double dv = static_cast<double>(v);
      if (char* const end = detail::write_f64_fast(dst, dv)) [[likely]] {
        ptr_ = end;
      } else {
        write_f64_nonfinite(dv);
      }
      return {};
    } else if constexpr (std::is_same_v<T, rfl::internal::CleanAsciiStringView>) {
      ptr_ = key_static_ptr<Name, PriorState, 0U>(p);
      write_clean_ascii(v.sv);
      return {};
    } else {
      ptr_ = key_static_ptr<Name, PriorState, 0U>(p);
      return value_as_root(v);
    }
  }

  template <rfl::internal::StringLiteral Name, int PriorState>
  RFL_ALWAYS_INLINE OutputVarType add_null_to_object_static(
      OutputObjectType* p) const {
    char* const dst = key_static_ptr<Name, PriorState, 4U>(p);
    std::memcpy(dst, "null", 4U);
    ptr_ = dst + 4U;
    return {};
  }

  template <rfl::internal::StringLiteral Name, int PriorState>
  RFL_ALWAYS_INLINE OutputArrayType add_array_to_object_static(
      std::size_t, OutputObjectType* p) const {
    const std::uint8_t sp = spaces_;
    char* const dst = key_static_ptr<Name, PriorState, 1U>(p);
    *dst = '[';
    ptr_ = dst + 1U;
    if (sp != 0U) [[unlikely]] ++depth_;
    return {};
  }

  template <rfl::internal::StringLiteral Name, int PriorState>
  RFL_ALWAYS_INLINE void add_empty_array_to_object_static(
      OutputObjectType* p) const {
    char* const dst = key_static_ptr<Name, PriorState, 2U>(p);
    std::memcpy(dst, "[]", 2U);
    ptr_ = dst + 2U;
  }

  template <rfl::internal::StringLiteral Name, int PriorState>
  RFL_ALWAYS_INLINE OutputObjectType add_object_to_object_static(
      std::size_t, OutputObjectType* p) const {
    const std::uint8_t sp = spaces_;
    char* const dst = key_static_ptr<Name, PriorState, 1U>(p);
    *dst = '{';
    ptr_ = dst + 1U;
    if (sp != 0U) [[unlikely]] ++depth_;
    return {};
  }

  template <rfl::internal::StringLiteral Name, int PriorState>
  RFL_ALWAYS_INLINE void add_empty_object_to_object_static(
      OutputObjectType* p) const {
    char* const dst = key_static_ptr<Name, PriorState, 2U>(p);
    std::memcpy(dst, "{}", 2U);
    ptr_ = dst + 2U;
  }

  RFL_ALWAYS_INLINE bool is_compact() const noexcept { return spaces_ == 0U; }
  RFL_ALWAYS_INLINE char* compact_ensure_ptr(const std::size_t _n) const {
    ensure(_n);
    return ptr_;
  }
  RFL_ALWAYS_INLINE void compact_commit_ptr(char* const _p) const noexcept {
    ptr_ = _p;
  }
  template <rfl::internal::StringLiteral Name>
  static constexpr bool kCompactStaticKeyClean =
      detail::PreparedJsonKeyStorage<Name>::utf8_ok &&
      detail::PreparedJsonKeyStorage<Name>::escape_mask == 0U;
  template <rfl::internal::StringLiteral Name>
  static constexpr std::size_t kCompactStaticKeyBytes =
      detail::PreparedJsonKeyStorage<Name>::size;
  template <rfl::internal::StringLiteral Name, bool LeadingComma>
  RFL_ALWAYS_INLINE static char* write_compact_key_ptr(char* dst) noexcept {
    using S = detail::PreparedJsonKeyStorage<Name>;
    if constexpr (LeadingComma) {
      constexpr std::size_t kLen = S::size - 1U;
      std::memcpy(dst, S::bytes.data(), kLen);
      return dst + kLen;
    } else {
      constexpr std::size_t kLen = S::size - 2U;
      std::memcpy(dst, S::bytes.data() + 1U, kLen);
      return dst + kLen;
    }
  }
  template <class IntT>
  RFL_ALWAYS_INLINE static char* write_compact_int_ptr(char* dst,
                                                       const IntT v) noexcept {
    if constexpr (std::is_same_v<IntT, bool>) {
      static constexpr char kBoolLit[2][5] = {
          {'f', 'a', 'l', 's', 'e'}, {'t', 'r', 'u', 'e', char{0}}};
      std::memcpy(dst, kBoolLit[static_cast<std::size_t>(v)], 5U);
      return dst + (5U - static_cast<std::size_t>(v));
    } else if constexpr (std::is_signed_v<IntT>) {
      return detail::write_i64_fwd_hdr(dst, static_cast<std::int64_t>(v));
    } else {
      return detail::write_u64_fwd_hdr(dst, static_cast<std::uint64_t>(v));
    }
  }
  bool write_compact_f64_pairs(const double* _vals, std::size_t _count,
                               bool _leading_comma) const;
  bool write_compact_f64_array(const double* _vals, std::size_t _count) const;
  bool write_compact_f32_array(const float* _vals, std::size_t _count) const;
  bool write_compact_i64_array(const std::int64_t* _vals,
                               std::size_t _count) const;
  bool write_compact_u64_array(const std::uint64_t* _vals,
                               std::size_t _count) const;
  bool write_compact_i32_array(const std::int32_t* _vals,
                               std::size_t _count) const;
  bool write_compact_u32_array(const std::uint32_t* _vals,
                               std::size_t _count) const;

 private:
  static constexpr std::size_t kStackSize = 4096U;

  enum class NonFinitePolicy : std::uint8_t {
    reject = 0,
    allow_literal = 1,
    as_null = 2,
  };

  RFL_ALWAYS_INLINE void ensure(const std::size_t _n) const {
    if (static_cast<std::size_t>(end_ - ptr_) < _n) [[unlikely]] {
      grow(_n);
    }
  }
  RFL_ALWAYS_INLINE void put(const char _c) const {
    if (ptr_ == end_) [[unlikely]] {
      grow(1U);
    }
    *ptr_++ = _c;
  }
  RFL_ALWAYS_INLINE void append_raw(const char* const _s,
                                    const std::size_t _n) const {
    ensure(_n);
    if (_n != 0U) {
      std::memcpy(ptr_, _s, _n);
      ptr_ += _n;
    }
  }
  RFL_ALWAYS_INLINE void open(const char _c) const {
    put(_c);
    if (spaces_ != 0U) [[unlikely]] {
      ++depth_;
    }
  }
  RFL_ALWAYS_INLINE void close(const char _c, const bool _empty) const {
    if (spaces_ != 0U) [[unlikely]] {
      --depth_;
      if (!_empty) indent();
    }
    put(_c);
  }
  RFL_ALWAYS_INLINE void separate(bool& _empty) const {
    if (!_empty) {
      put(',');
    } else {
      _empty = false;
    }
    if (spaces_ != 0U) [[unlikely]] {
      indent();
    }
  }
  RFL_ALWAYS_INLINE void key_inline(const std::string_view name,
                                    OutputObjectType* const p) const {
    if ((spaces_ != 0U) | escape_unicode_ | escape_slashes_) [[unlikely]] {
      key(name, p);
      return;
    }
    const std::size_t n = name.size();
    if (n > static_cast<std::size_t>(
                (std::numeric_limits<std::ptrdiff_t>::max)()) -
                4U) [[unlikely]] {
      key(name, p);
      return;
    }
    ensure(n + 4U);
    char* dst = ptr_;
    if (!p->empty) {
      *dst++ = ',';
    } else {
      p->empty = false;
    }
    *dst++ = '"';
    const std::size_t i =
        detail::copy_clean_ascii_json_swar(dst, name.data(), n);
    if (i == n) [[likely]] {
      dst[n] = '"';
      dst[n + 1U] = ':';
      ptr_ = dst + n + 2U;
      return;
    }
    ptr_ = dst + i;
    quote_tail_slow(name.substr(i));
    put(':');
  }

  template <std::size_t ValueSlack = 0U>
  RFL_ALWAYS_INLINE void key_prepared(const std::string_view _raw,
                                      const PreparedKeyType& _pk,
                                      OutputObjectType* const _p) const {
    const bool was_empty = _p->empty;
    _p->empty = false;
    if (_pk.escape_mask != 0U &&
        (_pk.escape_mask & key_escape_mask_) != 0U) [[unlikely]] {
      key_prepared_escape_slow(_raw.data(), _raw.size(), was_empty, ValueSlack);
      return;
    }
    if (spaces_ != 0U) [[unlikely]] {
      key_prepared_pretty_slow(_pk.data, _pk.size, was_empty, ValueSlack);
      return;
    }
    const std::size_t skip = was_empty ? 1U : 0U;
    const std::size_t copy_len = static_cast<std::size_t>(_pk.size) - 1U;
    ensure(copy_len + ValueSlack);
    std::memcpy(ptr_, _pk.data + skip, copy_len);
    ptr_ += copy_len - skip;
  }

  RFL_ALWAYS_INLINE void write_clean_ascii(const std::string_view _sv) const {
    const std::size_t n = _sv.size();
    ensure(n + 2U);
    char* p = ptr_;
    *p++ = '"';
    if (n > 0U) {
      std::memcpy(p, _sv.data(), n);
      p += n;
    }
    *p++ = '"';
    ptr_ = p;
  }

  std::string finish_large(std::size_t _n) const;
  void finish_into_large(std::string& _out, std::size_t _n) const;
  RFL_COLD void grow(std::size_t _need) const;
  RFL_COLD void grow_hint(std::size_t _extra) const;
  RFL_COLD void indent() const;
  void key(std::string_view name, OutputObjectType* p) const;
  RFL_COLD void key_prepared_pretty_slow(const char* pk_data,
                                         std::uint32_t pk_size,
                                         bool was_empty,
                                         std::size_t value_slack) const;
  RFL_COLD void key_prepared_escape_slow(const char* raw_data,
                                         std::size_t raw_size,
                                         bool was_empty,
                                         std::size_t value_slack) const;
  void quote(std::string_view value) const;
  RFL_COLD void quote_tail_slow(std::string_view value) const;
  RFL_COLD void quote_flagged(std::string_view value) const;
  void write_raw(std::string_view raw) const;
  void write_bytestring(const Bytestring& value) const;
  void write_f64(double value) const;
  RFL_COLD void write_f64_nonfinite(double value) const;

  mutable char* ptr_ = stack_;
  mutable char* end_ = stack_ + kStackSize;
  mutable char* data_ = stack_;
  mutable void* tls_owner_ = nullptr;
  mutable bool on_heap_ = false;
  mutable std::size_t depth_ = 0;
  std::uint8_t spaces_ = 0;
  std::uint8_t key_escape_mask_ = detail::kKeyInvalidUtf8;
  NonFinitePolicy non_finite_ = NonFinitePolicy::reject;
  bool escape_unicode_ = false;
  bool escape_slashes_ = false;
  bool newline_at_end_ = false;
  alignas(64) mutable char stack_[kStackSize];
};

}  // namespace rfl::json
#undef RFL_JSON_WRITER_HAS_SSE2
#endif
