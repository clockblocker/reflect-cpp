#ifndef RFL_MSGPACK_INTERNAL_DIRECTMSGPACKBUF_HPP_
#define RFL_MSGPACK_INTERNAL_DIRECTMSGPACKBUF_HPP_

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../../Bytestring.hpp"
#include "../../Result.hpp"
#include "../../common.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/cold.hpp"

namespace rfl {
class Generic;
}  // namespace rfl

namespace rfl::msgpack {
class Raw;
}  // namespace rfl::msgpack

namespace rfl::msgpack::native {

/// Options controlling native zero-dependency MessagePack decoding.
struct ReadOptions {
  /// Maximum allowed container nesting depth (arrays, maps, records).
  int max_depth = 128;

  /// When true, decode `msgpackr` record extensions (`0xd4 0x72 <id>` /
  /// `0xd5 0x72 <id> <hi>` and single-byte `0x40..0x7f` record references).
  bool allow_msgpackr_records = true;

  /// When true, decode `msgpackr` / `notepack` `undefined` (`fixext1(0, 0)` =
  /// `0xd4 0x00 0x00`) as an omitted/empty value.
  bool allow_msgpackr_undefined = true;

  /// When true, validate all MessagePack strings (including map keys and
  /// ignored/unknown fields) as strict RFC 3629 UTF-8.
  bool validate_utf8 = false;

  /// When true, reject IEEE 754 `NaN` and `+/-Infinity` in `float32`/`float64`
  /// values anywhere in the document (including ignored/unknown fields).
  bool reject_non_finite_floats = false;

  /// When true, reject MessagePack `bin8`/`bin16`/`bin32` payloads anywhere in
  /// the document.
  bool reject_binary = false;

  /// When true, reject MessagePack `ext`/`fixext` values anywhere in the
  /// document (except `msgpackr` records/undefined when
  /// `allow_msgpackr_records` is true).
  bool reject_ext = false;

  /// When true, require every key in every MessagePack map (including
  /// ignored/unknown sub-objects) to be a string.
  bool require_string_map_keys = false;

  /// Preset enforcing the strict JSON-compatible MessagePack value subset
  /// recursively across the entire document (standard maps, string keys, valid
  /// UTF-8, finite floats, no `bin`/`ext`, no `msgpackr` extensions).
  static constexpr ReadOptions json_compatible(
      const int _max_depth = 128) noexcept {
    ReadOptions opts{};
    opts.max_depth = _max_depth;
    opts.allow_msgpackr_records = false;
    opts.allow_msgpackr_undefined = false;
    opts.validate_utf8 = true;
    opts.reject_non_finite_floats = true;
    opts.reject_binary = true;
    opts.reject_ext = true;
    opts.require_string_map_keys = true;
    return opts;
  }
};

/// Options controlling native zero-dependency MessagePack encoding.
struct WriteOptions {
  /// When true, encode objects/maps recursively as self-contained `msgpackr`
  /// record definitions (`0xd4 0x72 0x40` + key array + values) and encode
  /// integers in `[64, 127]` using `uint8` (`0xcc <u8>`) so `msgpackr`
  /// unpackers configured with `useRecords: true` (and `mapsAsObjects: false`)
  /// decode objects as plain JavaScript objects rather than `Map` instances.
  /// When false (default), emit standard compact RFC MessagePack maps/integers.
  bool msgpackr_records = false;
};

/// Outcome of scanning a byte buffer for one complete MessagePack value frame.
struct FrameScanResult {
  enum class Status : std::uint8_t {
    Complete,
    Incomplete,
    Malformed,
  };

  Status status = Status::Incomplete;
  std::size_t frame_length = 0;
  bool used_records = false;
  std::string error_message{};
};

namespace internal {

struct DirectMsgPackScratchSlot;
struct MsgPackDoc;

/// Contiguous 16 KiB stack-backed output buffer for zero-DOM native MessagePack
/// serialization. Instantiated only inside out-of-line `mp_write_root_*`
/// entrypoints (zero consumer stack frame cost); larger payloads spill into a
/// re-entrancy-safe thread-local raw scratch buffer.
struct DirectMsgPackBuf {
  std::byte* ptr;
  std::byte* end;
  std::byte* data;
  DirectMsgPackScratchSlot* tls_owner_ = nullptr;
  bool on_heap = false;
  bool msgpackr_records = false;
  alignas(64) std::byte stack_[16384];

  explicit DirectMsgPackBuf(const bool _msgpackr_records = false) noexcept
      : ptr(stack_),
        end(stack_ + sizeof(stack_)),
        data(stack_),
        msgpackr_records(_msgpackr_records) {}

  ~DirectMsgPackBuf() noexcept {
    if (on_heap) [[unlikely]] {
      release_heap();
    }
  }

  DirectMsgPackBuf(const DirectMsgPackBuf&) = delete;
  DirectMsgPackBuf& operator=(const DirectMsgPackBuf&) = delete;

  RFL_API RFL_COLD void grow(std::size_t _need);
  RFL_API RFL_COLD void release_heap() noexcept;

  RFL_ALWAYS_INLINE void ensure(const std::size_t _n) {
    if (static_cast<std::size_t>(end - ptr) < _n) [[unlikely]] {
      grow(_n);
    }
  }

  RFL_ALWAYS_INLINE void put_u8(const std::uint8_t _v) {
    ensure(1U);
    *ptr++ = static_cast<std::byte>(_v);
  }

  RFL_ALWAYS_INLINE void append_bytes(const void* _src,
                                      const std::size_t _len) {
    if (_len == 0U) return;
    ensure(_len);
    std::memcpy(ptr, _src, _len);
    ptr += _len;
  }

  /// Compact inline fast path for short fixstr (<= 31 B, e.g. enum wire names)
  /// avoiding cross-TU call overhead while keeping consumer `.text` tiny.
  RFL_ALWAYS_INLINE void write_str_fast(const char* _s,
                                        const std::size_t _len) {
    if (_len <= 31U && static_cast<std::size_t>(end - ptr) >= _len + 1U)
        [[likely]] {
      *ptr++ = static_cast<std::byte>(0xa0U | _len);
      if (_len > 0U) {
        std::memcpy(ptr, _s, _len);
        ptr += _len;
      }
      return;
    }
    write_str(_s, _len);
  }

  RFL_ALWAYS_INLINE std::size_t size() const noexcept {
    return static_cast<std::size_t>(ptr - data);
  }

  RFL_ALWAYS_INLINE std::span<const std::byte> span() const noexcept {
    return std::span<const std::byte>(data, size());
  }

  RFL_API void write_nil();
  RFL_API void write_bool(bool _v);
  RFL_API void write_uint(std::uint64_t _v);
  RFL_API void write_int(std::int64_t _v);
  RFL_API void write_float32(float _v);
  RFL_API void write_float64(double _v);
  RFL_API void write_str(const char* _s, std::size_t _len);
  RFL_API RFL_COLD void write_enum_int_str_cold(std::int64_t _v);
  RFL_API RFL_COLD void write_enum_uint_str_cold(std::uint64_t _v);
  RFL_API void write_bin(const void* _p, std::size_t _len);
  RFL_API void write_array_header(std::size_t _n);
  RFL_API void write_map_header(std::size_t _n);
  RFL_API void write_record_prefix(std::size_t _field_count);
  RFL_API void write_raw_bytes(const std::byte* _bytes, std::size_t _len,
                               bool _is_record_encoded);
  RFL_API void write_generic(const Generic& _g);
  RFL_API void insert_zeros_at(std::size_t _pos, std::size_t _count);
  RFL_API std::vector<std::byte> to_vector() const;
  RFL_API void append_to_vector(std::vector<std::byte>& _out) const;
  RFL_API std::string to_string() const;
  RFL_API void append_to_string(std::string& _out) const;
};

// ---------------------------------------------------------------------------
// Table-Driven Layer-A Direct MessagePack Runtime ABI
// ---------------------------------------------------------------------------

enum class MpFieldKind : std::uint8_t {
  Custom = 0,
  SkipField = 1,
  ExtraFields = 2,
  Bool,
  I8,
  I16,
  I32,
  I64,
  U8,
  U16,
  U32,
  U64,
  F32,
  F64,
  String,
  Raw,
  OptBool,
  OptI8,
  OptI16,
  OptI32,
  OptI64,
  OptU8,
  OptU16,
  OptU32,
  OptU64,
  OptF32,
  OptF64,
  OptString,
  OptRaw,
  OmitBool,
  OmitI32,
  OmitI64,
  OmitU32,
  OmitU64,
  OmitF64,
  OmitString,
  OmitRaw,
  PresOptBool,
  PresOptI64,
  PresOptU64,
  PresOptString,
  VecF64,
  VecString,
  VecVecF64,
  NonEmptyString,
  OptNonEmptyString,
  NonNegI64,
  OptNonNegI64,
};

inline constexpr std::uint8_t kMpWriteAlwaysEmit = 0x01U;
inline constexpr std::uint8_t kMpWriteNullInstead = 0x02U;
inline constexpr std::uint8_t kMpWriteNullablePtr = 0x04U;

/// Sentinel stored in `MpWriteFieldDesc::key_size` when a field's encoded
/// MessagePack key length is `>= 0xFF` bytes (name length `>= 253`).
/// Runtime writers decode the exact byte length from the self-delimited
/// MessagePack `str8`/`str16`/`str32` header in `keys_blob`, keeping ordinary
/// DTOs compact with an aligned 8-byte descriptor and O(1) key offset.
inline constexpr std::uint8_t kMpWriteWideKeySize = 0xFFU;

using MpWriteCustomFn = void (*)(DirectMsgPackBuf& _buf, const void* _ptr);
using MpIsEmptyFn = bool (*)(const void* _ptr);
using MpExtraCountFn = std::size_t (*)(const void* _extra_ptr);
using MpExtraWriteFn = void (*)(DirectMsgPackBuf& _buf, const void* _extra_ptr);

struct MpWriteCustomOps {
  MpWriteCustomFn write_fn = nullptr;
  MpIsEmptyFn is_empty_fn = nullptr;
};

union MpWriteCustomArg {
  const MpWriteCustomOps* ops;
  MpWriteCustomFn single_fn;
  constexpr MpWriteCustomArg() noexcept : ops(nullptr) {}
  constexpr explicit MpWriteCustomArg(const MpWriteCustomOps* _ops) noexcept
      : ops(_ops) {}
  constexpr explicit MpWriteCustomArg(const MpWriteCustomFn _fn) noexcept
      : single_fn(_fn) {}
};
static_assert(sizeof(MpWriteCustomArg) == sizeof(void*));

struct MpWriteFieldDesc {
  std::uint32_t key_offset = 0;
  std::uint8_t key_size = 0;
  MpFieldKind kind = MpFieldKind::Custom;
  std::uint8_t flags = 0;
  std::uint8_t custom_idx = 0;
};
static_assert(sizeof(MpWriteFieldDesc) == 8U);
static_assert(std::has_unique_object_representations_v<MpWriteFieldDesc>);

template <class T>
inline constexpr char kMpTypeTag = 0;

struct MpTaggedPrefix {
  const std::byte* key_bytes = nullptr;
  std::uint32_t key_size = 0;
  const std::byte* val_bytes = nullptr;
  std::uint32_t val_size = 0;
};

struct MpWriteExtraOps {
  MpExtraCountFn extra_count_fn = nullptr;
  MpExtraWriteFn extra_pairs_fn = nullptr;
  MpExtraWriteFn extra_keys_fn = nullptr;
  MpExtraWriteFn extra_vals_fn = nullptr;
};

struct MpWritePlan {
  std::uint32_t all_keys_size = 0;
  std::uint32_t max_fixed_bytes = 0;
  std::uint16_t num_fields = 0;
  std::uint16_t fixed_emit_count = 0;
  std::int16_t pos_extra = -1;
  std::uint8_t all_fixed_emit = 0;
  std::uint8_t has_custom = 0;
};
static_assert(sizeof(MpWritePlan) == 16U);
static_assert(std::has_unique_object_representations_v<MpWritePlan>);

RFL_API void mp_write_struct_table(DirectMsgPackBuf& _buf,
                                   const std::byte* _plan_blob,
                                   const void* const* _ptrs,
                                   MpWriteCustomArg _custom = {},
                                   const MpWriteExtraOps* _extra_ops = nullptr,
                                   const MpTaggedPrefix* _prefix = nullptr);

RFL_API void mp_write_tagged_empty(DirectMsgPackBuf& _buf,
                                   const MpTaggedPrefix* _prefix);

RFL_API void mp_write_empty_struct(DirectMsgPackBuf& _buf);

// Type-erased root write entrypoints (single out-of-line DirectMsgPackBuf
// lifecycle, zero per-DTO buffer boilerplate in consumer TUs).
RFL_API std::vector<std::byte> mp_write_root_vec(const void* _obj,
                                                 MpWriteCustomFn _fn,
                                                 const WriteOptions& _opts);
RFL_API void mp_write_root_into_vec(const void* _obj, MpWriteCustomFn _fn,
                                    std::vector<std::byte>& _out,
                                    const WriteOptions& _opts);
RFL_API std::string mp_write_root_str(const void* _obj, MpWriteCustomFn _fn,
                                      const WriteOptions& _opts);
RFL_API void mp_write_root_into_str(const void* _obj, MpWriteCustomFn _fn,
                                    std::string& _out,
                                    const WriteOptions& _opts);

// Out-of-line vector writers for root / non-struct calls as well
RFL_API void mp_write_vec_f64(DirectMsgPackBuf& _buf, const double* _data,
                              std::size_t _n);
RFL_API void mp_write_vec_f32(DirectMsgPackBuf& _buf, const float* _data,
                              std::size_t _n);
RFL_API void mp_write_vec_i32(DirectMsgPackBuf& _buf, const std::int32_t* _data,
                              std::size_t _n);
RFL_API void mp_write_vec_i64(DirectMsgPackBuf& _buf, const std::int64_t* _data,
                              std::size_t _n);
RFL_API void mp_write_vec_u32(DirectMsgPackBuf& _buf,
                              const std::uint32_t* _data, std::size_t _n);
RFL_API void mp_write_vec_u64(DirectMsgPackBuf& _buf,
                              const std::uint64_t* _data, std::size_t _n);
RFL_API void mp_write_vec_str(DirectMsgPackBuf& _buf, const std::string* _data,
                              std::size_t _n);
RFL_API void mp_write_vec_bool(DirectMsgPackBuf& _buf,
                               const std::vector<bool>& _v);
RFL_API void mp_write_vec_arr_f32(DirectMsgPackBuf& _buf, const float* _data,
                                  std::size_t _outer, std::size_t _inner);
RFL_API void mp_write_vec_arr_f64(DirectMsgPackBuf& _buf, const double* _data,
                                  std::size_t _outer, std::size_t _inner);

// ---------------------------------------------------------------------------
// Zero-DOM Streaming Reader Context & Table ABI
// ---------------------------------------------------------------------------

template <class T>
consteval void mp_pack_trivially_copyable_into(std::byte* _dst,
                                               const T& _v) noexcept {
  const auto bytes = std::bit_cast<std::array<std::byte, sizeof(T)>>(_v);
  for (std::size_t i = 0; i < sizeof(T); ++i) {
    _dst[i] = bytes[i];
  }
}

struct MpReadCtx {
  const std::byte* p = nullptr;
  const std::byte* end = nullptr;
  const std::byte* start = nullptr;
  const std::string_view* ignored_key = nullptr;
  ReadOptions opts{};
  int depth = 0;
  bool hit_msgpackr_record = false;
  bool check_eof_at_depth0 = false;
  bool fresh_empty = false;
  std::optional<Error> err{};
};

struct MpReadPlan;
struct MpReadPlanRef;

using MpReadCustomFn = bool (*)(MpReadCtx& _ctx, void* _ptr);
using MpReadSlotsIntoRawFn = bool (*)(MpReadCtx& _ctx,
                                      const MpReadPlanRef* _plan,
                                      void* _raw_out,
                                      const std::string_view* _ignored_key);
using MpResetOptFn = void (*)(void* _ptr) noexcept;
using MpResetAndRetieFn = void (*)(void* _obj, void** _ptrs) noexcept;
using MpExtraReadFn = bool (*)(MpReadCtx& _ctx, void* _extra_ptr,
                               std::string_view _key);
using MpResetUnseenFn = void (*)(void* const* _ptrs,
                                 const std::uint64_t* _unseen_words);

struct MpReadFieldDesc {
  MpFieldKind kind = MpFieldKind::Custom;
  std::uint8_t custom_idx = 0;
};
static_assert(sizeof(MpReadFieldDesc) == 2U);
static_assert(std::has_unique_object_representations_v<MpReadFieldDesc>);

inline constexpr std::uint8_t kMpReadPlanUseWordHash = 0x01U;
inline constexpr std::uint8_t kMpReadPlanAllNamesAscii = 0x02U;
inline constexpr std::uint8_t kMpReadPlanNoExtraFields = 0x04U;
inline constexpr std::uint8_t kMpReadPlanFailFast = 0x08U;
inline constexpr std::uint8_t kMpReadPlanHasDefaultOrDim = 0x10U;
inline constexpr std::uint8_t kMpReadPlanSlotsMode = 0x20U;
inline constexpr std::uint8_t kMpReadPlanDirectResetFn = 0x40U;
inline constexpr std::uint8_t kMpReadPlanWideNames = 0x80U;

struct MpReadAuxOps {
  MpExtraReadFn extra_read_fn = nullptr;
  MpResetUnseenFn reset_unseen_fn = nullptr;
  std::uint64_t required_mask_hi = 0ULL;
  std::uint64_t resettable_mask_hi = 0ULL;
};

union MpReadCustomArg {
  const MpReadCustomFn* fns;
  MpReadCustomFn single_fn;
  constexpr MpReadCustomArg() noexcept : fns(nullptr) {}
  constexpr explicit MpReadCustomArg(const MpReadCustomFn* _fns) noexcept
      : fns(_fns) {}
  constexpr explicit MpReadCustomArg(const MpReadCustomFn _fn) noexcept
      : single_fn(_fn) {}
};
static_assert(sizeof(MpReadCustomArg) == sizeof(void*));

union MpReadAuxArg {
  const MpReadAuxOps* ptr;
  MpResetUnseenFn reset_fn;
  constexpr MpReadAuxArg() noexcept : ptr(nullptr) {}
  constexpr explicit MpReadAuxArg(const MpReadAuxOps* _p) noexcept : ptr(_p) {}
  constexpr explicit MpReadAuxArg(const MpResetUnseenFn _fn) noexcept
      : reset_fn(_fn) {}
};
static_assert(sizeof(MpReadAuxArg) == sizeof(void*));

/// Compact 24-byte zero-pointer read-plan header packed at the start of each
/// DTO's pure-`.rodata` `kPlanBlob` (followed in the same byte array by
/// `MpReadFieldDesc[num_fields]` and, when `hash_mask != 0`, the open-addressed
/// `StructKeyHashSlot[hash_mask + 1]` table).
struct MpReadPlan {
  std::uint64_t required_mask = 0ULL;
  std::uint64_t resettable_mask = 0ULL;
  std::uint16_t hash_mask = 0;
  std::uint8_t num_fields = 0;
  std::int8_t pos_extra = -1;
  std::uint8_t flags = 0;
  std::uint8_t has_custom = 0;
  std::uint8_t reserved0 = 0;
  std::uint8_t reserved1 = 0;

  RFL_ALWAYS_INLINE constexpr bool use_word_hash() const noexcept {
    return (flags & kMpReadPlanUseWordHash) != 0U;
  }

  RFL_ALWAYS_INLINE constexpr bool all_names_ascii() const noexcept {
    return (flags & kMpReadPlanAllNamesAscii) != 0U;
  }

  RFL_ALWAYS_INLINE constexpr bool no_extra_fields() const noexcept {
    return (flags & kMpReadPlanNoExtraFields) != 0U;
  }

  RFL_ALWAYS_INLINE constexpr bool fail_fast() const noexcept {
    return (flags & kMpReadPlanFailFast) != 0U;
  }

  RFL_ALWAYS_INLINE constexpr bool has_default_or_dim() const noexcept {
    return (flags & kMpReadPlanHasDefaultOrDim) != 0U;
  }

  RFL_ALWAYS_INLINE constexpr bool slots_mode() const noexcept {
    return (flags & kMpReadPlanSlotsMode) != 0U;
  }

  RFL_ALWAYS_INLINE constexpr bool direct_reset_fn() const noexcept {
    return (flags & kMpReadPlanDirectResetFn) != 0U;
  }

  RFL_ALWAYS_INLINE constexpr bool wide_names() const noexcept {
    return (flags & kMpReadPlanWideNames) != 0U;
  }
};
static_assert(sizeof(MpReadPlan) == 24U);
static_assert(std::has_unique_object_representations_v<MpReadPlan>);
static_assert([]() consteval {
  MpReadPlan p{};
  p.num_fields = 0x11U;
  p.pos_extra = 0x22;
  p.flags = 0x33U;
  p.has_custom = 0x44U;
  const auto b = std::bit_cast<std::array<std::byte, sizeof(MpReadPlan)>>(p);
  return b[18] == std::byte{0x11} && b[19] == std::byte{0x22} &&
         b[20] == std::byte{0x33} && b[21] == std::byte{0x44};
}());

/// Ephemeral call-site descriptor tying a DTO's pure-`.rodata` `kPlanBlob` and
/// shared `PackedFieldNames` table to optional custom-field / aux pointers
/// with zero `.data.rel.ro` overhead for built-in and single-custom DTOs.
struct MpReadPlanRef {
  const std::byte* blob = nullptr;
  const void* packed_names = nullptr;
  MpReadCustomArg custom{};
  MpReadAuxArg aux{};
  bool fresh_empty = false;

  RFL_ALWAYS_INLINE constexpr const MpReadAuxOps* aux_ops_ptr(
      const std::uint8_t _flags) const noexcept {
    return (_flags & kMpReadPlanDirectResetFn) != 0U ? nullptr : aux.ptr;
  }

  RFL_ALWAYS_INLINE constexpr MpResetUnseenFn reset_unseen_fn(
      const std::uint8_t _flags) const noexcept {
    if ((_flags & kMpReadPlanDirectResetFn) != 0U) {
      return aux.reset_fn;
    }
    return aux.ptr != nullptr ? aux.ptr->reset_unseen_fn : nullptr;
  }
};

// Type-erased root read entrypoints (single out-of-line framing + msgpackr
// record normalization fallback, eliminating ~3.6 KB/DTO of template bloat).
RFL_API std::optional<Error> mp_read_root(std::span<const std::byte> _bytes,
                                          const ReadOptions& _opts,
                                          void* _opt_out,
                                          MpReadCustomFn _read_fn,
                                          MpResetOptFn _reset_fn) noexcept;

RFL_API std::optional<Error> mp_read_root_node(const MsgPackDoc* _doc,
                                               std::uint32_t _idx,
                                               void* _opt_out,
                                               MpReadCustomFn _read_fn,
                                               MpResetOptFn _reset_fn) noexcept;

RFL_API std::optional<Error> mp_read_root_struct_in_place(
    std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const MpReadPlanRef* _plan, void* const* _ptrs) noexcept;

RFL_API std::optional<Error> mp_read_root_struct_in_place_resettable(
    std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const MpReadPlanRef* _plan, void** _ptrs, void* _obj,
    MpResetAndRetieFn _reset_obj_fn) noexcept;

RFL_API std::optional<Error> mp_read_root_node_struct_in_place(
    const MsgPackDoc* _doc, std::uint32_t _idx, const MpReadPlanRef* _plan,
    void* const* _ptrs) noexcept;

/// Root in-place entrypoint matching `ResultBuilderAccess`: on failure,
/// placement-constructs `Error` into caller-supplied `_err_buf` and returns
/// `false` so the caller reuses `Result<T>::destroy()` via
/// `ResultBuilderAccess::destroy_value_to_uninit` +
/// `mp_move_and_destroy_err_into` with zero per-DTO destructor thunks.
RFL_API bool mp_read_root_struct_plain_into_buf(
    std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const std::byte* _plan_blob, const void* _packed_names,
    void* const* _ptrs, void* _err_buf) noexcept;

RFL_API bool mp_read_root_struct_in_place_into_buf(
    std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const MpReadPlanRef* _plan, void* const* _ptrs, void* _err_buf) noexcept;

RFL_API bool mp_read_root_struct_in_place_resettable_into_buf(
    std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const MpReadPlanRef* _plan, void** _ptrs, void* _err_buf, void* _obj,
    MpResetAndRetieFn _reset_obj_fn) noexcept;

RFL_API bool mp_read_root_node_struct_plain_into_buf(
    const MsgPackDoc* _doc, std::uint32_t _idx, const std::byte* _plan_blob,
    const void* _packed_names, void* const* _ptrs, void* _err_buf) noexcept;

RFL_API bool mp_read_root_node_struct_in_place_into_buf(
    const MsgPackDoc* _doc, std::uint32_t _idx, const MpReadPlanRef* _plan,
    void* const* _ptrs, void* _err_buf) noexcept;

RFL_API RFL_COLD void mp_move_and_destroy_err_into(void* _dst,
                                                   void* _err_buf) noexcept;

RFL_API RFL_COLD Error mp_null_ptr_error() noexcept;

RFL_API RFL_COLD bool mp_fail_err(MpReadCtx& _ctx, Error&& _err) noexcept;

RFL_API RFL_COLD bool mp_fail_msg(MpReadCtx& _ctx, const char* _msg) noexcept;

RFL_API RFL_COLD void mp_set_enum_names_only_err(
    MpReadCtx& _ctx, std::string_view _sv, const std::uint8_t* _packed_names,
    std::size_t _n) noexcept;

/// Reads a MessagePack string and matches it against length-prefixed packed
/// enum names `_packed_names` (containing `_n` entries, pure `.rodata` with
/// zero PIE relocations).
/// Returns matched index `[0, _n)` on hit, `-2` on non-string/wire error
/// (already recorded in `_ctx`), or `-1` on unmatched string (sets enum error
/// when `_names_only` is true, or writes `*_out_sv` when false).
RFL_API std::int32_t mp_read_enum_name_index(
    MpReadCtx& _ctx, const std::uint8_t* _packed_names, std::size_t _n,
    bool _names_only, std::string_view* _out_sv) noexcept;

RFL_API RFL_COLD bool mp_parse_enum_signed_cold(
    MpReadCtx& _ctx, std::string_view _sv, std::int64_t _min_val,
    std::int64_t _max_val, const std::uint8_t* _packed_names, std::size_t _n,
    std::int64_t& _out) noexcept;

RFL_API RFL_COLD bool mp_parse_enum_unsigned_cold(
    MpReadCtx& _ctx, std::string_view _sv, std::uint64_t _max_val,
    const std::uint8_t* _packed_names, std::size_t _n,
    std::uint64_t& _out) noexcept;

RFL_API RFL_COLD void mp_wrap_elem_err(MpReadCtx& _ctx,
                                       std::uint32_t _idx) noexcept;

RFL_API RFL_COLD void mp_wrap_field_err(MpReadCtx& _ctx,
                                        std::string_view _key) noexcept;

/// Root slots-mode entrypoint constructing `T` directly into `_raw_out` on
/// success (`true`) or placement-constructing `Error` into `_raw_out` on
/// failure (`false`), eliminating per-DTO `std::optional<T>`, `reset_opt_thunk`,
/// `read_root_thunk`, and `std::optional<Error>` boilerplate at call sites.
RFL_API bool mp_read_root_struct_slots_plain_into_err(
    std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const std::byte* _plan_blob, const void* _packed_names, void* _raw_out,
    MpReadSlotsIntoRawFn _slots_fn) noexcept;

RFL_API bool mp_read_root_struct_slots_into_err(
    std::span<const std::byte> _bytes, const ReadOptions& _opts,
    const MpReadPlanRef* _plan, void* _raw_out,
    MpReadSlotsIntoRawFn _slots_fn) noexcept;

RFL_API bool mp_read_root_node_struct_slots_into_err(
    const MsgPackDoc* _doc, std::uint32_t _idx, const MpReadPlanRef* _plan,
    void* _raw_out, MpReadSlotsIntoRawFn _slots_fn) noexcept;

RFL_API bool mp_read_struct_slots_builtin(
    MpReadCtx& _ctx, const MpReadPlanRef* _plan, void* const* _ptrs,
    const std::string_view* _ignored_key);

RFL_API RFL_COLD void mp_set_default_opt_err(MpReadCtx& _ctx) noexcept;

// Core zero-DOM streaming reader primitives (RFL_API out-of-line)
RFL_API bool mp_read_struct_table(MpReadCtx& _ctx, const std::byte* _plan_blob,
                                  const void* _packed_names, void* const* _ptrs,
                                  MpReadCustomArg _custom = {},
                                  MpReadAuxArg _aux = {});

RFL_API bool mp_read_struct_table_ignored(
    MpReadCtx& _ctx, const std::byte* _plan_blob, const void* _packed_names,
    void* const* _ptrs, MpReadCustomArg _custom, MpReadAuxArg _aux,
    const std::string_view* _ignored_key);

RFL_API bool mp_read_empty_struct(MpReadCtx& _ctx, bool _no_extra_fields,
                                  bool _fail_fast,
                                  const std::string_view* _ignored_key = nullptr);

RFL_API bool mp_skip_value(MpReadCtx& _ctx);
RFL_API bool mp_is_nil_or_undefined_consume(MpReadCtx& _ctx) noexcept;
RFL_API bool mp_is_undefined_consume(MpReadCtx& _ctx) noexcept;
RFL_API bool mp_read_bool(MpReadCtx& _ctx, bool& _out);
RFL_API bool mp_read_i64(MpReadCtx& _ctx, std::int64_t& _out,
                         std::int64_t _min_val, std::int64_t _max_val);
RFL_API bool mp_read_u64(MpReadCtx& _ctx, std::uint64_t& _out,
                         std::uint64_t _max_val);
RFL_API bool mp_read_f64(MpReadCtx& _ctx, double& _out);
RFL_API bool mp_read_str_view(MpReadCtx& _ctx, std::string_view& _out);
RFL_API bool mp_read_string(MpReadCtx& _ctx, std::string& _out);
RFL_API bool mp_read_bin_span(MpReadCtx& _ctx,
                              std::span<const std::byte>& _out);
RFL_API bool mp_read_raw(MpReadCtx& _ctx, Raw& _out);
RFL_API bool mp_read_generic(MpReadCtx& _ctx, Generic& _out);
RFL_API bool mp_read_array_header(MpReadCtx& _ctx, std::uint32_t& _count);
RFL_API bool mp_read_map_header(MpReadCtx& _ctx, std::uint32_t& _count);
RFL_API bool mp_read_map_key_str(MpReadCtx& _ctx, std::uint32_t _elem_idx,
                                 std::string_view& _out_key);
RFL_API bool mp_find_tagged_union_disc(MpReadCtx& _ctx, std::string_view _disc,
                                       std::optional<std::string_view>& _out);

RFL_API bool mp_read_vec_f64(MpReadCtx& _ctx, std::vector<double>& _out);
RFL_API bool mp_read_vec_f32(MpReadCtx& _ctx, std::vector<float>& _out);
RFL_API bool mp_read_vec_i32(MpReadCtx& _ctx, std::vector<std::int32_t>& _out);
RFL_API bool mp_read_vec_i64(MpReadCtx& _ctx, std::vector<std::int64_t>& _out);
RFL_API bool mp_read_vec_u32(MpReadCtx& _ctx, std::vector<std::uint32_t>& _out);
RFL_API bool mp_read_vec_u64(MpReadCtx& _ctx, std::vector<std::uint64_t>& _out);
RFL_API bool mp_read_vec_str(MpReadCtx& _ctx, std::vector<std::string>& _out);
RFL_API bool mp_read_vec_bool(MpReadCtx& _ctx, std::vector<bool>& _out);
RFL_API bool mp_read_vec_vec_f64(MpReadCtx& _ctx,
                                 std::vector<std::vector<double>>& _out);

// Tiny inline hot-path guards for custom validator/optional leaf thunks
RFL_ALWAYS_INLINE bool mp_is_nil_fast(MpReadCtx& _ctx) noexcept {
  if (_ctx.p < _ctx.end) [[likely]] {
    const auto b = static_cast<std::uint8_t>(*_ctx.p);
    if (b == 0xc0U) {
      ++_ctx.p;
      return true;
    }
    if (b == 0xd4U && _ctx.opts.allow_msgpackr_undefined) [[unlikely]] {
      return mp_is_undefined_consume(_ctx);
    }
  }
  return false;
}

RFL_ALWAYS_INLINE bool mp_read_f64_fast(MpReadCtx& _ctx, double& _out) {
  if (static_cast<std::size_t>(_ctx.end - _ctx.p) >= 9U &&
      static_cast<std::uint8_t>(*_ctx.p) == 0xcbU) [[likely]] {
    std::uint64_t bits = 0;
    std::memcpy(&bits, _ctx.p + 1, 8U);
    if constexpr (std::endian::native == std::endian::little) {
#if defined(__GNUC__) || defined(__clang__)
      bits = __builtin_bswap64(bits);
#else
      return mp_read_f64(_ctx, _out);
#endif
    }
    const double d = std::bit_cast<double>(bits);
    if (!_ctx.opts.reject_non_finite_floats || std::isfinite(d)) [[likely]] {
      _ctx.p += 9;
      _out = d;
      return true;
    }
  }
  return mp_read_f64(_ctx, _out);
}

RFL_ALWAYS_INLINE bool mp_read_i64_fast(MpReadCtx& _ctx, std::int64_t& _out,
                                        const std::int64_t _min_val,
                                        const std::int64_t _max_val) {
  if (_ctx.p < _ctx.end) [[likely]] {
    const auto b = static_cast<std::uint8_t>(*_ctx.p);
    if (b <= 0x7fU && static_cast<std::int64_t>(b) >= _min_val &&
        static_cast<std::int64_t>(b) <= _max_val) [[likely]] {
      ++_ctx.p;
      _out = static_cast<std::int64_t>(b);
      return true;
    }
  }
  return mp_read_i64(_ctx, _out, _min_val, _max_val);
}

RFL_ALWAYS_INLINE bool mp_read_u64_fast(MpReadCtx& _ctx, std::uint64_t& _out,
                                        const std::uint64_t _max_val) {
  if (_ctx.p < _ctx.end) [[likely]] {
    const auto b = static_cast<std::uint8_t>(*_ctx.p);
    if (b <= 0x7fU && static_cast<std::uint64_t>(b) <= _max_val) [[likely]] {
      ++_ctx.p;
      _out = static_cast<std::uint64_t>(b);
      return true;
    }
  }
  return mp_read_u64(_ctx, _out, _max_val);
}

}  // namespace internal

}  // namespace rfl::msgpack::native

#endif
