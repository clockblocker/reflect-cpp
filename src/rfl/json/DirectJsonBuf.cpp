#include "rfl/json/internal/DirectJsonBuf.hpp"
#include "rfl/internal/exceptions.hpp"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <ostream>
#include <stdexcept>
#include <string>

namespace rfl::json::internal {

namespace {

[[noreturn]] RFL_COLD void throw_invalid_utf8() {
  RFL_THROW_OR_ABORT(std::runtime_error(
      "An error occured while writing to JSON: invalid UTF-8 encoding in "
      "string"));
}

RFL_COLD std::size_t validate_utf8_sequence(const char* _s,
                                            const std::size_t _i,
                                            const std::size_t _len) {
  const std::size_t ulen = validate_utf8_len(_s + _i, _s + _len);
  if (ulen == 0) throw_invalid_utf8();
  return ulen;
}

}  // namespace

/// Reference-counted per-thread raw scratch slot for > 4 KiB JSON outputs.
struct DirectJsonScratchSlot {
  static constexpr std::size_t kSoftRetainedBytes = std::size_t{256U} << 10;
  static constexpr std::size_t kHardMaxRetainedBytes = std::size_t{4U} << 20;
  static constexpr std::uint32_t kTrimAfterSmallSpills = 8U;
  // Bias TLS scratch payload start by +2048 B to avoid x86 4K-aliasing on
  // `rep movsb` when copying into freshly allocated `std::string` buffers.
  static constexpr std::size_t kDataOffset = 2048U;
  char* buf = nullptr;
  std::size_t cap = 0;
  std::uint32_t small_spills = 0;
  std::atomic<bool> in_use{false};
  std::atomic<int> refs{1};

  void release_ref() noexcept {
    if (refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
      std::free(buf);
      delete this;
    }
  }
};

namespace {

thread_local bool g_direct_json_scratch_destroyed = false;

struct DirectJsonThreadScratchHolder {
  DirectJsonScratchSlot* slot = nullptr;

  DirectJsonScratchSlot* get_or_create() noexcept {
    if (!slot) [[unlikely]] {
      slot = new (std::nothrow) DirectJsonScratchSlot();
    }
    return slot;
  }

  ~DirectJsonThreadScratchHolder() noexcept {
    g_direct_json_scratch_destroyed = true;
    if (slot) {
      slot->release_ref();
      slot = nullptr;
    }
  }
};

DirectJsonScratchSlot* thread_json_scratch_slot() noexcept {
  if (g_direct_json_scratch_destroyed) [[unlikely]] {
    return nullptr;
  }
  thread_local DirectJsonThreadScratchHolder holder;
  return holder.get_or_create();
}

}  // namespace

RFL_COLD void DirectJsonBuf::release_heap() noexcept {
  const std::size_t used = static_cast<std::size_t>(ptr - data);
  if (tls_owner_) {
    DirectJsonScratchSlot* const slot = tls_owner_;
    tls_owner_ = nullptr;
    if (slot->cap > DirectJsonScratchSlot::kHardMaxRetainedBytes) [[unlikely]] {
      std::free(slot->buf);
      slot->buf = nullptr;
      slot->cap = 0;
      slot->small_spills = 0;
    } else if (slot->cap > DirectJsonScratchSlot::kSoftRetainedBytes) {
      if (used <= DirectJsonScratchSlot::kSoftRetainedBytes) {
        if (++slot->small_spills >=
            DirectJsonScratchSlot::kTrimAfterSmallSpills) [[unlikely]] {
          std::free(slot->buf);
          slot->buf = nullptr;
          slot->cap = 0;
          slot->small_spills = 0;
        }
      } else {
        slot->small_spills = 0;
      }
    }
    slot->in_use.store(false, std::memory_order_release);
    slot->release_ref();
  } else {
    std::free(data);
  }
  data = stack_;
  ptr = stack_;
  end = stack_ + sizeof(stack_);
  on_heap = false;
}

RFL_COLD void DirectJsonBuf::grow(const std::size_t _need) {
  const std::size_t cur_len = static_cast<std::size_t>(ptr - data);
  const std::size_t cur_cap = static_cast<std::size_t>(end - data);
  constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
  if (_need > kMax - 16 || _need > kMax - 16 - cur_len) [[unlikely]] {
    RFL_THROW_OR_ABORT(std::bad_alloc());
  }
  const std::size_t min_cap = cur_len + _need;

  if (out_str_) {
    const std::size_t max_sz = out_str_->max_size();
    if (min_cap > max_sz) [[unlikely]] {
      RFL_THROW_OR_ABORT(std::bad_alloc());
    }
    const std::size_t out_cap = out_str_->capacity();
    // Unlock already-allocated slack in `*out_str_` with zero reallocation,
    // growing geometrically up to 1 MiB per step so small payloads in large
    // slack never zero-fill the entire reservation while multi-MiB payloads
    // avoid hundreds of tiny resize calls.
    if (min_cap <= out_cap) {
      constexpr std::size_t kMaxSlackStep = std::size_t{1U} << 20;
      const std::size_t base_step =
          cur_cap >= sizeof(stack_) ? cur_cap : sizeof(stack_);
      const std::size_t step =
          base_step < kMaxSlackStep ? base_step : kMaxSlackStep;
      const std::size_t step_target =
          (cur_cap <= kMax - step) ? (cur_cap + step) : kMax;
      const std::size_t min_target =
          (min_cap <= kMax - 256U) ? (min_cap + 256U) : min_cap;
      std::size_t target = min_target > step_target ? min_target : step_target;
      if (target > out_cap) target = out_cap;
      out_str_->resize(target);
      data = out_str_->data();
      ptr = data + cur_len;
      end = data + out_str_->size();
      return;
    }
    // Growth past caller capacity: spill to uninitialized raw TLS/malloc
    // scratch (never triggering std::string's 2x geometric doubling on
    // speculative tail headroom), and commit the exact final size once in
    // `finish_into()`.
    spill_target_ = out_str_;
    out_str_ = nullptr;
  } else if (raw_out_) {
    // Raw capacity-bounded output (`resize_and_overwrite`) overflowed caller
    // capacity: spill to raw TLS/malloc scratch without touching the caller's
    // `std::string`, and let the outer driver commit once after exit.
    raw_out_ = false;
  }

  std::size_t new_cap;
  if (cur_cap >= (std::size_t{1U} << 20)) {
    const std::size_t half = cur_cap >> 1;
    new_cap = (cur_cap <= kMax - half) ? (cur_cap + half) : kMax;
  } else {
    new_cap = (cur_cap <= kMax / 2) ? (cur_cap * 2) : kMax;
  }
  if (!on_heap && new_cap < 65536U) {
    new_cap = 65536U;
  }
  if (new_cap < min_cap) {
    new_cap = (min_cap <= kMax - 256U) ? (min_cap + 256U) : min_cap;
  }

  if (!on_heap) {
    const char* const prev_data = data;
    DirectJsonScratchSlot* const slot = thread_json_scratch_slot();
    if (slot && !slot->in_use.exchange(true, std::memory_order_acq_rel))
        [[likely]] {
      constexpr std::size_t kOff = DirectJsonScratchSlot::kDataOffset;
      if (new_cap > kMax - kOff) [[unlikely]] {
        slot->in_use.store(false, std::memory_order_release);
        RFL_THROW_OR_ABORT(std::bad_alloc());
      }
      slot->refs.fetch_add(1, std::memory_order_relaxed);
      if (slot->cap < new_cap) {
        std::free(slot->buf);
        slot->buf = nullptr;
        slot->cap = 0;
        char* fresh = static_cast<char*>(std::malloc(new_cap + kOff));
        if (!fresh) [[unlikely]] {
          slot->in_use.store(false, std::memory_order_release);
          slot->release_ref();
          RFL_THROW_OR_ABORT(std::bad_alloc());
        }
        slot->buf = fresh;
        slot->cap = new_cap;
      }
      char* const base = slot->buf + kOff;
      if (cur_len > 0) std::memcpy(base, prev_data, cur_len);
      data = base;
      ptr = base + cur_len;
      end = base + slot->cap;
      on_heap = true;
      tls_owner_ = slot;
      return;
    }
    char* priv = static_cast<char*>(std::malloc(new_cap));
    if (!priv) [[unlikely]]
      RFL_THROW_OR_ABORT(std::bad_alloc());
    if (cur_len > 0) std::memcpy(priv, prev_data, cur_len);
    data = priv;
    ptr = data + cur_len;
    end = data + new_cap;
    on_heap = true;
    tls_owner_ = nullptr;
    return;
  }

  if (tls_owner_) {
    constexpr std::size_t kOff = DirectJsonScratchSlot::kDataOffset;
    if (new_cap > kMax - kOff) [[unlikely]]
      RFL_THROW_OR_ABORT(std::bad_alloc());
    char* grown =
        static_cast<char*>(std::realloc(tls_owner_->buf, new_cap + kOff));
    if (!grown) [[unlikely]]
      RFL_THROW_OR_ABORT(std::bad_alloc());
    tls_owner_->buf = grown;
    tls_owner_->cap = new_cap;
    data = grown + kOff;
    ptr = data + cur_len;
    end = data + new_cap;
    return;
  }

  char* grown = static_cast<char*>(std::realloc(data, new_cap));
  if (!grown) [[unlikely]]
    RFL_THROW_OR_ABORT(std::bad_alloc());
  data = grown;
  ptr = data + cur_len;
  end = data + new_cap;
}

RFL_COLD void DirectJsonBuf::write_u64_slow(const std::uint64_t _v) {
  if (has_direct_output()) {
    char tmp[24];
    append(tmp, static_cast<std::size_t>(write_u64_fast(tmp, _v) - tmp));
    return;
  }
  grow(24);
  ptr = write_u64_fast(ptr, _v);
}

RFL_COLD void DirectJsonBuf::write_i64_slow(const std::int64_t _v) {
  if (has_direct_output()) {
    char tmp[24];
    append(tmp, static_cast<std::size_t>(write_i64_fast(tmp, _v) - tmp));
    return;
  }
  grow(24);
  ptr = write_i64_fast(ptr, _v);
}

RFL_COLD void DirectJsonBuf::write_double_slow(const double _v) {
  if (has_direct_output()) {
    char tmp[48];
    char* const next = write_f64_hot(tmp, _v);
    if (!next) [[unlikely]] {
      handle_non_finite_double(_v);
      return;
    }
    append(tmp, static_cast<std::size_t>(next - tmp));
    return;
  }
  grow(48);
  char* const next = write_f64_hot(ptr, _v);
  if (!next) [[unlikely]] {
    handle_non_finite_double(_v);
    return;
  }
  ptr = next;
}

void DirectJsonBuf::write_string_slow(const char* _s, const std::size_t _len,
                                      const std::size_t _pos) {
  static constexpr char kEscChar[128] = {
      0, 0, 0, 0, 0, 0, 0, 0, 'b', 't', 'n', 0, 'f', 'r', 0, 0,   0,    0, 0,
      0, 0, 0, 0, 0, 0, 0, 0, 0,   0,   0,   0, 0,   0,   0, '"', 0,    0, 0,
      0, 0, 0, 0, 0, 0, 0, 0, 0,   0,   0,   0, 0,   0,   0, 0,   0,    0, 0,
      0, 0, 0, 0, 0, 0, 0, 0, 0,   0,   0,   0, 0,   0,   0, 0,   0,    0, 0,
      0, 0, 0, 0, 0, 0, 0, 0, 0,   0,   0,   0, 0,   0,   0, 0,   '\\', 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0, 0,   0,   0,   0, 0,   0,   0, 0,   0,    0, 0,
      0, 0, 0, 0, 0, 0, 0, 0, 0,   0,   0,   0, 0,   0,
  };
  static constexpr char kHex[] = "0123456789ABCDEF";

  auto emit_one_special = [&](char*& dst, std::size_t& i) {
    const unsigned char c = static_cast<unsigned char>(_s[i]);
    if (c >= 0x80U) [[unlikely]] {
      const std::size_t ulen = validate_utf8_sequence(_s, i, _len);
      std::memcpy(dst, _s + i, ulen);
      dst += ulen;
      i += ulen;
    } else {
      const char esc = kEscChar[c];
      if (esc != 0) [[likely]] {
        dst[0] = '\\';
        dst[1] = esc;
        dst += 2;
      } else {
        dst[0] = '\\';
        dst[1] = 'u';
        dst[2] = '0';
        dst[3] = '0';
        dst[4] = kHex[c >> 4];
        dst[5] = kHex[c & 0x0F];
        dst += 6;
      }
      ++i;
    }
  };

  std::size_t i = _pos;
  while (i < _len) {
    const std::size_t rem = _len - i;
    std::size_t chunk = rem < 4096U ? rem : 4096U;
    if (!has_direct_output()) {
      ensure(chunk * 6U + 24U);
    } else {
      const std::size_t avail = static_cast<std::size_t>(end - ptr);
      const std::size_t fit = avail > 24U ? ((avail - 24U) / 6U) : 0U;
      if (fit < chunk) chunk = fit;
    }
    if (chunk >= 16U || (!has_direct_output() && chunk > 0U)) [[likely]] {
      const std::size_t chunk_end = i + chunk;
      char* dst = ptr;
      while (i < chunk_end) {
#if RFL_JSON_HAS_SSE2
        while (chunk_end - i >= 16U) {
          const __m128i v =
              _mm_loadu_si128(reinterpret_cast<const __m128i*>(_s + i));
          _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), v);
          const std::uint32_t mask = simd_bad_mask_16(v);
          if (mask != 0U) {
            const std::size_t adv =
                static_cast<std::size_t>(std::countr_zero(mask));
            dst += adv;
            i += adv;
            emit_one_special(dst, i);
            goto next_simd_iter;
          }
          dst += 16;
          i += 16;
        }
#elif RFL_JSON_HAS_NEON64
        while (chunk_end - i >= 16U) {
          const uint8x16_t v =
              vld1q_u8(reinterpret_cast<const std::uint8_t*>(_s + i));
          vst1q_u8(reinterpret_cast<std::uint8_t*>(dst), v);
          const std::uint64_t mask = simd_bad_mask_16(v);
          if (mask != 0ULL) {
            const std::size_t adv =
                static_cast<std::size_t>(std::countr_zero(mask)) >> 2;
            dst += adv;
            i += adv;
            emit_one_special(dst, i);
            goto next_simd_iter;
          }
          dst += 16;
          i += 16;
        }
#endif
        while (i < chunk_end) {
          const unsigned char c = static_cast<unsigned char>(_s[i]);
          if (c < 0x20U || c >= 0x80U || c == '"' || c == '\\') [[unlikely]] {
            emit_one_special(dst, i);
            break;
          }
          *dst++ = static_cast<char>(c);
          ++i;
        }
#if RFL_JSON_HAS_SSE2 || RFL_JSON_HAS_NEON64
      next_simd_iter:;
#endif
      }
      ptr = dst;
      continue;
    }
    // Exact-fit direct-bound tail: never reserves 6x on sparse escapes.
    while (i < _len) {
      const std::size_t r = _len - i;
      std::size_t avail = static_cast<std::size_t>(end - ptr);
      if (avail < 2U) [[unlikely]] {
        ensure((r < 4096U ? r : 4096U) + 16U);
        avail = static_cast<std::size_t>(end - ptr);
      }
      const std::size_t step = r < (avail - 1U) ? r : (avail - 1U);
      const std::size_t clean = copy_clean_json_ascii(ptr, _s + i, step);
      ptr += clean;
      i += clean;
      if (clean < step) {
        if (has_direct_output() && static_cast<std::size_t>(end - ptr) < 8U) {
          char tmp[8];
          char* dst = tmp;
          emit_one_special(dst, i);
          append(tmp, static_cast<std::size_t>(dst - tmp));
        } else {
          ensure(8);
          char* dst = ptr;
          emit_one_special(dst, i);
          ptr = dst;
        }
        break;
      }
    }
  }
  ensure(1);
  *ptr++ = '"';
}

[[noreturn]] RFL_COLD void DirectJsonBuf::throw_non_finite_double() {
  RFL_THROW_OR_ABORT(std::runtime_error(
      "An error occured while writing to JSON: nan or inf number is not "
      "allowed"));
}

RFL_COLD void DirectJsonBuf::handle_non_finite_double(const double _v) {
  if (!allow_inf_and_nan) {
    throw_non_finite_double();
  }
  if (std::isnan(_v)) {
    append("NaN", 3);
  } else if (std::signbit(_v)) {
    append("-Infinity", 9);
  } else {
    append("Infinity", 8);
  }
}

RFL_COLD char* DirectJsonBuf::write_non_finite_double_raw(
    char* const _p, const double _v, const bool _allow_inf_nan) {
  if (!_allow_inf_nan) {
    throw_non_finite_double();
  }
  if (std::isnan(_v)) {
    std::memcpy(_p, "NaN", 3);
    return _p + 3;
  }
  if (std::signbit(_v)) {
    std::memcpy(_p, "-Infinity", 9);
    return _p + 9;
  }
  std::memcpy(_p, "Infinity", 8);
  return _p + 8;
}

void DirectJsonBuf::write_to_ostream(std::ostream& _stream) const {
  std::size_t rem = size();
  const char* p = data;
  constexpr std::size_t kMaxChunk =
      static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max());
  while (rem > 0) {
    const std::size_t chunk = rem > kMaxChunk ? kMaxChunk : rem;
    _stream.write(p, static_cast<std::streamsize>(chunk));
    p += chunk;
    rem -= chunk;
  }
}

namespace {

inline bool may_4k_alias(const char* const _dst,
                         const char* const _src) noexcept {
  const std::uintptr_t diff = (reinterpret_cast<std::uintptr_t>(_dst) -
                               reinterpret_cast<std::uintptr_t>(_src)) &
                              std::uintptr_t{4095U};
  return diff > 0U && diff < 1024U;
}

inline void append_chunked_no_4k_alias(std::string& _out, const char* _src,
                                       const std::size_t _n) {
  _out.reserve(_n);
  if (!may_4k_alias(_out.data(), _src)) [[likely]] {
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
    _out.resize_and_overwrite(
        _n, [_src](char* const _dst, const std::size_t _len) noexcept {
          if (_len > 0U) std::memcpy(_dst, _src, _len);
          return _len;
        });
#else
    _out.assign(_src, _n);
#endif
    return;
  }
  // When `(dst - src) & 4095` lands in `(0, 1024)` on brk-heap allocations,
  // chunk copies in 1 KiB slices so standard C++20 `append` stays on
  // vectorized memcpy instead of glibc's ERMS `rep movsb` 4K-aliasing cliff.
  std::size_t off = 0U;
  while (off < _n) {
    const std::size_t chunk = (_n - off > 1024U) ? 1024U : (_n - off);
    _out.append(_src + off, chunk);
    off += chunk;
  }
}

}  // namespace

std::string DirectJsonBuf::to_string_large() const {
  std::string out;
  append_chunked_no_4k_alias(out, data, size());
  return out;
}

void DirectJsonBuf::write_string(const char* const _s, const std::size_t _len) {
  if (_len > (std::numeric_limits<std::size_t>::max)() - 8) [[unlikely]] {
    grow(_len);
  }
  ensure(_len + 2);
  *ptr++ = '"';
  const std::size_t done = copy_clean_json_ascii(ptr, _s, _len);
  ptr += done;
  if (done == _len) [[likely]] {
    *ptr++ = '"';
    return;
  }
  write_string_slow(_s, _len, done);
}

void DirectJsonBuf::write_key(const std::string_view _name, const bool _comma) {
  const std::size_t len = _name.size();
  if (len > (std::numeric_limits<std::size_t>::max)() - 8) [[unlikely]] {
    grow(len);
  }
  ensure(len + 4);
  if (_comma) *ptr++ = ',';
  *ptr++ = '"';
  const std::size_t done = copy_clean_json_ascii(ptr, _name.data(), len);
  ptr += done;
  if (done == len) [[likely]] {
    *ptr++ = '"';
  } else {
    write_string_slow(_name.data(), len, done);
  }
  put(':');
}

std::string write_direct_to_string_driver(DirectJsonWriteFn const _fn,
                                          const void* const _obj) {
  DirectJsonBuf buf;
  _fn(buf, _obj);
  return buf.to_string();
}

RFL_COLD void write_direct_via_tmp_cold(DirectJsonBuf& _buf,
                                        DirectJsonWriteFn const _fn,
                                        const void* const _obj) {
  DirectJsonBuf tmp;
  tmp.allow_inf_and_nan = _buf.allow_inf_and_nan;
  _fn(tmp, _obj);
  _buf.append(tmp.data, static_cast<std::size_t>(tmp.ptr - tmp.data));
}

char* copy_quoted_clean_json_ascii(char* const _dst, const char* const _s,
                                   const std::size_t _len) noexcept {
  *_dst = '"';
  const std::size_t clean = copy_clean_json_ascii(_dst + 1, _s, _len);
  if (clean == _len) [[likely]] {
    _dst[_len + 1] = '"';
    return _dst + _len + 2;
  }
  return nullptr;
}

RFL_COLD char* write_flat_str_escape_slow_cold(
    DirectJsonBuf& _buf, char* p, const std::string& _str,
    const std::size_t _rem_fixed, const std::size_t _dyn_rem,
    const std::size_t _saved_off) {
  *p++ = '"';
  const std::size_t slen = _str.size();
  const std::size_t clean = copy_clean_json_ascii(p, _str.data(), slen);
  _buf.ptr = p + clean;
  _buf.write_string_slow(_str.data(), slen, clean);
  constexpr std::size_t kMaxSz = (std::numeric_limits<std::size_t>::max)();
  const std::size_t rem_need =
      (_dyn_rem > kMaxSz - _rem_fixed) ? kMaxSz : (_rem_fixed + _dyn_rem);
  const std::size_t avail = static_cast<std::size_t>(_buf.end - _buf.ptr);
  if (avail < rem_need) [[unlikely]] {
    if (_buf.has_direct_output()) {
      if (!_buf.try_unlock_output_slack(rem_need)) {
        _buf.ptr = _buf.data + _saved_off;
        return nullptr;
      }
    } else {
      _buf.grow(rem_need);
    }
  }
  return _buf.ptr;
}

void DirectJsonBuf::to_string_into_large(std::string& _out) const {
  _out.clear();
  append_chunked_no_4k_alias(_out, data, size());
}

namespace {

inline void append_spaces(DirectJsonBuf& _buf, std::size_t _count) {
  static constexpr char kSpaces32[33] = "                                ";
  while (_count >= 32U) {
    _buf.append(kSpaces32, 32U);
    _count -= 32U;
  }
  if (_count > 0U) {
    _buf.append(kSpaces32, _count);
  }
}

inline void append_u16_hex(DirectJsonBuf& _buf, const std::uint32_t _u) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  char tmp[6] = {'\\',
                 'u',
                 kHex[(_u >> 12) & 0x0FU],
                 kHex[(_u >> 8) & 0x0FU],
                 kHex[(_u >> 4) & 0x0FU],
                 kHex[_u & 0x0FU]};
  _buf.append(tmp, 6U);
}

inline std::uint32_t decode_utf8_cp(const char* _p,
                                    const std::size_t _ulen) noexcept {
  const auto b0 = static_cast<unsigned char>(_p[0]);
  if (_ulen == 2U) {
    return (static_cast<std::uint32_t>(b0 & 0x1FU) << 6) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(_p[1]) &
                                      0x3FU);
  }
  if (_ulen == 3U) {
    return (static_cast<std::uint32_t>(b0 & 0x0FU) << 12) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(_p[1]) &
                                       0x3FU)
            << 6) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(_p[2]) &
                                      0x3FU);
  }
  return (static_cast<std::uint32_t>(b0 & 0x07U) << 18) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(_p[1]) & 0x3FU)
          << 12) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(_p[2]) & 0x3FU)
          << 6) |
         static_cast<std::uint32_t>(static_cast<unsigned char>(_p[3]) & 0x3FU);
}

void format_json_into_buf(DirectJsonBuf& _out, const std::string_view _compact,
                          const WriteFlag _flag) {
  const std::size_t indent_step =
      (_flag & pretty_two_spaces) ? 2U : ((_flag & pretty) ? 4U : 0U);
  const bool esc_unicode = (_flag & escape_unicode) != 0U;
  const bool esc_slashes = (_flag & escape_slashes) != 0U;
  const bool trailing_nl = (_flag & newline_at_end) != 0U;

  if (indent_step == 0U && !esc_unicode && !esc_slashes) {
    _out.append(_compact.data(), _compact.size());
    if (trailing_nl) _out.put('\n');
    return;
  }

  if (_compact.size() > 256U) {
    _out.reserve_hint(_compact.size() + (_compact.size() >> 1));
  }

  const char* p = _compact.data();
  const char* const end = p + _compact.size();
  std::size_t depth = 0U;

  while (p < end) {
    const char c = *p;
    if (c == '"') {
      const char* const str_start = p++;
      if (!esc_unicode && !esc_slashes) {
        while (p < end) {
          p = find_json_str_special(p, end);
          if (p >= end) break;
          if (*p == '"') {
            ++p;
            break;
          }
          if (*p == '\\') {
            p += (end - p >= 2) ? 2 : (end - p);
          } else {
            const std::size_t ulen = validate_utf8_len(p, end);
            p += (ulen > 0U) ? ulen : 1U;
          }
        }
        _out.append(str_start, static_cast<std::size_t>(p - str_start));
      } else {
        _out.put('"');
        while (p < end) {
          const unsigned char uc = static_cast<unsigned char>(*p);
          if (uc == '"') {
            _out.put('"');
            ++p;
            break;
          }
          if (uc == '\\') {
            if (end - p >= 2) {
              _out.append(p, 2U);
              p += 2;
            } else {
              _out.put(*p++);
            }
          } else if (uc == '/' && esc_slashes) {
            _out.append("\\/", 2U);
            ++p;
          } else if (uc >= 0x80U && esc_unicode) {
            const std::size_t ulen = validate_utf8_len(p, end);
            if (ulen == 0U) {
              _out.put(*p++);
              continue;
            }
            const std::uint32_t cp = decode_utf8_cp(p, ulen);
            p += ulen;
            if (cp <= 0xFFFFU) {
              append_u16_hex(_out, cp);
            } else {
              const std::uint32_t adj = cp - 0x10000U;
              append_u16_hex(_out, 0xD800U + (adj >> 10));
              append_u16_hex(_out, 0xDC00U + (adj & 0x3FFU));
            }
          } else {
            _out.put(*p++);
          }
        }
      }
      continue;
    }

    if (indent_step > 0U) {
      if (c == '{' || c == '[') {
        const char close_ch = (c == '{') ? '}' : ']';
        const char* next = skip_ws_fast(p + 1, end);
        if (next < end && *next == close_ch) {
          char pair[2] = {c, close_ch};
          _out.append(pair, 2U);
          p = next + 1;
        } else {
          char open_nl[2] = {c, '\n'};
          _out.append(open_nl, 2U);
          ++depth;
          append_spaces(_out, depth * indent_step);
          p = next;
        }
        continue;
      }
      if (c == '}' || c == ']') {
        if (depth > 0U) --depth;
        _out.put('\n');
        append_spaces(_out, depth * indent_step);
        _out.put(c);
        ++p;
        continue;
      }
      if (c == ',') {
        _out.append(",\n", 2U);
        append_spaces(_out, depth * indent_step);
        p = skip_ws_fast(p + 1, end);
        continue;
      }
      if (c == ':') {
        _out.append(": ", 2U);
        p = skip_ws_fast(p + 1, end);
        continue;
      }
      if (is_json_ws(c)) {
        p = skip_ws_fast(p + 1, end);
        continue;
      }
    }
    _out.put(c);
    ++p;
  }

  if (trailing_nl) {
    _out.put('\n');
  }
}

}  // namespace

std::string DirectJsonBuf::finish_flags_str(const WriteFlag _flag) const {
  if ((_flag & ~rfl::json::allow_inf_and_nan) == 0U) {
    return to_string();
  }
  DirectJsonBuf buf;
  format_json_into_buf(buf, std::string_view(data, size()), _flag);
  return buf.to_string();
}

void DirectJsonBuf::finish_flags_into(const WriteFlag _flag,
                                      std::string& _out) const {
  if ((_flag & ~rfl::json::allow_inf_and_nan) == 0U) {
    to_string_into(_out);
    return;
  }
  DirectJsonBuf buf;
  format_json_into_buf(buf, std::string_view(data, size()), _flag);
  buf.to_string_into(_out);
}

void DirectJsonBuf::finish_flags_stream(std::ostream& _stream,
                                        const WriteFlag _flag) const {
  if ((_flag & ~rfl::json::allow_inf_and_nan) == 0U) {
    write_to_ostream(_stream);
    return;
  }
  DirectJsonBuf buf;
  format_json_into_buf(buf, std::string_view(data, size()), _flag);
  buf.write_to_ostream(_stream);
}

void write_string_vector(DirectJsonBuf& _buf, const std::string* const _data,
                         const std::size_t _n) {
  auto write_one = [&_buf](const std::string& _s, const bool _comma) {
    const std::size_t slen = _s.size();
    if (slen > (std::numeric_limits<std::size_t>::max)() - 8U) [[unlikely]] {
      _buf.grow(slen);
    }
    _buf.ensure(slen + 3U);
    char* p = _buf.ptr;
    if (_comma) *p++ = ',';
    *p++ = '"';
    const std::size_t clean = copy_clean_json_ascii(p, _s.data(), slen);
    p += clean;
    if (clean == slen) [[likely]] {
      *p++ = '"';
      _buf.ptr = p;
    } else {
      _buf.ptr = p;
      _buf.write_string_slow(_s.data(), slen, clean);
    }
  };

  _buf.put('[');
  if (_n > 16U && !_buf.has_direct_output()) {
    const std::size_t max_sample = (_n >= 64U) ? 4U : 1U;
    const std::size_t start = _buf.size();
    std::size_t sampled = 0U;
    while (sampled < max_sample) {
      write_one(_data[sampled], sampled > 0U);
      ++sampled;
      if (_buf.on_heap || _buf.size() - start >= 1024U) break;
    }
    constexpr std::size_t kMaxReserve = std::size_t{32U} << 20;
    const std::size_t rem = _n - sampled;
    const std::size_t avg = (_buf.size() - start) / sampled;
    const std::size_t headroom = (avg >> 3) + 16U;
    const std::size_t per_elem =
        (avg > kMaxReserve - headroom)
            ? kMaxReserve
            : ((avg + headroom) > 32U ? (avg + headroom) : 32U);
    const std::size_t need =
        (rem < (kMaxReserve / per_elem)) ? (rem * per_elem) : kMaxReserve;
    _buf.reserve_hint(need);
    for (std::size_t i = sampled; i < _n; ++i) {
      write_one(_data[i], true);
    }
  } else {
    for (std::size_t i = 0; i < _n; ++i) {
      write_one(_data[i], i > 0U);
    }
  }
  _buf.put(']');
}

}  // namespace rfl::json::internal
