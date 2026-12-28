#include "rfl/json/Writer.hpp"

#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <ostream>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "json_escape_internal.hpp"
#include "numconv_internal.hpp"
#include "rfl/internal/base64.hpp"
#include "rfl/json/internal/DirectJsonUtf8.hpp"

namespace rfl::json {

namespace {

constexpr std::size_t kMaxBufSize =
    static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
constexpr std::size_t kScratchSoftCap = 256U * 1024U;
constexpr std::size_t kScratchHardCap = 4U * 1024U * 1024U;
constexpr std::uint32_t kScratchSmallSpillTrimCount = 8U;

std::size_t round_up_64k(const std::size_t n) noexcept {
  return (n <= kMaxBufSize - 65535U) ? ((n + 65535U) & ~std::size_t{65535U})
                                     : kMaxBufSize;
}

// Clamped 4x/1.5x growth (SIMP-146 / SIMP-190):
// - Below kScratchHardCap (4 MiB), grow 4x (16K -> 64K -> 256K -> 1M -> 4M)
//   and clamp to kScratchHardCap whenever min_cap <= kScratchHardCap so 2-4 MiB
//   payloads land cleanly on 4 MiB and remain TLS-cached without thrashing.
// - At >= 4 MiB, grow 1.5x (4M -> 6M -> 9M -> 13.5M -> 20.25M -> ...) rounded
//   to 64 KiB granularity so demand-driven growth above the 4 MiB speculative
//   cap bounds peak transient memory without extra doubling overshoot.
std::size_t compute_grown_cap(const std::size_t cur_cap,
                              const std::size_t min_cap) noexcept {
  std::size_t new_cap = 0U;
  if (cur_cap < kScratchHardCap) {
    new_cap = cur_cap <= kScratchHardCap / 4U ? (cur_cap * 4U)
                                              : kScratchHardCap;
  } else {
    const std::size_t add = cur_cap >> 1U;
    new_cap = cur_cap <= kMaxBufSize - add ? round_up_64k(cur_cap + add)
                                           : kMaxBufSize;
  }
  if (new_cap < min_cap) {
    if (min_cap <= kScratchHardCap) {
      new_cap = std::bit_ceil(min_cap);
    } else {
      new_cap = round_up_64k(min_cap);
    }
  }
  return new_cap;
}

inline bool may_4k_alias(const char* const _dst,
                         const char* const _src) noexcept {
#if (defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || \
     defined(_M_IX86)) &&                                           \
    !defined(_M_ARM64EC)
  const std::uintptr_t diff = (reinterpret_cast<std::uintptr_t>(_dst) -
                               reinterpret_cast<std::uintptr_t>(_src)) &
                              std::uintptr_t{4095U};
  return diff > 0U && diff < 1024U;
#else
  (void)_dst;
  (void)_src;
  return false;
#endif
}

void copy_into_reserved_string(std::string& _out, const char* const _src,
                               const std::size_t _n) noexcept {
  const bool alias = may_4k_alias(_out.data(), _src);
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
  _out.resize_and_overwrite(
      _n, [_src, alias](char* const _dst, const std::size_t _len) noexcept {
        if (!alias) [[likely]] {
          if (_len > 0U) std::memcpy(_dst, _src, _len);
        } else {
          // Copy in 1 KiB slices so x86 ERMS `rep movsb` cannot trigger
          // store-to-load 4K-aliasing pipeline stalls.
          std::size_t off = 0U;
          while (off < _len) {
            const std::size_t chunk =
                (_len - off > 1024U) ? 1024U : (_len - off);
            std::memcpy(_dst + off, _src + off, chunk);
            off += chunk;
          }
        }
        return _len;
      });
#else
  if (!alias) [[likely]] {
    _out.assign(_src, _n);
    return;
  }
  _out.clear();
  std::size_t off = 0U;
  while (off < _n) {
    const std::size_t chunk = (_n - off > 1024U) ? 1024U : (_n - off);
    _out.append(_src + off, chunk);
    off += chunk;
  }
#endif
}

void assign_no_4k_alias(std::string& _out, const char* const _src,
                        const std::size_t _n) {
  // When `_out` needs a larger buffer, allocate a fresh empty `std::string`
  // with exact `_n` capacity and swap after copying: avoids copying old
  // discarded bytes, avoids 2x growth overshoot on growing buffers, and
  // preserves strong exception safety if `reserve(_n)` throws.
  if (_out.capacity() < _n) {
    std::string tmp;
    tmp.reserve(_n);
    copy_into_reserved_string(tmp, _src, _n);
    _out.swap(tmp);
    return;
  }
  copy_into_reserved_string(_out, _src, _n);
}

inline const char* raw_skip_ws(const char* _p, const char* _end) noexcept {
  while (_p < _end &&
         (*_p == ' ' || *_p == '\t' || *_p == '\n' || *_p == '\r')) {
    ++_p;
  }
  return _p;
}

inline bool raw_decode_json_string(const char*& _p, const char* _end,
                                   std::string& _out) {
  if (_p >= _end || *_p != '"') return false;
  ++_p;
  _out.clear();
  while (_p < _end) {
    const char* const run = _p;
    const auto scan =
        internal::utf8_simd::scan_json_str_utf8_fused(_p, _end);
    if (!scan.valid || scan.stop == _end) return false;
    _p = scan.stop;
    _out.append(run, static_cast<std::size_t>(_p - run));
    if (*_p == '"') {
      ++_p;
      return true;
    }
    if (*_p != '\\' || _p + 1 >= _end) return false;
    ++_p;
    const char esc = *_p++;
    switch (esc) {
      case '"':
        _out.push_back('"');
        break;
      case '\\':
        _out.push_back('\\');
        break;
      case '/':
        _out.push_back('/');
        break;
      case 'b':
        _out.push_back('\b');
        break;
      case 'f':
        _out.push_back('\f');
        break;
      case 'n':
        _out.push_back('\n');
        break;
      case 'r':
        _out.push_back('\r');
        break;
      case 't':
        _out.push_back('\t');
        break;
      case 'u': {
        std::uint32_t cp = 0U;
        if (!detail::parse_json_unicode_escape(_p, _end, cp)) return false;
        detail::append_utf8_scalar(_out, cp);
        break;
      }
      default:
        return false;
    }
  }
  return false;
}

struct ScratchSlot {
  char* data = nullptr;
  std::size_t cap = 0U;
  std::uint32_t small_spills = 0U;
  std::atomic<std::uint32_t> refs{1U};
  std::atomic<bool> in_use{false};

  ~ScratchSlot() noexcept { std::free(data); }

  void release_ref() noexcept {
    if (refs.fetch_sub(1U, std::memory_order_acq_rel) == 1U) {
      delete this;
    }
  }
};

thread_local bool g_tls_scratch_destroyed = false;
thread_local bool g_tls_scratch_allocating = false;

struct ScratchSlotHolder {
  ScratchSlot* slot = nullptr;
  ~ScratchSlotHolder() noexcept {
    g_tls_scratch_destroyed = true;
    if (slot != nullptr) {
      slot->release_ref();
      slot = nullptr;
    }
  }
};

ScratchSlot* acquire_tls_scratch() noexcept {
  if (g_tls_scratch_destroyed || g_tls_scratch_allocating) [[unlikely]] {
    return nullptr;
  }
  thread_local ScratchSlotHolder holder;
  if (holder.slot == nullptr) {
    g_tls_scratch_allocating = true;
    ScratchSlot* const allocated = new (std::nothrow) ScratchSlot();
    g_tls_scratch_allocating = false;
    if (allocated == nullptr) return nullptr;
    holder.slot = allocated;
  }
  if (holder.slot->in_use.exchange(true, std::memory_order_acq_rel)) {
    // Reentrant serialization on the same thread falls back to private malloc.
    return nullptr;
  }
  holder.slot->refs.fetch_add(1U, std::memory_order_relaxed);
  return holder.slot;
}

void release_tls_scratch(ScratchSlot* const _slot, char* const _data,
                         const std::size_t _cap,
                         const std::size_t _used) noexcept {
  if (_cap > kScratchHardCap) {
    std::free(_data);
    _slot->data = nullptr;
    _slot->cap = 0U;
    _slot->small_spills = 0U;
  } else if (_cap > kScratchSoftCap && _used <= kScratchSoftCap) {
    if (++_slot->small_spills >= kScratchSmallSpillTrimCount) {
      std::free(_data);
      _slot->data = nullptr;
      _slot->cap = 0U;
      _slot->small_spills = 0U;
    } else {
      _slot->data = _data;
      _slot->cap = _cap;
    }
  } else {
    _slot->data = _data;
    _slot->cap = _cap;
    _slot->small_spills = 0U;
  }
  _slot->in_use.store(false, std::memory_order_release);
  _slot->release_ref();
}

inline void write_u16_hex(char* const _dst, const std::uint32_t _u) noexcept {
  static constexpr char kHex[] = "0123456789ABCDEF";
  _dst[0] = '\\';
  _dst[1] = 'u';
  _dst[2] = kHex[(_u >> 12) & 0x0FU];
  _dst[3] = kHex[(_u >> 8) & 0x0FU];
  _dst[4] = kHex[(_u >> 4) & 0x0FU];
  _dst[5] = kHex[_u & 0x0FU];
}

}  // namespace

namespace detail {

char* write_u64_fast(char* dst, const std::uint64_t v) noexcept {
  return internal::numconv::write_u64_inline(dst, v);
}

char* write_i64_fast(char* dst, const std::int64_t v) noexcept {
  std::uint64_t u;
  if (v < 0) {
    *dst++ = '-';
    u = std::uint64_t{0} - static_cast<std::uint64_t>(v);
  } else {
    u = static_cast<std::uint64_t>(v);
  }
  return write_u64_fast(dst, u);
}

}  // namespace detail

Writer::Writer(const WriteFlags flags) {
  if ((flags.raw() & ~detail::kValidWriteFlagsMask) != 0U) {
    throw std::invalid_argument("Unsupported JSON write flags.");
  }
  if (flags & pretty_two_spaces) {
    spaces_ = 2U;
  } else if (flags & pretty) {
    spaces_ = 4U;
  }
  escape_unicode_ = static_cast<bool>(flags & escape_unicode);
  escape_slashes_ = static_cast<bool>(flags & escape_slashes);
  newline_at_end_ = static_cast<bool>(flags & newline_at_end);
  key_escape_mask_ = static_cast<std::uint8_t>(
      detail::kKeyInvalidUtf8 |
      (escape_slashes_ ? detail::kKeyHasSlash : 0U) |
      (escape_unicode_ ? detail::kKeyHasNonAscii : 0U));
  // `inf_and_nan_as_null` takes precedence over `allow_inf_and_nan` in either
  // combination order.
  if (flags & inf_and_nan_as_null) {
    non_finite_ = NonFinitePolicy::as_null;
  } else if (flags & allow_inf_and_nan) {
    non_finite_ = NonFinitePolicy::allow_literal;
  } else {
    non_finite_ = NonFinitePolicy::reject;
  }
}

Writer::~Writer() noexcept {
  if (tls_owner_ != nullptr) {
    release_tls_scratch(static_cast<ScratchSlot*>(tls_owner_), data_,
                        static_cast<std::size_t>(end_ - data_),
                        static_cast<std::size_t>(ptr_ - data_));
  } else if (on_heap_) {
    std::free(data_);
  }
}

void Writer::grow(const std::size_t _need) const {
  const std::size_t used = static_cast<std::size_t>(ptr_ - data_);
  if (_need > kMaxBufSize - used) {
    throw std::bad_alloc();
  }
  const std::size_t min_cap = used + _need;
  if (!on_heap_) {
    if (ScratchSlot* const slot = acquire_tls_scratch(); slot != nullptr) {
      if (slot->data != nullptr && slot->cap >= min_cap) {
        char* const buf = slot->data;
        const std::size_t cap = slot->cap;
        slot->data = nullptr;
        slot->cap = 0U;
        if (used != 0U) std::memcpy(buf, data_, used);
        data_ = buf;
        ptr_ = buf + used;
        end_ = buf + cap;
        tls_owner_ = slot;
        on_heap_ = true;
        return;
      }
      const std::size_t new_cap = compute_grown_cap(
          slot->cap >= 16384U ? slot->cap : 4096U, min_cap);
      if (slot->data != nullptr) {
        std::free(slot->data);
        slot->data = nullptr;
        slot->cap = 0U;
      }
      char* const nb = static_cast<char*>(std::malloc(new_cap));
      if (nb == nullptr) {
        slot->in_use.store(false, std::memory_order_release);
        slot->release_ref();
        throw std::bad_alloc();
      }
      if (used != 0U) std::memcpy(nb, data_, used);
      data_ = nb;
      ptr_ = nb + used;
      end_ = nb + new_cap;
      tls_owner_ = slot;
      on_heap_ = true;
      return;
    }
    const std::size_t new_cap = compute_grown_cap(4096U, min_cap);
    char* const nb = static_cast<char*>(std::malloc(new_cap));
    if (nb == nullptr) {
      throw std::bad_alloc();
    }
    if (used != 0U) std::memcpy(nb, data_, used);
    data_ = nb;
    ptr_ = nb + used;
    end_ = nb + new_cap;
    on_heap_ = true;
    return;
  }

  const std::size_t cur_cap = static_cast<std::size_t>(end_ - data_);
  const std::size_t new_cap = compute_grown_cap(cur_cap, min_cap);
  char* const nb = static_cast<char*>(std::realloc(data_, new_cap));
  if (nb == nullptr) {
    throw std::bad_alloc();
  }
  data_ = nb;
  ptr_ = nb + used;
  end_ = nb + new_cap;
}

void Writer::grow_hint(const std::size_t _extra) const {
  const std::size_t used = static_cast<std::size_t>(ptr_ - data_);
  if (_extra > kMaxBufSize - used) {
    return;  // Advisory hint never throws on speculative overflow.
  }
  const std::size_t min_cap = used + _extra;
  const std::size_t cur_cap = static_cast<std::size_t>(end_ - data_);
  if (min_cap <= cur_cap) return;
  // Library adaptive hints clamp target capacity <= kScratchHardCap (4 MiB);
  // direct public `reserve_hint` calls requesting > 4 MiB round up to 64 KiB
  // granularity rather than doubling to power-of-2.
  const std::size_t new_cap =
      (min_cap <= kScratchHardCap)
          ? compute_grown_cap(cur_cap, min_cap)
          : round_up_64k(min_cap);
  if (!on_heap_) {
    if (new_cap <= kScratchHardCap) {
      if (ScratchSlot* const slot = acquire_tls_scratch(); slot != nullptr) {
        if (slot->data != nullptr && slot->cap >= min_cap) {
          char* const buf = slot->data;
          const std::size_t cap = slot->cap;
          slot->data = nullptr;
          slot->cap = 0U;
          if (used != 0U) std::memcpy(buf, data_, used);
          data_ = buf;
          ptr_ = buf + used;
          end_ = buf + cap;
          tls_owner_ = slot;
          on_heap_ = true;
          return;
        }
        if (slot->data != nullptr) {
          std::free(slot->data);
          slot->data = nullptr;
          slot->cap = 0U;
        }
        char* const nb = static_cast<char*>(std::malloc(new_cap));
        if (nb == nullptr) {
          slot->in_use.store(false, std::memory_order_release);
          slot->release_ref();
          return;  // Advisory hint: stay on current buffer on OOM.
        }
        if (used != 0U) std::memcpy(nb, data_, used);
        data_ = nb;
        ptr_ = nb + used;
        end_ = nb + new_cap;
        tls_owner_ = slot;
        on_heap_ = true;
        return;
      }
    }
    char* const nb = static_cast<char*>(std::malloc(new_cap));
    if (nb == nullptr) return;
    if (used != 0U) std::memcpy(nb, data_, used);
    data_ = nb;
    ptr_ = nb + used;
    end_ = nb + new_cap;
    on_heap_ = true;
    return;
  }
  char* const nb = static_cast<char*>(std::realloc(data_, new_cap));
  if (nb == nullptr) return;
  data_ = nb;
  ptr_ = nb + used;
  end_ = nb + new_cap;
}

std::string Writer::finish_large(const std::size_t _n) const {
  std::string out;
  assign_no_4k_alias(out, data_, _n);
  return out;
}

void Writer::finish_into_large(std::string& _out, const std::size_t _n) const {
  assign_no_4k_alias(_out, data_, _n);
}

void Writer::finish_stream(std::ostream& _stream) && {
  if (newline_at_end_) put('\n');
  const char* p = data_;
  std::size_t rem = static_cast<std::size_t>(ptr_ - data_);
  constexpr std::size_t kMaxChunk =
      static_cast<std::size_t>((std::numeric_limits<std::streamsize>::max)());
  while (rem > 0U) {
    const std::size_t chunk = rem > kMaxChunk ? kMaxChunk : rem;
    _stream.write(p, static_cast<std::streamsize>(chunk));
    if (!_stream) break;
    p += chunk;
    rem -= chunk;
  }
}

void Writer::indent() const {
  if (spaces_ != 0U) {
    if (depth_ > (kMaxBufSize - 1U) / spaces_) {
      throw std::bad_alloc();
    }
    const std::size_t n_spaces = depth_ * spaces_;
    ensure(1U + n_spaces);
    *ptr_++ = '\n';
    if (n_spaces != 0U) {
      std::memset(ptr_, ' ', n_spaces);
      ptr_ += n_spaces;
    }
  }
}

void Writer::key(std::string_view name, OutputObjectType* p) const {
  separate(p->empty);
  quote(name);
  if (spaces_ != 0U) {
    append_raw(": ", 2U);
  } else {
    put(':');
  }
}

void Writer::key_prepared_pretty_slow(const char* const pk_data,
                                      const std::uint32_t pk_size,
                                      const bool was_empty,
                                      const std::size_t value_slack) const {
  OutputObjectType tmp{was_empty};
  separate(tmp.empty);
  const std::size_t len = static_cast<std::size_t>(pk_size) - 1U;
  ensure(len + value_slack);
  std::memcpy(ptr_, pk_data + 1U, len);
  ptr_ += len;
}

void Writer::key_prepared_escape_slow(const char* const raw_data,
                                      const std::size_t raw_size,
                                      const bool was_empty,
                                      const std::size_t value_slack) const {
  OutputObjectType tmp{was_empty};
  key(std::string_view(raw_data, raw_size), &tmp);
  if (value_slack != 0U) {
    ensure(value_slack);
  }
}

void Writer::quote(std::string_view value) const {
  if (escape_unicode_ || escape_slashes_) [[unlikely]] {
    quote_flagged(value);
    return;
  }
  const std::size_t n = value.size();
  if (n > kMaxBufSize - 2U) {
    throw std::bad_alloc();
  }
  ensure(n + 2U);
  ptr_[0] = '"';
  const std::size_t i =
      detail::copy_clean_ascii_json_swar(ptr_ + 1U, value.data(), n);
  if (i == n) [[likely]] {
    ptr_[1U + n] = '"';
    ptr_ += n + 2U;
    return;
  }
  ptr_ += 1U + i;
  quote_tail_slow(value.substr(i));
}

void Writer::quote_tail_slow(std::string_view value) const {
  while (!value.empty()) {
    const std::size_t avail = static_cast<std::size_t>(end_ - ptr_);
    if (avail <= 1U) {
      grow(64U);
    }
    const std::size_t cur_avail = static_cast<std::size_t>(end_ - ptr_);
    const auto copy = internal::utf8_simd::copy_json_str_utf8_escaped(
        ptr_, cur_avail - 1U, value.data(), value.size());
    if (!copy.valid) [[unlikely]] {
      throw std::runtime_error("Invalid UTF-8 in JSON string.");
    }
    ptr_ += copy.dst_written;
    value.remove_prefix(copy.src_consumed);
    if (!value.empty()) {
      const std::size_t rem = value.size();
      const std::size_t extra = rem < 4096U ? rem : 4096U;
      const std::size_t need =
          (rem > kMaxBufSize - extra - 16U) ? rem : (rem + extra + 16U);
      grow(need < 64U ? 64U : need);
    }
  }
  put('"');
}

void Writer::quote_flagged(const std::string_view value) const {
  put('"');
  const char* const data = value.data();
  const std::size_t n = value.size();
  std::size_t i = 0U;
  std::size_t run_start = 0U;

  auto flush_run = [&](const std::size_t _end) {
    if (_end > run_start) {
      append_raw(data + run_start, _end - run_start);
    }
  };

  while (i < n) {
    const auto c = static_cast<unsigned char>(data[i]);
    if (c < 0x80U) {
      if (c >= 0x20U && c != '"' && c != '\\' &&
          (!escape_slashes_ || c != '/')) {
        ++i;
        continue;
      }
      flush_run(i);
      switch (c) {
        case '"':
          append_raw("\\\"", 2U);
          break;
        case '\\':
          append_raw("\\\\", 2U);
          break;
        case '/':
          append_raw("\\/", 2U);
          break;
        case '\b':
          append_raw("\\b", 2U);
          break;
        case '\f':
          append_raw("\\f", 2U);
          break;
        case '\n':
          append_raw("\\n", 2U);
          break;
        case '\r':
          append_raw("\\r", 2U);
          break;
        case '\t':
          append_raw("\\t", 2U);
          break;
        default:
          ensure(6U);
          write_u16_hex(ptr_, c);
          ptr_ += 6U;
          break;
      }
      ++i;
      run_start = i;
    } else {
      std::uint32_t cp = 0U;
      const std::size_t ulen = detail::decode_utf8_strict(data + i, n - i, cp);
      if (ulen == 0U) {
        throw std::runtime_error("Invalid UTF-8 in JSON string.");
      }
      if (escape_unicode_) {
        flush_run(i);
        if (cp <= 0xFFFFU) {
          ensure(6U);
          write_u16_hex(ptr_, cp);
          ptr_ += 6U;
        } else {
          const std::uint32_t adj = cp - 0x10000U;
          ensure(12U);
          write_u16_hex(ptr_, 0xD800U + (adj >> 10));
          write_u16_hex(ptr_ + 6U, 0xDC00U + (adj & 0x3FFU));
          ptr_ += 12U;
        }
        i += ulen;
        run_start = i;
      } else {
        i += ulen;
      }
    }
  }
  flush_run(n);
  put('"');
}

void Writer::write_raw(const std::string_view raw) const {
  if (raw.empty()) {
    append_raw("null", 4U);
    return;
  }
  if (spaces_ == 0U && !escape_unicode_ && !escape_slashes_) [[likely]] {
    append_raw(raw.data(), raw.size());
    return;
  }

  // Streaming single-pass zero-DOM reformatter for pretty/escaped output.
  const std::size_t saved_depth = depth_;
  const char* p = raw.data();
  const char* const end = p + raw.size();
  std::string str_tmp;

  p = raw_skip_ws(p, end);
  while (p < end) {
    const char c = *p;
    if (c == '{' || c == '[') {
      const char close_ch = (c == '{') ? '}' : ']';
      const char* const next = raw_skip_ws(p + 1, end);
      if (next < end && *next == close_ch) {
        put(c);
        put(close_ch);
        p = raw_skip_ws(next + 1, end);
      } else {
        open(c);
        indent();
        p = next;
      }
    } else if (c == '}' || c == ']') {
      if (depth_ > saved_depth) {
        close(c, false);
      } else {
        put(c);
      }
      p = raw_skip_ws(p + 1, end);
    } else if (c == ',') {
      put(',');
      indent();
      p = raw_skip_ws(p + 1, end);
    } else if (c == ':') {
      append_raw(spaces_ ? ": " : ":", spaces_ ? 2U : 1U);
      p = raw_skip_ws(p + 1, end);
    } else if (c == '"') {
      if (escape_unicode_ || escape_slashes_) {
        if (!raw_decode_json_string(p, end, str_tmp)) {
          depth_ = saved_depth;
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
          throw std::runtime_error("Invalid raw JSON string.");
#else
          std::abort();
#endif
        }
        quote_flagged(str_tmp);
      } else {
        const char* const start = p++;
        while (p < end) {
          if (*p == '\\') {
            p += (p + 1 < end) ? 2 : 1;
          } else if (*p == '"') {
            ++p;
            break;
          } else {
            ++p;
          }
        }
        append_raw(start, static_cast<std::size_t>(p - start));
      }
      p = raw_skip_ws(p, end);
    } else {
      const char* const start = p;
      while (p < end && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r' &&
             *p != ',' && *p != ']' && *p != '}' && *p != ':') {
        ++p;
      }
      append_raw(start, static_cast<std::size_t>(p - start));
      p = raw_skip_ws(p, end);
    }
  }
  depth_ = saved_depth;
}

void Writer::write_bytestring(const Bytestring& value) const {
  const std::size_t n = value.size();
  const std::size_t groups = n / 3U + (n % 3U != 0U ? 1U : 0U);
  if (!escape_slashes_) [[likely]] {
    if (groups > (kMaxBufSize - 2U) / 4U) {
      throw std::bad_alloc();
    }
    const std::size_t enc_len = groups * 4U;
    ensure(enc_len + 2U);
    *ptr_++ = '"';
    ptr_ = rfl::internal::encode_base64_raw<false>(ptr_, value.data(), n);
    *ptr_++ = '"';
    return;
  }
  put('"');
  constexpr std::size_t kRawChunk = 3072U;
  const std::byte* const src = value.data();
  std::size_t off = 0U;
  while (off < n) {
    const std::size_t chunk = (n - off) > kRawChunk ? kRawChunk : (n - off);
    const std::size_t chunk_groups = chunk / 3U + (chunk % 3U != 0U ? 1U : 0U);
    ensure(chunk_groups * 8U);
    ptr_ = rfl::internal::encode_base64_raw<true>(ptr_, src + off, chunk);
    off += chunk;
  }
  put('"');
}

namespace detail {

char* write_f64_fast(char* const dst, const double value) noexcept {
  return internal::numconv::write_f64_raw(dst, value);
}

}  // namespace detail

void Writer::write_f64(const double value) const {
  ensure(64U);
  char* const end = internal::numconv::write_f64_raw(ptr_, value);
  if (!end) [[unlikely]] {
    write_f64_nonfinite(value);
    return;
  }
  ptr_ = end;
}

void Writer::write_f64_nonfinite(const double value) const {
  if (non_finite_ == NonFinitePolicy::as_null) {
    append_raw("null", 4U);
    return;
  }
  if (non_finite_ == NonFinitePolicy::allow_literal) {
    // Inspect IEEE-754 bits directly so `-ffinite-math-only` cannot fold away
    // NaN/Infinity classification. `write_f64_raw` returns nullptr iff the
    // 11-bit exponent is all 1s (0x7FF).
    const std::uint64_t bits = std::bit_cast<std::uint64_t>(value);
    constexpr std::uint64_t kMantissaMask = (std::uint64_t{1} << 52) - 1ULL;
    if ((bits & kMantissaMask) != 0ULL) {
      append_raw("NaN", 3U);
    } else if ((bits >> 63) != 0ULL) {
      append_raw("-Infinity", 9U);
    } else {
      append_raw("Infinity", 8U);
    }
    return;
  }
  throw std::runtime_error("Cannot encode a nonfinite JSON number.");
}

bool Writer::write_compact_f64_pairs(const double* const _vals,
                                     const std::size_t _count,
                                     const bool _leading_comma) const {
  if (spaces_ != 0U) [[unlikely]] {
    return false;
  }
  if (_count == 0U) [[unlikely]] {
    return true;
  }
  ensure(114U);
  char* p = ptr_;
  if (_leading_comma) {
    *p++ = ',';
  }
  *p++ = '[';
  std::size_t j = 0U;
  while (j < _count) {
    const std::size_t rem = _count - j;
    const std::size_t chunk = rem < 64U ? rem : 64U;
    const std::size_t need = chunk * 60U + 48U;
    if (static_cast<std::size_t>(end_ - p) < need) [[unlikely]] {
      ptr_ = p;
      grow(need);
      p = ptr_;
    }
    const std::size_t limit = j + chunk;
    for (; j < limit; ++j) {
      const double v0 = _vals[j * 2U];
      if (char* const next0 = internal::numconv::write_f64_raw(p, v0))
          [[likely]] {
        p = next0;
      } else {
        ptr_ = p;
        write_f64_nonfinite(v0);
        ensure((limit - j) * 60U + 48U);
        p = ptr_;
      }
      *p++ = ',';
      const double v1 = _vals[j * 2U + 1U];
      if (char* const next1 = internal::numconv::write_f64_raw(p, v1))
          [[likely]] {
        p = next1;
      } else {
        ptr_ = p;
        write_f64_nonfinite(v1);
        ensure((limit - j) * 60U + 48U);
        p = ptr_;
      }
      std::memcpy(p, "],[", 3U);
      p += 3U;
    }
  }
  p -= 2U;
  ptr_ = p;
  return true;
}

bool Writer::write_compact_f64_array(const double* const _vals,
                                     const std::size_t _count) const {
  if (spaces_ != 0U) [[unlikely]] {
    return false;
  }
  if (_count == 0U) [[unlikely]] {
    return true;
  }
  ensure(64U);
  char* p = ptr_;
  char* e = end_;
  for (std::size_t i = 0U; i < _count; ++i) {
    if (static_cast<std::size_t>(e - p) < 64U) [[unlikely]] {
      ptr_ = p;
      grow(64U);
      p = ptr_;
      e = end_;
    }
    if (i != 0U) [[likely]] {
      *p++ = ',';
    }
    const double v = _vals[i];
    if (char* const next = internal::numconv::write_f64_raw(p, v)) [[likely]] {
      p = next;
    } else {
      ptr_ = p;
      write_f64_nonfinite(v);
      p = ptr_;
      e = end_;
    }
  }
  ptr_ = p;
  return true;
}

bool Writer::write_compact_f32_array(const float* const _vals,
                                     const std::size_t _count) const {
  if (spaces_ != 0U) [[unlikely]] {
    return false;
  }
  if (_count == 0U) [[unlikely]] {
    return true;
  }
  ensure(64U);
  char* p = ptr_;
  char* e = end_;
  for (std::size_t i = 0U; i < _count; ++i) {
    if (static_cast<std::size_t>(e - p) < 64U) [[unlikely]] {
      ptr_ = p;
      grow(64U);
      p = ptr_;
      e = end_;
    }
    if (i != 0U) [[likely]] {
      *p++ = ',';
    }
    const double v = static_cast<double>(_vals[i]);
    if (char* const next = internal::numconv::write_f64_raw(p, v)) [[likely]] {
      p = next;
    } else {
      ptr_ = p;
      write_f64_nonfinite(v);
      p = ptr_;
      e = end_;
    }
  }
  ptr_ = p;
  return true;
}

bool Writer::write_compact_i64_array(const std::int64_t* const _vals,
                                     const std::size_t _count) const {
  if (spaces_ != 0U) [[unlikely]] {
    return false;
  }
  if (_count == 0U) [[unlikely]] {
    return true;
  }
  ensure(32U);
  char* p = ptr_;
  char* e = end_;
  for (std::size_t i = 0U; i < _count; ++i) {
    if (static_cast<std::size_t>(e - p) < 32U) [[unlikely]] {
      ptr_ = p;
      grow(32U);
      p = ptr_;
      e = end_;
    }
    if (i != 0U) [[likely]] {
      *p++ = ',';
    }
    const std::int64_t sv = _vals[i];
    std::uint64_t u;
    if (sv < 0) {
      *p++ = '-';
      u = std::uint64_t{0} - static_cast<std::uint64_t>(sv);
    } else {
      u = static_cast<std::uint64_t>(sv);
    }
    p = internal::numconv::write_u64_inline(p, u);
  }
  ptr_ = p;
  return true;
}

bool Writer::write_compact_u64_array(const std::uint64_t* const _vals,
                                     const std::size_t _count) const {
  if (spaces_ != 0U) [[unlikely]] {
    return false;
  }
  if (_count == 0U) [[unlikely]] {
    return true;
  }
  ensure(32U);
  char* p = ptr_;
  char* e = end_;
  for (std::size_t i = 0U; i < _count; ++i) {
    if (static_cast<std::size_t>(e - p) < 32U) [[unlikely]] {
      ptr_ = p;
      grow(32U);
      p = ptr_;
      e = end_;
    }
    if (i != 0U) [[likely]] {
      *p++ = ',';
    }
    p = internal::numconv::write_u64_inline(p, _vals[i]);
  }
  ptr_ = p;
  return true;
}

bool Writer::write_compact_i32_array(const std::int32_t* const _vals,
                                     const std::size_t _count) const {
  if (spaces_ != 0U) [[unlikely]] {
    return false;
  }
  if (_count == 0U) [[unlikely]] {
    return true;
  }
  ensure(32U);
  char* p = ptr_;
  char* e = end_;
  for (std::size_t i = 0U; i < _count; ++i) {
    if (static_cast<std::size_t>(e - p) < 32U) [[unlikely]] {
      ptr_ = p;
      grow(32U);
      p = ptr_;
      e = end_;
    }
    if (i != 0U) [[likely]] {
      *p++ = ',';
    }
    const std::int64_t sv = static_cast<std::int64_t>(_vals[i]);
    std::uint64_t u;
    if (sv < 0) {
      *p++ = '-';
      u = std::uint64_t{0} - static_cast<std::uint64_t>(sv);
    } else {
      u = static_cast<std::uint64_t>(sv);
    }
    p = internal::numconv::write_u64_inline(p, u);
  }
  ptr_ = p;
  return true;
}

bool Writer::write_compact_u32_array(const std::uint32_t* const _vals,
                                     const std::size_t _count) const {
  if (spaces_ != 0U) [[unlikely]] {
    return false;
  }
  if (_count == 0U) [[unlikely]] {
    return true;
  }
  ensure(32U);
  char* p = ptr_;
  char* e = end_;
  for (std::size_t i = 0U; i < _count; ++i) {
    if (static_cast<std::size_t>(e - p) < 32U) [[unlikely]] {
      ptr_ = p;
      grow(32U);
      p = ptr_;
      e = end_;
    }
    if (i != 0U) [[likely]] {
      *p++ = ',';
    }
    p = internal::numconv::write_u64_inline(
        p, static_cast<std::uint64_t>(_vals[i]));
  }
  ptr_ = p;
  return true;
}

}  // namespace rfl::json
