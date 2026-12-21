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

#include "../../Tuple.hpp"
#include "../../internal/DirectFieldNames.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/direct/StructMeta.hpp"
#include "../../internal/direct/TypeTraits.hpp"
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

namespace rfl::json::internal {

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

template <class FlatList, class ProcessorsType, class Names, bool _kFlatStr>
struct struct_serialized_budget;

template <class ProcessorsType, class Names, bool _kFlatStr, class... Fields>
struct struct_serialized_budget<rfl::internal::MemberTypeList<Fields...>,
                                ProcessorsType, Names, _kFlatStr> {
  static constexpr std::size_t compute() noexcept {
    constexpr bool kAllReq = rfl::internal::no_optionals_v<ProcessorsType>;
    constexpr std::array<std::size_t, sizeof...(Fields)> field_bytes = {
        (_kFlatStr ? direct_flat_str_field_fixed_bytes<Fields, ProcessorsType>()
                   : direct_max_serialized_bytes<Fields, ProcessorsType>())...};
    constexpr std::array<bool, sizeof...(Fields)> is_req = {
        (_kFlatStr || kAllReq ||
         parsing::is_required<const std::remove_cvref_t<Fields>*, false>())...};
    constexpr std::array<bool, sizeof...(Fields)> is_extra = {
        rfl::internal::is_extra_fields_v<std::remove_cvref_t<Fields>>...};
    constexpr std::array<bool, sizeof...(Fields)> is_skip = {
        direct::is_skip_v<std::remove_cvref_t<Fields>>...};
    constexpr std::size_t kBudgetCap = _kFlatStr ? 2048U : 1024U;
    std::size_t total = 2;
    for (std::size_t i = 0; i < sizeof...(Fields); ++i) {
      if (is_extra[i] || is_skip[i] || !is_req[i] || field_bytes[i] == 0) {
        return 0;
      }
      if (!is_simple_json_key(Names::names_[i])) return 0;
      total += Names::names_[i].size() + 4U + field_bytes[i];
    }
    return total <= kBudgetCap ? total : 0U;
  }
  static constexpr std::size_t value = compute();
};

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
  } else if constexpr (rfl::internal::is_validator_v<U>) {
    return direct_max_serialized_bytes<typename U::ReflectionType,
                                       ProcessorsType>();
  } else if constexpr (rfl::internal::enums::is_non_byte_enum<U> &&
                       !rfl::internal::has_write_reflector<U> &&
                       rfl::internal::underlying_enums_v<ProcessorsType>) {
    return 21;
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
  } else if constexpr (direct::is_direct_struct_base_v<U, ProcessorsType>) {
    using CasePipeline = rfl::internal::direct_case_pipeline_t<ProcessorsType>;
    using Names = rfl::internal::DirectFieldNames<U, CasePipeline>;
    return struct_serialized_budget<direct::flattened_field_type_list_t<U>,
                                    ProcessorsType, Names, false>::value;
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
  if constexpr (direct::is_wrapper_v<U> || rfl::internal::is_validator_v<U>) {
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
    } else if constexpr (direct::is_optional_v<U>) {
      if constexpr (!flat_str_wrappers_no_reflector<typename U::value_type>()) {
        return 0;
      } else {
        using Inner = flat_str_core_t<typename U::value_type>;
        if constexpr (std::is_same_v<Inner, std::string>) {
          return 4;  // "null" or 2 quotes; dynamic part is opt ? opt->size() :
                     // 0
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
  if constexpr (!direct::is_direct_struct_base_v<U, ProcessorsType>) {
    return 0;
  } else {
    using CasePipeline = rfl::internal::direct_case_pipeline_t<ProcessorsType>;
    using Names = rfl::internal::DirectFieldNames<U, CasePipeline>;
    return struct_serialized_budget<direct::flattened_field_type_list_t<U>,
                                    ProcessorsType, Names, true>::value;
  }
}

// ---------------------------------------------------------------------------
// Single-ensure register-pointer struct & vector writers
// ---------------------------------------------------------------------------

template <class ProcessorsType>
struct DirectJsonFastWriters {
  static constexpr std::size_t kMaxReserve = std::size_t{4U} << 20;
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
        p, direct::get_slot<_i>(_refs), _allow_inf_nan);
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
    } else if constexpr (direct::is_wrapper_v<U> ||
                         rfl::internal::is_validator_v<U>) {
      return write_bounded_raw<_inline_f64, _inline_int>(p, _v.value(),
                                                         _allow_inf_nan);
    } else if constexpr (rfl::internal::enums::is_non_byte_enum<U>) {
      using Raw = std::underlying_type_t<U>;
      if constexpr (std::is_same_v<Raw, bool>) {
        return write_bounded_raw<_inline_f64, _inline_int>(
            p, static_cast<bool>(_v), _allow_inf_nan);
      } else if constexpr (std::is_unsigned_v<Raw>) {
        return _inline_int ? write_u64_inline(p, static_cast<std::uint64_t>(_v))
                           : write_u64_fast(p, static_cast<std::uint64_t>(_v));
      } else {
        return _inline_int ? write_i64_inline(p, static_cast<std::int64_t>(_v))
                           : write_i64_fast(p, static_cast<std::int64_t>(_v));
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
    } else if constexpr (direct::is_direct_struct_base_v<U, ProcessorsType>) {
      using CasePipeline =
          rfl::internal::direct_case_pipeline_t<ProcessorsType>;
      using Names = rfl::internal::DirectFieldNames<U, CasePipeline>;
      constexpr std::size_t kN =
          rfl::internal::direct_flattened_field_count_v<U>;
      constexpr bool kSubF64 = _inline_f64 && (kN <= 2);
      constexpr bool kSubInt = _inline_int && (kN <= 2);
      const auto refs = direct::tie_flattened_fields(_v);
      p = write_bounded_struct_fields<kSubF64, kSubInt, Names>(
          p, refs, _allow_inf_nan, std::make_index_sequence<kN>{});
      *p++ = '}';
      return p;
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
    if (_buf.out_str_) [[unlikely]] {
      write_bounded_val_tail(_buf, _v);
      return;
    }
    _buf.grow(kMax);
    _buf.ptr = write_bounded_raw(_buf.ptr, _v, _buf.allow_inf_and_nan);
  }

  /// Cold fallback for direct-bound `out_str_` reuse when remaining capacity is
  /// tighter than worst-case scalar headroom: serializes into an unbound stack
  /// `DirectJsonBuf` (`out_str_ == nullptr`) and appends exact final bytes so
  /// exact-fit caller buffers never spill and no duplicate per-field serializer
  /// template is instantiated.
  template <class S>
  RFL_COLD static void write_struct_flat_str_via_tmp(DirectJsonBuf& _buf,
                                                     const S& _s) {
    DirectJsonBuf tmp;
    tmp.allow_inf_and_nan = _buf.allow_inf_and_nan;
    write_struct_flat_str(tmp, _s);
    _buf.append(tmp.data, static_cast<std::size_t>(tmp.ptr - tmp.data));
  }

  template <class CleanS>
  struct FlatStrRemFixed {
    using M = direct::StructLayoutMeta<CleanS, ProcessorsType>;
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
    const auto& core = flat_str_peel_ref(direct::get_slot<_i>(_refs));
    using CoreU = std::remove_cvref_t<decltype(core)>;
    if constexpr (std::is_same_v<CoreU, std::string>) {
      return core.size();
    } else if constexpr (direct::is_optional_v<CoreU>) {
      if constexpr (std::is_same_v<flat_str_core_t<typename CoreU::value_type>,
                                   std::string>) {
        return core.has_value() ? flat_str_peel_ref(*core).size() : 0U;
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

  /// Single cold escape slow path per struct `S` (not indexed by field `_i`),
  /// eliminating per-field weak-symbol duplication on wide structs.
  template <class S>
  RFL_COLD static char* write_flat_str_escape_slow(
      DirectJsonBuf& _buf, const S& _s, char* p, const std::string& _str,
      const std::size_t _clean, const std::size_t _rem_fixed,
      const std::size_t _dyn_rem, const std::size_t _saved_off) {
    _buf.ptr = p;
    _buf.write_string_slow(_str.data(), _str.size(), _clean);
    const std::size_t rem_need = add_sat_sz(_rem_fixed, _dyn_rem);
    const std::size_t avail = static_cast<std::size_t>(_buf.end - _buf.ptr);
    if (avail < rem_need) [[unlikely]] {
      if (_buf.out_str_) {
        _buf.ptr = _buf.data + _saved_off;
        write_struct_flat_str_via_tmp(_buf, _s);
        return nullptr;
      }
      _buf.grow(rem_need);
    }
    return _buf.ptr;
  }

  template <class S>
  RFL_ALWAYS_INLINE static char* write_flat_str_field_val(
      DirectJsonBuf& _buf, const S& _s, char* p, const std::string& _str,
      const std::size_t _rem_fixed, std::size_t& _dyn_rem,
      const std::size_t _saved_off) {
    *p++ = '"';
    const std::size_t slen = _str.size();
    _dyn_rem = (slen <= _dyn_rem) ? (_dyn_rem - slen) : 0U;
    const std::size_t clean = copy_clean_json_ascii(p, _str.data(), slen);
    p += clean;
    if (clean == slen) [[likely]] {
      *p++ = '"';
      return p;
    }
    return write_flat_str_escape_slow(_buf, _s, p, _str, clean, _rem_fixed,
                                      _dyn_rem, _saved_off);
  }

  template <class S, class V>
  RFL_ALWAYS_INLINE static char* emit_flat_str_leaf(
      DirectJsonBuf& _buf, const S& _s, char* p, const V& _val,
      const std::size_t _rem_fixed, std::size_t& _dyn_rem,
      const std::size_t _saved_off) {
    if constexpr (constexpr std::size_t kM =
                      direct_max_serialized_bytes<V, ProcessorsType>();
                  kM > 0) {
      return write_bounded_raw(p, _val, _buf.allow_inf_and_nan);
    } else if constexpr (std::is_same_v<V, std::string>) {
      return write_flat_str_field_val(_buf, _s, p, _val, _rem_fixed, _dyn_rem,
                                      _saved_off);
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

  template <class S, class M, std::size_t _i, class RefsT>
  RFL_ALWAYS_INLINE static bool emit_flat_str_field(
      DirectJsonBuf& _buf, const S& _s, const RefsT& _refs, char*& _p,
      bool& _comma, const std::size_t _rem_fixed, std::size_t& _dyn_rem,
      const std::size_t _saved_off) {
    using Names = typename M::Names;
    constexpr bool kFirstBakedOpen = M::kAlwaysEmitArr[0];
    constexpr bool kAlways = M::kAlwaysEmitArr[_i];
    constexpr bool kPrior = M::template has_prior_emitted<false>()[_i];
    const auto& core = flat_str_peel_ref(direct::get_slot<_i>(_refs));
    using CoreU = std::remove_cvref_t<decltype(core)>;

    if constexpr (kAlways) {
      _p = emit_flat_str_key<Names, _i, kFirstBakedOpen, kPrior>(_p, _comma);
      if constexpr (direct::is_optional_v<CoreU>) {
        if (!core.has_value()) {
          std::memcpy(_p, "null", 4);
          _p += 4;
          return true;
        }
        const auto& inner = flat_str_peel_ref(*core);
        _p = emit_flat_str_leaf(_buf, _s, _p, inner, _rem_fixed, _dyn_rem,
                                _saved_off);
      } else {
        _p = emit_flat_str_leaf(_buf, _s, _p, core, _rem_fixed, _dyn_rem,
                                _saved_off);
      }
      return _p != nullptr;
    } else {
      if (core.has_value()) {
        _p = emit_flat_str_key<Names, _i, kFirstBakedOpen, kPrior>(_p, _comma);
        const auto& inner = flat_str_peel_ref(*core);
        _p = emit_flat_str_leaf(_buf, _s, _p, inner, _rem_fixed, _dyn_rem,
                                _saved_off);
        return _p != nullptr;
      }
      return true;
    }
  }

  template <class S, class M, class RefsT, std::size_t... _is>
  RFL_ALWAYS_INLINE static bool write_struct_flat_str_seq(
      DirectJsonBuf& _buf, const S& _s, const RefsT& _refs, char*& _p,
      bool& _comma, std::size_t& _dyn_rem, const std::size_t _saved_off,
      std::index_sequence<_is...>) {
    using CleanS = std::remove_cvref_t<S>;
    constexpr auto kRemAfter = FlatStrRemFixed<CleanS>::kAfter;
    return (emit_flat_str_field<S, M, _is>(_buf, _s, _refs, _p, _comma,
                                           kRemAfter[_is], _dyn_rem,
                                           _saved_off) &&
            ...);
  }

  /// Single-ensure register-pointer writer for flat structs whose fields are
  /// bounded scalars, std::string, optional<scalar/string>, or single literals
  /// (e.g. Record2, Record16, License sub-structs, Telemetry, Fanuc, Wolf).
  template <class S>
  static void write_struct_flat_str(DirectJsonBuf& _buf, const S& _s) {
    using CleanS = std::remove_cvref_t<S>;
    using M = direct::StructLayoutMeta<CleanS, ProcessorsType>;
    using FlatList = typename M::FlatList;
    constexpr std::size_t kN = M::kN;
    constexpr std::size_t kFixed =
        direct_struct_flat_str_fixed_v<CleanS, ProcessorsType>();
    const direct::DirectFieldPtrs<FlatList, true> refs =
        direct::tie_flattened_fields(_s);

    std::size_t dyn_rem =
        flat_str_total_dyn_len(refs, std::make_index_sequence<kN>{});
    const std::size_t need = add_sat_sz(kFixed, dyn_rem);

    const std::size_t saved_off =
        static_cast<std::size_t>(_buf.ptr - _buf.data);
    if (static_cast<std::size_t>(_buf.end - _buf.ptr) < need) [[unlikely]] {
      if (_buf.out_str_) {
        write_struct_flat_str_via_tmp(_buf, _s);
        return;
      }
      _buf.grow(need);
    }

    char* p = _buf.ptr;
    bool comma = false;
    if constexpr (!M::kAlwaysEmitArr[0]) {
      *p++ = '{';
    }

    if (write_struct_flat_str_seq<S, M>(
            _buf, _s, refs, p, comma, dyn_rem, saved_off,
            std::make_index_sequence<kN>{})) [[likely]] {
      *p++ = '}';
      _buf.ptr = p;
    }
  }

  template <class S>
  RFL_NOINLINE static void write_struct_flat_str_outlined(DirectJsonBuf& _buf,
                                                          const S& _s) {
    write_struct_flat_str(_buf, _s);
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
        if (_buf.out_str_) {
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
      if constexpr (std::is_same_v<E, std::tuple<double, double>> ||
                    std::is_same_v<E, std::pair<double, double>> ||
                    std::is_same_v<E, std::array<double, 2>>) {
        constexpr std::size_t kPairBatch = 64U;
        if (cnt > kPairBatch) cnt = kPairBatch;
        double vals[kPairBatch * 2U];
        for (std::size_t j = 0; j < cnt; ++j) {
          if constexpr (std::is_same_v<E, std::array<double, 2>>) {
            vals[j * 2U] = _data[i + j][0];
            vals[j * 2U + 1U] = _data[i + j][1];
          } else {
            vals[j * 2U] = std::get<0>(_data[i + j]);
            vals[j * 2U + 1U] = std::get<1>(_data[i + j]);
          }
        }
        char* const next = rfl::internal::numconv::write_f64_pairs_chunk_hot(
            _buf.ptr, vals, cnt, i > 0);
        if (next) [[likely]] {
          _buf.ptr = next;
          i += cnt;
          continue;
        }
        char* p = _buf.ptr;
        const bool allow_inf_nan = _buf.allow_inf_and_nan;
        for (std::size_t j = 0; j < cnt; ++j, ++i) {
          if (i > 0) *p++ = ',';
          p = write_bounded_raw<false, false>(p, _data[i], allow_inf_nan);
        }
        _buf.ptr = p;
      } else {
        char* p = _buf.ptr;
        const bool allow_inf_nan = _buf.allow_inf_and_nan;
        for (std::size_t j = 0; j < cnt; ++j, ++i) {
          if (i > 0) *p++ = ',';
          p = write_bounded_raw<kInlineF64, kInlineInt>(p, _data[i],
                                                        allow_inf_nan);
        }
        _buf.ptr = p;
      }
    }
    _buf.put(']');
  }

  /// Single-ensure serializer for `std::vector<E>` where `E` is a flat struct
  /// with strings/optionals/bounded scalars (`kFlatFixed > 0`).
  template <class E>
  static void write_flat_str_vector(DirectJsonBuf& _buf, const E* _data,
                                    const std::size_t _n) {
    constexpr std::size_t kN =
        rfl::internal::direct_flattened_field_count_v<std::remove_cvref_t<E>>;
    constexpr std::size_t kFlatFixed =
        direct_struct_flat_str_fixed_v<E, ProcessorsType>();
    constexpr std::size_t kEstPerElem = kFlatFixed + 32U;
    constexpr std::size_t kMaxN = kMaxReserve / kEstPerElem;
    if (_n > 8) {
      _buf.reserve_hint(_n < kMaxN ? _n * kEstPerElem : kMaxReserve);
    }
    _buf.put('[');
    for (std::size_t i = 0; i < _n; ++i) {
      if (i > 0) _buf.put(',');
      if constexpr (kN > 4) {
        write_struct_flat_str_outlined(_buf, _data[i]);
      } else {
        write_struct_flat_str(_buf, _data[i]);
      }
    }
    _buf.put(']');
  }
};

}  // namespace rfl::json::internal

#endif
