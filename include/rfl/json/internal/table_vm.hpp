#ifndef RFL_JSON_INTERNAL_TABLEVM_HPP_
#define RFL_JSON_INTERNAL_TABLEVM_HPP_

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>

#include "../../Result.hpp"
#include "../../common.hpp"

namespace rfl::json::internal {

enum class FieldKind : std::uint8_t {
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
  VecBool,
  VecI32,
  VecI64,
  VecU32,
  VecU64,
  VecF32,
  VecF64,
  VecString,
  MapStrStr,
  MapStrI32,
  MapStrI64,
  MapStrF64,
  MapStrVecI64,
  NestedStruct,
  VecNestedStruct,
  MapStrNestedStruct,
  SingleLiteral,
  VecVecTupleF64F64,
  Fallback,
};

namespace VmProcFlag {
inline constexpr std::uint32_t kNone = 0;
inline constexpr std::uint32_t kNoExtraFields = 1u << 0;
inline constexpr std::uint32_t kFailFast = 1u << 1;
inline constexpr std::uint32_t kNoFieldNames = 1u << 2;
inline constexpr std::uint32_t kAllRequired = 1u << 3;
inline constexpr std::uint32_t kDefaultIfMissing = 1u << 4;
}  // namespace VmProcFlag

namespace VmFieldFlag {
inline constexpr std::uint8_t kNone = 0;
inline constexpr std::uint8_t kOptional = 1u << 0;
inline constexpr std::uint8_t kConst = 1u << 1;
inline constexpr std::uint8_t kDefaultVal = 1u << 2;
inline constexpr std::uint8_t kExtraFields = 1u << 3;
inline constexpr std::uint8_t kNameSimple = 1u << 4;
inline constexpr std::uint8_t kOptFallback = 1u << 5;
}  // namespace VmFieldFlag

enum class FastBufMode : std::uint8_t {
  Disabled = 0,
  Direct = 1,
  CheckNested = 2,
};

enum class VmDomParentKind : std::uint8_t {
  Root = 0,
  Object = 1,
  Array = 2,
};

struct JsonStructDesc;

using FallbackReadUninitFn = std::optional<Error> (*)(const void* _yyval,
                                                      void* _field_dst,
                                                      bool* _is_set);

using FallbackReadDefaultFn = std::optional<Error> (*)(const void* _yyval,
                                                       void* _field_dst);

using FallbackMissingUninitFn =
    std::optional<Error> (*)(std::string_view _name, void* _field_dst,
                             bool* _is_set) noexcept;

using FallbackDestroyFn = void (*)(void* _field_dst) noexcept;

using FallbackWriteObjFn = void (*)(const void* _writer,
                                    std::string_view _name,
                                    const void* _field_src, void* _out_obj);

using FallbackWriteArrFn = void (*)(const void* _writer, const void* _field_src,
                                    void* _out_arr);

using ExtraReadUninitFn = std::optional<Error> (*)(std::string_view _key,
                                                   const void* _yyval,
                                                   void* _extra_dst,
                                                   std::uint8_t* _state_slot);

using ExtraReadDefaultFn = std::optional<Error> (*)(std::string_view _key,
                                                    const void* _yyval,
                                                    void* _extra_dst);

using ExtraWriteObjFn = void (*)(const void* _writer, const void* _extra_src,
                                 void* _out_obj);

using DestroyStructFn = void (*)(void* _struct_dst) noexcept;

using OptFallbackMaskFn = std::uint64_t (*)(const void* _struct_src) noexcept;

struct JsonFallbackOps {
  FallbackReadUninitFn read_uninit;
  FallbackReadDefaultFn read_default;
  FallbackMissingUninitFn missing_uninit;
  FallbackDestroyFn destroy;
  FallbackWriteObjFn write_obj;
  FallbackWriteArrFn write_arr;
};

struct JsonSingleLiteralDesc {
  const char* str;
  std::size_t len;
  bool simple;
};

struct JsonVecStructOps {
  const JsonStructDesc* (*get_desc)() noexcept;
  void (*construct_empty)(void* _vec_dst) noexcept;
  void (*destroy)(void* _vec_dst) noexcept;
  void (*clear_and_reserve)(void* _vec_dst, std::size_t _n);
  void* (*resize_default)(void* _vec_dst, std::size_t _n);
  void* (*emplace_default)(void* _vec_dst);
  void (*push_move)(void* _vec_dst, void* _elem_src);
  const void* (*data_and_size)(const void* _vec_src,
                               std::size_t* _out_size) noexcept;
};

struct JsonMapStructOps {
  using EmitEntryFn = void (*)(void* _ctx, const char* _key,
                               std::size_t _key_len, const void* _val);
  const JsonStructDesc* (*get_desc)() noexcept;
  void (*construct_empty)(void* _map_dst) noexcept;
  void (*destroy)(void* _map_dst) noexcept;
  void (*clear)(void* _map_dst) noexcept;
  void* (*emplace_default_hint)(void* _map_dst, const char* _key,
                                std::size_t _key_len, bool* _inserted);
  void (*emplace_hint_move)(void* _map_dst, const char* _key,
                            std::size_t _key_len, void* _elem_src);
  void (*for_each)(const void* _map_src, void* _ctx, EmitEntryFn _emit);
};

struct JsonExtraOps {
  ExtraReadUninitFn read_uninit;
  ExtraReadDefaultFn read_default;
  ExtraWriteObjFn write_obj;
};

/// Compact 32-byte field descriptor (two fields per 64-byte cache line on
/// 64-bit targets). For `kind != Fallback`, `extra` is `nullptr` (primitives,
/// `optional<prim>`, `vector<prim>`, `map<string, prim>`), `const
/// JsonStructDesc*` (`NestedStruct`), `const JsonVecStructOps*`
/// (`VecNestedStruct`), or `const JsonMapStructOps*` (`MapStrNestedStruct`).
/// For `Fallback`, `extra` points to a `const JsonFallbackOps*`.
struct JsonFieldDesc {
  const char* name_data;
  std::uint32_t name_len;
  std::uint32_t offset;
  FieldKind kind;
  std::uint8_t flags;
  std::uint16_t reserved;
  const void* extra;
};

struct JsonStructDesc {
  std::uint32_t struct_size;
  std::uint32_t struct_align;
  std::uint32_t num_fields;
  std::int32_t pos_extra_fields;
  FastBufMode fastbuf_mode;
  bool has_non_trivial_dtor;
  bool has_default_val;
  std::uint8_t reserved;
  const JsonFieldDesc* fields;
  const std::uint32_t* sorted_indices;
  const JsonExtraOps* extra_ops;
  DestroyStructFn destroy_struct;
  OptFallbackMaskFn opt_fallback_mask;
};

/// Parses a JSON string into uninitialized struct storage `_dst` using an
/// 8 KiB stack allocator pool (falling back to heap for large payloads).
/// On error, destroys every subobject constructed so far and returns `Error`.
RFL_API std::optional<Error> read_vm_json_str_uninit(
    std::string_view _json_str, std::uint32_t _yyjson_flags, void* _dst,
    const JsonStructDesc* _desc, std::uint32_t _proc_flags);

/// Parses a JSON string into an already-default-constructed struct `_dst`.
RFL_API std::optional<Error> read_vm_json_str_default(
    std::string_view _json_str, std::uint32_t _yyjson_flags, void* _dst,
    const JsonStructDesc* _desc, std::uint32_t _proc_flags,
    bool _check_required);

/// Parses an existing `yyjson_val*` (passed opaquely as `const void*`) into
/// uninitialized struct storage `_dst`.
RFL_API std::optional<Error> read_vm_json_val_uninit(
    const void* _yyval, void* _dst, const JsonStructDesc* _desc,
    std::uint32_t _proc_flags);

/// Parses an existing `yyjson_val*` into an already-default-constructed `_dst`.
RFL_API std::optional<Error> read_vm_json_val_default(
    const void* _yyval, void* _dst, const JsonStructDesc* _desc,
    std::uint32_t _proc_flags, bool _check_required);

/// Serializes `_src` directly to a JSON string. Uses the zero-DOM `VmFastBuf`
/// writer when `_yyjson_flags == 0` and `_desc` is fast-buffer eligible;
/// otherwise builds a `yyjson_mut_doc` via `write_vm_json_dom` and formats it
/// with `_yyjson_flags`.
RFL_API std::string write_vm_json_str(const void* _src,
                                      const JsonStructDesc* _desc,
                                      std::uint32_t _proc_flags,
                                      std::uint32_t _yyjson_flags);

/// Serializes `_src` directly to `_stream`, avoiding intermediate `std::string`
/// allocation when `_yyjson_flags == 0` and `_desc` is fast-buffer eligible.
RFL_API void write_vm_json_stream(const void* _src, const JsonStructDesc* _desc,
                                  std::uint32_t _proc_flags,
                                  std::uint32_t _yyjson_flags,
                                  std::ostream& _stream);

/// Serializes `_src` into an existing `rfl::json::Writer` mutable DOM parent.
RFL_API void write_vm_json_dom(const void* _writer, const void* _src,
                               const JsonStructDesc* _desc,
                               std::uint32_t _proc_flags,
                               VmDomParentKind _parent_kind,
                               std::string_view _parent_key,
                               void* _parent_val);

}  // namespace rfl::json::internal

#endif
