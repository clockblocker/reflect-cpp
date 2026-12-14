#include "rfl/json/internal/DirectJsonBuf.hpp"

#include <atomic>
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
  throw std::runtime_error(
      "An error occured while writing to JSON: invalid UTF-8 encoding in "
      "string");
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
    throw std::bad_alloc();
  }
  const std::size_t min_cap = cur_len + _need;

  if (out_str_) {
    const std::size_t max_sz = out_str_->max_size();
    if (min_cap > max_sz) [[unlikely]] {
      throw std::bad_alloc();
    }
    const std::size_t out_cap = out_str_->capacity();
    // Unlock already-allocated slack in `*out_str_` with zero reallocation,
    // capped per step so large slack (e.g. 1 MiB) never zero-fills far past
    // what the current payload needs.
    if (min_cap <= out_cap) {
      const std::size_t step = cur_cap < 65536U ? cur_cap : 65536U;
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
    // scratch (never calling illegal no-op resize_and_overwrite or triggering
    // std::string's 2x geometric doubling on speculative tail headroom), and
    // commit the exact final size once in `finish_into()`.
    spill_target_ = out_str_;
    out_str_ = nullptr;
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
        throw std::bad_alloc();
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
          throw std::bad_alloc();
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
      throw std::bad_alloc();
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
      throw std::bad_alloc();
    char* grown =
        static_cast<char*>(std::realloc(tls_owner_->buf, new_cap + kOff));
    if (!grown) [[unlikely]]
      throw std::bad_alloc();
    tls_owner_->buf = grown;
    tls_owner_->cap = new_cap;
    data = grown + kOff;
    ptr = data + cur_len;
    end = data + new_cap;
    return;
  }

  char* grown = static_cast<char*>(std::realloc(data, new_cap));
  if (!grown) [[unlikely]]
    throw std::bad_alloc();
  data = grown;
  ptr = data + cur_len;
  end = data + new_cap;
}

RFL_COLD RFL_NOINLINE void DirectJsonBuf::write_u64_slow(
    const std::uint64_t _v) {
  if (out_str_) {
    char tmp[24];
    append(tmp, static_cast<std::size_t>(write_u64_fast(tmp, _v) - tmp));
    return;
  }
  grow(24);
  ptr = write_u64_fast(ptr, _v);
}

RFL_COLD RFL_NOINLINE void DirectJsonBuf::write_i64_slow(
    const std::int64_t _v) {
  if (out_str_) {
    char tmp[24];
    append(tmp, static_cast<std::size_t>(write_i64_fast(tmp, _v) - tmp));
    return;
  }
  grow(24);
  ptr = write_i64_fast(ptr, _v);
}

RFL_COLD RFL_NOINLINE void DirectJsonBuf::write_double_slow(const double _v) {
  if (out_str_) {
    char tmp[48];
    char* const next = write_f64_hot(tmp, _v);
    if (!next) [[unlikely]]
      throw_non_finite_double();
    append(tmp, static_cast<std::size_t>(next - tmp));
    return;
  }
  grow(48);
  char* const next = write_f64_hot(ptr, _v);
  if (!next) [[unlikely]]
    throw_non_finite_double();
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
    if (!out_str_) {
      ensure(chunk * 6U + 24U);
    } else {
      const std::size_t avail = static_cast<std::size_t>(end - ptr);
      const std::size_t fit = avail > 24U ? ((avail - 24U) / 6U) : 0U;
      if (fit < chunk) chunk = fit;
    }
    if (chunk >= 16U || (!out_str_ && chunk > 0U)) [[likely]] {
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
        if (out_str_ && static_cast<std::size_t>(end - ptr) < 8U) {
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
  throw std::runtime_error(
      "An error occured while writing to JSON: nan or inf number is not "
      "allowed");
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

inline void append_chunked_no_4k_alias(std::string& _out, const char* _src,
                                       const std::size_t _n) {
  // Chunk large (>= 64 KiB) copies in 1 KiB slices so standard C++20
  // `reserve + append` stays on vectorized memcpy instead of glibc's ERMS
  // `rep movsb`, eliminating the ~10x-15x x86-64 4K-aliasing cliff whenever
  // `(dst - src) & 4095` lands in `(0, 1024)` on brk-heap allocations.
  _out.reserve(_n);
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

void DirectJsonBuf::to_string_into_large(std::string& _out) const {
  _out.clear();
  append_chunked_no_4k_alias(_out, data, size());
}

}  // namespace rfl::json::internal
