#ifndef RFL_JSON_INTERNAL_DIRECTJSONBUF_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONBUF_HPP_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iosfwd>
#include <limits>
#include <string>
#include <string_view>

#include "../../common.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/cold.hpp"
#include "../Flags.hpp"
#include "DirectJsonPrimitives.hpp"

namespace rfl::json::internal {

struct DirectJsonScratchSlot;

/// Contiguous stack-backed output buffer for direct compact RFC 8259 JSON
/// serialization without building an intermediate mutable JSON DOM.
///
/// Small payloads (<= 4 KiB) stay on the stack; larger payloads spill into a
/// re-entrancy-safe thread-local raw scratch buffer. For pre-reserved or reused
/// caller strings (`_out.capacity() >= sizeof(stack_)`), direct output writes
/// straight into `_out.data()` (via C++23 `resize_and_overwrite` when slack
/// exists, or `bind_output(_out)` with geometric slack unlock on C++20),
/// spilling out-of-capacity growth to raw TLS scratch and finalizing once.
struct DirectJsonBuf {
  char* ptr;
  char* end;
  char* data;
  DirectJsonScratchSlot* tls_owner_ = nullptr;
  std::string* out_str_ = nullptr;
  std::string* spill_target_ = nullptr;
  bool on_heap = false;
  bool allow_inf_and_nan = false;
  bool raw_out_ = false;
  alignas(64) char stack_[4096];

  DirectJsonBuf() noexcept
      : ptr(stack_), end(stack_ + sizeof(stack_)), data(stack_) {}

  ~DirectJsonBuf() noexcept {
    if (on_heap) [[unlikely]] {
      release_heap();
    }
    if (out_str_) [[unlikely]] {
      out_str_->clear();
    } else if (spill_target_) [[unlikely]] {
      spill_target_->clear();
    }
  }

  RFL_ALWAYS_INLINE bool has_direct_output() const noexcept {
    return out_str_ != nullptr || raw_out_;
  }

  RFL_ALWAYS_INLINE void bind_output(std::string& _out) {
    out_str_ = &_out;
    raw_out_ = false;
    if (_out.size() < sizeof(stack_)) {
      const std::size_t out_cap = _out.capacity();
      const std::size_t init_sz =
          out_cap < sizeof(stack_) ? out_cap : sizeof(stack_);
      _out.resize(init_sz);
    }
    data = _out.data();
    ptr = data;
    end = data + _out.size();
  }

  RFL_ALWAYS_INLINE void bind_raw_output(char* const _dst,
                                         const std::size_t _cap) noexcept {
    out_str_ = nullptr;
    spill_target_ = nullptr;
    raw_out_ = true;
    data = _dst;
    ptr = _dst;
    end = _dst + _cap;
  }

  /// Unlocks already-allocated slack inside a bound `out_str_` if `_need`
  /// additional bytes fit within `out_str_->capacity()`, without reallocating
  /// or spilling. Returns false when spilling would be required or when bound
  /// to raw full-capacity storage (`raw_out_`).
  RFL_ALWAYS_INLINE bool try_unlock_output_slack(const std::size_t _need) {
    if (!out_str_) return false;
    const std::size_t cur_len = static_cast<std::size_t>(ptr - data);
    const std::size_t out_cap = out_str_->capacity();
    if (_need > out_cap || cur_len > out_cap - _need) return false;
    grow(_need);
    return true;
  }

  DirectJsonBuf(const DirectJsonBuf&) = delete;
  DirectJsonBuf& operator=(const DirectJsonBuf&) = delete;

  RFL_API RFL_COLD void grow(std::size_t _need);
  RFL_API RFL_COLD void release_heap() noexcept;
  RFL_API RFL_COLD void write_u64_slow(std::uint64_t _v);
  RFL_API RFL_COLD void write_i64_slow(std::int64_t _v);
  RFL_API RFL_COLD void write_double_slow(double _v);
  RFL_API void write_string_slow(const char* _s, std::size_t _len,
                                 std::size_t _pos);
  [[noreturn]] RFL_API RFL_COLD static void throw_non_finite_double();
  RFL_API RFL_COLD void handle_non_finite_double(double _v);
  RFL_API RFL_COLD static char* write_non_finite_double_raw(
      char* _p, double _v, bool _allow_inf_nan);
  RFL_API void write_to_ostream(std::ostream& _stream) const;

  RFL_ALWAYS_INLINE void ensure(const std::size_t _n) {
    if (static_cast<std::size_t>(end - ptr) < _n) [[unlikely]] {
      grow(_n);
    }
  }

  /// Speculative capacity hint: pre-reserves raw scratch on staging writes,
  /// but is a no-op while bound directly to a caller `std::string&` so
  /// conservative over-estimates never bloat caller capacity.
  RFL_ALWAYS_INLINE void reserve_hint(const std::size_t _n) {
    if (!has_direct_output() && static_cast<std::size_t>(end - ptr) < _n)
        [[unlikely]] {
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
    if (_v) {
      ensure(4);
      std::memcpy(ptr, "true", 4);
      ptr += 4;
    } else {
      ensure(5);
      std::memcpy(ptr, "false", 5);
      ptr += 5;
    }
  }

  RFL_ALWAYS_INLINE void write_u64(const std::uint64_t _v) {
    if (static_cast<std::size_t>(end - ptr) >= 24U) [[likely]] {
      ptr = write_u64_fast(ptr, _v);
      return;
    }
    write_u64_slow(_v);
  }

  RFL_ALWAYS_INLINE void write_i64(const std::int64_t _v) {
    if (static_cast<std::size_t>(end - ptr) >= 24U) [[likely]] {
      ptr = write_i64_fast(ptr, _v);
      return;
    }
    write_i64_slow(_v);
  }

  RFL_ALWAYS_INLINE void write_double(const double _v) {
    if (static_cast<std::size_t>(end - ptr) >= 48U) [[likely]] {
      char* const next = write_f64_hot(ptr, _v);
      if (!next) [[unlikely]] {
        handle_non_finite_double(_v);
        return;
      }
      ptr = next;
      return;
    }
    write_double_slow(_v);
  }

  RFL_API void write_string(const char* _s, std::size_t _len);

  RFL_API void write_key(std::string_view _name, bool _comma);

  RFL_ALWAYS_INLINE std::size_t size() const noexcept {
    return static_cast<std::size_t>(ptr - data);
  }

  RFL_API std::string to_string_large() const;
  RFL_API void to_string_into_large(std::string& _out) const;

  std::string to_string() const {
    const std::size_t n = size();
    if (n >= 2048U) [[unlikely]] {
      return to_string_large();
    }
    return std::string(data, n);
  }

  void to_string_into(std::string& _out) const {
    const std::size_t n = size();
    if (n >= 2048U) [[unlikely]] {
      to_string_into_large(_out);
      return;
    }
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
    _out.resize_and_overwrite(
        n, [src = data](char* _dst, const std::size_t _len) noexcept {
          if (_len > 0) std::memcpy(_dst, src, _len);
          return _len;
        });
#else
    _out.assign(data, n);
#endif
  }

  /// Finalizes a direct-write `bind_output(std::string&)` session.
  /// Steady-state in-place writes trim via 2-instruction iterator-range
  /// `erase`; spilled writes commit once via legal `resize_and_overwrite` /
  /// `assign`.
  RFL_ALWAYS_INLINE void finish_into() {
    if (out_str_) [[likely]] {
      std::string* const dst = out_str_;
      out_str_ = nullptr;
      const std::size_t n = size();
      if (n < dst->size()) [[unlikely]] {
        dst->erase(dst->begin() + static_cast<std::ptrdiff_t>(n), dst->end());
      }
      return;
    }
    if (spill_target_) [[unlikely]] {
      to_string_into(*spill_target_);
      spill_target_ = nullptr;
    }
  }

  /// Finalizes compact buffer output with native `WriteFlag` formatting
  /// (`pretty`, `pretty_two_spaces`, `escape_unicode`, `escape_slashes`,
  /// `newline_at_end`). Zero external library dependency.
  RFL_API std::string finish_flags_str(WriteFlag _flag) const;
  RFL_API void finish_flags_into(WriteFlag _flag, std::string& _out) const;
  RFL_API void finish_flags_stream(std::ostream& _stream,
                                   WriteFlag _flag) const;
};

using DirectJsonWriteFn = void (*)(DirectJsonBuf&, const void*);

/// Out-of-line stack-buffer + string-finalization driver for outlined direct
/// JSON writers, avoiding per-DTO 4 KiB buffer setup, `to_string()`, and
/// exception-unwind landing pads at every `write_str<T>` call site.
RFL_API std::string write_direct_to_string_driver(DirectJsonWriteFn _fn,
                                                  const void* _obj);

/// Shared cold fallback for direct-bound `out_str_` reuse when a flat-string
/// struct exceeds remaining capacity or hits an escaped string spill.
RFL_API RFL_COLD void write_direct_via_tmp_cold(DirectJsonBuf& _buf,
                                                DirectJsonWriteFn _fn,
                                                const void* _obj);

/// Out-of-line hot SSE2/SWAR quoted clean-ASCII writer for single-ensure
/// flat-string struct serializers. Returns `_dst + _len + 2` when all bytes are
/// clean ASCII, or `nullptr` if escaping is needed (handled by
/// `write_flat_str_escape_slow_cold`).
RFL_API char* copy_quoted_clean_json_ascii(char* _dst, const char* _s,
                                           std::size_t _len) noexcept;

/// Shared cold escape slow path for single-ensure flat-string struct
/// serializers (returns nullptr only when bound `_buf.out_str_` needs staging
/// spill via `write_direct_via_tmp_cold`).
RFL_API RFL_COLD char* write_flat_str_escape_slow_cold(
    DirectJsonBuf& _buf, char* _p, const std::string& _str,
    std::size_t _rem_fixed, std::size_t _dyn_rem, std::size_t _saved_off);

/// Out-of-line JSON array writer for non-empty `std::vector<std::string>`
/// (eliminates duplicated SSE2/SWAR string-vector loops across consumer TUs).
RFL_API void write_string_vector(DirectJsonBuf& _buf, const std::string* _data,
                                 std::size_t _n);

}  // namespace rfl::json::internal

#endif
