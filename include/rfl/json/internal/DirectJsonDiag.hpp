#ifndef RFL_JSON_INTERNAL_DIRECTJSONDIAG_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONDIAG_HPP_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "../../Result.hpp"
#include "../../common.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/direct/KeyMatch.hpp"
#include "../Flags.hpp"

#ifndef RFL_JSON_DIAG_IMPL_ONLY
#include <array>
#include <exception>
#include <limits>
#include <type_traits>
#include <utility>

#include "../../Bytestring.hpp"
#include "../../Generic.hpp"
#include "../../atomic/is_atomic.hpp"
#include "../../enums.hpp"
#include "../../internal/FastBuiltinValidator.hpp"
#include "../../internal/HasFromReflectionMethod.hpp"
#include "../../internal/default_if_missing_v.hpp"
#include "../../internal/default_tag.hpp"
#include "../../internal/direct/StructMeta.hpp"
#include "../../internal/direct/TypeTraits.hpp"
#include "../../internal/enum_name_transform_v.hpp"
#include "../../internal/enum_names_only_v.hpp"
#include "../../internal/exceptions.hpp"
#include "../../internal/fail_fast_v.hpp"
#include "../../internal/get_type_name.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/is_extra_fields.hpp"
#include "../../internal/is_literal.hpp"
#include "../../internal/is_validator.hpp"
#include "../../internal/no_extra_fields_v.hpp"
#include "../../internal/no_optionals_v.hpp"
#include "../../internal/nth_element_t.hpp"
#include "../../internal/underlying_enums_v.hpp"
#include "../../parsing/Parser_base.hpp"
#include "../../parsing/is_required.hpp"
#include "../Reader.hpp"
#include "DirectJsonPrimitives.hpp"
#include "DirectJsonReader.hpp"
#include "JsonDom.hpp"

namespace rfl::json {
class Writer;
}  // namespace rfl::json
#endif

namespace rfl::json::internal {

#ifndef RFL_JSON_DIAG_IMPL_ONLY
namespace direct = rfl::internal::direct;
#endif

struct DirectDiagCtx {
  bool fail_fast = false;
};

using DirectDiagFn = const char* (*)(const char* _p, const char* _end,
                                     DirectDiagCtx& _ctx, int _depth,
                                     std::optional<Error>& _err_out);

using DirectDefaultCheckFn = bool (*)(std::string& _what_out);

enum class DirectDiagFieldKind : std::uint8_t {
  None = 0,
  Skip = 1,
  Raw = 2,
  Bool = 3,
  Double = 4,
  I8 = 5,
  I16 = 6,
  I32 = 7,
  I64 = 8,
  U8 = 9,
  U16 = 10,
  U32 = 11,
  U64 = 12,
  String = 13,
  Bytestring = 14,
  Generic = 15,
  OptRaw = 16,
  OptString = 17,
  OptBool = 18,
  OptDouble = 19,
  OptI32 = 20,
  OptI64 = 21,
  OptU32 = 22,
  OptU64 = 23,
  NonEmptyString = 24,
  OptNonEmptyString = 25,
  NonNegI64 = 26,
  OptNonNegI64 = 27,
  CustomBase = 0x80U,
};

inline constexpr std::uint8_t kDirectDiagNoExtraFields = 1U << 0;
inline constexpr std::uint8_t kDirectDiagDefaultIfMissing = 1U << 1;
inline constexpr std::uint8_t kDirectDiagHasDefaultVal = 1U << 2;
inline constexpr std::uint8_t kDirectDiagUseWordHash = 1U << 3;
inline constexpr std::size_t kDirectDiagBlobHeaderBytes = 24U;

/// Rare pointer-bearing diagnostic metadata (non-nothrow defaults, >32-field
/// hash tables, ExtraFields, or throwing struct default constructors). Null
/// for >99% of structs so they emit zero extra PIE relocations.
struct DirectDiagStructRareExt {
  const DirectDefaultCheckFn* default_fns;
  const rfl::internal::direct::StructKeyHashSlot* hash_table;
  DirectDefaultCheckFn struct_default_ctor_check;
  DirectDiagFn extra_val_fn;
  std::string_view type_name;
};

/// Typed stack-constructed diagnostic view referencing a single pure-`.rodata`
/// byte array (`diag_blob`) plus optional typed `custom_fns` and `rare_ext`
/// arrays (strict single-object pointer provenance, zero cross-member pointer
/// arithmetic, zero static pointer relocations).
struct DirectDiagStructView {
  const char* diag_blob;
  const DirectDiagFn* custom_fns;
  const DirectDiagStructRareExt* rare_ext;
};

struct DirectDiagTaggedUnionDesc {
  std::string_view disc;
  int (*lookup_tag)(std::string_view) noexcept;
  const std::string_view* allowed_tags;
  std::size_t n_allowed_tags;
  const DirectDiagFn* alt_fns;
  const DirectDiagStructView* alt_struct_views;
  const bool* alt_owns_disc;
  DirectDiagFn fallback_tu_fn;
  std::size_t n_alts;
  std::string_view default_tag;
};

struct DirectFastErrBasic;
struct DirectFastErrNoExtra;

using DirectStructReadFieldsFn = const char* (*)(
    const char* _p, const char* _end, void* _target_raw, int _depth,
    const std::string_view* _ignore_key, DirectFastErrBasic* _fast_err_out,
    bool _fresh_default);

using DirectFillDiagViewFn = void (*)(DirectDiagStructView& _out) noexcept;

inline constexpr std::uint8_t kDirectRootFlagFailFast = 1U << 0;
inline constexpr std::uint8_t kDirectRootFlagCanFastErr = 1U << 1;
inline constexpr std::uint8_t kDirectRootFlagFreshDefault = 1U << 2;

/// Stack-only cold error sink passed to root struct drivers. Neither field is
/// read on the success path, eliminating static per-root descriptor tables and
/// their PIE relocations.
struct DirectRootErrSink {
  void* err_storage;
  DirectFillDiagViewFn fill_diag_view;
};

struct DirectReadErrorMeta {
  DirectDiagFn diag_fn;
  const void* packed_names;
  std::size_t n_fields;
  bool fail_fast;
  bool no_extra_fields;
  bool has_default;
};

// Out-of-line non-templated cold diagnostic walkers
// (src/rfl/json/DirectJsonDiag.cpp)
RFL_API RFL_COLD Error diag_root_cold(std::string_view _json_str,
                                      ReadFlag _flag, bool _fail_fast,
                                      DirectDiagFn _root_fn);

/// Unified non-templated cold error finalizer for root `rfl::json::read<T>`.
/// Handles definitive Reflector/from_reflection errors, nesting depth errors,
/// trailing-byte diagnostics, fast NoExtraFields/missing-field errors, and
/// full cold diagnostics without inlining `Error` machinery into every `read<T>`.
RFL_API RFL_COLD Error finish_direct_read_error_cold(
    const DirectReadErrorMeta& _meta, std::string_view _sv,
    const char* _start_p, const char* _end_p, std::uint64_t _missing_mask,
    const DirectFastErrNoExtra* _no_extra_err);

RFL_API RFL_COLD Error finish_direct_read_error_flags_cold(
    const DirectReadErrorMeta& _meta, std::string_view _sv,
    std::string_view _raw_json, ReadFlag _flag, const char* _start_p,
    const char* _end_p, std::uint64_t _missing_mask,
    const DirectFastErrNoExtra* _no_extra_err);

RFL_API RFL_COLD void finish_direct_read_error_into_cold(
    void* _err_storage, const DirectReadErrorMeta& _meta, std::string_view _sv,
    const char* _start_p, const char* _end_p, std::uint64_t _missing_mask,
    const DirectFastErrNoExtra* _no_extra_err);

RFL_API RFL_COLD void finish_direct_read_error_flags_into_cold(
    void* _err_storage, const DirectReadErrorMeta& _meta, std::string_view _sv,
    std::string_view _raw_json, ReadFlag _flag, const char* _start_p,
    const char* _end_p, std::uint64_t _missing_mask,
    const DirectFastErrNoExtra* _no_extra_err);

RFL_API RFL_COLD void finish_direct_read_error_struct_into_cold(
    void* _err_storage, DirectFillDiagViewFn _fill_diag_view, bool _fail_fast,
    bool _can_fast_err, std::string_view _sv, const char* _start_p,
    const char* _end_p, std::uint64_t _missing_mask,
    const DirectFastErrNoExtra* _no_extra_err);

RFL_API RFL_COLD void finish_direct_read_error_struct_flags_into_cold(
    void* _err_storage, DirectFillDiagViewFn _fill_diag_view, bool _fail_fast,
    bool _can_fast_err, std::string_view _sv, std::string_view _raw_json,
    ReadFlag _flag, const char* _start_p, const char* _end_p,
    std::uint64_t _missing_mask, const DirectFastErrNoExtra* _no_extra_err);

/// Unified non-templated root struct reader drivers. Execute
/// `VariantProbeSuspendGuard`, `DirectRootStateGuard`, leading/trailing
/// whitespace skip, opening `{` check, `read_fields_fn`, and cold error
/// finalization out-of-line so TLS guards stay live across finalization and
/// diagnostics without per-type destroyer thunks or static descriptor tables.
RFL_API bool read_direct_root_struct_driver(
    DirectStructReadFieldsFn _read_fields_fn, void* _target, const char* _data,
    std::size_t _size, const DirectRootErrSink* _err_sink,
    std::uint8_t _flags);

RFL_API bool read_direct_root_struct_no_extra_driver(
    DirectStructReadFieldsFn _read_fields_fn, void* _target, const char* _data,
    std::size_t _size, const DirectRootErrSink* _err_sink,
    std::uint8_t _flags);

RFL_API RFL_COLD bool read_direct_root_struct_flags_driver(
    DirectStructReadFieldsFn _read_fields_fn, void* _target,
    std::string_view _sv, std::string_view _raw_json, ReadFlag _flag,
    const DirectRootErrSink* _err_sink, std::uint8_t _flags,
    bool _no_extra_fields);

RFL_API RFL_COLD void move_and_destroy_error_into_cold(
    void* _dst_storage, void* _src_storage) noexcept;

RFL_API RFL_COLD const char* diag_skip_val_cold(const char* _p,
                                                const char* _end,
                                                DirectDiagCtx& _ctx, int _depth,
                                                std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_i8_cold(const char* _p, const char* _end,
                                          DirectDiagCtx& _ctx, int _depth,
                                          std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_i16_cold(const char* _p, const char* _end,
                                           DirectDiagCtx& _ctx, int _depth,
                                           std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_i32_cold(const char* _p, const char* _end,
                                           DirectDiagCtx& _ctx, int _depth,
                                           std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_i64_cold(const char* _p, const char* _end,
                                           DirectDiagCtx& _ctx, int _depth,
                                           std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_u8_cold(const char* _p, const char* _end,
                                          DirectDiagCtx& _ctx, int _depth,
                                          std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_u16_cold(const char* _p, const char* _end,
                                           DirectDiagCtx& _ctx, int _depth,
                                           std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_u32_cold(const char* _p, const char* _end,
                                           DirectDiagCtx& _ctx, int _depth,
                                           std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_u64_cold(const char* _p, const char* _end,
                                           DirectDiagCtx& _ctx, int _depth,
                                           std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_bool_cold(const char* _p, const char* _end,
                                            DirectDiagCtx& _ctx, int _depth,
                                            std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_double_cold(const char* _p, const char* _end,
                                              DirectDiagCtx& _ctx, int _depth,
                                              std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_signed_cold(const char* _p, const char* _end,
                                              std::int64_t _min_v,
                                              std::int64_t _max_v,
                                              DirectDiagCtx& _ctx, int _depth,
                                              std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_unsigned_cold(const char* _p,
                                                const char* _end,
                                                std::uint64_t _max_v,
                                                DirectDiagCtx& _ctx, int _depth,
                                                std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_string_cold(const char* _p, const char* _end,
                                              DirectDiagCtx& _ctx, int _depth,
                                              std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_enum_names_only_cold(
    const char* _p, const char* _end, const void* _packed_names, std::size_t _n,
    DirectDiagCtx& _ctx, int _depth, std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_bytestring_cold(
    const char* _p, const char* _end, DirectDiagCtx& _ctx, int _depth,
    std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_generic_cold(const char* _p, const char* _end,
                                               DirectDiagCtx& _ctx, int _depth,
                                               std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_raw_cold(const char* _p, const char* _end,
                                           DirectDiagCtx& _ctx, int _depth,
                                           std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_nullable_cold(const char* _p,
                                                const char* _end,
                                                DirectDiagFn _inner_fn,
                                                DirectDiagCtx& _ctx, int _depth,
                                                std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_opt_raw_cold(const char* _p, const char* _end,
                                               DirectDiagCtx& _ctx, int _depth,
                                               std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_opt_string_cold(
    const char* _p, const char* _end, DirectDiagCtx& _ctx, int _depth,
    std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_opt_bool_cold(const char* _p,
                                                const char* _end,
                                                DirectDiagCtx& _ctx, int _depth,
                                                std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_opt_double_cold(
    const char* _p, const char* _end, DirectDiagCtx& _ctx, int _depth,
    std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_opt_i32_cold(const char* _p, const char* _end,
                                               DirectDiagCtx& _ctx, int _depth,
                                               std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_opt_i64_cold(const char* _p, const char* _end,
                                               DirectDiagCtx& _ctx, int _depth,
                                               std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_opt_u32_cold(const char* _p, const char* _end,
                                               DirectDiagCtx& _ctx, int _depth,
                                               std::optional<Error>& _err_out);
RFL_API RFL_COLD const char* diag_opt_u64_cold(const char* _p, const char* _end,
                                               DirectDiagCtx& _ctx, int _depth,
                                               std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_seq_cold(const char* _p, const char* _end,
                                           DirectDiagFn _elem_fn,
                                           DirectDiagCtx& _ctx, int _depth,
                                           std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_fixed_array_cold(
    const char* _p, const char* _end, DirectDiagFn _elem_fn, std::size_t _n,
    DirectDiagCtx& _ctx, int _depth, std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_map_cold(const char* _p, const char* _end,
                                           DirectDiagFn _val_fn,
                                           DirectDiagCtx& _ctx, int _depth,
                                           std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_tuple_cold(
    const char* _p, const char* _end, const DirectDiagFn* _elem_fns,
    const DirectDefaultCheckFn* _default_fns, std::uint64_t _req_lo,
    std::uint64_t _req_hi, std::size_t _n, DirectDiagCtx& _ctx, int _depth,
    std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_struct_cold(
    const char* _p, const char* _end, const DirectDiagStructView& _view,
    const std::string_view* _ignore_key, DirectDiagCtx& _ctx, int _depth,
    std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_tagged_union_cold(
    const char* _p, const char* _end, const DirectDiagTaggedUnionDesc& _desc,
    DirectDiagCtx& _ctx, int _depth, std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_variant_cold(const char* _p, const char* _end,
                                               const DirectDiagFn* _alt_fns,
                                               std::size_t _n_alts,
                                               DirectDiagCtx& _ctx, int _depth,
                                               std::optional<Error>& _err_out);

#ifndef RFL_JSON_DIAG_IMPL_ONLY
template <class E>
struct PackedEnumNamesHolder {
  static constexpr auto kArr = rfl::get_enumerator_array<E>();
  static constexpr std::size_t kN = kArr.size();
  static constexpr std::size_t kBlobBytes = []() consteval {
    std::size_t total = 0U;
    for (std::size_t i = 0U; i < kN; ++i) total += kArr[i].first.size();
    return total;
  }();
  static constexpr auto kPacked =
      rfl::internal::make_packed_field_names<kN, kBlobBytes>(
          [](const std::size_t _i) constexpr { return kArr[_i].first; });
};

/// Table-driven cold error diagnostic generator for `DirectJsonReader`.
/// Emits exact upstream `rfl::Error` & `ErrorDetail` paths on direct-eligible
/// types without instantiating `Parser_default`, `NamedTupleParser`, or
/// `ViewReader`.
template <class ProcessorsType>
struct DirectJsonDiag {
  using ReaderT = DirectJsonReader<ProcessorsType>;
  static constexpr bool kAllRequired =
      rfl::internal::no_optionals_v<ProcessorsType>;
  static constexpr bool kNoExtraFields =
      rfl::internal::no_extra_fields_v<ProcessorsType>;
  static constexpr bool kDefaultIfMissing =
      rfl::internal::default_if_missing_v<ProcessorsType>;
  static constexpr bool kEnumNamesOnly =
      rfl::internal::enum_names_only_v<ProcessorsType>;
  static constexpr bool kFailFast = rfl::internal::fail_fast_v<ProcessorsType>;

  template <class T>
  RFL_COLD static bool default_ctor_check_fn(
      [[maybe_unused]] std::string& _what_out) {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_default_constructible_v<U>) {
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        U tmp{};
        (void)tmp;
        return true;
#if RFL_HAS_EXCEPTIONS
      } catch (const std::exception& e) {
        _what_out = e.what();
        return false;
      } catch (...) {
        _what_out = "unknown exception";
        return false;
      }
#endif
    } else {
      return true;
    }
  }

  template <class T>
  static constexpr bool needs_default_check_v =
      !rfl::internal::is_extra_fields_v<std::remove_cvref_t<T>> &&
      std::is_default_constructible_v<std::remove_cvref_t<T>> &&
      !std::is_nothrow_default_constructible_v<std::remove_cvref_t<T>>;

  template <class T>
  static constexpr DirectDefaultCheckFn default_check_for() noexcept {
    using U = std::remove_cvref_t<T>;
    if constexpr (!needs_default_check_v<U>) {
      return nullptr;
    } else {
      return &default_ctor_check_fn<U>;
    }
  }

  template <class U>
  RFL_COLD static const char* diag_fallback_slice_fn(
      const char* _p, const char* _end, DirectDiagCtx&, const int _depth,
      std::optional<Error>& _err_out) {
    const char* const start = _p;
    const char* const val_end = skip_json_value_cold(_p, _end, _depth);
    if (!val_end) return nullptr;
    JsonDomDoc doc;
    std::string err_msg;
    if (!parse_json_dom(
            std::string_view(start, static_cast<std::size_t>(val_end - start)),
            direct_reader_allow_inf_nan_flag() ? allow_inf_and_nan : 0U, doc,
            err_msg)) {
      _err_out.emplace(std::move(err_msg));
      return val_end;
    }
    const Reader r{};
    auto res = parsing::Parser<Reader, Writer, U, ProcessorsType>::read(
        r, Reader::InputVarType(doc.root));
    if (!res) {
      _err_out.emplace(std::move(res).error());
    }
    return val_end;
  }

  template <bool _is_rfl, std::size_t _i, class Tup>
  struct tuple_elem_helper {
    using type = std::tuple_element_t<_i, Tup>;
  };
  template <std::size_t _i, class Tup>
  struct tuple_elem_helper<true, _i, Tup> {
    using type = rfl::tuple_element_t<_i, Tup>;
  };

  template <std::size_t _kn>
  static constexpr std::uint64_t mask_hi_word(
      const direct::FieldMask<_kn>& _m) noexcept {
    if constexpr (_kn > 64U) {
      return _m.w[1];
    } else {
      return 0ULL;
    }
  }

  template <class CleanS, bool _need>
  struct StructDiagTypeName {
    static constexpr std::string_view value{};
  };

  template <class CleanS>
  struct StructDiagTypeName<CleanS, true> {
    static constexpr auto kHolder = rfl::internal::get_type_name<CleanS>();
    static constexpr std::string_view value = kHolder.string_view();
  };

  template <class CleanS, bool _any>
  struct StructDiagDefFns {
    static constexpr const DirectDefaultCheckFn* ptr = nullptr;
  };

  template <class CleanS>
  struct StructDiagDefFns<CleanS, true> {
    using M = typename ReaderT::template StructMeta<CleanS>;
    static constexpr std::size_t kN = M::kN;

    template <class F, std::size_t _i>
    static consteval DirectDefaultCheckFn one_def_fn() noexcept {
      if constexpr (!M::kRequiredMask.test(_i)) {
        return default_check_for<F>();
      } else {
        return nullptr;
      }
    }

    static constexpr std::array<DirectDefaultCheckFn, kN> kArr =
        []<class... Fs, std::size_t... Is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<Is...>) consteval {
          return std::array<DirectDefaultCheckFn, kN>{
              one_def_fn<Fs, Is>()...};
        }(typename M::FlatList{}, std::make_index_sequence<kN>{});
    static constexpr const DirectDefaultCheckFn* ptr = kArr.data();
  };

  template <class CleanS>
  struct StructDiagHolder;

  template <class S>
  RFL_ALWAYS_INLINE static constexpr DirectDiagStructView
  struct_diag_view() noexcept {
    using H = StructDiagHolder<std::remove_cvref_t<S>>;
    return DirectDiagStructView{H::kDiagBlob.data(), H::kCustomFnsPtr,
                                H::kRareExtPtr};
  }

  template <class S>
  RFL_COLD static void fill_struct_diag_view(
      DirectDiagStructView& _out) noexcept {
    _out = struct_diag_view<S>();
  }

  static constexpr std::array<char, kDirectDiagBlobHeaderBytes>
      kEmptyStructDiagBlob = []() consteval {
        std::array<char, kDirectDiagBlobHeaderBytes> out{};
        rfl::internal::packed_names_detail::store_u16_le(
            out.data() + 20U, static_cast<std::uint16_t>(std::int16_t{-1}));
        out[22] = static_cast<char>(
            (kNoExtraFields ? kDirectDiagNoExtraFields : 0U) |
            (kDefaultIfMissing ? kDirectDiagDefaultIfMissing : 0U));
        out[23] = 0;
        return out;
      }();

  RFL_ALWAYS_INLINE static constexpr DirectDiagStructView
  empty_struct_diag_view() noexcept {
    return DirectDiagStructView{kEmptyStructDiagBlob.data(), nullptr, nullptr};
  }

  template <class T>
  RFL_COLD static const char* diag_val_fn(const char* _p, const char* _end,
                                          DirectDiagCtx& _ctx, const int _depth,
                                          std::optional<Error>& _err_out) {
    using U = std::remove_cvref_t<T>;
    if constexpr (direct::has_effective_read_reflector_v<U>) {
      using ReflT = std::remove_cvref_t<typename Reflector<U>::ReflType>;
      std::optional<ReflT> tmp;
      const char* const next = ReaderT::read_val_opt(_p, _end, tmp, _depth);
      if (!next) {
        return diag_fn_for<ReflT>()(_p, _end, _ctx, _depth, _err_out);
      }
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        auto converted = Reflector<U>::to(std::move(*tmp));
        if constexpr (direct::is_result_v<decltype(converted)>) {
          if (!converted) _err_out.emplace(std::move(converted).error());
        }
#if RFL_HAS_EXCEPTIONS
      } catch (const std::exception& e) {
        _err_out.emplace(e.what());
      } catch (...) {
        _err_out.emplace("Reflector::to threw an unknown exception.");
      }
#endif
      return next;
    } else if constexpr (std::is_unsigned_v<U>) {
      return diag_unsigned_cold(
          _p, _end, static_cast<std::uint64_t>((std::numeric_limits<U>::max)()),
          _ctx, _depth, _err_out);
    } else if constexpr (std::is_integral_v<U>) {
      return diag_signed_cold(
          _p, _end, static_cast<std::int64_t>((std::numeric_limits<U>::min)()),
          static_cast<std::int64_t>((std::numeric_limits<U>::max)()), _ctx,
          _depth, _err_out);
    } else if constexpr (direct::is_optional_v<U>) {
      return diag_nullable_cold(_p, _end, diag_fn_for<typename U::value_type>(),
                                _ctx, _depth, _err_out);
    } else if constexpr (direct::is_omittable_v<U> ||
                         direct::is_present_v<U>) {
      return diag_fn_for<typename U::Type>()(_p, _end, _ctx, _depth, _err_out);
    } else if constexpr (direct::is_unique_ptr_v<U> ||
                         direct::is_shared_ptr_v<U>) {
      using Inner = std::remove_cv_t<typename U::element_type>;
      if constexpr (rfl::atomic::is_atomic_v<Inner> ||
                    (direct::is_unique_ptr_v<U> &&
                     !std::is_convertible_v<std::unique_ptr<Inner>, U>)) {
        return diag_fallback_slice_fn<U>(_p, _end, _ctx, _depth, _err_out);
      } else {
        return diag_nullable_cold(_p, _end, diag_fn_for<Inner>(), _ctx, _depth,
                                  _err_out);
      }
    } else if constexpr (direct::is_box_v<U> || direct::is_ref_v<U>) {
      using Inner = std::remove_cv_t<direct::single_child_t<U>>;
      if constexpr (rfl::atomic::is_atomic_v<Inner>) {
        return diag_fallback_slice_fn<U>(_p, _end, _ctx, _depth, _err_out);
      } else {
        return diag_fn_for<Inner>()(_p, _end, _ctx, _depth + 1, _err_out);
      }
    } else if constexpr (direct::is_skip_v<U>) {
      const char* const next = skip_json_value_cold(_p, _end, _depth);
      if (!next) return nullptr;
      std::string what;
      if (!default_ctor_check_fn<U>(what)) {
        _err_out.emplace(std::move(what));
      }
      return next;
    } else if constexpr (rfl::internal::is_validator_v<U>) {
      using Inner = std::remove_cvref_t<typename U::ReflectionType>;
      std::optional<Inner> inner;
      const char* const next = ReaderT::read_val_opt(_p, _end, inner, _depth);
      if (!next) {
        return diag_fn_for<Inner>()(_p, _end, _ctx, _depth, _err_out);
      }
      auto res = U::from_value(std::move(*inner));
      if (!res) {
        _err_out.emplace(std::move(res).error());
      }
      return next;
    } else if constexpr (rfl::internal::is_literal_v<U>) {
      std::string s;
      const char* const next = scan_string_into_fast(_p, _end, s);
      if (!next) {
        return diag_string_cold(_p, _end, _ctx, _depth, _err_out);
      }
      auto res = U::from_string(s);
      if (!res) {
        _err_out.emplace(std::move(res).error());
      }
      return next;
    } else if constexpr (rfl::internal::enums::is_non_byte_enum<U>) {
      if constexpr (kEnumNamesOnly && !rfl::internal::enums::is_flag_enum<U> &&
                    !rfl::internal::has_custom_enum_names_v<U,
                                                            ProcessorsType>) {
        using EnumNames = PackedEnumNamesHolder<U>;
        return diag_enum_names_only_cold(
            _p, _end,
            EnumNames::kN > 0U ? static_cast<const void*>(EnumNames::kPacked.raw())
                               : nullptr,
            EnumNames::kN, _ctx, _depth, _err_out);
      } else {
        std::string s;
        const char* const next = scan_string_into_fast(_p, _end, s);
        if (!next) {
          return diag_string_cold(_p, _end, _ctx, _depth, _err_out);
        }
        auto res = rfl::internal::string_to_enum_with_transform_noexcept<
            U, kEnumNamesOnly,
            rfl::internal::enum_name_transform_v<ProcessorsType>>(s);
        if (!res) {
          _err_out.emplace(std::move(res).error());
        }
        return next;
      }
    } else if constexpr (direct::direct_std_vector_any<U>::value ||
                         direct::is_direct_seq_container_v<U> ||
                         direct::is_direct_set_container_v<U>) {
      return diag_seq_cold(_p, _end, diag_fn_for<typename U::value_type>(),
                           _ctx, _depth, _err_out);
    } else if constexpr (direct::is_array_v<U>) {
      return diag_fixed_array_cold(
          _p, _end, diag_fn_for<typename U::value_type>(), std::tuple_size_v<U>,
          _ctx, _depth, _err_out);
    } else if constexpr (direct::is_rfl_array_v<U>) {
      using InnerArr = decltype(std::declval<const U&>().arr_);
      return diag_fixed_array_cold(
          _p, _end,
          diag_fn_for<typename std::remove_cvref_t<InnerArr>::value_type>(),
          std::tuple_size_v<std::remove_cvref_t<InnerArr>>, _ctx, _depth,
          _err_out);
    } else if constexpr (direct::is_pair_v<U> || direct::is_tuple_v<U> ||
                         direct::is_rfl_tuple_v<U>) {
      constexpr std::size_t kSz = direct::tuple_size_any_v<U>;
      constexpr bool kIsRfl = direct::is_rfl_tuple_v<U>;
      if constexpr (kSz == 0U) {
        return diag_tuple_cold(_p, _end, nullptr, nullptr, 0ULL, 0ULL, 0U, _ctx,
                               _depth, _err_out);
      } else if constexpr (kSz > direct::kMaxStructFields) {
        return diag_fallback_slice_fn<U>(_p, _end, _ctx, _depth, _err_out);
      } else {
        static const std::array<DirectDiagFn, kSz> kElemFns =
            []<std::size_t... _is>(std::index_sequence<_is...>) {
              return std::array<DirectDiagFn, kSz>{diag_fn_for<
                  typename tuple_elem_helper<kIsRfl, _is, U>::type>()...};
            }(std::make_index_sequence<kSz>{});
        static constexpr auto kReqMask =
            []<std::size_t... _is>(std::index_sequence<_is...>) consteval {
              direct::FieldMask<kSz> m{};
              auto check_req = [&]<std::size_t _i>() {
                using ElemT = std::remove_cvref_t<
                    typename tuple_elem_helper<kIsRfl, _i, U>::type>;
                if constexpr (kAllRequired ||
                              parsing::is_required<ElemT, false>()) {
                  m.set(_i);
                }
              };
              (check_req.template operator()<_is>(), ...);
              return m;
            }(std::make_index_sequence<kSz>{});
        constexpr bool kAnyNonReqDef =
            []<std::size_t... _is>(std::index_sequence<_is...>) consteval {
              return (false || ... ||
                      (!kReqMask.test(_is) &&
                       needs_default_check_v<
                           typename tuple_elem_helper<kIsRfl, _is, U>::type>));
            }(std::make_index_sequence<kSz>{});
        static const DirectDefaultCheckFn* const kDefFnsPtr = []() {
          if constexpr (kAnyNonReqDef) {
            static const std::array<DirectDefaultCheckFn, kSz> kDefFns =
                []<std::size_t... _is>(std::index_sequence<_is...>) {
                  auto get_def = []<std::size_t _i>() -> DirectDefaultCheckFn {
                    if constexpr (!kReqMask.test(_i)) {
                      return default_check_for<
                          typename tuple_elem_helper<kIsRfl, _i, U>::type>();
                    } else {
                      return nullptr;
                    }
                  };
                  return std::array<DirectDefaultCheckFn, kSz>{
                      get_def.template operator()<_is>()...};
                }(std::make_index_sequence<kSz>{});
            return kDefFns.data();
          } else {
            return static_cast<const DirectDefaultCheckFn*>(nullptr);
          }
        }();
        return diag_tuple_cold(_p, _end, kElemFns.data(), kDefFnsPtr,
                               kReqMask.lo_word(), mask_hi_word(kReqMask), kSz,
                               _ctx, _depth, _err_out);
      }
    } else if constexpr (direct::is_direct_str_map_v<U>) {
      return diag_map_cold(_p, _end, diag_fn_for<typename U::mapped_type>(),
                           _ctx, _depth, _err_out);
    } else if constexpr (direct::is_tagged_union_v<U>) {
      using Info = direct::TaggedUnionInfo<U>;
      using Lookup = typename Info::Lookup;
      constexpr std::size_t kAlts = Info::kNumAlts;
      static const std::array<DirectDiagFn, kAlts> kAltFns =
          []<class... Alts>(rfl::internal::MemberTypeList<Alts...>) {
            return std::array<DirectDiagFn, kAlts>{diag_fn_for<Alts>()...};
          }(typename Info::AltsList{});
      static const std::array<DirectDiagStructView, kAlts> kAltViews =
          []<class... Alts>(rfl::internal::MemberTypeList<Alts...>) {
            auto get_view = []<class Alt>() -> DirectDiagStructView {
              using CleanAlt = std::remove_cvref_t<Alt>;
              if constexpr (is_direct_struct_v<CleanAlt, ProcessorsType>) {
                return struct_diag_view<CleanAlt>();
              } else if constexpr (direct::is_direct_empty_struct_v<CleanAlt>) {
                return empty_struct_diag_view();
              } else {
                return DirectDiagStructView{nullptr, nullptr, nullptr};
              }
            };
            return std::array<DirectDiagStructView, kAlts>{
                get_view.template operator()<Alts>()...};
          }(typename Info::AltsList{});
      static constexpr std::array<bool, kAlts> kOwnsDisc =
          []<class... Alts>(rfl::internal::MemberTypeList<Alts...>) consteval {
            return std::array<bool, kAlts>{direct::tagged_union_owns_disc_v<
                std::remove_cvref_t<Alts>, Info::kDisc,
                is_direct_struct_v<std::remove_cvref_t<Alts>,
                                   ProcessorsType>>...};
          }(typename Info::AltsList{});
      constexpr bool kNeedsFallbackAlt =
          []<class... Alts>(rfl::internal::MemberTypeList<Alts...>) consteval {
            return (
                false || ... ||
                (!direct::tagged_union_owns_disc_v<
                     std::remove_cvref_t<Alts>, Info::kDisc,
                     is_direct_struct_v<std::remove_cvref_t<Alts>,
                                        ProcessorsType>> &&
                 !is_direct_struct_v<std::remove_cvref_t<Alts>,
                                     ProcessorsType> &&
                 !direct::is_direct_empty_struct_v<std::remove_cvref_t<Alts>>));
          }(typename Info::AltsList{});
      static const DirectDiagFn kFallbackTuFn = []() -> DirectDiagFn {
        if constexpr (kNeedsFallbackAlt) {
          return &diag_fallback_slice_fn<U>;
        } else {
          return nullptr;
        }
      }();
      static constexpr auto kAllowedTags = []() consteval {
        std::array<std::string_view, Lookup::total_tags_> tags{};
        std::size_t pos = 0U;
        for (const auto& grp : Lookup::groups_) {
          for (std::size_t j = 0U; j < grp.size; ++j) {
            tags[pos++] = grp.data[j];
          }
        }
        return tags;
      }();
      static constexpr std::string_view kDefaultTag = []() consteval {
        if constexpr (rfl::internal::has_default_tag_v<ProcessorsType,
                                                       Info::kDisc>) {
          return rfl::internal::default_tag_literal_v<ProcessorsType,
                                                      Info::kDisc>
              .string_view();
        } else {
          return std::string_view{};
        }
      }();
      static const DirectDiagTaggedUnionDesc kDesc{
          Info::kDisc.string_view(), &Lookup::find,  kAllowedTags.data(),
          Lookup::total_tags_,       kAltFns.data(), kAltViews.data(),
          kOwnsDisc.data(),          kFallbackTuFn,  kAlts,
          kDefaultTag,
      };
      return diag_tagged_union_cold(_p, _end, kDesc, _ctx, _depth, _err_out);
    } else if constexpr (direct::is_variant_v<U> ||
                         direct::is_rfl_variant_v<U>) {
      if constexpr (direct::all_fields_pack_v<U>) {
        return diag_fallback_slice_fn<U>(_p, _end, _ctx, _depth, _err_out);
      } else {
        using Pack = direct::type_pack_t<U>;
        static const auto kAltFns =
            []<class... Alts>(rfl::internal::MemberTypeList<Alts...>) {
              return std::array<DirectDiagFn, sizeof...(Alts)>{
                  diag_fn_for<Alts>()...};
            }(Pack{});
        return diag_variant_cold(_p, _end, kAltFns.data(), kAltFns.size(), _ctx,
                                 _depth, _err_out);
      }
    } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
      using ReflT = std::remove_cvref_t<typename U::ReflectionType>;
      std::optional<ReflT> tmp;
      const char* const next = ReaderT::read_val_opt(_p, _end, tmp, _depth);
      if (!next) {
        return diag_fn_for<ReflT>()(_p, _end, _ctx, _depth, _err_out);
      }
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        if constexpr (rfl::internal::HasFromReflectionMethod<U>) {
          auto converted = U::from_reflection(std::move(*tmp));
          if constexpr (direct::is_result_v<decltype(converted)>) {
            if (!converted) _err_out.emplace(std::move(converted).error());
          }
        } else {
          U constructed{std::move(*tmp)};
          (void)constructed;
        }
#if RFL_HAS_EXCEPTIONS
      } catch (const std::exception& e) {
        _err_out.emplace(e.what());
      } catch (...) {
        _err_out.emplace(
            "ReflectionType construction threw unknown exception.");
      }
#endif
      return next;
    } else if constexpr (is_direct_struct_v<U, ProcessorsType>) {
      return diag_struct_cold(_p, _end, struct_diag_view<U>(), nullptr, _ctx,
                              _depth, _err_out);
    } else if constexpr (direct::is_direct_empty_struct_v<U>) {
      return diag_struct_cold(_p, _end, empty_struct_diag_view(), nullptr, _ctx,
                              _depth, _err_out);
    } else {
      return diag_fallback_slice_fn<U>(_p, _end, _ctx, _depth, _err_out);
    }
  }

  template <class U>
  static constexpr DirectDiagFn canonical_diag_val_fn() noexcept {
    using CanonProc = direct_json_table_field_processors_t<U, ProcessorsType>;
    return &DirectJsonDiag<CanonProc>::template diag_val_fn<U>;
  }

  template <class T>
  static constexpr DirectDiagFn diag_fn_for() noexcept {
    using U = std::remove_cvref_t<T>;
    if constexpr (is_json_raw_v<U>) {
      return &diag_raw_cold;
    } else if constexpr (Reader::template has_custom_constructor<U> ||
                         rfl::internal::is_extra_fields_v<U>) {
      return &diag_fallback_slice_fn<U>;
    } else if constexpr (!direct::has_effective_read_reflector_v<U>) {
      if constexpr (std::is_same_v<U, bool>) {
        return &diag_bool_cold;
      } else if constexpr (std::is_floating_point_v<U>) {
        return &diag_double_cold;
      } else if constexpr (std::is_integral_v<U> && std::is_signed_v<U> &&
                           sizeof(U) == 1) {
        return &diag_i8_cold;
      } else if constexpr (std::is_integral_v<U> && std::is_signed_v<U> &&
                           sizeof(U) == 2) {
        return &diag_i16_cold;
      } else if constexpr (std::is_integral_v<U> && std::is_signed_v<U> &&
                           sizeof(U) == 4) {
        return &diag_i32_cold;
      } else if constexpr (std::is_integral_v<U> && std::is_signed_v<U> &&
                           sizeof(U) == 8) {
        return &diag_i64_cold;
      } else if constexpr (std::is_integral_v<U> && std::is_unsigned_v<U> &&
                           sizeof(U) == 1) {
        return &diag_u8_cold;
      } else if constexpr (std::is_integral_v<U> && std::is_unsigned_v<U> &&
                           sizeof(U) == 2) {
        return &diag_u16_cold;
      } else if constexpr (std::is_integral_v<U> && std::is_unsigned_v<U> &&
                           sizeof(U) == 4) {
        return &diag_u32_cold;
      } else if constexpr (std::is_integral_v<U> && std::is_unsigned_v<U> &&
                           sizeof(U) == 8) {
        return &diag_u64_cold;
      } else if constexpr (std::is_same_v<U, std::string> ||
                           direct::is_filepath_v<U>) {
        return &diag_string_cold;
      } else if constexpr (std::is_same_v<U, Bytestring>) {
        return &diag_bytestring_cold;
      } else if constexpr (std::is_same_v<U, Generic>) {
        return &diag_generic_cold;
      } else if constexpr (direct::is_wrapper_v<U> ||
                           direct::is_omittable_v<U> ||
                           direct::is_present_v<U> ||
                           (direct::is_skip_v<U> &&
                            !direct::is_skip_deserialization_v<U>)) {
        return diag_fn_for<direct::single_child_t<U>>();
      } else if constexpr (direct::is_optional_v<U>) {
        using Inner = std::remove_cvref_t<typename U::value_type>;
        if constexpr (!Reader::template has_custom_constructor<Inner> &&
                      !direct::has_effective_read_reflector_v<Inner>) {
          if constexpr (is_json_raw_v<Inner>) {
            return &diag_opt_raw_cold;
          } else if constexpr (std::is_same_v<Inner, std::string>) {
            return &diag_opt_string_cold;
          } else if constexpr (std::is_same_v<Inner, bool>) {
            return &diag_opt_bool_cold;
          } else if constexpr (std::is_floating_point_v<Inner>) {
            return &diag_opt_double_cold;
          } else if constexpr (std::is_integral_v<Inner> &&
                               std::is_signed_v<Inner> && sizeof(Inner) == 4) {
            return &diag_opt_i32_cold;
          } else if constexpr (std::is_integral_v<Inner> &&
                               std::is_signed_v<Inner> && sizeof(Inner) == 8) {
            return &diag_opt_i64_cold;
          } else if constexpr (std::is_integral_v<Inner> &&
                               std::is_unsigned_v<Inner> &&
                               sizeof(Inner) == 4) {
            return &diag_opt_u32_cold;
          } else if constexpr (std::is_integral_v<Inner> &&
                               std::is_unsigned_v<Inner> &&
                               sizeof(Inner) == 8) {
            return &diag_opt_u64_cold;
          } else {
            return canonical_diag_val_fn<U>();
          }
        } else {
          return canonical_diag_val_fn<U>();
        }
      } else if constexpr (rfl::internal::enums::is_non_byte_enum<U> &&
                           rfl::internal::underlying_enums_v<ProcessorsType>) {
        return diag_fn_for<std::underlying_type_t<U>>();
      } else {
        return canonical_diag_val_fn<U>();
      }
    } else {
      return canonical_diag_val_fn<U>();
    }
  }

  template <class T>
  static constexpr DirectDiagFieldKind diag_kind_for() noexcept {
    using U = std::remove_cvref_t<T>;
    if constexpr (is_json_raw_v<U>) {
      return DirectDiagFieldKind::Raw;
    } else if constexpr (Reader::template has_custom_constructor<U> ||
                         rfl::internal::is_extra_fields_v<U>) {
      return DirectDiagFieldKind::CustomBase;
    } else if constexpr (!direct::has_effective_read_reflector_v<U>) {
      if constexpr (std::is_same_v<U, bool>) {
        return DirectDiagFieldKind::Bool;
      } else if constexpr (std::is_floating_point_v<U>) {
        return DirectDiagFieldKind::Double;
      } else if constexpr (std::is_integral_v<U> && std::is_signed_v<U> &&
                           sizeof(U) == 1) {
        return DirectDiagFieldKind::I8;
      } else if constexpr (std::is_integral_v<U> && std::is_signed_v<U> &&
                           sizeof(U) == 2) {
        return DirectDiagFieldKind::I16;
      } else if constexpr (std::is_integral_v<U> && std::is_signed_v<U> &&
                           sizeof(U) == 4) {
        return DirectDiagFieldKind::I32;
      } else if constexpr (std::is_integral_v<U> && std::is_signed_v<U> &&
                           sizeof(U) == 8) {
        return DirectDiagFieldKind::I64;
      } else if constexpr (std::is_integral_v<U> && std::is_unsigned_v<U> &&
                           sizeof(U) == 1) {
        return DirectDiagFieldKind::U8;
      } else if constexpr (std::is_integral_v<U> && std::is_unsigned_v<U> &&
                           sizeof(U) == 2) {
        return DirectDiagFieldKind::U16;
      } else if constexpr (std::is_integral_v<U> && std::is_unsigned_v<U> &&
                           sizeof(U) == 4) {
        return DirectDiagFieldKind::U32;
      } else if constexpr (std::is_integral_v<U> && std::is_unsigned_v<U> &&
                           sizeof(U) == 8) {
        return DirectDiagFieldKind::U64;
      } else if constexpr (std::is_same_v<U, std::string> ||
                           direct::is_filepath_v<U>) {
        return DirectDiagFieldKind::String;
      } else if constexpr (std::is_same_v<U, Bytestring>) {
        return DirectDiagFieldKind::Bytestring;
      } else if constexpr (std::is_same_v<U, Generic>) {
        return DirectDiagFieldKind::Generic;
      } else if constexpr ((rfl::internal::DirectKnownValidatorTrait<U>::value ==
                                rfl::internal::DirectKnownValidatorKind::
                                    NonEmptyString ||
                            rfl::internal::DirectKnownValidatorTrait<U>::value ==
                                rfl::internal::DirectKnownValidatorKind::
                                    NonEmptyStringDiagOnly) &&
                           !Reader::template has_custom_constructor<
                               std::string> &&
                           !direct::has_effective_read_reflector_v<
                               std::string>) {
        return DirectDiagFieldKind::NonEmptyString;
      } else if constexpr ((rfl::internal::DirectKnownValidatorTrait<U>::value ==
                                rfl::internal::DirectKnownValidatorKind::
                                    NonNegI64 ||
                            rfl::internal::DirectKnownValidatorTrait<U>::value ==
                                rfl::internal::DirectKnownValidatorKind::
                                    NonNegI64DiagOnly) &&
                           !Reader::template has_custom_constructor<
                               std::int64_t> &&
                           !direct::has_effective_read_reflector_v<
                               std::int64_t>) {
        return DirectDiagFieldKind::NonNegI64;
      } else if constexpr (direct::is_wrapper_v<U> ||
                           direct::is_omittable_v<U> ||
                           direct::is_present_v<U> ||
                           (direct::is_skip_v<U> &&
                            !direct::is_skip_deserialization_v<U>)) {
        return diag_kind_for<direct::single_child_t<U>>();
      } else if constexpr (direct::is_optional_v<U>) {
        using Inner = std::remove_cvref_t<typename U::value_type>;
        if constexpr (!Reader::template has_custom_constructor<Inner> &&
                      !direct::has_effective_read_reflector_v<Inner>) {
          if constexpr (is_json_raw_v<Inner>) {
            return DirectDiagFieldKind::OptRaw;
          } else if constexpr (std::is_same_v<Inner, std::string>) {
            return DirectDiagFieldKind::OptString;
          } else if constexpr (std::is_same_v<Inner, bool>) {
            return DirectDiagFieldKind::OptBool;
          } else if constexpr (std::is_floating_point_v<Inner>) {
            return DirectDiagFieldKind::OptDouble;
          } else if constexpr (std::is_integral_v<Inner> &&
                               std::is_signed_v<Inner> && sizeof(Inner) == 4) {
            return DirectDiagFieldKind::OptI32;
          } else if constexpr (std::is_integral_v<Inner> &&
                               std::is_signed_v<Inner> && sizeof(Inner) == 8) {
            return DirectDiagFieldKind::OptI64;
          } else if constexpr (std::is_integral_v<Inner> &&
                               std::is_unsigned_v<Inner> &&
                               sizeof(Inner) == 4) {
            return DirectDiagFieldKind::OptU32;
          } else if constexpr (std::is_integral_v<Inner> &&
                               std::is_unsigned_v<Inner> &&
                               sizeof(Inner) == 8) {
            return DirectDiagFieldKind::OptU64;
          } else if constexpr (
              (rfl::internal::DirectKnownValidatorTrait<Inner>::value ==
                   rfl::internal::DirectKnownValidatorKind::NonEmptyString ||
               rfl::internal::DirectKnownValidatorTrait<Inner>::value ==
                   rfl::internal::DirectKnownValidatorKind::
                       NonEmptyStringDiagOnly) &&
              !Reader::template has_custom_constructor<std::string> &&
              !direct::has_effective_read_reflector_v<std::string>) {
            return DirectDiagFieldKind::OptNonEmptyString;
          } else if constexpr (
              (rfl::internal::DirectKnownValidatorTrait<Inner>::value ==
                   rfl::internal::DirectKnownValidatorKind::NonNegI64 ||
               rfl::internal::DirectKnownValidatorTrait<Inner>::value ==
                   rfl::internal::DirectKnownValidatorKind::
                       NonNegI64DiagOnly) &&
              !Reader::template has_custom_constructor<std::int64_t> &&
              !direct::has_effective_read_reflector_v<std::int64_t>) {
            return DirectDiagFieldKind::OptNonNegI64;
          } else {
            return DirectDiagFieldKind::CustomBase;
          }
        } else {
          return DirectDiagFieldKind::CustomBase;
        }
      } else if constexpr (rfl::internal::enums::is_non_byte_enum<U> &&
                           rfl::internal::underlying_enums_v<ProcessorsType>) {
        return diag_kind_for<std::underlying_type_t<U>>();
      } else {
        return DirectDiagFieldKind::CustomBase;
      }
    } else {
      return DirectDiagFieldKind::CustomBase;
    }
  }

  // Constant-initialized per-struct diagnostic descriptor bundled with 1-byte
  // built-in field kinds and only genuinely custom `DirectDiagFn` entries
  // (zero `_ZGV` guard, zero internal self-pointers, zero built-in fn relocs).
  template <class CleanS>
  struct StructDiagHolder {
    using M = typename ReaderT::template StructMeta<CleanS>;
    using KL = typename M::KeyLookup;
    static constexpr std::size_t kN = M::kN;

    static constexpr bool kAnyNonNothrowDefault =
        (!M::kDefaultIfMissing && !M::kHasDefaultVal) &&
        []<class... Fs, std::size_t... Is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<Is...>) consteval {
          return (false || ... ||
                  (!M::kRequiredMask.test(Is) && needs_default_check_v<Fs>));
        }(typename M::FlatList{}, std::make_index_sequence<kN>{});

    static constexpr DirectDiagFn kExtraFn = []() consteval -> DirectDiagFn {
      if constexpr (M::kPosExtra >= 0) {
        return []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
          using ExtraField = rfl::internal::nth_element_t<
              static_cast<std::size_t>(M::kPosExtra), Fs...>;
          return diag_fn_for<typename std::remove_cvref_t<ExtraField>::Type>();
        }(typename M::FlatList{});
      } else {
        return nullptr;
      }
    }();

    static constexpr bool kNeedStructDefCheck =
        (M::kDefaultIfMissing || M::kHasDefaultVal) &&
        std::is_default_constructible_v<CleanS> &&
        !std::is_nothrow_default_constructible_v<CleanS>;

    static constexpr DirectDefaultCheckFn kStructDefCheck = []() consteval {
      if constexpr (kNeedStructDefCheck) {
        return &default_ctor_check_fn<CleanS>;
      } else {
        return static_cast<DirectDefaultCheckFn>(nullptr);
      }
    }();

    static constexpr std::string_view kTypeName =
        StructDiagTypeName<CleanS, kNeedStructDefCheck>::value;

    template <class F, std::size_t _i>
    static consteval DirectDiagFieldKind field_raw_kind() noexcept {
      if constexpr (static_cast<int>(_i) == M::kPosExtra) {
        return DirectDiagFieldKind::None;
      } else if constexpr (M::kMetaSkipReadMask.template test_c<_i>()) {
        return DirectDiagFieldKind::Skip;
      } else {
        return diag_kind_for<F>();
      }
    }

    struct KindLayout {
      std::array<std::uint8_t, kN> encoded{};
      std::size_t custom_count = 0U;
    };

    static constexpr KindLayout kKindLayout =
        []<class... Fs, std::size_t... Is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<Is...>) consteval {
          KindLayout out{};
          auto add = [&]<class F, std::size_t _i>() consteval {
            constexpr DirectDiagFieldKind k = field_raw_kind<F, _i>();
            if constexpr (k == DirectDiagFieldKind::CustomBase) {
              out.encoded[_i] = static_cast<std::uint8_t>(
                  static_cast<std::uint8_t>(DirectDiagFieldKind::CustomBase) |
                  static_cast<std::uint8_t>(out.custom_count++));
            } else {
              out.encoded[_i] = static_cast<std::uint8_t>(k);
            }
          };
          (add.template operator()<Fs, Is>(), ...);
          return out;
        }(typename M::FlatList{}, std::make_index_sequence<kN>{});

    static constexpr std::size_t kCustomCount = kKindLayout.custom_count;
    static_assert(kCustomCount <= 128U);
    static constexpr std::size_t kPackedBytes =
        rfl::internal::kPackedNamesTotalBytes<kN, M::Names::packed_blob_bytes_>;
    static constexpr std::size_t kDiagBlobBytes =
        kDirectDiagBlobHeaderBytes + kN + kPackedBytes;

    static constexpr bool kUseColdHash = (KL::kUseHashTable && kN > 32U);
    static constexpr std::uint8_t kDescFlags = static_cast<std::uint8_t>(
        (kNoExtraFields ? kDirectDiagNoExtraFields : 0U) |
        (M::kDefaultIfMissing ? kDirectDiagDefaultIfMissing : 0U) |
        (M::kHasDefaultVal ? kDirectDiagHasDefaultVal : 0U) |
        (KL::kUseWordHash ? kDirectDiagUseWordHash : 0U));

    static constexpr std::array<char, kDiagBlobBytes> kDiagBlob =
        []() consteval {
          std::array<char, kDiagBlobBytes> out{};
          rfl::internal::packed_names_detail::store_u64_le(
              out.data(), M::kRequiredMask.lo_word());
          rfl::internal::packed_names_detail::store_u64_le(
              out.data() + 8U, mask_hi_word(M::kRequiredMask));
          rfl::internal::packed_names_detail::store_u16_le(
              out.data() + 16U, static_cast<std::uint16_t>(kN));
          rfl::internal::packed_names_detail::store_u16_le(
              out.data() + 18U,
              static_cast<std::uint16_t>(kUseColdHash ? KL::kTableMask : 0U));
          rfl::internal::packed_names_detail::store_u16_le(
              out.data() + 20U, static_cast<std::uint16_t>(
                                    static_cast<std::int16_t>(M::kPosExtra)));
          out[22] = static_cast<char>(kDescFlags);
          out[23] = 1;
          for (std::size_t i = 0U; i < kN; ++i) {
            out[kDirectDiagBlobHeaderBytes + i] =
                static_cast<char>(kKindLayout.encoded[i]);
          }
          rfl::internal::write_packed_names_into<kN,
                                                 M::Names::packed_blob_bytes_>(
              out.data() + kDirectDiagBlobHeaderBytes + kN,
              [](const std::size_t _i) constexpr {
                return M::Names::names_[_i];
              });
          return out;
        }();

    template <std::size_t _kCustom, bool _kZero = (_kCustom == 0U)>
    struct CustomFnsStorage {
      template <class... Fs, std::size_t... Is>
      static consteval std::array<DirectDiagFn, _kCustom> make_arr(
          rfl::internal::MemberTypeList<Fs...>,
          std::index_sequence<Is...>) noexcept {
        std::array<DirectDiagFn, _kCustom> out{};
        std::size_t cidx = 0U;
        auto fill = [&]<class F, std::size_t _i>() consteval {
          if constexpr (field_raw_kind<F, _i>() ==
                        DirectDiagFieldKind::CustomBase) {
            out[cidx++] = diag_fn_for<F>();
          }
        };
        (fill.template operator()<Fs, Is>(), ...);
        return out;
      }
      static constexpr std::array<DirectDiagFn, _kCustom> kArr =
          make_arr(typename M::FlatList{}, std::make_index_sequence<kN>{});
      static constexpr const DirectDiagFn* ptr = kArr.data();
    };

    template <std::size_t _kCustom>
    struct CustomFnsStorage<_kCustom, true> {
      static constexpr const DirectDiagFn* ptr = nullptr;
    };

    static constexpr const DirectDiagFn* kCustomFnsPtr =
        CustomFnsStorage<kCustomCount>::ptr;

    static constexpr bool kHasRareExt = kAnyNonNothrowDefault ||
                                        kNeedStructDefCheck ||
                                        (M::kPosExtra >= 0) || kUseColdHash;

    template <bool _enabled, int _dummy = 0>
    struct RareExtStorage {
      static constexpr DirectDiagStructRareExt kVal{
          StructDiagDefFns<CleanS, kAnyNonNothrowDefault>::ptr,
          kUseColdHash ? KL::kHashTable.data() : nullptr,
          kStructDefCheck,
          kExtraFn,
          kTypeName,
      };
      static constexpr const DirectDiagStructRareExt* ptr = &kVal;
    };

    template <int _dummy>
    struct RareExtStorage<false, _dummy> {
      static constexpr const DirectDiagStructRareExt* ptr = nullptr;
    };

    static constexpr const DirectDiagStructRareExt* kRareExtPtr =
        RareExtStorage<kHasRareExt>::ptr;
  };

  template <class T>
  RFL_COLD static Error diagnose_root(const std::string_view _json_str,
                                      const ReadFlag _flag) {
    return diag_root_cold(_json_str, _flag, kFailFast, diag_fn_for<T>());
  }
};
#endif

}  // namespace rfl::json::internal

#endif
