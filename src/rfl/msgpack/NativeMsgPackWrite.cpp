#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "rfl/Bytestring.hpp"
#include "rfl/Generic.hpp"
#include "rfl/Omittable.hpp"
#include "rfl/Present.hpp"
#include "rfl/internal/always_inline.hpp"
#include "rfl/internal/cold.hpp"
#include "rfl/internal/exceptions.hpp"
#include "rfl/internal/noinline.hpp"
#include "rfl/msgpack/Raw.hpp"
#include "NativeMsgPackCommon.hpp"

namespace rfl::msgpack::native::internal {

// ---------------------------------------------------------------------------
// DirectMsgPackScratchSlot (re-entrancy-safe TLS scratch for > 16 KiB writes)
// ---------------------------------------------------------------------------

struct DirectMsgPackScratchSlot {
  static constexpr std::size_t kSoftRetainedBytes = std::size_t{256U} << 10;
  static constexpr std::size_t kHardMaxRetainedBytes = std::size_t{4U} << 20;
  static constexpr std::uint32_t kTrimAfterSmallSpills = 8U;
  static constexpr std::size_t kDataOffset = 2048U;
  std::byte* buf = nullptr;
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

thread_local bool g_direct_mp_scratch_destroyed = false;

struct DirectMsgPackThreadScratchHolder {
  DirectMsgPackScratchSlot* slot = nullptr;

  DirectMsgPackScratchSlot* get_or_create() noexcept {
    if (!slot) [[unlikely]] {
      slot = new (std::nothrow) DirectMsgPackScratchSlot();
    }
    return slot;
  }

  ~DirectMsgPackThreadScratchHolder() noexcept {
    g_direct_mp_scratch_destroyed = true;
    if (slot) {
      slot->release_ref();
      slot = nullptr;
    }
  }
};

DirectMsgPackScratchSlot* thread_mp_scratch_slot() noexcept {
  if (g_direct_mp_scratch_destroyed) [[unlikely]] {
    return nullptr;
  }
  thread_local DirectMsgPackThreadScratchHolder holder;
  return holder.get_or_create();
}

// ---------------------------------------------------------------------------
// Compact Register-Pointer & Slow-Path Encoders
// ---------------------------------------------------------------------------

RFL_NOINLINE std::byte* put_uint_slow(std::byte* _p,
                                      const std::uint64_t _v) noexcept {
  if (_v <= 0xffULL) {
    _p[0] = std::byte{0xcc};
    _p[1] = static_cast<std::byte>(_v);
    return _p + 2;
  }
  if (_v <= 0xffffULL) {
    _p[0] = std::byte{0xcd};
    store_be16(_p + 1, static_cast<std::uint16_t>(_v));
    return _p + 3;
  }
  if (_v <= 0xffffffffULL) {
    _p[0] = std::byte{0xce};
    store_be32(_p + 1, static_cast<std::uint32_t>(_v));
    return _p + 5;
  }
  _p[0] = std::byte{0xcf};
  store_be64(_p + 1, _v);
  return _p + 9;
}

RFL_NOINLINE std::byte* put_int_slow(std::byte* _p,
                                     const std::int64_t _v) noexcept {
  if (_v >= 0) {
    return put_uint_slow(_p, static_cast<std::uint64_t>(_v));
  }
  if (_v >= -32) {
    *_p = static_cast<std::byte>(static_cast<std::uint8_t>(_v));
    return _p + 1;
  }
  if (_v >= -128) {
    _p[0] = std::byte{0xd0};
    _p[1] = static_cast<std::byte>(static_cast<std::uint8_t>(_v));
    return _p + 2;
  }
  if (_v >= -32768) {
    _p[0] = std::byte{0xd1};
    store_be16(_p + 1,
               static_cast<std::uint16_t>(static_cast<std::int16_t>(_v)));
    return _p + 3;
  }
  if (_v >= std::numeric_limits<std::int32_t>::min()) {
    _p[0] = std::byte{0xd2};
    store_be32(_p + 1,
               static_cast<std::uint32_t>(static_cast<std::int32_t>(_v)));
    return _p + 5;
  }
  _p[0] = std::byte{0xd3};
  store_be64(_p + 1, static_cast<std::uint64_t>(_v));
  return _p + 9;
}

RFL_ALWAYS_INLINE std::byte* put_uint_at(std::byte* _p,
                                         const std::uint64_t _v) noexcept {
  if (_v <= 0x7fULL) [[likely]] {
    *_p = static_cast<std::byte>(_v);
    return _p + 1;
  }
  return put_uint_slow(_p, _v);
}

RFL_ALWAYS_INLINE std::byte* put_int_at(std::byte* _p,
                                        const std::int64_t _v) noexcept {
  if (static_cast<std::uint64_t>(_v) <= 0x7fULL) [[likely]] {
    *_p = static_cast<std::byte>(_v);
    return _p + 1;
  }
  return put_int_slow(_p, _v);
}

RFL_ALWAYS_INLINE std::byte* put_f32_at(std::byte* _p,
                                        const float _v) noexcept {
  _p[0] = std::byte{0xca};
  store_be32(_p + 1, std::bit_cast<std::uint32_t>(_v));
  return _p + 5;
}

RFL_ALWAYS_INLINE std::byte* put_f64_at(std::byte* _p,
                                        const double _v) noexcept {
  _p[0] = std::byte{0xcb};
  store_be64(_p + 1, std::bit_cast<std::uint64_t>(_v));
  return _p + 9;
}

RFL_ALWAYS_INLINE std::byte* put_map_header_at(std::byte* _p,
                                               const std::size_t _n) noexcept {
  if (_n <= 15U) [[likely]] {
    *_p = static_cast<std::byte>(0x80U | _n);
    return _p + 1;
  }
  if (_n <= 0xffffU) {
    _p[0] = std::byte{0xde};
    store_be16(_p + 1, static_cast<std::uint16_t>(_n));
    return _p + 3;
  }
  _p[0] = std::byte{0xdf};
  store_be32(_p + 1, static_cast<std::uint32_t>(_n));
  return _p + 5;
}

RFL_COLD RFL_NOINLINE std::size_t mp_decode_wide_key_size(
    const std::byte* const _p) noexcept {
  const auto b = static_cast<std::uint8_t>(_p[0]);
  if (b == 0xdaU) {
    return 3U + static_cast<std::size_t>(load_be16(_p + 1));
  }
  if (b == 0xdbU) {
    return 5U + static_cast<std::size_t>(load_be32(_p + 1));
  }
  if (b == 0xd9U) {
    return 2U + static_cast<std::size_t>(static_cast<std::uint8_t>(_p[1]));
  }
  return 1U + static_cast<std::size_t>(b & 0x1fU);
}

RFL_ALWAYS_INLINE std::uint8_t load_u8_at(const std::byte* const _p) noexcept {
  return static_cast<std::uint8_t>(*_p);
}

RFL_ALWAYS_INLINE std::uint32_t load_u32_at(const std::byte* const _p) noexcept {
  std::uint32_t v = 0;
  std::memcpy(&v, _p, sizeof(v));
  return v;
}

RFL_ALWAYS_INLINE MpWriteFieldDesc load_write_desc(
    const std::byte* const _fields_raw, const std::size_t _i) noexcept {
  MpWriteFieldDesc fd{};
  std::memcpy(&fd, _fields_raw + _i * sizeof(MpWriteFieldDesc), sizeof(fd));
  return fd;
}

RFL_ALWAYS_INLINE std::size_t mp_resolve_key_size(
    const std::uint8_t _stored_size,
    const std::byte* const _key_ptr) noexcept {
  if (_stored_size != kMpWriteWideKeySize) [[likely]] {
    return _stored_size;
  }
  return mp_decode_wide_key_size(_key_ptr);
}

RFL_ALWAYS_INLINE std::byte* copy_key_fast(std::byte* _dst,
                                           const std::byte* _src,
                                           const std::size_t _len) noexcept {
  if (_len <= 16U) [[likely]] {
    if (_len >= 8U) {
      std::uint64_t a = 0;
      std::uint64_t b = 0;
      std::memcpy(&a, _src, 8U);
      std::memcpy(&b, _src + _len - 8U, 8U);
      std::memcpy(_dst, &a, 8U);
      std::memcpy(_dst + _len - 8U, &b, 8U);
    } else if (_len >= 4U) {
      std::uint32_t a = 0;
      std::uint32_t b = 0;
      std::memcpy(&a, _src, 4U);
      std::memcpy(&b, _src + _len - 4U, 4U);
      std::memcpy(_dst, &a, 4U);
      std::memcpy(_dst + _len - 4U, &b, 4U);
    } else if (_len >= 2U) {
      std::uint16_t a = 0;
      std::uint16_t b = 0;
      std::memcpy(&a, _src, 2U);
      std::memcpy(&b, _src + _len - 2U, 2U);
      std::memcpy(_dst, &a, 2U);
      std::memcpy(_dst + _len - 2U, &b, 2U);
    } else if (_len == 1U) {
      *_dst = *_src;
    }
    return _dst + _len;
  }
  if (_len <= 32U) [[likely]] {
    std::byte a[16];
    std::byte b[16];
    std::memcpy(a, _src, 16U);
    std::memcpy(b, _src + _len - 16U, 16U);
    std::memcpy(_dst, a, 16U);
    std::memcpy(_dst + _len - 16U, b, 16U);
    return _dst + _len;
  }
  std::memcpy(_dst, _src, _len);
  return _dst + _len;
}

RFL_ALWAYS_INLINE std::byte* put_str_at(std::byte* _p, const char* _s,
                                        const std::size_t _n) noexcept {
  if (_n <= 31U) [[likely]] {
    *_p++ = static_cast<std::byte>(0xa0U | _n);
  } else if (_n <= 0xffU) {
    _p[0] = std::byte{0xd9};
    _p[1] = static_cast<std::byte>(_n);
    _p += 2;
  } else {
    _p[0] = std::byte{0xda};
    store_be16(_p + 1, static_cast<std::uint16_t>(_n));
    _p += 3;
  }
  return copy_key_fast(_p, reinterpret_cast<const std::byte*>(_s), _n);
}

RFL_COLD RFL_NOINLINE std::byte* write_str_in_reg_slow(
    DirectMsgPackBuf& _buf, std::byte* _p, const std::size_t _reserve_fixed,
    const char* _s, const std::size_t _n) {
  _buf.ptr = _p;
  _buf.write_str(_s, _n);
  if (static_cast<std::size_t>(_buf.end - _buf.ptr) < _reserve_fixed)
      [[unlikely]] {
    _buf.grow(_reserve_fixed);
  }
  return _buf.ptr;
}

RFL_COLD RFL_NOINLINE std::byte* write_raw_in_reg_slow(
    DirectMsgPackBuf& _buf, std::byte* _p, const std::size_t _reserve_fixed,
    const Raw& _r) {
  _buf.ptr = _p;
  const auto sp = _r.bytes();
  _buf.write_raw_bytes(sp.data(), sp.size(), _r.is_record_encoded());
  if (static_cast<std::size_t>(_buf.end - _buf.ptr) < _reserve_fixed)
      [[unlikely]] {
    _buf.grow(_reserve_fixed);
  }
  return _buf.ptr;
}

#if defined(_MSC_VER)
#define RFL_MP_RESTRICT __restrict
#else
#define RFL_MP_RESTRICT __restrict__
#endif

RFL_NOINLINE bool mp_field_is_empty(
    const MpFieldKind _kind, const std::uint8_t _custom_idx,
    const MpWriteCustomOps* const _custom_ops, const void* _ptr) {
  switch (_kind) {
    case MpFieldKind::SkipField:
      return true;
    case MpFieldKind::OptBool:
      return !static_cast<const std::optional<bool>*>(_ptr)->has_value();
    case MpFieldKind::OptI8:
      return !static_cast<const std::optional<std::int8_t>*>(_ptr)->has_value();
    case MpFieldKind::OptI16:
      return !static_cast<const std::optional<std::int16_t>*>(_ptr)
                  ->has_value();
    case MpFieldKind::OptI32:
      return !static_cast<const std::optional<std::int32_t>*>(_ptr)
                  ->has_value();
    case MpFieldKind::OptI64:
      return !static_cast<const std::optional<std::int64_t>*>(_ptr)
                  ->has_value();
    case MpFieldKind::OptU8:
      return !static_cast<const std::optional<std::uint8_t>*>(_ptr)
                  ->has_value();
    case MpFieldKind::OptU16:
      return !static_cast<const std::optional<std::uint16_t>*>(_ptr)
                  ->has_value();
    case MpFieldKind::OptU32:
      return !static_cast<const std::optional<std::uint32_t>*>(_ptr)
                  ->has_value();
    case MpFieldKind::OptU64:
      return !static_cast<const std::optional<std::uint64_t>*>(_ptr)
                  ->has_value();
    case MpFieldKind::OptF32:
      return !static_cast<const std::optional<float>*>(_ptr)->has_value();
    case MpFieldKind::OptF64:
      return !static_cast<const std::optional<double>*>(_ptr)->has_value();
    case MpFieldKind::OptString:
      return !static_cast<const std::optional<std::string>*>(_ptr)->has_value();
    case MpFieldKind::OptRaw:
      return !static_cast<const std::optional<Raw>*>(_ptr)->has_value();
    case MpFieldKind::OptGeneric:
      return !static_cast<const std::optional<Generic>*>(_ptr)->has_value();
    case MpFieldKind::OmitBool:
      return !static_cast<const Omittable<bool>*>(_ptr)->has_value();
    case MpFieldKind::OmitI32:
      return !static_cast<const Omittable<std::int32_t>*>(_ptr)->has_value();
    case MpFieldKind::OmitI64:
      return !static_cast<const Omittable<std::int64_t>*>(_ptr)->has_value();
    case MpFieldKind::OmitU32:
      return !static_cast<const Omittable<std::uint32_t>*>(_ptr)->has_value();
    case MpFieldKind::OmitU64:
      return !static_cast<const Omittable<std::uint64_t>*>(_ptr)->has_value();
    case MpFieldKind::OmitF64:
      return !static_cast<const Omittable<double>*>(_ptr)->has_value();
    case MpFieldKind::OmitString:
      return !static_cast<const Omittable<std::string>*>(_ptr)->has_value();
    case MpFieldKind::OmitRaw:
      return !static_cast<const Omittable<Raw>*>(_ptr)->has_value();
    case MpFieldKind::PresOptBool:
    case MpFieldKind::PresOptI64:
    case MpFieldKind::PresOptU64:
    case MpFieldKind::PresOptString:
      return false;
    case MpFieldKind::Custom: {
      const auto fn =
          _custom_ops ? _custom_ops[_custom_idx].is_empty_fn : nullptr;
      return fn ? fn(_ptr) : false;
    }
    default:
      return false;
  }
}

RFL_NOINLINE void mp_write_field_value_records(
    DirectMsgPackBuf& _buf, const MpWriteFieldDesc& _fd,
    const MpWriteCustomOps* const _custom_ops, const void* _ptr) {
  if (_ptr == nullptr ||
      ((_fd.flags & kMpWriteNullInstead) != 0U &&
       _fd.kind == MpFieldKind::SkipField)) [[unlikely]] {
    _buf.write_nil();
    return;
  }
  switch (_fd.kind) {
    case MpFieldKind::Bool: {
      bool v = false;
      std::memcpy(&v, _ptr, sizeof(v));
      _buf.write_bool(v);
      return;
    }
    case MpFieldKind::I8: {
      std::int8_t v = 0;
      std::memcpy(&v, _ptr, sizeof(v));
      _buf.write_int(v);
      return;
    }
    case MpFieldKind::I16: {
      std::int16_t v = 0;
      std::memcpy(&v, _ptr, sizeof(v));
      _buf.write_int(v);
      return;
    }
    case MpFieldKind::I32: {
      std::int32_t v = 0;
      std::memcpy(&v, _ptr, sizeof(v));
      _buf.write_int(v);
      return;
    }
    case MpFieldKind::I64: {
      std::int64_t v = 0;
      std::memcpy(&v, _ptr, sizeof(v));
      _buf.write_int(v);
      return;
    }
    case MpFieldKind::U8: {
      std::uint8_t v = 0;
      std::memcpy(&v, _ptr, sizeof(v));
      _buf.write_uint(v);
      return;
    }
    case MpFieldKind::U16: {
      std::uint16_t v = 0;
      std::memcpy(&v, _ptr, sizeof(v));
      _buf.write_uint(v);
      return;
    }
    case MpFieldKind::U32: {
      std::uint32_t v = 0;
      std::memcpy(&v, _ptr, sizeof(v));
      _buf.write_uint(v);
      return;
    }
    case MpFieldKind::U64: {
      std::uint64_t v = 0;
      std::memcpy(&v, _ptr, sizeof(v));
      _buf.write_uint(v);
      return;
    }
    case MpFieldKind::F32: {
      float v = 0.0f;
      std::memcpy(&v, _ptr, sizeof(v));
      _buf.write_float32(v);
      return;
    }
    case MpFieldKind::F64: {
      double v = 0.0;
      std::memcpy(&v, _ptr, sizeof(v));
      _buf.write_float64(v);
      return;
    }
    case MpFieldKind::String: {
      const auto& s = *static_cast<const std::string*>(_ptr);
      _buf.write_str(s.data(), s.size());
      return;
    }
    case MpFieldKind::Bytestring: {
      const auto& b = *static_cast<const Bytestring*>(_ptr);
      _buf.write_bin(b.data(), b.size());
      return;
    }
    case MpFieldKind::Raw: {
      const auto& r = *static_cast<const Raw*>(_ptr);
      _buf.write_raw_bytes(r.bytes().data(), r.bytes().size(),
                           r.is_record_encoded());
      return;
    }
    case MpFieldKind::Generic:
      write_generic_to_direct_buf(*static_cast<const Generic*>(_ptr), _buf);
      return;
    case MpFieldKind::OptBool: {
      const auto& o = *static_cast<const std::optional<bool>*>(_ptr);
      if (o.has_value())
        _buf.write_bool(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptI8: {
      const auto& o = *static_cast<const std::optional<std::int8_t>*>(_ptr);
      if (o.has_value())
        _buf.write_int(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptI16: {
      const auto& o = *static_cast<const std::optional<std::int16_t>*>(_ptr);
      if (o.has_value())
        _buf.write_int(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptI32: {
      const auto& o = *static_cast<const std::optional<std::int32_t>*>(_ptr);
      if (o.has_value())
        _buf.write_int(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptI64: {
      const auto& o = *static_cast<const std::optional<std::int64_t>*>(_ptr);
      if (o.has_value())
        _buf.write_int(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptU8: {
      const auto& o = *static_cast<const std::optional<std::uint8_t>*>(_ptr);
      if (o.has_value())
        _buf.write_uint(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptU16: {
      const auto& o = *static_cast<const std::optional<std::uint16_t>*>(_ptr);
      if (o.has_value())
        _buf.write_uint(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptU32: {
      const auto& o = *static_cast<const std::optional<std::uint32_t>*>(_ptr);
      if (o.has_value())
        _buf.write_uint(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptU64: {
      const auto& o = *static_cast<const std::optional<std::uint64_t>*>(_ptr);
      if (o.has_value())
        _buf.write_uint(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptF32: {
      const auto& o = *static_cast<const std::optional<float>*>(_ptr);
      if (o.has_value())
        _buf.write_float32(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptF64: {
      const auto& o = *static_cast<const std::optional<double>*>(_ptr);
      if (o.has_value())
        _buf.write_float64(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptString: {
      const auto& o = *static_cast<const std::optional<std::string>*>(_ptr);
      if (o.has_value())
        _buf.write_str(o->data(), o->size());
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptRaw: {
      const auto& o = *static_cast<const std::optional<Raw>*>(_ptr);
      if (o.has_value())
        _buf.write_raw_bytes(o->bytes().data(), o->bytes().size(),
                             o->is_record_encoded());
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OptGeneric: {
      const auto& o = *static_cast<const std::optional<Generic>*>(_ptr);
      if (o.has_value())
        write_generic_to_direct_buf(*o, _buf);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OmitBool: {
      const auto& o = *static_cast<const Omittable<bool>*>(_ptr);
      if (o.has_value())
        _buf.write_bool(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OmitI32: {
      const auto& o = *static_cast<const Omittable<std::int32_t>*>(_ptr);
      if (o.has_value())
        _buf.write_int(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OmitI64: {
      const auto& o = *static_cast<const Omittable<std::int64_t>*>(_ptr);
      if (o.has_value())
        _buf.write_int(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OmitU32: {
      const auto& o = *static_cast<const Omittable<std::uint32_t>*>(_ptr);
      if (o.has_value())
        _buf.write_uint(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OmitU64: {
      const auto& o = *static_cast<const Omittable<std::uint64_t>*>(_ptr);
      if (o.has_value())
        _buf.write_uint(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OmitF64: {
      const auto& o = *static_cast<const Omittable<double>*>(_ptr);
      if (o.has_value())
        _buf.write_float64(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OmitString: {
      const auto& o = *static_cast<const Omittable<std::string>*>(_ptr);
      if (o.has_value())
        _buf.write_str(o->data(), o->size());
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::OmitRaw: {
      const auto& o = *static_cast<const Omittable<Raw>*>(_ptr);
      if (o.has_value())
        _buf.write_raw_bytes(o->bytes().data(), o->bytes().size(),
                             o->is_record_encoded());
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::PresOptBool: {
      const auto& o =
          static_cast<const Present<std::optional<bool>>*>(_ptr)->value_;
      if (o.has_value())
        _buf.write_bool(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::PresOptI64: {
      const auto& o =
          static_cast<const Present<std::optional<std::int64_t>>*>(_ptr)
              ->value_;
      if (o.has_value())
        _buf.write_int(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::PresOptU64: {
      const auto& o =
          static_cast<const Present<std::optional<std::uint64_t>>*>(_ptr)
              ->value_;
      if (o.has_value())
        _buf.write_uint(*o);
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::PresOptString: {
      const auto& o =
          static_cast<const Present<std::optional<std::string>>*>(_ptr)->value_;
      if (o.has_value())
        _buf.write_str(o->data(), o->size());
      else
        _buf.write_nil();
      return;
    }
    case MpFieldKind::VecBool:
      mp_write_vec_bool(_buf, *static_cast<const std::vector<bool>*>(_ptr));
      return;
    case MpFieldKind::VecI32: {
      const auto& v = *static_cast<const std::vector<std::int32_t>*>(_ptr);
      mp_write_vec_i32(_buf, v.data(), v.size());
      return;
    }
    case MpFieldKind::VecI64: {
      const auto& v = *static_cast<const std::vector<std::int64_t>*>(_ptr);
      mp_write_vec_i64(_buf, v.data(), v.size());
      return;
    }
    case MpFieldKind::VecU32: {
      const auto& v = *static_cast<const std::vector<std::uint32_t>*>(_ptr);
      mp_write_vec_u32(_buf, v.data(), v.size());
      return;
    }
    case MpFieldKind::VecU64: {
      const auto& v = *static_cast<const std::vector<std::uint64_t>*>(_ptr);
      mp_write_vec_u64(_buf, v.data(), v.size());
      return;
    }
    case MpFieldKind::VecF32: {
      const auto& v = *static_cast<const std::vector<float>*>(_ptr);
      mp_write_vec_f32(_buf, v.data(), v.size());
      return;
    }
    case MpFieldKind::VecF64: {
      const auto& v = *static_cast<const std::vector<double>*>(_ptr);
      mp_write_vec_f64(_buf, v.data(), v.size());
      return;
    }
    case MpFieldKind::VecString: {
      const auto& v = *static_cast<const std::vector<std::string>*>(_ptr);
      mp_write_vec_str(_buf, v.data(), v.size());
      return;
    }
    case MpFieldKind::VecVecF64: {
      const auto& vv =
          *static_cast<const std::vector<std::vector<double>>*>(_ptr);
      _buf.write_array_header(vv.size());
      for (const auto& inner : vv) {
        mp_write_vec_f64(_buf, inner.data(), inner.size());
      }
      return;
    }
    case MpFieldKind::Custom:
      _custom_ops[_fd.custom_idx].write_fn(_buf, _ptr);
      return;
    case MpFieldKind::SkipField:
    case MpFieldKind::ExtraFields:
    case MpFieldKind::NonEmptyString:
    case MpFieldKind::OptNonEmptyString:
    case MpFieldKind::NonNegI64:
    case MpFieldKind::OptNonNegI64:
      return;
  }
}

RFL_COLD RFL_NOINLINE void mp_write_struct_records(
    DirectMsgPackBuf& _buf, const std::byte* _plan_blob,
    const void* const* _ptrs, const MpWriteCustomArg _custom,
    const MpWriteExtraOps* _extra_ops, const MpTaggedPrefix* _prefix) {
  MpWritePlan plan{};
  std::memcpy(&plan, _plan_blob, sizeof(plan));
  const MpWriteCustomOps single_ops{
      plan.has_custom == 2U ? _custom.single_fn : nullptr, nullptr};
  const MpWriteCustomOps* const custom_ops =
      plan.has_custom == 2U ? &single_ops : _custom.ops;
  const std::size_t n = plan.num_fields;
  const std::byte* const fields_raw = _plan_blob + sizeof(MpWritePlan);
  const std::byte* const keys_blob = fields_raw + n * sizeof(MpWriteFieldDesc);
  const std::size_t prefix_count = _prefix ? 1U : 0U;

  if (plan.all_fixed_emit != 0U) {
    const std::size_t total = prefix_count + plan.fixed_emit_count;
    _buf.write_record_prefix(total);
    if (_prefix) {
      _buf.append_bytes(_prefix->key_bytes, _prefix->key_size);
    }
    _buf.append_bytes(keys_blob, plan.all_keys_size);
    if (_prefix) {
      _buf.append_bytes(_prefix->val_bytes, _prefix->val_size);
    }
    for (std::size_t i = 0; i < n; ++i) {
      const MpWriteFieldDesc fd = load_write_desc(fields_raw, i);
      if (fd.key_size == 0U) continue;
      mp_write_field_value_records(_buf, fd, custom_ops, _ptrs[i]);
    }
    return;
  }

  std::uint64_t emit_mask[2] = {0ULL, 0ULL};
  std::size_t emit_count = prefix_count;
  for (std::size_t i = 0; i < n; ++i) {
    const MpWriteFieldDesc fd = load_write_desc(fields_raw, i);
    if (fd.kind == MpFieldKind::ExtraFields || fd.key_size == 0U) continue;
    bool should_emit = false;
    if ((fd.flags & kMpWriteAlwaysEmit) != 0U) {
      should_emit = true;
    } else if ((fd.flags & kMpWriteNullablePtr) != 0U) {
      should_emit = (_ptrs[i] != nullptr);
    } else {
      should_emit = !mp_field_is_empty(fd.kind, fd.custom_idx, custom_ops, _ptrs[i]);
    }
    if (should_emit) {
      emit_mask[i >> 6] |= (std::uint64_t{1} << (i & 63U));
      ++emit_count;
    }
  }
  const int pos_extra = plan.pos_extra;
  if (pos_extra >= 0 && _extra_ops && _extra_ops->extra_count_fn) {
    emit_count += _extra_ops->extra_count_fn(_ptrs[pos_extra]);
  }

  _buf.write_record_prefix(emit_count);
  if (_prefix) {
    _buf.append_bytes(_prefix->key_bytes, _prefix->key_size);
  }
  for (std::size_t w = 0; w < 2U; ++w) {
    std::uint64_t m = emit_mask[w];
    while (m != 0ULL) {
      const std::size_t bit = static_cast<std::size_t>(std::countr_zero(m));
      m &= (m - 1ULL);
      const std::size_t i = (w << 6) | bit;
      const MpWriteFieldDesc fd = load_write_desc(fields_raw, i);
      const std::byte* const kp = keys_blob + fd.key_offset;
      _buf.append_bytes(kp, mp_resolve_key_size(fd.key_size, kp));
    }
  }
  if (pos_extra >= 0 && _extra_ops && _extra_ops->extra_keys_fn) {
    _extra_ops->extra_keys_fn(_buf, _ptrs[pos_extra]);
  }
  if (_prefix) {
    _buf.append_bytes(_prefix->val_bytes, _prefix->val_size);
  }
  for (std::size_t w = 0; w < 2U; ++w) {
    std::uint64_t m = emit_mask[w];
    while (m != 0ULL) {
      const std::size_t bit = static_cast<std::size_t>(std::countr_zero(m));
      m &= (m - 1ULL);
      const std::size_t i = (w << 6) | bit;
      const MpWriteFieldDesc fd = load_write_desc(fields_raw, i);
      mp_write_field_value_records(_buf, fd, custom_ops, _ptrs[i]);
    }
  }
  if (pos_extra >= 0 && _extra_ops && _extra_ops->extra_vals_fn) {
    _extra_ops->extra_vals_fn(_buf, _ptrs[pos_extra]);
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// DirectMsgPackBuf Out-of-Line Lifecycle & Primitive Writers
// ---------------------------------------------------------------------------

RFL_COLD void DirectMsgPackBuf::release_heap() noexcept {
  const std::size_t used = static_cast<std::size_t>(ptr - data);
  if (tls_owner_) {
    DirectMsgPackScratchSlot* const slot = tls_owner_;
    tls_owner_ = nullptr;
    if (slot->cap > DirectMsgPackScratchSlot::kHardMaxRetainedBytes)
        [[unlikely]] {
      std::free(slot->buf);
      slot->buf = nullptr;
      slot->cap = 0;
      slot->small_spills = 0;
    } else if (slot->cap > DirectMsgPackScratchSlot::kSoftRetainedBytes) {
      if (used <= DirectMsgPackScratchSlot::kSoftRetainedBytes) {
        if (++slot->small_spills >=
            DirectMsgPackScratchSlot::kTrimAfterSmallSpills) [[unlikely]] {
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

RFL_COLD void DirectMsgPackBuf::grow(const std::size_t _need) {
  const std::size_t cur_len = static_cast<std::size_t>(ptr - data);
  const std::size_t cur_cap = static_cast<std::size_t>(end - data);
  constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
  if (_need > kMax - 16U || _need > kMax - 16U - cur_len) [[unlikely]] {
    RFL_THROW_OR_ABORT(std::bad_alloc());
  }
  const std::size_t min_cap = cur_len + _need;
  std::size_t new_cap = cur_cap > 0U ? cur_cap : sizeof(stack_);
  while (new_cap < min_cap) {
    if (new_cap > kMax / 2U) {
      new_cap = min_cap;
      break;
    }
    new_cap *= 2U;
  }

  if (!on_heap) {
    DirectMsgPackScratchSlot* slot = thread_mp_scratch_slot();
    bool expected = false;
    if (slot &&
        slot->in_use.compare_exchange_strong(expected, true,
                                             std::memory_order_acq_rel)) {
      if (slot->cap < new_cap) {
        constexpr std::size_t kOff = DirectMsgPackScratchSlot::kDataOffset;
        if (new_cap > kMax - kOff) {
          slot->in_use.store(false, std::memory_order_release);
          RFL_THROW_OR_ABORT(std::bad_alloc());
        }
        auto* raw = static_cast<std::byte*>(std::malloc(new_cap + kOff));
        if (!raw) {
          slot->in_use.store(false, std::memory_order_release);
          RFL_THROW_OR_ABORT(std::bad_alloc());
        }
        std::free(slot->buf);
        slot->buf = raw;
        slot->cap = new_cap;
      }
      slot->refs.fetch_add(1, std::memory_order_relaxed);
      std::byte* const dst = slot->buf + DirectMsgPackScratchSlot::kDataOffset;
      if (cur_len > 0U) {
        std::memcpy(dst, data, cur_len);
      }
      data = dst;
      ptr = dst + cur_len;
      end = dst + slot->cap;
      tls_owner_ = slot;
      on_heap = true;
      return;
    }
    auto* raw = static_cast<std::byte*>(std::malloc(new_cap));
    if (!raw) RFL_THROW_OR_ABORT(std::bad_alloc());
    if (cur_len > 0U) std::memcpy(raw, data, cur_len);
    data = raw;
    ptr = raw + cur_len;
    end = raw + new_cap;
    on_heap = true;
    return;
  }

  if (tls_owner_) {
    constexpr std::size_t kOff = DirectMsgPackScratchSlot::kDataOffset;
    if (new_cap > kMax - kOff) RFL_THROW_OR_ABORT(std::bad_alloc());
    auto* raw = static_cast<std::byte*>(std::realloc(tls_owner_->buf,
                                                     new_cap + kOff));
    if (!raw) RFL_THROW_OR_ABORT(std::bad_alloc());
    tls_owner_->buf = raw;
    tls_owner_->cap = new_cap;
    data = raw + kOff;
    ptr = data + cur_len;
    end = data + new_cap;
    return;
  }

  auto* raw = static_cast<std::byte*>(std::realloc(data, new_cap));
  if (!raw) RFL_THROW_OR_ABORT(std::bad_alloc());
  data = raw;
  ptr = raw + cur_len;
  end = raw + new_cap;
}

void DirectMsgPackBuf::write_nil() { put_u8(0xc0U); }

void DirectMsgPackBuf::write_bool(const bool _v) {
  put_u8(_v ? 0xc3U : 0xc2U);
}

void DirectMsgPackBuf::write_uint(const std::uint64_t _v) {
  ensure(9U);
  if (msgpackr_records && _v >= 0x40ULL && _v <= 0x7fULL) [[unlikely]] {
    ptr[0] = std::byte{0xcc};
    ptr[1] = static_cast<std::byte>(_v);
    ptr += 2;
    return;
  }
  ptr = put_uint_at(ptr, _v);
}

void DirectMsgPackBuf::write_int(const std::int64_t _v) {
  ensure(9U);
  if (_v >= 0) {
    const auto u = static_cast<std::uint64_t>(_v);
    if (msgpackr_records && u >= 0x40ULL && u <= 0x7fULL) [[unlikely]] {
      ptr[0] = std::byte{0xcc};
      ptr[1] = static_cast<std::byte>(u);
      ptr += 2;
      return;
    }
    ptr = put_uint_at(ptr, u);
    return;
  }
  ptr = put_int_slow(ptr, _v);
}

void DirectMsgPackBuf::write_float32(const float _v) {
  ensure(5U);
  ptr = put_f32_at(ptr, _v);
}

void DirectMsgPackBuf::write_float64(const double _v) {
  ensure(9U);
  ptr = put_f64_at(ptr, _v);
}

void DirectMsgPackBuf::write_str(const char* _s, const std::size_t _n) {
  if (_n > (std::numeric_limits<std::size_t>::max)() - 8U) [[unlikely]] {
    grow(_n);
  }
  ensure(_n + 5U);
  std::byte* p = ptr;
  if (_n <= 31U) [[likely]] {
    *p++ = static_cast<std::byte>(0xa0U | _n);
  } else if (_n <= 0xffU) {
    p[0] = std::byte{0xd9};
    p[1] = static_cast<std::byte>(_n);
    p += 2;
  } else if (_n <= 0xffffU) {
    p[0] = std::byte{0xda};
    store_be16(p + 1, static_cast<std::uint16_t>(_n));
    p += 3;
  } else {
    p[0] = std::byte{0xdb};
    store_be32(p + 1, static_cast<std::uint32_t>(_n));
    p += 5;
  }
  if (_n > 0U) {
    std::memcpy(p, _s, _n);
    p += _n;
  }
  ptr = p;
}

void DirectMsgPackBuf::write_bin(const void* _src, const std::size_t _n) {
  if (_n > (std::numeric_limits<std::size_t>::max)() - 8U) [[unlikely]] {
    grow(_n);
  }
  ensure(_n + 5U);
  std::byte* p = ptr;
  if (_n <= 0xffU) {
    p[0] = std::byte{0xc4};
    p[1] = static_cast<std::byte>(_n);
    p += 2;
  } else if (_n <= 0xffffU) {
    p[0] = std::byte{0xc5};
    store_be16(p + 1, static_cast<std::uint16_t>(_n));
    p += 3;
  } else {
    p[0] = std::byte{0xc6};
    store_be32(p + 1, static_cast<std::uint32_t>(_n));
    p += 5;
  }
  if (_n > 0U) {
    std::memcpy(p, _src, _n);
    p += _n;
  }
  ptr = p;
}

void DirectMsgPackBuf::write_array_header(const std::size_t _n) {
  ensure(5U);
  std::byte* p = ptr;
  if (_n <= 15U) [[likely]] {
    *p++ = static_cast<std::byte>(0x90U | _n);
  } else if (_n <= 0xffffU) {
    p[0] = std::byte{0xdc};
    store_be16(p + 1, static_cast<std::uint16_t>(_n));
    p += 3;
  } else {
    p[0] = std::byte{0xdd};
    store_be32(p + 1, static_cast<std::uint32_t>(_n));
    p += 5;
  }
  ptr = p;
}

void DirectMsgPackBuf::write_map_header(const std::size_t _n) {
  ensure(5U);
  ptr = put_map_header_at(ptr, _n);
}

void DirectMsgPackBuf::write_record_prefix(const std::size_t _field_count) {
  ensure(8U);
  ptr[0] = std::byte{0xd4};
  ptr[1] = std::byte{0x72};
  ptr[2] = std::byte{0x40};
  ptr += 3;
  write_array_header(_field_count);
}

void DirectMsgPackBuf::write_generic(const Generic& _g) {
  write_generic_to_direct_buf(_g, *this);
}

void DirectMsgPackBuf::write_raw_bytes(const std::byte* _bytes,
                                       const std::size_t _len,
                                       const bool _is_record_encoded) {
  if (_len == 0U || _bytes == nullptr) {
    write_nil();
    return;
  }
  if (msgpackr_records == _is_record_encoded) [[likely]] {
    append_bytes(_bytes, _len);
    return;
  }
  MsgPackDoc doc;
  if (!parse_doc(std::span<const std::byte>(_bytes, _len), ReadOptions{}, doc,
                 true)) {
    write_node_to_direct_buf(doc, doc.root, *this);
  } else {
    append_bytes(_bytes, _len);
  }
}

void DirectMsgPackBuf::insert_zeros_at(const std::size_t _pos,
                                       const std::size_t _count) {
  if (_count == 0U) return;
  const std::size_t cur_len = size();
  ensure(_count);
  if (_pos < cur_len) {
    std::memmove(data + _pos + _count, data + _pos, cur_len - _pos);
  }
  std::memset(data + _pos, 0, _count);
  ptr += _count;
}

std::vector<std::byte> DirectMsgPackBuf::to_vector() const {
  const std::size_t n = size();
  std::vector<std::byte> out(n);
  if (n > 0U) {
    std::memcpy(out.data(), data, n);
  }
  return out;
}

void DirectMsgPackBuf::append_to_vector(std::vector<std::byte>& _out) const {
  const std::size_t n = size();
  if (n == 0U) return;
  const std::size_t old_sz = _out.size();
  _out.resize(old_sz + n);
  std::memcpy(_out.data() + old_sz, data, n);
}

std::string DirectMsgPackBuf::to_string() const {
  return std::string(reinterpret_cast<const char*>(data), size());
}

void DirectMsgPackBuf::append_to_string(std::string& _out) const {
  const std::size_t n = size();
  if (n == 0U) return;
  _out.append(reinterpret_cast<const char*>(data), n);
}

// ---------------------------------------------------------------------------
// Direct Generic Writer (zero MsgPackDoc dependency)
// ---------------------------------------------------------------------------

void write_generic_to_direct_buf(const Generic& _g, DirectMsgPackBuf& _buf) {
  std::visit(
      [&]<class T>(const T& _v) {
        if constexpr (std::same_as<T, std::nullopt_t>) {
          _buf.write_nil();
        } else if constexpr (std::same_as<T, bool>) {
          _buf.write_bool(_v);
        } else if constexpr (std::same_as<T, std::int64_t>) {
          _buf.write_int(_v);
        } else if constexpr (std::same_as<T, double>) {
          _buf.write_float64(_v);
        } else if constexpr (std::same_as<T, std::string>) {
          _buf.write_str(_v.data(), _v.size());
        } else if constexpr (std::same_as<T, Generic::Array>) {
          _buf.write_array_header(_v.size());
          for (const auto& elem : _v) {
            write_generic_to_direct_buf(elem, _buf);
          }
        } else if constexpr (std::same_as<T, Generic::Object>) {
          if (_buf.msgpackr_records) {
            _buf.write_record_prefix(_v.size());
            for (const auto& [k, _] : _v) {
              _buf.write_str(k.data(), k.size());
            }
            for (const auto& [_, val] : _v) {
              write_generic_to_direct_buf(val, _buf);
            }
          } else {
            _buf.write_map_header(_v.size());
            for (const auto& [k, val] : _v) {
              _buf.write_str(k.data(), k.size());
              write_generic_to_direct_buf(val, _buf);
            }
          }
        }
      },
      _g.variant());
}

// ---------------------------------------------------------------------------
// Fast Bulk Vector & Vector-of-Array Writers
// ---------------------------------------------------------------------------

void mp_write_vec_f64(DirectMsgPackBuf& _buf, const double* _data,
                      const std::size_t _n) {
  _buf.write_array_header(_n);
  if (_n == 0U) return;
  if (_n <= (std::numeric_limits<std::size_t>::max)() / 9U) [[likely]] {
    _buf.ensure(_n * 9U);
    std::byte* p = _buf.ptr;
    for (std::size_t i = 0; i < _n; ++i) {
      p = put_f64_at(p, _data[i]);
    }
    _buf.ptr = p;
  } else {
    for (std::size_t i = 0; i < _n; ++i) {
      _buf.write_float64(_data[i]);
    }
  }
}

void mp_write_vec_f32(DirectMsgPackBuf& _buf, const float* _data,
                      const std::size_t _n) {
  _buf.write_array_header(_n);
  if (_n == 0U) return;
  if (_n <= (std::numeric_limits<std::size_t>::max)() / 5U) [[likely]] {
    _buf.ensure(_n * 5U);
    std::byte* p = _buf.ptr;
    for (std::size_t i = 0; i < _n; ++i) {
      p = put_f32_at(p, _data[i]);
    }
    _buf.ptr = p;
  } else {
    for (std::size_t i = 0; i < _n; ++i) {
      _buf.write_float32(_data[i]);
    }
  }
}

void mp_write_vec_i32(DirectMsgPackBuf& _buf, const std::int32_t* _data,
                      const std::size_t _n) {
  _buf.write_array_header(_n);
  for (std::size_t i = 0; i < _n; ++i) {
    _buf.write_int(_data[i]);
  }
}

void mp_write_vec_i64(DirectMsgPackBuf& _buf, const std::int64_t* _data,
                      const std::size_t _n) {
  _buf.write_array_header(_n);
  for (std::size_t i = 0; i < _n; ++i) {
    _buf.write_int(_data[i]);
  }
}

void mp_write_vec_u32(DirectMsgPackBuf& _buf, const std::uint32_t* _data,
                      const std::size_t _n) {
  _buf.write_array_header(_n);
  for (std::size_t i = 0; i < _n; ++i) {
    _buf.write_uint(_data[i]);
  }
}

void mp_write_vec_u64(DirectMsgPackBuf& _buf, const std::uint64_t* _data,
                      const std::size_t _n) {
  _buf.write_array_header(_n);
  for (std::size_t i = 0; i < _n; ++i) {
    _buf.write_uint(_data[i]);
  }
}

void mp_write_vec_str(DirectMsgPackBuf& _buf, const std::string* _data,
                      const std::size_t _n) {
  _buf.write_array_header(_n);
  for (std::size_t i = 0; i < _n; ++i) {
    _buf.write_str(_data[i].data(), _data[i].size());
  }
}

void mp_write_vec_bool(DirectMsgPackBuf& _buf, const std::vector<bool>& _v) {
  const std::size_t n = _v.size();
  _buf.write_array_header(n);
  if (n == 0U) return;
  _buf.ensure(n);
  std::byte* p = _buf.ptr;
  for (std::size_t i = 0; i < n; ++i) {
    *p++ = _v[i] ? std::byte{0xc3} : std::byte{0xc2};
  }
  _buf.ptr = p;
}

void mp_write_vec_arr_f32(DirectMsgPackBuf& _buf, const float* _data,
                          const std::size_t _outer, const std::size_t _inner) {
  _buf.write_array_header(_outer);
  if (_outer == 0U) return;
  const std::size_t inner_hdr =
      (_inner <= 15U) ? 1U : ((_inner <= 0xffffU) ? 3U : 5U);
  constexpr std::size_t kMax = (std::numeric_limits<std::size_t>::max)();
  if (_inner <= (kMax - inner_hdr) / 5U &&
      _outer <= kMax / (inner_hdr + _inner * 5U)) [[likely]] {
    _buf.ensure(_outer * (inner_hdr + _inner * 5U));
    std::byte* p = _buf.ptr;
    for (std::size_t i = 0; i < _outer; ++i) {
      if (_inner <= 15U) [[likely]] {
        *p++ = static_cast<std::byte>(0x90U | _inner);
      } else if (_inner <= 0xffffU) {
        p[0] = std::byte{0xdc};
        store_be16(p + 1, static_cast<std::uint16_t>(_inner));
        p += 3;
      } else {
        p[0] = std::byte{0xdd};
        store_be32(p + 1, static_cast<std::uint32_t>(_inner));
        p += 5;
      }
      const float* const row = _data + i * _inner;
      for (std::size_t j = 0; j < _inner; ++j) {
        p = put_f32_at(p, row[j]);
      }
    }
    _buf.ptr = p;
  } else {
    for (std::size_t i = 0; i < _outer; ++i) {
      mp_write_vec_f32(_buf, _data + i * _inner, _inner);
    }
  }
}

void mp_write_vec_arr_f64(DirectMsgPackBuf& _buf, const double* _data,
                          const std::size_t _outer, const std::size_t _inner) {
  _buf.write_array_header(_outer);
  if (_outer == 0U) return;
  const std::size_t inner_hdr =
      (_inner <= 15U) ? 1U : ((_inner <= 0xffffU) ? 3U : 5U);
  constexpr std::size_t kMax = (std::numeric_limits<std::size_t>::max)();
  if (_inner <= (kMax - inner_hdr) / 9U &&
      _outer <= kMax / (inner_hdr + _inner * 9U)) [[likely]] {
    _buf.ensure(_outer * (inner_hdr + _inner * 9U));
    std::byte* p = _buf.ptr;
    for (std::size_t i = 0; i < _outer; ++i) {
      if (_inner <= 15U) [[likely]] {
        *p++ = static_cast<std::byte>(0x90U | _inner);
      } else if (_inner <= 0xffffU) {
        p[0] = std::byte{0xdc};
        store_be16(p + 1, static_cast<std::uint16_t>(_inner));
        p += 3;
      } else {
        p[0] = std::byte{0xdd};
        store_be32(p + 1, static_cast<std::uint32_t>(_inner));
        p += 5;
      }
      const double* const row = _data + i * _inner;
      for (std::size_t j = 0; j < _inner; ++j) {
        p = put_f64_at(p, row[j]);
      }
    }
    _buf.ptr = p;
  } else {
    for (std::size_t i = 0; i < _outer; ++i) {
      mp_write_vec_f64(_buf, _data + i * _inner, _inner);
    }
  }
}

// ---------------------------------------------------------------------------
// Table-Driven Struct Writer (Single-Loop Standard Map + Outlined Records)
// ---------------------------------------------------------------------------

void mp_write_struct_table(DirectMsgPackBuf& _buf, const std::byte* _plan_blob,
                           const void* const* _ptrs,
                           const MpWriteCustomArg _custom,
                           const MpWriteExtraOps* _extra_ops,
                           const MpTaggedPrefix* _prefix) {
  if (_buf.msgpackr_records) [[unlikely]] {
    mp_write_struct_records(_buf, _plan_blob, _ptrs, _custom, _extra_ops,
                            _prefix);
    return;
  }

  MpWritePlan plan{};
  std::memcpy(&plan, _plan_blob, sizeof(plan));
  const std::size_t n = plan.num_fields;
  const std::byte* RFL_MP_RESTRICT const fields_raw =
      _plan_blob + sizeof(MpWritePlan);
  const std::byte* RFL_MP_RESTRICT const keys_blob =
      fields_raw + n * sizeof(MpWriteFieldDesc);
  const int pos_extra = plan.pos_extra;
  const MpWriteExtraOps* const extra_ops = _extra_ops;
  const std::size_t prefix_count = _prefix ? 1U : 0U;
  const bool all_fixed = (plan.all_fixed_emit != 0U);

  std::uint64_t emit_mask[2] = {0ULL, 0ULL};
  std::size_t emit_count = prefix_count + plan.fixed_emit_count;
  if (!all_fixed) {
    emit_count = prefix_count;
    for (std::size_t i = 0; i < n; ++i) {
      const std::byte* const fdp = fields_raw + i * sizeof(MpWriteFieldDesc);
      const std::uint8_t ksz = load_u8_at(fdp + 4U);
      if (ksz == 0U) continue;
      const std::uint8_t flags = load_u8_at(fdp + 6U);
      bool should_emit = false;
      if ((flags & kMpWriteAlwaysEmit) != 0U) {
        should_emit = true;
      } else if ((flags & kMpWriteNullablePtr) != 0U) {
        should_emit = (_ptrs[i] != nullptr);
      } else {
        const auto kind = static_cast<MpFieldKind>(load_u8_at(fdp + 5U));
        const void* const fp = _ptrs[i];
        switch (kind) {
          case MpFieldKind::OptF64:
            should_emit =
                static_cast<const std::optional<double>*>(fp)->has_value();
            break;
          case MpFieldKind::OptString:
            should_emit =
                static_cast<const std::optional<std::string>*>(fp)->has_value();
            break;
          case MpFieldKind::OptI32:
            should_emit =
                static_cast<const std::optional<std::int32_t>*>(fp)->has_value();
            break;
          case MpFieldKind::OptBool:
            should_emit =
                static_cast<const std::optional<bool>*>(fp)->has_value();
            break;
          case MpFieldKind::OptI64:
            should_emit =
                static_cast<const std::optional<std::int64_t>*>(fp)->has_value();
            break;
          case MpFieldKind::OptU32:
            should_emit =
                static_cast<const std::optional<std::uint32_t>*>(fp)->has_value();
            break;
          case MpFieldKind::OptU64:
            should_emit =
                static_cast<const std::optional<std::uint64_t>*>(fp)->has_value();
            break;
          default: {
            const MpWriteCustomOps* const custom_ops =
                plan.has_custom == 2U ? nullptr : _custom.ops;
            should_emit = !mp_field_is_empty(kind, load_u8_at(fdp + 7U),
                                             custom_ops, fp);
            break;
          }
        }
      }
      if (should_emit) {
        emit_mask[i >> 6] |= (std::uint64_t{1} << (i & 63U));
        ++emit_count;
      }
    }
    if (extra_ops && extra_ops->extra_count_fn) [[unlikely]] {
      emit_count += extra_ops->extra_count_fn(_ptrs[pos_extra]);
    }
  }

  const std::size_t prefix_bytes =
      _prefix ? (static_cast<std::size_t>(_prefix->key_size) +
                 static_cast<std::size_t>(_prefix->val_size))
              : 0U;
  const std::size_t reserve_fixed =
      static_cast<std::size_t>(plan.max_fixed_bytes) + 16U;
  _buf.ensure(5U + prefix_bytes + reserve_fixed);
  std::byte* RFL_MP_RESTRICT p = put_map_header_at(_buf.ptr, emit_count);
  if (_prefix) [[unlikely]] {
    p = copy_key_fast(p, _prefix->key_bytes, _prefix->key_size);
    p = copy_key_fast(p, _prefix->val_bytes, _prefix->val_size);
  }

  for (std::size_t i = 0; i < n; ++i) {
    if (!all_fixed &&
        ((emit_mask[i >> 6] & (std::uint64_t{1} << (i & 63U))) == 0ULL)) {
      continue;
    }
    const std::byte* const fdp = fields_raw + i * sizeof(MpWriteFieldDesc);
    const std::uint8_t ksz_raw = load_u8_at(fdp + 4U);
    if (ksz_raw == 0U) continue;
    const auto kind = static_cast<MpFieldKind>(load_u8_at(fdp + 5U));
    const std::uint8_t flags = load_u8_at(fdp + 6U);
    const std::byte* const kp = keys_blob + load_u32_at(fdp);
    p = copy_key_fast(p, kp, mp_resolve_key_size(ksz_raw, kp));
    if ((flags & kMpWriteNullInstead) != 0U) [[unlikely]] {
      if (kind == MpFieldKind::SkipField || _ptrs[i] == nullptr) {
        *p++ = std::byte{0xc0};
        continue;
      }
    }

    const void* const fp = _ptrs[i];
    std::int64_t sv = 0;
    std::uint64_t uv = 0;
    const std::string* sp = nullptr;
    const Raw* rp = nullptr;

    switch (kind) {
      case MpFieldKind::Bool: {
        bool v = false;
        std::memcpy(&v, fp, sizeof(v));
        *p++ = v ? std::byte{0xc3} : std::byte{0xc2};
        continue;
      }
      case MpFieldKind::I8: {
        std::int8_t v = 0;
        std::memcpy(&v, fp, sizeof(v));
        sv = v;
        goto write_signed;
      }
      case MpFieldKind::I16: {
        std::int16_t v = 0;
        std::memcpy(&v, fp, sizeof(v));
        sv = v;
        goto write_signed;
      }
      case MpFieldKind::I32: {
        std::int32_t v = 0;
        std::memcpy(&v, fp, sizeof(v));
        sv = v;
        goto write_signed;
      }
      case MpFieldKind::I64: {
        std::memcpy(&sv, fp, sizeof(sv));
        goto write_signed;
      }
      case MpFieldKind::U8: {
        std::uint8_t v = 0;
        std::memcpy(&v, fp, sizeof(v));
        uv = v;
        goto write_unsigned;
      }
      case MpFieldKind::U16: {
        std::uint16_t v = 0;
        std::memcpy(&v, fp, sizeof(v));
        uv = v;
        goto write_unsigned;
      }
      case MpFieldKind::U32: {
        std::uint32_t v = 0;
        std::memcpy(&v, fp, sizeof(v));
        uv = v;
        goto write_unsigned;
      }
      case MpFieldKind::U64: {
        std::memcpy(&uv, fp, sizeof(uv));
        goto write_unsigned;
      }
      case MpFieldKind::F32: {
        float v = 0.0f;
        std::memcpy(&v, fp, sizeof(v));
        p = put_f32_at(p, v);
        continue;
      }
      case MpFieldKind::F64: {
        double v = 0.0;
        std::memcpy(&v, fp, sizeof(v));
        p = put_f64_at(p, v);
        continue;
      }
      case MpFieldKind::String:
        sp = static_cast<const std::string*>(fp);
        goto write_str;
      case MpFieldKind::Raw:
        rp = static_cast<const Raw*>(fp);
        goto write_raw;
      case MpFieldKind::OptBool: {
        const auto& o = *static_cast<const std::optional<bool>*>(fp);
        *p++ = o.has_value() ? (*o ? std::byte{0xc3} : std::byte{0xc2})
                             : std::byte{0xc0};
        continue;
      }
      case MpFieldKind::OptI8: {
        const auto& o = *static_cast<const std::optional<std::int8_t>*>(fp);
        if (!o.has_value()) goto write_nil;
        sv = *o;
        goto write_signed;
      }
      case MpFieldKind::OptI16: {
        const auto& o = *static_cast<const std::optional<std::int16_t>*>(fp);
        if (!o.has_value()) goto write_nil;
        sv = *o;
        goto write_signed;
      }
      case MpFieldKind::OptI32: {
        const auto& o = *static_cast<const std::optional<std::int32_t>*>(fp);
        if (!o.has_value()) goto write_nil;
        sv = *o;
        goto write_signed;
      }
      case MpFieldKind::OptI64: {
        const auto& o = *static_cast<const std::optional<std::int64_t>*>(fp);
        if (!o.has_value()) goto write_nil;
        sv = *o;
        goto write_signed;
      }
      case MpFieldKind::OptU8: {
        const auto& o = *static_cast<const std::optional<std::uint8_t>*>(fp);
        if (!o.has_value()) goto write_nil;
        uv = *o;
        goto write_unsigned;
      }
      case MpFieldKind::OptU16: {
        const auto& o = *static_cast<const std::optional<std::uint16_t>*>(fp);
        if (!o.has_value()) goto write_nil;
        uv = *o;
        goto write_unsigned;
      }
      case MpFieldKind::OptU32: {
        const auto& o = *static_cast<const std::optional<std::uint32_t>*>(fp);
        if (!o.has_value()) goto write_nil;
        uv = *o;
        goto write_unsigned;
      }
      case MpFieldKind::OptU64: {
        const auto& o = *static_cast<const std::optional<std::uint64_t>*>(fp);
        if (!o.has_value()) goto write_nil;
        uv = *o;
        goto write_unsigned;
      }
      case MpFieldKind::OptF32: {
        const auto& o = *static_cast<const std::optional<float>*>(fp);
        if (!o.has_value()) goto write_nil;
        p = put_f32_at(p, *o);
        continue;
      }
      case MpFieldKind::OptF64: {
        const auto& o = *static_cast<const std::optional<double>*>(fp);
        if (!o.has_value()) goto write_nil;
        p = put_f64_at(p, *o);
        continue;
      }
      case MpFieldKind::OptString: {
        const auto& o = *static_cast<const std::optional<std::string>*>(fp);
        if (!o.has_value()) goto write_nil;
        sp = &(*o);
        goto write_str;
      }
      case MpFieldKind::OptRaw: {
        const auto& o = *static_cast<const std::optional<Raw>*>(fp);
        if (!o.has_value()) goto write_nil;
        rp = &(*o);
        goto write_raw;
      }
      case MpFieldKind::OmitBool: {
        const auto& o = *static_cast<const Omittable<bool>*>(fp);
        *p++ = o.has_value() ? (*o ? std::byte{0xc3} : std::byte{0xc2})
                             : std::byte{0xc0};
        continue;
      }
      case MpFieldKind::OmitI32: {
        const auto& o = *static_cast<const Omittable<std::int32_t>*>(fp);
        if (!o.has_value()) goto write_nil;
        sv = *o;
        goto write_signed;
      }
      case MpFieldKind::OmitI64: {
        const auto& o = *static_cast<const Omittable<std::int64_t>*>(fp);
        if (!o.has_value()) goto write_nil;
        sv = *o;
        goto write_signed;
      }
      case MpFieldKind::OmitU32: {
        const auto& o = *static_cast<const Omittable<std::uint32_t>*>(fp);
        if (!o.has_value()) goto write_nil;
        uv = *o;
        goto write_unsigned;
      }
      case MpFieldKind::OmitU64: {
        const auto& o = *static_cast<const Omittable<std::uint64_t>*>(fp);
        if (!o.has_value()) goto write_nil;
        uv = *o;
        goto write_unsigned;
      }
      case MpFieldKind::OmitF64: {
        const auto& o = *static_cast<const Omittable<double>*>(fp);
        if (!o.has_value()) goto write_nil;
        p = put_f64_at(p, *o);
        continue;
      }
      case MpFieldKind::OmitString: {
        const auto& o = *static_cast<const Omittable<std::string>*>(fp);
        if (!o.has_value()) goto write_nil;
        sp = &(*o);
        goto write_str;
      }
      case MpFieldKind::OmitRaw: {
        const auto& o = *static_cast<const Omittable<Raw>*>(fp);
        if (!o.has_value()) goto write_nil;
        rp = &(*o);
        goto write_raw;
      }
      case MpFieldKind::PresOptBool: {
        const auto& o =
            static_cast<const Present<std::optional<bool>>*>(fp)->value_;
        *p++ = o.has_value() ? (*o ? std::byte{0xc3} : std::byte{0xc2})
                             : std::byte{0xc0};
        continue;
      }
      case MpFieldKind::PresOptI64: {
        const auto& o =
            static_cast<const Present<std::optional<std::int64_t>>*>(fp)
                ->value_;
        if (!o.has_value()) goto write_nil;
        sv = *o;
        goto write_signed;
      }
      case MpFieldKind::PresOptU64: {
        const auto& o =
            static_cast<const Present<std::optional<std::uint64_t>>*>(fp)
                ->value_;
        if (!o.has_value()) goto write_nil;
        uv = *o;
        goto write_unsigned;
      }
      case MpFieldKind::PresOptString: {
        const auto& o =
            static_cast<const Present<std::optional<std::string>>*>(fp)->value_;
        if (!o.has_value()) goto write_nil;
        sp = &(*o);
        goto write_str;
      }
      case MpFieldKind::OptGeneric: {
        const auto& o = *static_cast<const std::optional<Generic>*>(fp);
        if (!o.has_value()) goto write_nil;
        _buf.ptr = p;
        write_generic_to_direct_buf(*o, _buf);
        goto sync_and_check;
      }
      case MpFieldKind::Bytestring: {
        _buf.ptr = p;
        const auto& b = *static_cast<const Bytestring*>(fp);
        _buf.write_bin(b.data(), b.size());
        goto sync_and_check;
      }
      case MpFieldKind::Generic:
        _buf.ptr = p;
        write_generic_to_direct_buf(*static_cast<const Generic*>(fp), _buf);
        goto sync_and_check;
      case MpFieldKind::VecBool:
        _buf.ptr = p;
        mp_write_vec_bool(_buf, *static_cast<const std::vector<bool>*>(fp));
        goto sync_and_check;
      case MpFieldKind::VecI32: {
        _buf.ptr = p;
        const auto& v = *static_cast<const std::vector<std::int32_t>*>(fp);
        mp_write_vec_i32(_buf, v.data(), v.size());
        goto sync_and_check;
      }
      case MpFieldKind::VecI64: {
        _buf.ptr = p;
        const auto& v = *static_cast<const std::vector<std::int64_t>*>(fp);
        mp_write_vec_i64(_buf, v.data(), v.size());
        goto sync_and_check;
      }
      case MpFieldKind::VecU32: {
        _buf.ptr = p;
        const auto& v = *static_cast<const std::vector<std::uint32_t>*>(fp);
        mp_write_vec_u32(_buf, v.data(), v.size());
        goto sync_and_check;
      }
      case MpFieldKind::VecU64: {
        _buf.ptr = p;
        const auto& v = *static_cast<const std::vector<std::uint64_t>*>(fp);
        mp_write_vec_u64(_buf, v.data(), v.size());
        goto sync_and_check;
      }
      case MpFieldKind::VecF32: {
        _buf.ptr = p;
        const auto& v = *static_cast<const std::vector<float>*>(fp);
        mp_write_vec_f32(_buf, v.data(), v.size());
        goto sync_and_check;
      }
      case MpFieldKind::VecF64: {
        _buf.ptr = p;
        const auto& v = *static_cast<const std::vector<double>*>(fp);
        mp_write_vec_f64(_buf, v.data(), v.size());
        goto sync_and_check;
      }
      case MpFieldKind::VecString: {
        _buf.ptr = p;
        const auto& v = *static_cast<const std::vector<std::string>*>(fp);
        mp_write_vec_str(_buf, v.data(), v.size());
        goto sync_and_check;
      }
      case MpFieldKind::VecVecF64: {
        const auto& vv =
            *static_cast<const std::vector<std::vector<double>>*>(fp);
        const std::size_t outer = vv.size();
        if (outer <= 15U) [[likely]] {
          std::size_t need = 1U;
          bool fast_ok = true;
          for (std::size_t j = 0; j < outer; ++j) {
            const std::size_t m = vv[j].size();
            if (m > 15U) [[unlikely]] {
              fast_ok = false;
              break;
            }
            need += 1U + m * 9U;
          }
          if (fast_ok &&
              static_cast<std::size_t>(_buf.end - p) >= need + reserve_fixed)
              [[likely]] {
            *p++ = static_cast<std::byte>(0x90U | outer);
            for (std::size_t j = 0; j < outer; ++j) {
              const auto& inner = vv[j];
              const std::size_t m = inner.size();
              *p++ = static_cast<std::byte>(0x90U | m);
              const double* const dptr = inner.data();
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
              for (std::size_t k = 0; k < m; ++k) {
                p = put_f64_at(p, dptr[k]);
              }
            }
            continue;
          }
        }
        _buf.ptr = p;
        _buf.write_array_header(outer);
        for (const auto& inner : vv) {
          mp_write_vec_f64(_buf, inner.data(), inner.size());
        }
        goto sync_and_check;
      }
      case MpFieldKind::Custom:
        _buf.ptr = p;
        if (plan.has_custom == 2U) {
          _custom.single_fn(_buf, fp);
        } else {
          _custom.ops[load_u8_at(fdp + 7U)].write_fn(_buf, fp);
        }
        goto sync_and_check;
      case MpFieldKind::SkipField:
      case MpFieldKind::ExtraFields:
      case MpFieldKind::NonEmptyString:
      case MpFieldKind::OptNonEmptyString:
      case MpFieldKind::NonNegI64:
      case MpFieldKind::OptNonNegI64:
        continue;
    }

  write_nil:
    *p++ = std::byte{0xc0};
    continue;

  write_signed:
    p = put_int_at(p, sv);
    continue;

  write_unsigned:
    p = put_uint_at(p, uv);
    continue;

  write_str: {
    const std::size_t slen = sp->size();
    if (slen <= 4096U &&
        static_cast<std::size_t>(_buf.end - p) >= slen + 5U + reserve_fixed)
        [[likely]] {
      p = put_str_at(p, sp->data(), slen);
    } else {
      p = write_str_in_reg_slow(_buf, p, reserve_fixed, sp->data(), slen);
    }
    continue;
  }

  write_raw: {
    const auto rsp = rp->bytes();
    if (!rp->is_record_encoded() && !rsp.empty() && rsp.size() <= 4096U &&
        static_cast<std::size_t>(_buf.end - p) >= rsp.size() + reserve_fixed)
        [[likely]] {
      p = copy_key_fast(p, rsp.data(), rsp.size());
    } else {
      p = write_raw_in_reg_slow(_buf, p, reserve_fixed, *rp);
    }
    continue;
  }

  sync_and_check:
    if (static_cast<std::size_t>(_buf.end - _buf.ptr) < reserve_fixed)
        [[unlikely]] {
      _buf.grow(reserve_fixed);
    }
    p = _buf.ptr;
  }

  _buf.ptr = p;
  if (!all_fixed && extra_ops && extra_ops->extra_pairs_fn) [[unlikely]] {
    extra_ops->extra_pairs_fn(_buf, _ptrs[pos_extra]);
  }
}

void mp_write_tagged_empty(DirectMsgPackBuf& _buf,
                           const MpTaggedPrefix* _prefix) {
  if (!_buf.msgpackr_records) {
    _buf.write_map_header(1U);
  } else {
    _buf.write_record_prefix(1U);
  }
  _buf.append_bytes(_prefix->key_bytes, _prefix->key_size);
  _buf.append_bytes(_prefix->val_bytes, _prefix->val_size);
}

void mp_write_empty_struct(DirectMsgPackBuf& _buf) {
  if (!_buf.msgpackr_records) {
    _buf.put_u8(0x80U);
  } else {
    _buf.write_record_prefix(0U);
  }
}

std::vector<std::byte> mp_write_root_vec(const void* _obj,
                                         const MpWriteCustomFn _fn,
                                         const WriteOptions& _opts) {
  DirectMsgPackBuf buf(_opts.msgpackr_records);
  _fn(buf, _obj);
  return buf.to_vector();
}

void mp_write_root_into_vec(const void* _obj, const MpWriteCustomFn _fn,
                            std::vector<std::byte>& _out,
                            const WriteOptions& _opts) {
  DirectMsgPackBuf buf(_opts.msgpackr_records);
  _fn(buf, _obj);
  buf.append_to_vector(_out);
}

std::string mp_write_root_str(const void* _obj, const MpWriteCustomFn _fn,
                              const WriteOptions& _opts) {
  DirectMsgPackBuf buf(_opts.msgpackr_records);
  _fn(buf, _obj);
  return buf.to_string();
}

void mp_write_root_into_str(const void* _obj, const MpWriteCustomFn _fn,
                            std::string& _out, const WriteOptions& _opts) {
  DirectMsgPackBuf buf(_opts.msgpackr_records);
  _fn(buf, _obj);
  buf.append_to_string(_out);
}

void write_generic_to_buf(const Generic& _g, std::vector<std::byte>& _out,
                          const WriteOptions& _opts) {
  DirectMsgPackBuf buf(_opts.msgpackr_records);
  write_generic_to_direct_buf(_g, buf);
  buf.append_to_vector(_out);
}

RFL_COLD void DirectMsgPackBuf::write_enum_uint_str_cold(std::uint64_t _v) {
  char tmp[24];
  char* p = tmp + sizeof(tmp);
  do {
    *--p = static_cast<char>('0' + (_v % 10U));
    _v /= 10U;
  } while (_v != 0U);
  write_str_fast(p, static_cast<std::size_t>((tmp + sizeof(tmp)) - p));
}

RFL_COLD void DirectMsgPackBuf::write_enum_int_str_cold(const std::int64_t _v) {
  if (_v >= 0) {
    write_enum_uint_str_cold(static_cast<std::uint64_t>(_v));
    return;
  }
  char tmp[24];
  char* p = tmp + sizeof(tmp);
  std::uint64_t mag =
      static_cast<std::uint64_t>(0ULL - static_cast<std::uint64_t>(_v));
  do {
    *--p = static_cast<char>('0' + (mag % 10U));
    mag /= 10U;
  } while (mag != 0U);
  *--p = '-';
  write_str_fast(p, static_cast<std::size_t>((tmp + sizeof(tmp)) - p));
}

}  // namespace rfl::msgpack::native::internal
