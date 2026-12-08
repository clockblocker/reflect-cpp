#ifndef RFL_JSON_INTERNAL_DIRECTJSONBUF_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONBUF_HPP_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iosfwd>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

#include "../../common.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/cold.hpp"

namespace rfl::json::internal {

/// Contiguous stack-backed output buffer for direct compact RFC 8259 JSON
/// serialization without building an intermediate yyjson_mut_doc DOM.
///
/// Small payloads (<= 4 KiB) stay entirely on the stack until `to_string()`;
/// larger payloads spill into `heap_` (starting at 64 KiB) so `to_string()`
/// returns via `std::move` with zero final copy.
struct RFL_API DirectJsonBuf {
  char* ptr;
  char* end;
  char* data;
  bool on_heap = false;
  std::string heap_;
  char stack_[4096];

  DirectJsonBuf() noexcept
      : ptr(stack_), end(stack_ + sizeof(stack_)), data(stack_) {}

  DirectJsonBuf(const DirectJsonBuf&) = delete;
  DirectJsonBuf& operator=(const DirectJsonBuf&) = delete;

  RFL_COLD void grow(std::size_t _need);

  /// Escapes and validates UTF-8 starting at `_pos` (where `[0, _pos)` was
  /// already copied into `this`), then appends the closing `"`.
  RFL_COLD void write_string_slow(const char* _s, std::size_t _len,
                                  std::size_t _pos);

  /// Formats a finite double identically to yyjson (via yyjson_write_number in
  /// Writer.cpp), throwing std::runtime_error on NaN/Inf.
  void write_double(double _v);

  /// Streams the serialized bytes into `_stream`.
  void write_to_ostream(std::ostream& _stream) const;

  RFL_ALWAYS_INLINE void ensure(const std::size_t _n) {
    if (static_cast<std::size_t>(end - ptr) < _n) [[unlikely]] {
      grow(_n);
    }
  }

  RFL_ALWAYS_INLINE void put(const char _c) {
    ensure(1);
    *ptr++ = _c;
  }

  RFL_ALWAYS_INLINE void append(const char* _s, const std::size_t _n) {
    ensure(_n);
    if (_n > 0) {
      std::memcpy(ptr, _s, _n);
      ptr += _n;
    }
  }

  RFL_ALWAYS_INLINE void write_null() {
    ensure(4);
    std::memcpy(ptr, "null", 4);
    ptr += 4;
  }

  RFL_ALWAYS_INLINE void write_bool(const bool _v) {
    ensure(5);
    if (_v) {
      std::memcpy(ptr, "true", 4);
      ptr += 4;
    } else {
      std::memcpy(ptr, "false", 5);
      ptr += 5;
    }
  }

  RFL_ALWAYS_INLINE static char* write_u64_raw(char* _p,
                                               std::uint64_t _v) noexcept {
    static constexpr char kDigits200[201] =
        "0001020304050607080910111213141516171819"
        "2021222324252627282930313233343536373839"
        "4041424344454647484950515253545556575859"
        "6061626364656667686970717273747576777879"
        "8081828384858687888990919293949596979899";
    if (_v < 100) {
      if (_v < 10) {
        *_p++ = static_cast<char>('0' + _v);
        return _p;
      }
      const std::size_t r = static_cast<std::size_t>(_v * 2);
      std::memcpy(_p, kDigits200 + r, 2);
      return _p + 2;
    }
    if (_v < 10000) {
      const std::uint32_t hi = static_cast<std::uint32_t>(_v / 100);
      const std::uint32_t lo = static_cast<std::uint32_t>(_v - hi * 100);
      if (hi < 10) {
        *_p++ = static_cast<char>('0' + hi);
      } else {
        std::memcpy(_p, kDigits200 + hi * 2, 2);
        _p += 2;
      }
      std::memcpy(_p, kDigits200 + lo * 2, 2);
      return _p + 2;
    }
    char tmp[24];
    char* q = tmp + sizeof(tmp);
    while (_v >= 100) {
      const std::uint64_t next = _v / 100;
      const std::size_t r = static_cast<std::size_t>((_v - next * 100) * 2);
      _v = next;
      *--q = kDigits200[r + 1];
      *--q = kDigits200[r];
    }
    if (_v < 10) {
      *--q = static_cast<char>('0' + _v);
    } else {
      const std::size_t r = static_cast<std::size_t>(_v * 2);
      *--q = kDigits200[r + 1];
      *--q = kDigits200[r];
    }
    const std::size_t len = static_cast<std::size_t>((tmp + sizeof(tmp)) - q);
    std::memcpy(_p, q, len);
    return _p + len;
  }

  RFL_ALWAYS_INLINE void write_u64(const std::uint64_t _v) {
    ensure(24);
    ptr = write_u64_raw(ptr, _v);
  }

  RFL_ALWAYS_INLINE void write_i64(const std::int64_t _v) {
    ensure(24);
    char* p = ptr;
    std::uint64_t u;
    if (_v < 0) {
      *p++ = '-';
      u = static_cast<std::uint64_t>(-(_v + 1)) + 1u;
    } else {
      u = static_cast<std::uint64_t>(_v);
    }
    ptr = write_u64_raw(p, u);
  }

  /// Returns non-zero iff any byte in `_w` is < 0x20, >= 0x80, '"' (0x22), or
  /// '\\' (0x5C). Exact across all 2^64 inputs (zero false positives/negatives).
  RFL_ALWAYS_INLINE static std::uint64_t swar_has_unsafe(
      const std::uint64_t _w) noexcept {
    constexpr std::uint64_t kHi = 0x8080808080808080ULL;
    constexpr std::uint64_t kLo = 0x0101010101010101ULL;
    const std::uint64_t q = _w ^ (kLo * 0x22ULL);
    const std::uint64_t b = _w ^ (kLo * 0x5CULL);
    const std::uint64_t bad =
        _w | (_w - (kLo * 0x20ULL)) | ((q - kLo) & ~q) | ((b - kLo) & ~b);
    return bad & kHi;
  }

  /// Copies `[0, _len)` assuming clean ASCII into `ptr` (caller must have
  /// ensured at least `_len + 2` bytes and written the opening `"`).
  /// Finishes with closing `"`. Falls back to `write_string_slow` on escape or
  /// non-ASCII UTF-8.
  RFL_ALWAYS_INLINE void write_string_body_and_close(const char* _s,
                                                     const std::size_t _len) {
    char* const dst = ptr;
    std::size_t i = 0;
    while (i + 8 <= _len) {
      std::uint64_t w;
      std::memcpy(&w, _s + i, 8);
      if (swar_has_unsafe(w) != 0) [[unlikely]] {
        break;
      }
      std::memcpy(dst + i, &w, 8);
      i += 8;
    }
    while (i < _len) {
      const unsigned char c = static_cast<unsigned char>(_s[i]);
      if (c < 0x20 || c >= 0x80 || c == '"' || c == '\\') [[unlikely]] {
        ptr = dst + i;
        write_string_slow(_s, _len, i);
        return;
      }
      dst[i] = static_cast<char>(c);
      ++i;
    }
    ptr = dst + _len;
    *ptr++ = '"';
  }

  RFL_ALWAYS_INLINE void write_string(const char* _s, const std::size_t _len) {
    if (_len > std::numeric_limits<std::size_t>::max() - 8) [[unlikely]] {
      grow(_len);
    }
    ensure(_len + 2);
    *ptr++ = '"';
    write_string_body_and_close(_s, _len);
  }

  RFL_ALWAYS_INLINE void write_key(const std::string_view _name,
                                   const bool _comma) {
    const std::size_t len = _name.size();
    if (len > std::numeric_limits<std::size_t>::max() - 8) [[unlikely]] {
      grow(len);
    }
    ensure(len + 4);
    if (_comma) {
      *ptr++ = ',';
    }
    *ptr++ = '"';
    write_string_body_and_close(_name.data(), len);
    put(':');
  }

  RFL_ALWAYS_INLINE std::size_t size() const noexcept {
    return static_cast<std::size_t>(ptr - data);
  }

  std::string to_string() {
    const std::size_t len = size();
    if (on_heap) {
      heap_.resize(len);
      return std::move(heap_);
    }
    return std::string(data, len);
  }
};

}  // namespace rfl::json::internal

#endif
