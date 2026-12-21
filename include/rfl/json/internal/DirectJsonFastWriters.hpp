#ifndef RFL_JSON_INTERNAL_DIRECTJSONFASTWRITERS_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONFASTWRITERS_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "../../EnumNames.hpp"
#include "../../Tuple.hpp"
#include "../../enums.hpp"
#include "../../internal/DirectFieldNames.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/direct/StructMeta.hpp"
#include "../../internal/direct/TypeTraits.hpp"
#include "../../internal/enums/is_flag_enum.hpp"
#include "../../internal/enums/is_scoped_enum.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/is_extra_fields.hpp"
#include "../../internal/is_validator.hpp"
#include "../../internal/no_optionals_v.hpp"
#include "../../internal/noinline.hpp"
#include "../../internal/underlying_enums_v.hpp"
#include "../../parsing/is_required.hpp"
#include "DirectJsonBuf.hpp"
#include "DirectJsonKeyHash.hpp"
#include "DirectJsonPrimitives.hpp"
#include "DirectJsonTraits.hpp"

namespace rfl::json::internal {

template <class NT, class ProcessorsType>
struct NamedTupleLayoutMeta;

template <class... FieldTypes, class ProcessorsType>
struct NamedTupleLayoutMeta<NamedTuple<FieldTypes...>, ProcessorsType> {
  static constexpr std::size_t kN = sizeof...(FieldTypes);
  using FlatList = rfl::internal::MemberTypeList<
      typename std::remove_cvref_t<FieldTypes>::Type...>;

  struct Names {
    static constexpr std::array<std::string_view, kN> names_ = {
        std::remove_cvref_t<FieldTypes>::name_.string_view()...};
    static constexpr std::array<bool, kN> meta_skip_write_{};
    static constexpr std::size_t packed_blob_bytes_ =
        (std::size_t{0} + ... +
         std::remove_cvref_t<FieldTypes>::name_.string_view().size());
  };

  struct AlwaysFalseMask {
    template <std::size_t>
    static consteval bool test_c() noexcept {
      return false;
    }
    static constexpr bool test(std::size_t) noexcept { return false; }
  };
  static constexpr AlwaysFalseMask kMetaSkipWriteMask{};

  static constexpr bool kAllRequired =
      rfl::internal::no_optionals_v<ProcessorsType>;

  static constexpr std::array<bool, kN> kAlwaysEmitArr = {
      (kAllRequired ||
       (!direct::is_skip_serialization_v<std::remove_cvref_t<
            typename std::remove_cvref_t<FieldTypes>::Type>> &&
        parsing::is_required<
            const std::remove_cvref_t<
                typename std::remove_cvref_t<FieldTypes>::Type>*,
            false>()))...};

  template <bool _has_prefix>
  static consteval std::array<bool, kN> has_prior_emitted() noexcept {
    std::array<bool, kN> arr{};
    bool seen = _has_prefix;
    for (std::size_t i = 0; i < kN; ++i) {
      arr[i] = seen;
      seen = seen || kAlwaysEmitArr[i];
    }
    return arr;
  }

  template <bool _has_prefix>
  static constexpr std::array<bool, kN> kHasPriorEmitted =
      has_prior_emitted<_has_prefix>();
};

template <class S, class ProcessorsType,
          bool _is_nt = is_direct_nonempty_named_tuple_v<S, ProcessorsType>>
struct FastLayoutMetaSelector {
  using type = direct::StructWriteLayoutMeta<S, ProcessorsType>;
};

template <class S, class ProcessorsType>
struct FastLayoutMetaSelector<S, ProcessorsType, true> {
  using type = NamedTupleLayoutMeta<S, ProcessorsType>;
};

template <class S, class ProcessorsType>
using FastLayoutMeta =
    typename FastLayoutMetaSelector<std::remove_cvref_t<S>,
                                    ProcessorsType>::type;

template <class S>
RFL_ALWAYS_INLINE decltype(auto) fast_tie_fields(const S& _s) noexcept {
  using U = std::remove_cvref_t<S>;
  if constexpr (rfl::internal::is_named_tuple_spec<U>::value) {
    return _s.values();
  } else {
    return direct::tie_flattened_fields(_s);
  }
}

template <std::size_t _i, class RefsT>
RFL_ALWAYS_INLINE const auto& fast_get_field(const RefsT& _refs) noexcept {
  if constexpr (direct::is_rfl_tuple_v<RefsT>) {
    return rfl::get<_i>(_refs);
  } else {
    return direct::get_slot<_i>(_refs);
  }
}

// ---------------------------------------------------------------------------
// Fixed-max-bytes analysis for single-ensure register-pointer writes
// ---------------------------------------------------------------------------

template <class T, class ProcessorsType>
consteval std::size_t direct_max_serialized_bytes() noexcept;

template <class T, class ProcessorsType>
consteval std::size_t direct_flat_str_field_fixed_bytes() noexcept;

template <class Pack, class ProcessorsType>
consteval std::size_t pack_max_serialized_bytes() noexcept {
  return []<class... Ts>(rfl::internal::MemberTypeList<Ts...>) consteval {
    constexpr std::array<std::size_t, sizeof...(Ts)> sizes = {
        direct_max_serialized_bytes<Ts, ProcessorsType>()...};
    std::size_t total = 2;
    for (std::size_t i = 0; i < sizeof...(Ts); ++i) {
      if (sizes[i] == 0) return std::size_t{0};
      total += sizes[i] + (i > 0 ? 1U : 0U);
    }
    return total;
  }(direct::type_pack_t<Pack>{});
}

template <class T, bool _kFlatStr>
struct BudgetFieldQuick {
  static constexpr bool compute() noexcept {
    using U = std::remove_cvref_t<T>;
    if constexpr (direct::has_effective_write_reflector_v<U>) {
      return false;
    } else if constexpr (std::is_arithmetic_v<U>) {
      return true;
    } else if constexpr (direct::is_wrapper_v<U>) {
      return BudgetFieldQuick<typename direct::is_wrapper<U>::inner_type,
                              _kFlatStr>::value;
    } else if constexpr (direct::is_present_v<U>) {
      return BudgetFieldQuick<typename U::Type, _kFlatStr>::value;
    } else if constexpr (rfl::internal::is_validator_v<U>) {
      return BudgetFieldQuick<typename U::ReflectionType, _kFlatStr>::value;
    } else if constexpr (rfl::internal::enums::is_non_byte_enum<U> &&
                         !rfl::internal::has_write_reflector<U>) {
      return true;
    } else if constexpr (direct::is_tuple_v<U> || direct::is_rfl_tuple_v<U> ||
                         direct::is_pair_v<U> || direct::is_array_v<U>) {
      return true;
    } else if constexpr (_kFlatStr &&
                         direct::single_literal_info<U>::is_single_literal) {
      return !rfl::internal::has_write_reflector<U>;
    } else if constexpr (is_json_raw_v<U>) {
      return _kFlatStr;
    } else if constexpr (direct::is_optional_v<U> ||
                         direct::is_omittable_v<U> ||
                         direct::is_unique_ptr_v<U> ||
                         direct::is_shared_ptr_v<U> || direct::is_box_v<U> ||
                         direct::is_ref_v<U> || direct::is_filepath_v<U> ||
                         direct::is_direct_any_container_v<U> ||
                         direct::is_variant_v<U> ||
                         direct::is_rfl_variant_v<U> ||
                         direct::is_tagged_union_v<U> ||
                         std::is_same_v<U, Generic> ||
                         std::is_same_v<U, Bytestring> ||
                         rfl::internal::is_literal_v<U> ||
                         rfl::internal::has_reflection_type_v<U>) {
      return false;
    } else {
      return std::is_class_v<U> && !std::is_union_v<U>;
    }
  }
  static constexpr bool value = compute();
};

// Fast partial specializations avoiding function instantiation for common field
// types (scalars, strings, optional/Omittable, containers).
template <class T, bool _kFlatStr>
  requires std::is_arithmetic_v<T>
struct BudgetFieldQuick<T, _kFlatStr> : std::true_type {};

template <bool _kFlatStr>
struct BudgetFieldQuick<std::string, _kFlatStr>
    : std::bool_constant<_kFlatStr> {};

template <class V>
struct BudgetFieldQuick<std::optional<V>, false> : std::false_type {};

template <class V>
struct BudgetFieldQuick<rfl::Omittable<V>, false> : std::false_type {};

template <class V>
struct BudgetFieldQuick<std::optional<V>, true> {
  static constexpr bool value =
      !direct::is_optional_v<std::remove_cvref_t<V>> &&
      !direct::is_omittable_v<std::remove_cvref_t<V>> &&
      BudgetFieldQuick<std::remove_cvref_t<V>, true>::value;
};

template <class V>
struct BudgetFieldQuick<rfl::Omittable<V>, true> {
  static constexpr bool value =
      !direct::is_optional_v<std::remove_cvref_t<V>> &&
      !direct::is_omittable_v<std::remove_cvref_t<V>> &&
      BudgetFieldQuick<std::remove_cvref_t<V>, true>::value;
};

template <class T, bool _kFlatStr>
inline constexpr bool budget_field_quick_v =
    BudgetFieldQuick<std::remove_cvref_t<T>, _kFlatStr>::value;

template <class FlatList, class ProcessorsType, class Names, bool _kFlatStr>
struct struct_serialized_budget;

template <class ProcessorsType, class Names, bool _kFlatStr, class... Fields>
struct struct_serialized_budget<rfl::internal::MemberTypeList<Fields...>,
                                ProcessorsType, Names, _kFlatStr> {
  static constexpr std::size_t compute() noexcept {
    constexpr std::size_t kN = sizeof...(Fields);
    constexpr std::size_t kBudgetCap = _kFlatStr ? 2048U : 1024U;
    constexpr std::size_t kMinPerField = 6U;
    // O(1) mathematical lower-bound short-circuit before touching any field
    // budget or enum reflection: every field needs at least `,"":` (4 B) plus
    // key bytes plus >= 2 B (e.g. `""` / `[]` / `{}`).
    if constexpr (kN == 0U ||
                  kN > (kBudgetCap - 2U) / kMinPerField ||
                  2U + Names::packed_blob_bytes_ + kN * kMinPerField >
                      kBudgetCap) {
      return 0U;
    } else {
      constexpr bool kAllReq = rfl::internal::no_optionals_v<ProcessorsType>;
      // Short-circuiting fold over cheap partial-specialized traits before
      // expanding any per-field budget array or enum reflection.
      constexpr bool kPreEligible =
          ((!rfl::internal::is_extra_fields_v<std::remove_cvref_t<Fields>> &&
            !direct::is_skip_v<std::remove_cvref_t<Fields>> &&
            (_kFlatStr || kAllReq ||
             parsing::is_required<const std::remove_cvref_t<Fields>*,
                                  false>()) &&
            budget_field_quick_v<Fields, _kFlatStr>) &&
           ...);
      if constexpr (!kPreEligible) {
        return 0U;
      } else {
        for (std::size_t i = 0; i < kN; ++i) {
          if (Names::meta_skip_write_[i] ||
              !is_simple_json_key(Names::names_[i])) {
            return 0U;
          }
        }
        constexpr std::array<std::size_t, kN> field_bytes = {
            (_kFlatStr
                 ? direct_flat_str_field_fixed_bytes<Fields, ProcessorsType>()
                 : direct_max_serialized_bytes<Fields, ProcessorsType>())...};
        std::size_t total = 2U;
        for (std::size_t i = 0; i < kN; ++i) {
          if (field_bytes[i] == 0U) return 0U;
          total += Names::names_[i].size() + 4U + field_bytes[i];
          if (total > kBudgetCap) return 0U;
        }
        return total;
      }
    }
  }
  static constexpr std::size_t value = compute();
};

template <class EnumType>
consteval std::size_t enum_single_wire_name_max_json_bytes() noexcept {
  using E = std::remove_cvref_t<EnumType>;
  constexpr auto kArr = rfl::get_enumerator_array<E>();
  std::size_t max_len = 21U;  // fallback quoted int64/uint64
  for (const auto& kv : kArr) {
    if (!is_simple_json_key(kv.first)) {
      return 0U;
    }
    if (kv.first.size() > max_len) {
      max_len = kv.first.size();
    }
  }
  return max_len + 2U;
}

template <class T, class ProcessorsType>
consteval std::size_t direct_max_serialized_bytes() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (direct::has_effective_write_reflector_v<U>) {
    return 0;
  } else if constexpr (std::is_same_v<U, bool>) {
    return 5;
  } else if constexpr (std::is_floating_point_v<U>) {
    return 40;
  } else if constexpr (std::is_integral_v<U>) {
    if constexpr (sizeof(U) == 1)
      return 4;
    else if constexpr (sizeof(U) == 2)
      return 6;
    else if constexpr (sizeof(U) == 4)
      return 11;
    else
      return 21;
  } else if constexpr (direct::is_wrapper_v<U>) {
    return direct_max_serialized_bytes<
        typename direct::is_wrapper<U>::inner_type, ProcessorsType>();
  } else if constexpr (direct::is_present_v<U>) {
    return direct_max_serialized_bytes<typename U::Type, ProcessorsType>();
  } else if constexpr (rfl::internal::is_validator_v<U>) {
    return direct_max_serialized_bytes<typename U::ReflectionType,
                                       ProcessorsType>();
  } else if constexpr (rfl::internal::enums::is_non_byte_enum<U> &&
                       !rfl::internal::has_write_reflector<U>) {
    if constexpr (rfl::internal::underlying_enums_v<ProcessorsType>) {
      return 21;
    } else if constexpr (!rfl::internal::enums::is_flag_enum<U> &&
                         !rfl::internal::has_custom_enum_names_v<
                             U, ProcessorsType>) {
      constexpr std::size_t kEnumMax = enum_single_wire_name_max_json_bytes<U>();
      return kEnumMax <= 256U ? kEnumMax : 0U;
    } else {
      return 0;
    }
  } else if constexpr (direct::is_tuple_v<U> || direct::is_rfl_tuple_v<U> ||
                       direct::is_pair_v<U>) {
    constexpr std::size_t sz = pack_max_serialized_bytes<U, ProcessorsType>();
    return sz <= 1024U ? sz : 0U;
  } else if constexpr (direct::is_array_v<U>) {
    constexpr std::size_t elem =
        direct_max_serialized_bytes<typename U::value_type, ProcessorsType>();
    constexpr std::size_t total =
        elem > 0 ? (2U + std::tuple_size_v<U> * (elem + 1U)) : 0U;
    return total <= 1024U ? total : 0U;
  } else if constexpr (direct::is_direct_write_struct_base_v<U,
                                                             ProcessorsType>) {
    // 1024 B budget cannot hold > 170 fields (even with 0-byte keys, 4+2 B/f).
    if constexpr (rfl::internal::direct_flattened_field_count_v<U> > 170U) {
      return 0U;
    } else {
      using CasePipeline = rfl::internal::direct_case_pipeline_t<ProcessorsType>;
      using Names = rfl::internal::DirectFieldNames<U, CasePipeline>;
      return struct_serialized_budget<direct::flattened_field_type_list_t<U>,
                                      ProcessorsType, Names, false>::value;
    }
  } else if constexpr (is_direct_nonempty_named_tuple_v<U, ProcessorsType>) {
    using M = NamedTupleLayoutMeta<U, ProcessorsType>;
    return struct_serialized_budget<typename M::FlatList, ProcessorsType,
                                    typename M::Names, false>::value;
  } else {
    return 0;
  }
}

// ---------------------------------------------------------------------------
// Flat-struct-with-strings single-ensure analysis (Record2, Record16, etc.)
// ---------------------------------------------------------------------------

template <class T>
consteval auto flat_str_core_helper() {
  using U = std::remove_cvref_t<T>;
  if constexpr (direct::is_wrapper_v<U>) {
    return flat_str_core_helper<typename direct::is_wrapper<U>::inner_type>();
  } else if constexpr (direct::is_present_v<U>) {
    return flat_str_core_helper<typename U::Type>();
  } else if constexpr (rfl::internal::is_validator_v<U>) {
    return flat_str_core_helper<typename U::ReflectionType>();
  } else {
    return std::type_identity<U>{};
  }
}

template <class T>
using flat_str_core_t = typename decltype(flat_str_core_helper<T>())::type;

template <class T>
RFL_ALWAYS_INLINE const auto& flat_str_peel_ref(const T& _v) noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (direct::is_wrapper_v<U> || direct::is_present_v<U> ||
                rfl::internal::is_validator_v<U>) {
    return flat_str_peel_ref(_v.value());
  } else {
    return _v;
  }
}

template <class T>
consteval bool flat_str_wrappers_no_reflector() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (direct::has_effective_write_reflector_v<U>) {
    return false;
  } else if constexpr (direct::is_wrapper_v<U>) {
    return flat_str_wrappers_no_reflector<
        typename direct::is_wrapper<U>::inner_type>();
  } else if constexpr (direct::is_present_v<U>) {
    return flat_str_wrappers_no_reflector<typename U::Type>();
  } else if constexpr (rfl::internal::is_validator_v<U>) {
    return flat_str_wrappers_no_reflector<typename U::ReflectionType>();
  } else {
    return true;
  }
}

template <class T, class ProcessorsType>
consteval std::size_t direct_flat_str_field_fixed_bytes() noexcept {
  if constexpr (!flat_str_wrappers_no_reflector<T>()) {
    return 0;
  } else {
    using U = flat_str_core_t<T>;
    if constexpr (constexpr std::size_t kMax =
                      direct_max_serialized_bytes<U, ProcessorsType>();
                  kMax > 0) {
      return kMax;
    } else if constexpr (std::is_same_v<U, std::string>) {
      return 2;  // opening & closing quotes; dynamic part is s.size()
    } else if constexpr (is_json_raw_v<U>) {
      return 4;  // "null" when empty; dynamic part is raw.str().size()
    } else if constexpr (direct::is_optional_v<U> ||
                         direct::is_omittable_v<U>) {
      if constexpr (!flat_str_wrappers_no_reflector<typename U::value_type>()) {
        return 0;
      } else {
        using Inner = flat_str_core_t<typename U::value_type>;
        if constexpr (std::is_same_v<Inner, std::string>) {
          return 4;  // "null" or 2 quotes; dynamic part is opt ? opt->size() :
                     // 0
        } else if constexpr (is_json_raw_v<Inner>) {
          return 4;  // "null" or raw text; dynamic part is opt ? opt->str().size()
                     // : 0
        } else if constexpr (constexpr std::size_t kIM =
                                 direct_max_serialized_bytes<Inner,
                                                             ProcessorsType>();
                             kIM > 0) {
          return kIM > 4U ? kIM : 4U;
        } else {
          return 0;
        }
      }
    } else if constexpr (direct::single_literal_info<U>::is_single_literal) {
      constexpr std::string_view kSv =
          direct::single_literal_info<U>::kName.string_view();
      if constexpr (is_simple_json_key(kSv) &&
                    !rfl::internal::has_write_reflector<U>) {
        return kSv.size() + 2U;
      } else {
        return 0;
      }
    } else {
      return 0;
    }
  }
}

template <class S, class ProcessorsType>
consteval std::size_t direct_struct_flat_str_fixed_v() noexcept {
  using U = std::remove_cvref_t<S>;
  if constexpr (direct::is_direct_write_struct_base_v<U, ProcessorsType>) {
    using CasePipeline = rfl::internal::direct_case_pipeline_t<ProcessorsType>;
    using Names = rfl::internal::DirectFieldNames<U, CasePipeline>;
    return struct_serialized_budget<direct::flattened_field_type_list_t<U>,
                                    ProcessorsType, Names, true>::value;
  } else if constexpr (is_direct_nonempty_named_tuple_v<U, ProcessorsType>) {
    using M = NamedTupleLayoutMeta<U, ProcessorsType>;
    return struct_serialized_budget<typename M::FlatList, ProcessorsType,
                                    typename M::Names, true>::value;
  } else {
    return 0;
  }
}

// ---------------------------------------------------------------------------
// Single-ensure register-pointer struct & vector writers
// ---------------------------------------------------------------------------

template <class ProcessorsType>
struct DirectJsonFastWriters {
  static constexpr std::size_t kMaxReserve = std::size_t{32U} << 20;
  static constexpr std::size_t kMaxSz =
      (std::numeric_limits<std::size_t>::max)();

  RFL_ALWAYS_INLINE static constexpr std::size_t add_sat_sz(
      const std::size_t _acc, const std::size_t _add) noexcept {
    return (_add > kMaxSz - _acc) ? kMaxSz : (_acc + _add);
  }

  template <bool _inline_f64, bool _inline_int, std::size_t _i, class U>
  RFL_ALWAYS_INLINE static char* write_bounded_tuple_elem(
      char* p, const U& _v, const bool _allow_inf_nan) {
    if constexpr (_i > 0) *p++ = ',';
    if constexpr (direct::is_rfl_tuple_v<U>) {
      return write_bounded_raw<_inline_f64, _inline_int>(p, rfl::get<_i>(_v),
                                                         _allow_inf_nan);
    } else {
      return write_bounded_raw<_inline_f64, _inline_int>(p, std::get<_i>(_v),
                                                         _allow_inf_nan);
    }
  }

  template <bool _inline_f64, bool _inline_int, class U, std::size_t... _is>
  RFL_ALWAYS_INLINE static char* write_bounded_tuple_elems(
      char* p, const U& _v, const bool _allow_inf_nan,
      std::index_sequence<_is...>) {
    (void)_v;
    (void)_allow_inf_nan;
    ((p = write_bounded_tuple_elem<_inline_f64, _inline_int, _is>(
          p, _v, _allow_inf_nan)),
     ...);
    return p;
  }

  template <bool _inline_f64, bool _inline_int, class Names, std::size_t _i,
            class RefsT>
  RFL_ALWAYS_INLINE static char* write_bounded_struct_field(
      char* p, const RefsT& _refs, const bool _allow_inf_nan) {
    constexpr std::string_view kName = Names::names_[_i];
    constexpr auto kKey =
        make_prefixed_key_colon<(_i == 0 ? '{' : ','), kName.size()>(kName);
    std::memcpy(p, kKey.data, kKey.size);
    p += kKey.size;
    return write_bounded_raw<_inline_f64, _inline_int>(
        p, fast_get_field<_i>(_refs), _allow_inf_nan);
  }

  template <bool _inline_f64, bool _inline_int, class Names, class RefsT,
            std::size_t... _is>
  RFL_ALWAYS_INLINE static char* write_bounded_struct_fields(
      char* p, const RefsT& _refs, const bool _allow_inf_nan,
      std::index_sequence<_is...>) {
    ((p = write_bounded_struct_field<_inline_f64, _inline_int, Names, _is>(
          p, _refs, _allow_inf_nan)),
     ...);
    return p;
  }

  template <class U>
  RFL_NOINLINE static char* write_bounded_struct_outlined(
      char* p, const U& _v, const bool _allow_inf_nan) {
    using M = FastLayoutMeta<U, ProcessorsType>;
    using Names = typename M::Names;
    constexpr std::size_t kN = M::kN;
    decltype(auto) refs = fast_tie_fields(_v);
    p = write_bounded_struct_fields<false, false, Names>(
        p, refs, _allow_inf_nan, std::make_index_sequence<kN>{});
    *p++ = '}';
    return p;
  }

  /// Writes a bounded-size value directly to register pointer `p`. Caller
  /// guarantees at least `direct_max_serialized_bytes<T, ProcessorsType>()`
  /// bytes of headroom at `p`.
  template <bool _inline_f64 = false, bool _inline_int = false, class T>
  RFL_ALWAYS_INLINE static char* write_bounded_raw(
      char* p, const T& _v, const bool _allow_inf_nan = false) {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, bool>) {
      if (_v) {
        std::memcpy(p, "true", 4);
        return p + 4;
      }
      std::memcpy(p, "false", 5);
      return p + 5;
    } else if constexpr (std::is_floating_point_v<U>) {
      char* const next = _inline_f64
                             ? write_f64_raw(p, static_cast<double>(_v))
                             : write_f64_hot(p, static_cast<double>(_v));
      if (!next) [[unlikely]] {
        return DirectJsonBuf::write_non_finite_double_raw(
            p, static_cast<double>(_v), _allow_inf_nan);
      }
      return next;
    } else if constexpr (std::is_unsigned_v<U>) {
      return _inline_int ? write_u64_inline(p, static_cast<std::uint64_t>(_v))
                         : write_u64_fast(p, static_cast<std::uint64_t>(_v));
    } else if constexpr (std::is_integral_v<U>) {
      return _inline_int ? write_i64_inline(p, static_cast<std::int64_t>(_v))
                         : write_i64_fast(p, static_cast<std::int64_t>(_v));
    } else if constexpr (direct::is_wrapper_v<U> || direct::is_present_v<U> ||
                         rfl::internal::is_validator_v<U>) {
      return write_bounded_raw<_inline_f64, _inline_int>(p, _v.value(),
                                                         _allow_inf_nan);
    } else if constexpr (rfl::internal::enums::is_non_byte_enum<U>) {
      using Raw = std::underlying_type_t<U>;
      if constexpr (rfl::internal::underlying_enums_v<ProcessorsType>) {
        if constexpr (std::is_same_v<Raw, bool>) {
          return write_bounded_raw<_inline_f64, _inline_int>(
              p, static_cast<bool>(_v), _allow_inf_nan);
        } else if constexpr (std::is_unsigned_v<Raw>) {
          return _inline_int
                     ? write_u64_inline(p, static_cast<std::uint64_t>(_v))
                     : write_u64_fast(p, static_cast<std::uint64_t>(_v));
        } else {
          return _inline_int
                     ? write_i64_inline(p, static_cast<std::int64_t>(_v))
                     : write_i64_fast(p, static_cast<std::int64_t>(_v));
        }
      } else {
        *p++ = '"';
        if (const auto sv = direct::lookup_enum_single_wire_name<U>(_v);
            sv.has_value()) [[likely]] {
          if (!sv->empty()) {
            std::memcpy(p, sv->data(), sv->size());
            p += sv->size();
          }
        } else {
          if constexpr (std::is_unsigned_v<Raw>) {
            p = write_u64_fast(p, static_cast<std::uint64_t>(_v));
          } else {
            p = write_i64_fast(p, static_cast<std::int64_t>(_v));
          }
        }
        *p++ = '"';
        return p;
      }
    } else if constexpr (direct::is_pair_v<U> || direct::is_tuple_v<U> ||
                         direct::is_rfl_tuple_v<U>) {
      constexpr std::size_t kN = direct::tuple_size_any_v<U>;
      *p++ = '[';
      p = write_bounded_tuple_elems<_inline_f64, _inline_int>(
          p, _v, _allow_inf_nan, std::make_index_sequence<kN>{});
      *p++ = ']';
      return p;
    } else if constexpr (direct::is_array_v<U>) {
      *p++ = '[';
      for (std::size_t i = 0; i < _v.size(); ++i) {
        if (i > 0) *p++ = ',';
        p = write_bounded_raw<_inline_f64, _inline_int>(p, _v[i],
                                                        _allow_inf_nan);
      }
      *p++ = ']';
      return p;
    } else if constexpr (direct::is_direct_write_struct_base_v<
                             U, ProcessorsType> ||
                         is_direct_nonempty_named_tuple_v<U, ProcessorsType>) {
      using M = FastLayoutMeta<U, ProcessorsType>;
      constexpr std::size_t kN = M::kN;
      if constexpr (kN >= 6U) {
        return write_bounded_struct_outlined<U>(p, _v, _allow_inf_nan);
      } else {
        using Names = typename M::Names;
        constexpr bool kSubF64 = _inline_f64 && (kN <= 2);
        constexpr bool kSubInt = _inline_int && (kN <= 2);
        decltype(auto) refs = fast_tie_fields(_v);
        p = write_bounded_struct_fields<kSubF64, kSubInt, Names>(
            p, refs, _allow_inf_nan, std::make_index_sequence<kN>{});
        *p++ = '}';
        return p;
      }
    }
  }

  template <class T>
  RFL_NOINLINE static void write_bounded_val_tail(DirectJsonBuf& _buf,
                                                  const T& _v) {
    constexpr std::size_t kMax =
        direct_max_serialized_bytes<T, ProcessorsType>();
    char tmp[kMax];
    char* const end = write_bounded_raw(tmp, _v, _buf.allow_inf_and_nan);
    _buf.append(tmp, static_cast<std::size_t>(end - tmp));
  }

  template <class T>
  RFL_ALWAYS_INLINE static void write_bounded_val(DirectJsonBuf& _buf,
                                                  const T& _v) {
    constexpr std::size_t kMax =
        direct_max_serialized_bytes<T, ProcessorsType>();
    if (static_cast<std::size_t>(_buf.end - _buf.ptr) >= kMax) [[likely]] {
      _buf.ptr = write_bounded_raw(_buf.ptr, _v, _buf.allow_inf_and_nan);
      return;
    }
    if (_buf.has_direct_output()) [[unlikely]] {
      write_bounded_val_tail(_buf, _v);
      return;
    }
    _buf.grow(kMax);
    _buf.ptr = write_bounded_raw(_buf.ptr, _v, _buf.allow_inf_and_nan);
  }

  template <class CleanS>
  struct FlatStrRemFixed {
    using M = FastLayoutMeta<CleanS, ProcessorsType>;
    using Names = typename M::Names;
    using FlatList = typename M::FlatList;
    static constexpr std::size_t kN = M::kN;

    static constexpr std::array<std::size_t, kN> kAfter =
        []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
          const std::array<std::size_t, sizeof...(Fs)> ffixed = {
              direct_flat_str_field_fixed_bytes<Fs, ProcessorsType>()...};
          std::array<std::size_t, sizeof...(Fs)> arr{};
          std::size_t rem = 1U;  // closing '}'
          for (std::size_t rev = sizeof...(Fs); rev > 0; --rev) {
            const std::size_t i = rev - 1U;
            arr[i] = rem;
            rem += Names::names_[i].size() + 4U + ffixed[i];
          }
          return arr;
        }(FlatList{});
  };

  template <std::size_t _i, class RefsT>
  RFL_ALWAYS_INLINE static std::size_t flat_str_dyn_len_of(
      const RefsT& _refs) noexcept {
    const auto& core = flat_str_peel_ref(fast_get_field<_i>(_refs));
    using CoreU = std::remove_cvref_t<decltype(core)>;
    if constexpr (std::is_same_v<CoreU, std::string>) {
      return core.size();
    } else if constexpr (is_json_raw_v<CoreU>) {
      return core.str().size();
    } else if constexpr (direct::is_optional_v<CoreU> ||
                         direct::is_omittable_v<CoreU>) {
      using Inner = flat_str_core_t<typename CoreU::value_type>;
      if constexpr (std::is_same_v<Inner, std::string>) {
        return core.has_value() ? flat_str_peel_ref(*core).size() : 0U;
      } else if constexpr (is_json_raw_v<Inner>) {
        return core.has_value() ? flat_str_peel_ref(*core).str().size() : 0U;
      } else {
        return 0U;
      }
    } else {
      return 0U;
    }
  }

  template <class RefsT, std::size_t... _is>
  RFL_ALWAYS_INLINE static std::size_t flat_str_total_dyn_len(
      const RefsT& _refs, std::index_sequence<_is...>) noexcept {
    std::size_t acc = 0U;
    ((acc = add_sat_sz(acc, flat_str_dyn_len_of<_is>(_refs))), ...);
    return acc;
  }

  RFL_ALWAYS_INLINE static char* write_flat_str_field_val(
      DirectJsonBuf& _buf, char* p, const std::string& _str,
      const std::size_t _rem_fixed, std::size_t& _dyn_rem,
      const std::size_t _saved_off) {
    const std::size_t slen = _str.size();
    _dyn_rem = (slen <= _dyn_rem) ? (_dyn_rem - slen) : 0U;
    if (char* const next = copy_quoted_clean_json_ascii(p, _str.data(), slen))
        [[likely]] {
      return next;
    }
    return write_flat_str_escape_slow_cold(_buf, p, _str, _rem_fixed, _dyn_rem,
                                           _saved_off);
  }

  template <class V>
  RFL_ALWAYS_INLINE static char* emit_flat_str_leaf(
      DirectJsonBuf& _buf, char* p, const V& _val, const std::size_t _rem_fixed,
      std::size_t& _dyn_rem, const std::size_t _saved_off) {
    if constexpr (constexpr std::size_t kM =
                      direct_max_serialized_bytes<V, ProcessorsType>();
                  kM > 0) {
      return write_bounded_raw(p, _val, _buf.allow_inf_and_nan);
    } else if constexpr (std::is_same_v<V, std::string>) {
      return write_flat_str_field_val(_buf, p, _val, _rem_fixed, _dyn_rem,
                                      _saved_off);
    } else if constexpr (is_json_raw_v<V>) {
      const auto& s = _val.str();
      const std::size_t n = s.size();
      _dyn_rem = (n <= _dyn_rem) ? (_dyn_rem - n) : 0U;
      if (n == 0U) [[unlikely]] {
        std::memcpy(p, "null", 4);
        return p + 4;
      }
      std::memcpy(p, s.data(), n);
      return p + n;
    } else {
      constexpr std::string_view kSv =
          direct::single_literal_info<V>::kName.string_view();
      *p++ = '"';
      if constexpr (kSv.size() > 0) {
        std::memcpy(p, kSv.data(), kSv.size());
        p += kSv.size();
      }
      *p++ = '"';
      return p;
    }
  }

  template <class Names, std::size_t _i, bool _kFirstBakedOpen, bool _kPrior>
  RFL_ALWAYS_INLINE static char* emit_flat_str_key(char* p,
                                                   bool& _comma) noexcept {
    constexpr std::string_view kName = Names::names_[_i];
    if constexpr (_i == 0 && _kFirstBakedOpen) {
      constexpr auto kOpen = make_prefixed_key_colon<'{', kName.size()>(kName);
      std::memcpy(p, kOpen.data, kOpen.size);
      return p + kOpen.size;
    } else if constexpr (_kPrior) {
      constexpr auto kCk = make_prefixed_key_colon<',', kName.size()>(kName);
      std::memcpy(p, kCk.data, kCk.size);
      return p + kCk.size;
    } else {
      constexpr auto kCk = make_prefixed_key_colon<',', kName.size()>(kName);
      const std::size_t off = _comma ? 0U : 1U;
      std::memcpy(p, kCk.data + off, kCk.size - off);
      _comma = true;
      return p + kCk.size - off;
    }
  }

  template <class M, std::size_t _i, class RefsT>
  RFL_ALWAYS_INLINE static bool emit_flat_str_field(
      DirectJsonBuf& _buf, const RefsT& _refs, char*& _p, bool& _comma,
      const std::size_t _rem_fixed, std::size_t& _dyn_rem,
      const std::size_t _saved_off) {
    using Names = typename M::Names;
    constexpr bool kFirstBakedOpen = M::kAlwaysEmitArr[0];
    constexpr bool kAlways = M::kAlwaysEmitArr[_i];
    constexpr bool kPrior = M::template kHasPriorEmitted<false>[_i];
    const auto& core = flat_str_peel_ref(fast_get_field<_i>(_refs));
    using CoreU = std::remove_cvref_t<decltype(core)>;

    if constexpr (kAlways) {
      _p = emit_flat_str_key<Names, _i, kFirstBakedOpen, kPrior>(_p, _comma);
      if constexpr (direct::is_optional_v<CoreU> ||
                    direct::is_omittable_v<CoreU>) {
        if (!core.has_value()) {
          std::memcpy(_p, "null", 4);
          _p += 4;
          return true;
        }
        const auto& inner = flat_str_peel_ref(*core);
        _p = emit_flat_str_leaf(_buf, _p, inner, _rem_fixed, _dyn_rem,
                                _saved_off);
      } else {
        _p = emit_flat_str_leaf(_buf, _p, core, _rem_fixed, _dyn_rem,
                                _saved_off);
      }
      return _p != nullptr;
    } else {
      if (core.has_value()) {
        _p = emit_flat_str_key<Names, _i, kFirstBakedOpen, kPrior>(_p, _comma);
        const auto& inner = flat_str_peel_ref(*core);
        _p = emit_flat_str_leaf(_buf, _p, inner, _rem_fixed, _dyn_rem,
                                _saved_off);
        return _p != nullptr;
      }
      return true;
    }
  }

  template <class S, class M, class RefsT, std::size_t... _is>
  RFL_ALWAYS_INLINE static bool write_struct_flat_str_seq(
      DirectJsonBuf& _buf, const RefsT& _refs, char*& _p, bool& _comma,
      std::size_t& _dyn_rem, const std::size_t _saved_off,
      std::index_sequence<_is...>) {
    using CleanS = std::remove_cvref_t<S>;
    constexpr auto kRemAfter = FlatStrRemFixed<CleanS>::kAfter;
    return (emit_flat_str_field<M, _is>(_buf, _refs, _p, _comma, kRemAfter[_is],
                                        _dyn_rem, _saved_off) &&
            ...);
  }

  /// Single-ensure register-pointer writer for flat structs whose fields are
  /// bounded scalars, std::string, optional<scalar/string>, or single literals
  /// (e.g. Record2, Record16, License sub-structs, Telemetry, Fanuc, Wolf).
  /// Takes `const void*` directly so `write_direct_to_string_driver` and
  /// `write_direct_via_tmp_cold` share this single function with zero thunks.
  template <class S>
  static void write_struct_flat_str(DirectJsonBuf& _buf,
                                    const void* const _obj) {
    using CleanS = std::remove_cvref_t<S>;
    const CleanS& _s = *static_cast<const CleanS*>(_obj);
    using M = FastLayoutMeta<CleanS, ProcessorsType>;
    constexpr std::size_t kN = M::kN;
    if constexpr (direct_max_serialized_bytes<CleanS, ProcessorsType>() > 0U &&
                  kN >= 6U) {
      write_bounded_val(_buf, _s);
    } else {
      constexpr std::size_t kFixed =
          direct_struct_flat_str_fixed_v<CleanS, ProcessorsType>();
      decltype(auto) refs = fast_tie_fields(_s);

      std::size_t dyn_rem =
          flat_str_total_dyn_len(refs, std::make_index_sequence<kN>{});
      const std::size_t need = add_sat_sz(kFixed, dyn_rem);

      const std::size_t saved_off =
          static_cast<std::size_t>(_buf.ptr - _buf.data);
      if (static_cast<std::size_t>(_buf.end - _buf.ptr) < need) [[unlikely]] {
        if (_buf.has_direct_output()) {
          if (!_buf.try_unlock_output_slack(need)) {
            write_direct_via_tmp_cold(_buf, &write_struct_flat_str<CleanS>,
                                      _obj);
            return;
          }
        } else {
          _buf.grow(need);
        }
      }

      char* p = _buf.ptr;
      bool comma = false;
      if constexpr (!M::kAlwaysEmitArr[0]) {
        *p++ = '{';
      }

      if (write_struct_flat_str_seq<CleanS, M>(
              _buf, refs, p, comma, dyn_rem, saved_off,
              std::make_index_sequence<kN>{})) [[likely]] {
        *p++ = '}';
        _buf.ptr = p;
      } else {
        write_direct_via_tmp_cold(_buf, &write_struct_flat_str<CleanS>, _obj);
      }
    }
  }

  template <class E>
  RFL_COLD static void write_bounded_elem_slow(DirectJsonBuf& _buf,
                                               const E& _elem,
                                               const bool _comma) {
    constexpr std::size_t kElemMax =
        direct_max_serialized_bytes<E, ProcessorsType>();
    char tmp[kElemMax + 1U];
    char* p = tmp;
    if (_comma) *p++ = ',';
    p = write_bounded_raw<false, false>(p, _elem, _buf.allow_inf_and_nan);
    _buf.append(tmp, static_cast<std::size_t>(p - tmp));
  }

  /// Unified single-loop chunked register-pointer serializer for
  /// `std::vector<E>` where `E` has a compile-time maximum serialized byte
  /// length (`kElemMax > 0`).
  template <class E>
  RFL_ALWAYS_INLINE static void write_bounded_vector(DirectJsonBuf& _buf,
                                                     const E* _data,
                                                     const std::size_t _n) {
    constexpr std::size_t kElemMax =
        direct_max_serialized_bytes<E, ProcessorsType>();
    constexpr std::size_t kEstPerElem = (kElemMax >> 1) + 2U;
    constexpr std::size_t kMaxN = kMaxReserve / kEstPerElem;
    if (_n > 32) {
      _buf.reserve_hint(_n < kMaxN ? _n * kEstPerElem : kMaxReserve);
    }
    // Inline `write_f64_raw` only for scalar float/double vectors (single
    // expansion); 2-element coordinate tuples/pairs/arrays call out-of-line
    // `write_f64_hot` to keep loop codegen tight (`canada_write` +6.5% fix).
    constexpr bool kInlineF64 = std::is_floating_point_v<E>;
    constexpr bool kInlineInt =
        std::is_integral_v<E> && !std::is_same_v<E, bool>;
    constexpr std::size_t kChunk =
        (4096U / (kElemMax + 1U)) > 0 ? (4096U / (kElemMax + 1U)) : 1U;
    _buf.put('[');
    std::size_t i = 0;
    while (i < _n) {
      std::size_t cnt = (_n - i < kChunk) ? (_n - i) : kChunk;
      const std::size_t need = cnt * (kElemMax + 1U) + 1U;
      const std::size_t avail = static_cast<std::size_t>(_buf.end - _buf.ptr);
      if (avail < need) [[unlikely]] {
        if (_buf.has_direct_output()) {
          const std::size_t fit =
              avail > 1U ? ((avail - 1U) / (kElemMax + 1U)) : 0U;
          if (fit == 0U) {
            write_bounded_elem_slow(_buf, _data[i], i > 0);
            ++i;
            continue;
          }
          cnt = fit;
        } else {
          _buf.grow(need);
        }
      }
      char* p = _buf.ptr;
      const bool allow_inf_nan = _buf.allow_inf_and_nan;
      for (std::size_t j = 0; j < cnt; ++j, ++i) {
        if (i > 0) *p++ = ',';
        p = write_bounded_raw<kInlineF64, kInlineInt>(p, _data[i],
                                                      allow_inf_nan);
      }
      _buf.ptr = p;
    }
    _buf.put(']');
  }

  /// Single-ensure serializer for `std::vector<E>` where `E` is a flat struct
  /// with strings/optionals/bounded scalars (`kFlatFixed > 0`).
  template <class E>
  static void write_flat_str_vector(DirectJsonBuf& _buf, const E* _data,
                                    const std::size_t _n) {
    using CleanE = std::remove_cvref_t<E>;
    _buf.put('[');
    if (_n > 16U && !_buf.has_direct_output()) {
      const std::size_t max_sample = (_n >= 64U) ? 4U : 1U;
      const std::size_t start = _buf.size();
      std::size_t sampled = 0U;
      while (sampled < max_sample) {
        if (sampled > 0U) _buf.put(',');
        write_struct_flat_str<CleanE>(_buf, &_data[sampled]);
        ++sampled;
        if (_buf.on_heap || _buf.size() - start >= 1024U) break;
      }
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
        _buf.put(',');
        write_struct_flat_str<CleanE>(_buf, &_data[i]);
      }
    } else {
      constexpr std::size_t kFlatFixed =
          direct_struct_flat_str_fixed_v<CleanE, ProcessorsType>();
      constexpr std::size_t kEstPerElem = kFlatFixed + 32U;
      constexpr std::size_t kMaxN = kMaxReserve / kEstPerElem;
      if (_n > 8U) {
        _buf.reserve_hint(_n < kMaxN ? _n * kEstPerElem : kMaxReserve);
      }
      for (std::size_t i = 0; i < _n; ++i) {
        if (i > 0) _buf.put(',');
        write_struct_flat_str<CleanE>(_buf, &_data[i]);
      }
    }
    _buf.put(']');
  }
};

}  // namespace rfl::json::internal

#endif
