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
#include "../Flags.hpp"

#ifndef RFL_JSON_DIAG_IMPL_ONLY
#include <array>
#include <exception>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

#include "../../Bytestring.hpp"
#include "../../Generic.hpp"
#include "../../atomic/is_atomic.hpp"
#include "../../enums.hpp"
#include "../../internal/HasFromReflectionMethod.hpp"
#include "../../internal/default_if_missing_v.hpp"
#include "../../internal/direct/KeyHash.hpp"
#include "../../internal/direct/StructMeta.hpp"
#include "../../internal/direct/TypeTraits.hpp"
#include "../../internal/enum_names_only_v.hpp"
#include "../../internal/fail_fast_v.hpp"
#include "../../internal/get_type_name.hpp"
#include "../../internal/has_default_val_v.hpp"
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
#include "../../parsing/make_type_name.hpp"
#include "../Reader.hpp"
#include "DirectJsonPrimitives.hpp"
#include "DirectJsonReader.hpp"
#include "DirectJsonTraits.hpp"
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
  bool suppress_errors = false;
};

using DirectDiagFn = const char* (*)(const char* _p, const char* _end,
                                     DirectDiagCtx& _ctx, int _depth,
                                     std::optional<Error>& _err_out);

using DirectDefaultCheckFn = bool (*)(std::string& _what_out);

struct DirectDiagStructDesc {
  const std::string_view* names;
  const DirectDiagFn* field_fns;
  const DirectDefaultCheckFn* default_fns;
  int (*match_key)(std::string_view) noexcept;
  DirectDefaultCheckFn struct_default_ctor_check;
  std::string_view type_name;
  std::size_t n;
  std::uint64_t req_lo;
  std::uint64_t req_hi;
  int pos_extra;
  DirectDiagFn extra_val_fn;
  bool no_extra_fields;
  bool default_if_missing;
  bool has_default_val;
};

struct DirectDiagTaggedUnionDesc {
  std::string_view disc;
  int (*lookup_tag)(std::string_view) noexcept;
  const std::string_view* allowed_tags;
  std::size_t n_allowed_tags;
  const DirectDiagFn* alt_fns;
  const DirectDiagStructDesc* const* alt_struct_descs;
  const bool* alt_owns_disc;
  const bool* alt_is_empty_struct;
  DirectDiagFn fallback_tu_fn;
  std::size_t n_alts;
  bool no_extra_fields;
  bool with_default;
};

// Out-of-line non-templated cold diagnostic walkers
// (src/rfl/json/DirectJsonDiag.cpp)
RFL_API RFL_COLD Error diag_root_cold(std::string_view _json_str,
                                      ReadFlag _flag, bool _fail_fast,
                                      DirectDiagFn _root_fn);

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

RFL_API RFL_COLD const char* diag_bytestring_cold(
    const char* _p, const char* _end, DirectDiagCtx& _ctx, int _depth,
    std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_generic_cold(const char* _p, const char* _end,
                                               DirectDiagCtx& _ctx, int _depth,
                                               std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_nullable_cold(const char* _p,
                                                const char* _end,
                                                DirectDiagFn _inner_fn,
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
    const char* _p, const char* _end, const DirectDiagStructDesc& _desc,
    const std::string_view* _ignore_key, DirectDiagCtx& _ctx, int _depth,
    std::optional<Error>& _err_out);

RFL_API RFL_COLD const char* diag_empty_struct_cold(
    const char* _p, const char* _end, bool _no_extra, bool _with_default,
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
  RFL_COLD static bool default_ctor_check_fn(std::string& _what_out) {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_default_constructible_v<U>) {
      try {
        U tmp{};
        (void)tmp;
        return true;
      } catch (const std::exception& e) {
        _what_out = e.what();
        return false;
      } catch (...) {
        _what_out = "unknown exception";
        return false;
      }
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

  template <std::size_t _kn>
  static constexpr std::uint64_t mask_hi_word(
      const direct::FieldMask<_kn>& _m) noexcept {
    if constexpr (_kn > 64U) {
      return _m.w[1];
    } else {
      return 0ULL;
    }
  }

  template <class S>
  static const DirectDiagStructDesc& struct_diag_desc() noexcept {
    using CleanS = std::remove_cvref_t<S>;
    using M = typename ReaderT::template StructMeta<CleanS>;
    using KL = typename M::KeyLookup;
    constexpr std::size_t kN = M::kN;

    static const std::array<DirectDiagFn, kN> kFieldFns =
        []<class... Fs, std::size_t... Is>(rfl::internal::MemberTypeList<Fs...>,
                                           std::index_sequence<Is...>) {
          auto get_fn = []<class F, std::size_t _i>() -> DirectDiagFn {
            if constexpr (static_cast<int>(_i) == M::kPosExtra)
              return nullptr;
            else
              return diag_fn_for<F>();
          };
          return std::array<DirectDiagFn, kN>{
              get_fn.template operator()<Fs, Is>()...};
        }(typename M::FlatList{}, std::make_index_sequence<kN>{});

    constexpr bool kAnyNonNothrowDefault =
        (!kDefaultIfMissing && !M::kHasDefaultVal) &&
        []<class... Fs, std::size_t... Is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<Is...>) consteval {
          return (false || ... ||
                  (!M::kRequiredMask.test(Is) && needs_default_check_v<Fs>));
        }(typename M::FlatList{}, std::make_index_sequence<kN>{});

    static const DirectDefaultCheckFn* const kDefFnsPtr = []() {
      if constexpr (kAnyNonNothrowDefault) {
        static const std::array<DirectDefaultCheckFn, kN> kDefFns =
            []<class... Fs, std::size_t... Is>(
                rfl::internal::MemberTypeList<Fs...>,
                std::index_sequence<Is...>) {
              auto get_def =
                  []<class F, std::size_t _i>() -> DirectDefaultCheckFn {
                if constexpr (!M::kRequiredMask.test(_i))
                  return default_check_for<F>();
                else
                  return nullptr;
              };
              return std::array<DirectDefaultCheckFn, kN>{
                  get_def.template operator()<Fs, Is>()...};
            }(typename M::FlatList{}, std::make_index_sequence<kN>{});
        return kDefFns.data();
      } else {
        return static_cast<const DirectDefaultCheckFn*>(nullptr);
      }
    }();

    static const DirectDiagFn kExtraFn = []() -> DirectDiagFn {
      if constexpr (M::kPosExtra >= 0) {
        return []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) {
          using ExtraField = rfl::internal::nth_element_t<
              static_cast<std::size_t>(M::kPosExtra), Fs...>;
          return diag_fn_for<typename std::remove_cvref_t<ExtraField>::Type>();
        }(typename M::FlatList{});
      } else {
        return nullptr;
      }
    }();

    constexpr bool kNeedStructDefCheck =
        (kDefaultIfMissing || M::kHasDefaultVal) &&
        std::is_default_constructible_v<CleanS> &&
        !std::is_nothrow_default_constructible_v<CleanS>;

    constexpr DirectDefaultCheckFn kStructDefCheck = []() consteval {
      if constexpr (kNeedStructDefCheck) {
        return &default_ctor_check_fn<CleanS>;
      } else {
        return static_cast<DirectDefaultCheckFn>(nullptr);
      }
    }();

    static constexpr auto kTypeNameHolder = []() consteval {
      if constexpr (kNeedStructDefCheck) {
        return rfl::internal::get_type_name<CleanS>();
      } else {
        return rfl::internal::StringLiteral<1>{""};
      }
    }();
    static const DirectDiagStructDesc kDesc{
        M::Names::names_.data(),
        kFieldFns.data(),
        kDefFnsPtr,
        &KL::match_key_fn,
        kStructDefCheck,
        kTypeNameHolder.string_view(),
        kN,
        M::kRequiredMask.lo_word(),
        mask_hi_word(M::kRequiredMask),
        M::kPosExtra,
        kExtraFn,
        kNoExtraFields,
        kDefaultIfMissing,
        M::kHasDefaultVal,
    };
    return kDesc;
  }

  template <class T>
  RFL_COLD static const char* diag_val_fn(const char* _p, const char* _end,
                                          DirectDiagCtx& _ctx, const int _depth,
                                          std::optional<Error>& _err_out) {
    using U = std::remove_cvref_t<T>;
    if constexpr (Reader::template has_custom_constructor<U>) {
      return diag_fallback_slice_fn<U>(_p, _end, _ctx, _depth, _err_out);
    } else if constexpr (direct::has_effective_read_reflector_v<U>) {
      using ReflT = std::remove_cvref_t<typename Reflector<U>::ReflType>;
      std::optional<ReflT> tmp;
      const char* const next = ReaderT::read_val_opt(_p, _end, tmp, _depth);
      if (!next) {
        return diag_fn_for<ReflT>()(_p, _end, _ctx, _depth, _err_out);
      }
      try {
        auto converted = Reflector<U>::to(std::move(*tmp));
        if constexpr (direct::is_result_v<decltype(converted)>) {
          if (!converted) _err_out.emplace(std::move(converted).error());
        }
      } catch (const std::exception& e) {
        _err_out.emplace(e.what());
      } catch (...) {
        _err_out.emplace("Reflector::to threw an unknown exception.");
      }
      return next;
    } else if constexpr (std::is_same_v<U, bool>) {
      return diag_bool_cold(_p, _end, _ctx, _depth, _err_out);
    } else if constexpr (std::is_floating_point_v<U>) {
      return diag_double_cold(_p, _end, _ctx, _depth, _err_out);
    } else if constexpr (std::is_unsigned_v<U>) {
      return diag_unsigned_cold(
          _p, _end, static_cast<std::uint64_t>((std::numeric_limits<U>::max)()),
          _ctx, _depth, _err_out);
    } else if constexpr (std::is_integral_v<U>) {
      return diag_signed_cold(
          _p, _end, static_cast<std::int64_t>((std::numeric_limits<U>::min)()),
          static_cast<std::int64_t>((std::numeric_limits<U>::max)()), _ctx,
          _depth, _err_out);
    } else if constexpr (std::is_same_v<U, std::string>) {
      return diag_string_cold(_p, _end, _ctx, _depth, _err_out);
    } else if constexpr (std::is_same_v<U, Bytestring>) {
      return diag_bytestring_cold(_p, _end, _ctx, _depth, _err_out);
    } else if constexpr (std::is_same_v<U, Generic>) {
      return diag_generic_cold(_p, _end, _ctx, _depth, _err_out);
    } else if constexpr (direct::is_optional_v<U>) {
      return diag_nullable_cold(_p, _end, diag_fn_for<typename U::value_type>(),
                                _ctx, _depth, _err_out);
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
    } else if constexpr (direct::is_wrapper_v<U> ||
                         (direct::is_skip_v<U> &&
                          !direct::is_skip_deserialization_v<U>)) {
      return diag_fn_for<direct::single_child_t<U>>()(_p, _end, _ctx, _depth,
                                                      _err_out);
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
    } else if constexpr (rfl::internal::is_literal_v<U> &&
                         !rfl::internal::has_read_reflector<U>) {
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
    } else if constexpr (direct::is_filepath_v<U>) {
      return diag_string_cold(_p, _end, _ctx, _depth, _err_out);
    } else if constexpr (rfl::internal::enums::is_non_byte_enum<U>) {
      if constexpr (rfl::internal::underlying_enums_v<ProcessorsType>) {
        using Raw = std::underlying_type_t<U>;
        return diag_fn_for<Raw>()(_p, _end, _ctx, _depth, _err_out);
      } else {
        std::string s;
        const char* const next = scan_string_into_fast(_p, _end, s);
        if (!next) {
          return diag_string_cold(_p, _end, _ctx, _depth, _err_out);
        }
        auto res = rfl::string_to_enum<U, kEnumNamesOnly>(s);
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
        auto elem_at = []<std::size_t _i>() {
          if constexpr (kIsRfl)
            return std::type_identity<rfl::tuple_element_t<_i, U>>{};
          else
            return std::type_identity<std::tuple_element_t<_i, U>>{};
        };
        static const std::array<DirectDiagFn, kSz> kElemFns =
            [&]<std::size_t... _is>(std::index_sequence<_is...>) {
              return std::array<DirectDiagFn, kSz>{
                  diag_fn_for<typename decltype(elem_at.template
                                                operator()<_is>())::type>()...};
            }(std::make_index_sequence<kSz>{});
        constexpr auto kReqMask =
            [&]<std::size_t... _is>(std::index_sequence<_is...>) consteval {
              direct::FieldMask<kSz> m{};
              auto check_req = [&]<std::size_t _i>() {
                using ElemT = std::remove_cvref_t<
                    typename decltype(elem_at.template operator()<_i>())::type>;
                if constexpr (kAllRequired ||
                              parsing::is_required<ElemT, false>()) {
                  m.set(_i);
                }
              };
              (check_req.template operator()<_is>(), ...);
              return m;
            }(std::make_index_sequence<kSz>{});
        constexpr bool kAnyNonReqDef =
            [&]<std::size_t... _is>(std::index_sequence<_is...>) consteval {
              return (false || ... ||
                      (!kReqMask.test(_is) &&
                       needs_default_check_v<
                           typename decltype(elem_at.template
                                             operator()<_is>())::type>));
            }(std::make_index_sequence<kSz>{});
        static const DirectDefaultCheckFn* const kDefFnsPtr = [&]() {
          if constexpr (kAnyNonReqDef) {
            static const std::array<DirectDefaultCheckFn, kSz> kDefFns =
                [&]<std::size_t... _is>(std::index_sequence<_is...>) {
                  auto get_def = [&]<std::size_t _i>() -> DirectDefaultCheckFn {
                    if constexpr (!kReqMask.test(_i)) {
                      using ElemT = typename decltype(elem_at.template
                                                      operator()<_i>())::type;
                      return default_check_for<ElemT>();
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
      static const std::array<const DirectDiagStructDesc*, kAlts> kAltDescs =
          []<class... Alts>(rfl::internal::MemberTypeList<Alts...>) {
            auto get_desc = []<class Alt>() -> const DirectDiagStructDesc* {
              using CleanAlt = std::remove_cvref_t<Alt>;
              if constexpr (is_direct_struct_v<CleanAlt, ProcessorsType>) {
                return &struct_diag_desc<CleanAlt>();
              } else {
                return nullptr;
              }
            };
            return std::array<const DirectDiagStructDesc*, kAlts>{
                get_desc.template operator()<Alts>()...};
          }(typename Info::AltsList{});
      static constexpr std::array<bool, kAlts> kOwnsDisc =
          []<class... Alts>(rfl::internal::MemberTypeList<Alts...>) consteval {
            return std::array<bool, kAlts>{direct::tagged_union_owns_disc_v<
                std::remove_cvref_t<Alts>, Info::kDisc,
                is_direct_struct_v<std::remove_cvref_t<Alts>,
                                   ProcessorsType>>...};
          }(typename Info::AltsList{});
      static constexpr std::array<bool, kAlts> kIsDirectAlt =
          []<class... Alts>(rfl::internal::MemberTypeList<Alts...>) consteval {
            return std::array<bool, kAlts>{
                is_direct_struct_v<std::remove_cvref_t<Alts>,
                                   ProcessorsType>...};
          }(typename Info::AltsList{});
      static constexpr std::array<bool, kAlts> kIsEmpty =
          []<class... Alts>(rfl::internal::MemberTypeList<Alts...>) consteval {
            return std::array<bool, kAlts>{
                direct::is_direct_empty_struct_v<std::remove_cvref_t<Alts>>...};
          }(typename Info::AltsList{});
      constexpr bool kNeedsFallbackAlt =
          []<std::size_t... _is>(std::index_sequence<_is...>) consteval {
            return (false || ... ||
                    (!kOwnsDisc[_is] && !kIsDirectAlt[_is] && !kIsEmpty[_is]));
          }(std::make_index_sequence<kAlts>{});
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
      static const DirectDiagTaggedUnionDesc kDesc{
          Info::kDisc.string_view(),
          &Lookup::find,
          kAllowedTags.data(),
          Lookup::total_tags_,
          kAltFns.data(),
          kAltDescs.data(),
          kOwnsDisc.data(),
          kIsEmpty.data(),
          kFallbackTuFn,
          kAlts,
          kNoExtraFields,
          kDefaultIfMissing,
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
      try {
        if constexpr (rfl::internal::HasFromReflectionMethod<U>) {
          auto converted = U::from_reflection(std::move(*tmp));
          if constexpr (direct::is_result_v<decltype(converted)>) {
            if (!converted) _err_out.emplace(std::move(converted).error());
          }
        } else {
          U constructed{std::move(*tmp)};
          (void)constructed;
        }
      } catch (const std::exception& e) {
        _err_out.emplace(e.what());
      } catch (...) {
        _err_out.emplace(
            "ReflectionType construction threw unknown exception.");
      }
      return next;
    } else if constexpr (is_direct_struct_v<U, ProcessorsType>) {
      return diag_struct_cold(_p, _end, struct_diag_desc<U>(), nullptr, _ctx,
                              _depth, _err_out);
    } else if constexpr (direct::is_direct_empty_struct_v<U>) {
      return diag_empty_struct_cold(_p, _end, kNoExtraFields, kDefaultIfMissing,
                                    nullptr, _ctx, _depth, _err_out);
    } else {
      return diag_fallback_slice_fn<U>(_p, _end, _ctx, _depth, _err_out);
    }
  }

  template <class T>
  static constexpr DirectDiagFn diag_fn_for() noexcept {
    using U = std::remove_cvref_t<T>;
    if constexpr (rfl::internal::is_extra_fields_v<U>) {
      return &diag_fallback_slice_fn<U>;
    } else if constexpr (std::is_same_v<U, bool> &&
                         !direct::has_effective_read_reflector_v<U>) {
      return &diag_bool_cold;
    } else if constexpr ((std::is_same_v<U, double> ||
                          std::is_same_v<U, float>) &&
                         !direct::has_effective_read_reflector_v<U>) {
      return &diag_double_cold;
    } else if constexpr (std::is_same_v<U, std::string> &&
                         !direct::has_effective_read_reflector_v<U>) {
      return &diag_string_cold;
    } else if constexpr (std::is_same_v<U, Bytestring> &&
                         !direct::has_effective_read_reflector_v<U>) {
      return &diag_bytestring_cold;
    } else if constexpr (std::is_same_v<U, Generic> &&
                         !direct::has_effective_read_reflector_v<U>) {
      return &diag_generic_cold;
    } else if constexpr (direct::is_wrapper_v<U> &&
                         !direct::has_effective_read_reflector_v<U>) {
      return diag_fn_for<direct::single_child_t<U>>();
    } else {
      return &diag_val_fn<U>;
    }
  }

  template <class T>
  RFL_COLD static Error diagnose_root(const std::string_view _json_str,
                                      const ReadFlag _flag) {
    return diag_root_cold(_json_str, _flag, kFailFast, diag_fn_for<T>());
  }
};
#endif

}  // namespace rfl::json::internal

#endif
