#ifndef RFL_JSON_INTERNAL_DIRECTJSONREADER_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONREADER_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "../../Bytestring.hpp"
#include "../../Result.hpp"
#include "../../Tuple.hpp"
#include "../../atomic/is_atomic.hpp"
#include "../../enums.hpp"
#include "../../internal/FastBuiltinValidator.hpp"
#include "../../internal/HasFromReflectionMethod.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/bind_to_tuple.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/decimal_int64.hpp"
#include "../../internal/default_if_missing_v.hpp"
#include "../../internal/direct/StructMeta.hpp"
#include "../../internal/direct/TypeTraits.hpp"
#include "../../internal/enum_name_transform_v.hpp"
#include "../../internal/enum_names_only_v.hpp"
#include "../../internal/enums/from_string.hpp"
#include "../../internal/enums/is_flag_enum.hpp"
#include "../../internal/enums/is_scoped_enum.hpp"
#include "../../internal/exceptions.hpp"
#include "../../internal/fail_fast_v.hpp"
#include "../../internal/has_default_val_v.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/is_extra_fields.hpp"
#include "../../internal/is_literal.hpp"
#include "../../internal/is_validator.hpp"
#include "../../internal/no_extra_fields_v.hpp"
#include "../../internal/no_optionals_v.hpp"
#include "../../internal/noinline.hpp"
#include "../../internal/underlying_enums_v.hpp"
#include "../../parsing/Parser_base.hpp"
#include "../../parsing/is_required.hpp"
#include "../Reader.hpp"
#include "DirectGeneric.hpp"
#include "DirectJsonFastError.hpp"
#include "DirectJsonKeyHash.hpp"
#include "DirectJsonPrimitives.hpp"
#include "DirectJsonReaderVariants.hpp"
#include "DirectJsonTraits.hpp"

namespace rfl::json {
class Writer;
}  // namespace rfl::json

namespace rfl::json::internal {

/// Iterative zero-DOM RFC 8259 canonicalizer for non-canonical or deeply
/// nested `rfl::json::Raw` values (defined in `src/rfl/json/Raw.cpp`).
RFL_API const char* read_raw_json_slow(const char* _p, const char* _end,
                                       std::string& _out);

/// Fast-path canonical `rfl::json::Raw` reader with transparent fallback to
/// `read_raw_json_slow` (defined in `src/rfl/json/Raw.cpp`).
RFL_API const char* read_raw_json_fast(const char* _p, const char* _end,
                                       int _depth, std::string& _out);

// ---------------------------------------------------------------------------
// Direct Monomorphized Reader (Zero-DOM single-pass reader)
// ---------------------------------------------------------------------------

template <class ProcessorsType>
struct DirectJsonReader;

template <class ProcessorsType, class FieldT>
const char* tbl_read_val(const char* _p, const char* _end, void* _field_ptr,
                         int _depth);

template <class ProcessorsType, class FieldT>
const char* tbl_read_opt(const char* _p, const char* _end, void* _field_ptr,
                         int _depth);

template <class FieldList, std::size_t _i>
struct direct_json_nth_member;

template <class... Fields, std::size_t _i>
struct direct_json_nth_member<rfl::internal::MemberTypeList<Fields...>, _i> {
  using type = rfl::internal::nth_element_t<_i, Fields...>;
};

template <class FieldList, std::size_t _i>
using direct_json_nth_member_t =
    typename direct_json_nth_member<FieldList, _i>::type;

template <class FieldT, class ProcessorsType>
using direct_json_table_field_processors_t = std::conditional_t<
    DirectJsonLegacyHooks<>::template has_read_hook_v<
        FieldT,
        std::conditional_t<
            json_type_may_contain_enum<FieldT>(), ProcessorsType,
            rfl::internal::direct::canonical_direct_reader_processors_no_enum_t<
                ProcessorsType>>>,
    ProcessorsType,
    std::conditional_t<
        json_type_may_contain_enum<FieldT>(), ProcessorsType,
        rfl::internal::direct::canonical_direct_reader_processors_no_enum_t<
            ProcessorsType>>>;

template <class T, bool _allow_aliased_int, class Ps = Processors<>>
consteval DirectJsonFieldKind direct_json_table_prim_base_kind() noexcept {
  using Raw = std::remove_reference_t<T>;
  if constexpr (rfl::internal::decimal_int64_v<Raw, Ps> ||
                (rfl::internal::int64_as_string_v<Ps> &&
                 rfl::internal::DirectKnownValidatorTrait<Raw>::value ==
                     rfl::internal::DirectKnownValidatorKind::NonNegI64)) {
    return DirectJsonFieldKind::Custom;
  } else if constexpr (std::is_const_v<Raw> || std::is_volatile_v<Raw>) {
    return DirectJsonFieldKind::Custom;
  } else if constexpr (is_json_raw_v<Raw>) {
    return DirectJsonFieldKind::BaseRaw;
  } else if constexpr (Reader::template has_custom_constructor<Raw> ||
                       rfl::internal::direct::has_effective_read_reflector_v<
                           Raw>) {
    return DirectJsonFieldKind::Custom;
  } else if constexpr (std::is_same_v<Raw, bool>) {
    return DirectJsonFieldKind::BaseBool;
  } else if constexpr (std::is_same_v<Raw, std::string>) {
    return DirectJsonFieldKind::BaseString;
  } else if constexpr (std::is_same_v<Raw, double>) {
    return DirectJsonFieldKind::BaseF64;
  } else if constexpr (std::is_same_v<Raw, float>) {
    return DirectJsonFieldKind::BaseF32;
  } else if constexpr (std::is_same_v<Raw, std::int8_t>) {
    return DirectJsonFieldKind::BaseI8;
  } else if constexpr (std::is_same_v<Raw, std::int16_t>) {
    return DirectJsonFieldKind::BaseI16;
  } else if constexpr (std::is_same_v<Raw, std::int32_t>) {
    return DirectJsonFieldKind::BaseI32;
  } else if constexpr (std::is_same_v<Raw, std::int64_t>) {
    return DirectJsonFieldKind::BaseI64;
  } else if constexpr (std::is_same_v<Raw, std::uint8_t>) {
    return DirectJsonFieldKind::BaseU8;
  } else if constexpr (std::is_same_v<Raw, std::uint16_t>) {
    return DirectJsonFieldKind::BaseU16;
  } else if constexpr (std::is_same_v<Raw, std::uint32_t>) {
    return DirectJsonFieldKind::BaseU32;
  } else if constexpr (std::is_same_v<Raw, std::uint64_t>) {
    return DirectJsonFieldKind::BaseU64;
  } else if constexpr (rfl::internal::DirectKnownValidatorTrait<Raw>::value ==
                           rfl::internal::DirectKnownValidatorKind::
                               NonEmptyString &&
                       !Reader::template has_custom_constructor<std::string> &&
                       !rfl::internal::direct::has_effective_read_reflector_v<
                           std::string>) {
    return DirectJsonFieldKind::BaseNonEmptyString;
  } else if constexpr (rfl::internal::DirectKnownValidatorTrait<Raw>::value ==
                           rfl::internal::DirectKnownValidatorKind::NonNegI64 &&
                       !Reader::template has_custom_constructor<std::int64_t> &&
                       !rfl::internal::direct::has_effective_read_reflector_v<
                           std::int64_t>) {
    return DirectJsonFieldKind::BaseNonNegI64;
  } else if constexpr (_allow_aliased_int && std::is_integral_v<Raw> &&
                       !std::is_same_v<Raw, bool>) {
    if constexpr (std::is_signed_v<Raw>) {
      if constexpr (sizeof(Raw) == 1U) return DirectJsonFieldKind::BaseI8;
      if constexpr (sizeof(Raw) == 2U) return DirectJsonFieldKind::BaseI16;
      if constexpr (sizeof(Raw) == 4U) return DirectJsonFieldKind::BaseI32;
      if constexpr (sizeof(Raw) == 8U) return DirectJsonFieldKind::BaseI64;
    } else {
      if constexpr (sizeof(Raw) == 1U) return DirectJsonFieldKind::BaseU8;
      if constexpr (sizeof(Raw) == 2U) return DirectJsonFieldKind::BaseU16;
      if constexpr (sizeof(Raw) == 4U) return DirectJsonFieldKind::BaseU32;
      if constexpr (sizeof(Raw) == 8U) return DirectJsonFieldKind::BaseU64;
    }
    return DirectJsonFieldKind::Custom;
  } else {
    return DirectJsonFieldKind::Custom;
  }
}

template <class T>
consteval bool direct_json_can_peel_inplace_wrapper() noexcept {
  using Raw = std::remove_reference_t<T>;
  if constexpr (std::is_const_v<Raw> || std::is_volatile_v<Raw>) {
    return false;
  } else if constexpr (is_json_raw_v<Raw> ||
                       Reader::template has_custom_constructor<Raw> ||
                       rfl::internal::direct::has_effective_read_reflector_v<
                           Raw>) {
    return false;
  } else {
    return rfl::internal::direct::is_wrapper_v<Raw> ||
           rfl::internal::direct::is_present_v<Raw> ||
           (rfl::internal::direct::is_skip_v<Raw> &&
            !rfl::internal::direct::is_skip_deserialization_v<Raw>);
  }
}

template <class T, bool _peel = direct_json_can_peel_inplace_wrapper<T>()>
struct direct_json_peel_inplace_field {
  using type = std::remove_reference_t<T>;
};

template <class T>
struct direct_json_peel_inplace_field<T, true>
    : direct_json_peel_inplace_field<decltype(std::declval<
                                              std::remove_reference_t<T>&>()
                                                  .value())> {};

template <class T>
using direct_json_peel_inplace_field_t =
    typename direct_json_peel_inplace_field<T>::type;

template <class T>
consteval bool direct_json_is_table_omittable_prim() noexcept {
  using Raw = std::remove_reference_t<T>;
  if constexpr (std::is_const_v<Raw> || std::is_volatile_v<Raw> ||
                !rfl::internal::direct::is_omittable_v<Raw> ||
                Reader::template has_custom_constructor<Raw> ||
                rfl::internal::direct::has_effective_read_reflector_v<Raw>) {
    return false;
  } else {
    return direct_json_table_prim_base_kind<typename Raw::Type, false>() !=
           DirectJsonFieldKind::Custom;
  }
}

template <class FieldT>
RFL_ALWAYS_INLINE void* direct_json_table_inplace_field_ptr(
    FieldT& _ref) noexcept {
  if constexpr (direct_json_can_peel_inplace_wrapper<FieldT>()) {
    return direct_json_table_inplace_field_ptr(_ref.value());
  } else if constexpr (direct_json_is_table_omittable_prim<FieldT>()) {
    return static_cast<void*>(std::addressof(_ref.optional()));
  } else {
    return const_cast<void*>(static_cast<const void*>(std::addressof(_ref)));
  }
}

template <class T>
RFL_ALWAYS_INLINE void fill_direct_json_table_inplace_ptrs(
    T& _t, void** const _out, std::size_t& _pos) noexcept {
  rfl::internal::apply_to_fields(_t, [_out, &_pos](auto&... _refs) noexcept {
    auto fill_one = [_out, &_pos](auto& _ref) noexcept {
      using U = std::remove_cvref_t<decltype(_ref)>;
      if constexpr (rfl::internal::is_flatten_field<U>::value) {
        fill_direct_json_table_inplace_ptrs(_ref.value_, _out, _pos);
      } else {
        _out[_pos++] = direct_json_table_inplace_field_ptr(_ref);
      }
    };
    (fill_one(_refs), ...);
  });
}

template <class ProcessorsType>
struct DirectJsonReader {
  using ProcessorsT = ProcessorsType;
  static constexpr bool kAllRequired =
      rfl::internal::no_optionals_v<ProcessorsType>;
  static constexpr bool kNoExtraFields =
      rfl::internal::no_extra_fields_v<ProcessorsType>;
  static constexpr bool kDefaultIfMissing =
      rfl::internal::default_if_missing_v<ProcessorsType>;
  static constexpr bool kEnumNamesOnly =
      rfl::internal::enum_names_only_v<ProcessorsType>;
  static constexpr bool kFailFast = rfl::internal::fail_fast_v<ProcessorsType>;
  static constexpr int kMaxReadDepth = 1024;

  /// Hybrid fallback for custom Parser specializations or exotic field types:
  /// skips only the single JSON value `[p, val_end)` and parses that slice via
  /// the native `JsonDomDoc` + `Parser<U>::read`, keeping the rest of the
  /// document completely zero-DOM.
  template <class U>
  RFL_COLD static const char* read_fallback_slice_opt(const char* p,
                                                      const char* const _end,
                                                      std::optional<U>& _out,
                                                      const int _depth = 0) {
    const char* const start = p;
    const char* const val_end = skip_json_value_cold(p, _end, _depth);
    if (!val_end) return nullptr;
    const std::size_t len = static_cast<std::size_t>(val_end - start);
    JsonDomDoc doc;
    std::string err_msg;
    if (!parse_json_dom(
            std::string_view(start, len),
            direct_reader_allow_inf_nan_flag() ? allow_inf_and_nan : 0U, doc,
            err_msg)) {
      return nullptr;
    }
    const Reader r{};
    auto res = parsing::Parser<Reader, Writer, U, ProcessorsType>::read(
        r, Reader::InputVarType(doc.root));
    if (!res) return nullptr;
    _out.emplace(std::move(*res));
    return val_end;
  }

  template <class U>
  RFL_COLD static const char* read_fallback_slice(const char* p,
                                                  const char* const _end,
                                                  U& _out,
                                                  const int _depth = 0) {
    std::optional<U> tmp;
    const char* const next = read_fallback_slice_opt(p, _end, tmp, _depth);
    if (!next) return nullptr;
    _out = std::move(*tmp);
    return next;
  }

  template <bool _in_place, class U, class Target>
  RFL_COLD static const char* read_fallback_target(const char* p,
                                                   const char* const _end,
                                                   Target& _target,
                                                   const int _depth = 0) {
    if constexpr (_in_place) {
      if constexpr (std::is_move_assignable_v<U>) {
        return read_fallback_slice<U>(p, _end, _target, _depth);
      } else {
        return signal_direct_bailout();
      }
    } else {
      return read_fallback_slice_opt<U>(p, _end, _target, _depth);
    }
  }

  template <class U>
  static const char* read_via_reflector_opt(const char* p,
                                            const char* const _end,
                                            std::optional<U>& _slot,
                                            const int _depth) {
    using ReflT = std::remove_cvref_t<typename Reflector<U>::ReflType>;
    std::optional<ReflT> tmp;
    p = read_val_opt(p, _end, tmp, _depth);
    if (!p) return nullptr;
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      auto converted = Reflector<U>::to(std::move(*tmp));
      if constexpr (direct::is_result_v<decltype(converted)>) {
        if (!converted) {
          record_definitive_error(std::move(converted).error());
          return nullptr;
        }
        _slot.emplace(std::move(*converted));
      } else {
        _slot.emplace(std::move(converted));
      }
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      record_definitive_error_msg(e.what());
      return nullptr;
    } catch (...) {
      record_definitive_error_msg(
          "Unknown exception while constructing reflected type.");
      return nullptr;
    }
#endif
    return p;
  }

  /// Reads a non-byte enum directly without allocating a std::string on clean
  /// unescaped wire names.
  template <class E>
  static const char* read_enum(const char* p, const char* const _end, E& _out,
                               const int _depth) {
    if constexpr (rfl::internal::has_read_reflector<E>) {
      std::optional<E> tmp;
      p = read_via_reflector_opt(p, _end, tmp, _depth);
      if (!p) return nullptr;
      _out = std::move(*tmp);
      return p;
    } else if constexpr (rfl::internal::underlying_enums_v<ProcessorsType>) {
      static_assert(rfl::internal::enums::is_scoped_enum<E>,
                    "The enum must be a scoped enum in order to retrieve "
                    "the underlying value.");
      using Raw = std::underlying_type_t<E>;
      if constexpr (std::is_same_v<Raw, bool>) {
        bool raw = false;
        p = scan_bool_fast(p, _end, raw);
        if (!p) return nullptr;
        _out = static_cast<E>(raw);
        return p;
      } else {
        Raw raw{};
        p = read_int_direct(p, _end, raw);
        if (!p) return nullptr;
        _out = static_cast<E>(raw);
        return p;
      }
    } else {
      std::string_view sv;
      std::string scratch;
      p = scan_string_view_or_unescape(p, _end, sv, scratch);
      if (!p) [[unlikely]]
        return nullptr;
      constexpr auto kEnumTransform =
          rfl::internal::enum_name_transform_v<ProcessorsType>;
      if constexpr (!rfl::internal::enums::is_flag_enum<E> &&
                    !rfl::internal::has_custom_enum_names_v<E,
                                                            ProcessorsType>) {
        if (const auto r = rfl::internal::enums::from_string<E>(sv); r)
            [[likely]] {
          _out = *r;
          return p;
        }
        if constexpr (kEnumNamesOnly) {
          return nullptr;
        } else {
          auto res = rfl::internal::string_to_enum_with_transform_noexcept<
              E, false, kEnumTransform>(sv);
          if (!res) [[unlikely]]
            return nullptr;
          _out = *res;
          return p;
        }
      } else {
        auto res = rfl::internal::string_to_enum_with_transform_noexcept<
            E, kEnumNamesOnly, kEnumTransform>(sv);
        if (!res) [[unlikely]]
          return nullptr;
        _out = *res;
        return p;
      }
    }
  }

  template <class Inner>
  RFL_NOINLINE static const char* read_optional_nondefault(
      const char* p, const char* const _end, std::optional<Inner>& _out,
      const int _depth) {
    if (static_cast<std::size_t>(_end - p) >= 4 &&
        std::memcmp(p, "null", 4) == 0) {
      _out.reset();
      return p + 4;
    }
    return read_val_opt(p, _end, _out, _depth);
  }

  template <class Inner>
  RFL_NOINLINE static const char* read_optional_nondefault_slot(
      const char* p, const char* const _end,
      std::optional<std::optional<Inner>>& _slot, const int _depth) {
    if (static_cast<std::size_t>(_end - p) >= 4 &&
        std::memcmp(p, "null", 4) == 0) {
      _slot.emplace(std::nullopt);
      return p + 4;
    }
    _slot.emplace();
    p = read_val_opt(p, _end, *_slot, _depth);
    if (!p) [[unlikely]] {
      _slot.reset();
      return nullptr;
    }
    return p;
  }

  /// Reads a value directly into an already-constructed safe target `_out`.
  template <class T>
  static const char* read_val(const char* p, const char* const _end, T& _out,
                              const int _depth) {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_const_v<std::remove_reference_t<T>>) {
      return signal_direct_bailout();
    } else if constexpr (is_json_raw_v<U>) {
      std::string raw_out;
      const char* const q = read_raw_json_fast(p, _end, _depth, raw_out);
      if (!q) [[unlikely]]
        return nullptr;
      _out = U::from_trusted_string(std::move(raw_out));
      return q;
    } else if constexpr (Reader::template has_custom_constructor<U>) {
      if constexpr (std::is_move_assignable_v<U>) {
        return read_fallback_slice(p, _end, _out, _depth);
      } else {
        return signal_direct_bailout();
      }
    } else if constexpr (direct::has_effective_read_reflector_v<U>) {
      if constexpr (std::is_move_assignable_v<U>) {
        std::optional<U> tmp;
        p = read_via_reflector_opt(p, _end, tmp, _depth);
        if (!p) return nullptr;
        _out = std::move(*tmp);
        return p;
      } else {
        return signal_direct_bailout();
      }
    } else if constexpr (std::is_same_v<U, bool>) {
      return scan_bool_fast(p, _end, _out);
    } else if constexpr (std::is_same_v<U, double>) {
      return scan_f64_hot(p, _end, _out);
    } else if constexpr (std::is_floating_point_v<U>) {
      double d = 0.0;
      p = scan_f64_hot(p, _end, d);
      if (!p) [[unlikely]]
        return nullptr;
      _out = static_cast<U>(d);
      return p;
    } else if constexpr (std::is_integral_v<U>) {
      if constexpr (rfl::internal::decimal_int64_v<U, ProcessorsType>) {
        std::string_view text;
        std::string scratch;
        p = scan_string_view_or_unescape(p, _end, text, scratch);
        return p && rfl::internal::parse_decimal_int64(text, _out) ? p
                                                                   : nullptr;
      } else {
        return read_int_direct(p, _end, _out);
      }
    } else if constexpr (std::is_same_v<U, std::string>) {
      return scan_string_into_fast(p, _end, _out);
    } else if constexpr (std::is_same_v<U, Bytestring>) {
      std::string_view sv;
      std::string scratch;
      p = scan_string_view_or_unescape(p, _end, sv, scratch);
      if (!p) [[unlikely]]
        return nullptr;
      auto dec = rfl::internal::decode_base64(sv);
      if (!dec) [[unlikely]]
        return nullptr;
      _out = std::move(*dec);
      return p;
    } else if constexpr (std::is_same_v<U, Generic>) {
      return stream_read_generic_value(p, _end, _out, _depth);
    } else if constexpr (direct::is_optional_v<U>) {
      using RawInner = typename U::value_type;
      using Inner = std::remove_cv_t<RawInner>;
      if constexpr (!std::is_const_v<RawInner> &&
                    !direct::is_default_init_safe<Inner>()) {
        return read_optional_nondefault(p, _end, _out, _depth);
      } else {
        if (static_cast<std::size_t>(_end - p) >= 4 &&
            std::memcmp(p, "null", 4) == 0) {
          _out.reset();
          return p + 4;
        }
        if constexpr (std::is_const_v<RawInner>) {
          std::optional<Inner> tmp;
          p = read_val_opt(p, _end, tmp, _depth);
          if (!p) return nullptr;
          _out.emplace(std::move(*tmp));
          return p;
        } else {
          return read_val_fresh(p, _end, _out.emplace(), _depth);
        }
      }
    } else if constexpr (direct::is_omittable_v<U>) {
      // Key is present on the wire: read strictly as Inner (do NOT accept null
      // unless Inner itself is nullable).
      using RawInner = typename U::Type;
      using Inner = std::remove_cv_t<RawInner>;
      if constexpr (std::is_const_v<RawInner>) {
        std::optional<Inner> tmp;
        p = read_val_opt(p, _end, tmp, _depth);
        if (!p) return nullptr;
        _out.emplace(std::move(*tmp));
        return p;
      } else if constexpr (direct::is_default_init_safe<Inner>()) {
        return read_val_fresh(p, _end, _out.emplace(), _depth);
      } else {
        return read_val_opt(p, _end, _out.optional(), _depth);
      }
    } else if constexpr (direct::is_unique_ptr_v<U> ||
                         direct::is_shared_ptr_v<U>) {
      if (static_cast<std::size_t>(_end - p) >= 4 &&
          std::memcmp(p, "null", 4) == 0) {
        _out.reset();
        return p + 4;
      }
      using Inner = std::remove_cv_t<typename U::element_type>;
      constexpr bool kIsUnique = direct::is_unique_ptr_v<U>;
      if constexpr (rfl::atomic::is_atomic_v<Inner> ||
                    (kIsUnique &&
                     !std::is_convertible_v<std::unique_ptr<Inner>, U>)) {
        return read_fallback_slice(p, _end, _out, _depth);
      } else if constexpr (direct::is_default_init_safe<Inner>()) {
        std::conditional_t<kIsUnique, std::unique_ptr<Inner>,
                           std::shared_ptr<Inner>>
            ptr;
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          if constexpr (kIsUnique)
            ptr = std::make_unique<Inner>();
          else
            ptr = std::make_shared<Inner>();
#if RFL_HAS_EXCEPTIONS
        } catch (...) {
          return signal_direct_bailout();
        }
#endif
        p = read_val_fresh(p, _end, *ptr, _depth);
        if (!p) return nullptr;
        _out = std::move(ptr);
        return p;
      } else {
        std::optional<Inner> tmp;
        p = read_val_opt(p, _end, tmp, _depth);
        if (!p) return nullptr;
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          if constexpr (kIsUnique)
            _out = std::make_unique<Inner>(std::move(*tmp));
          else
            _out = std::make_shared<Inner>(std::move(*tmp));
#if RFL_HAS_EXCEPTIONS
        } catch (...) {
          return signal_direct_bailout();
        }
#endif
        return p;
      }
    } else if constexpr (direct::is_box_v<U>) {
      using Inner = direct::single_child_t<U>;
      if constexpr (!std::is_const_v<Inner> &&
                    !rfl::atomic::is_atomic_v<Inner> &&
                    direct::is_default_init_safe<Inner>()) {
        return read_val(p, _end, *_out, _depth);
      } else if constexpr (std::is_move_assignable_v<U>) {
        std::optional<U> tmp;
        p = read_val_opt(p, _end, tmp, _depth);
        if (!p) return nullptr;
        _out = std::move(*tmp);
        return p;
      } else {
        return signal_direct_bailout();
      }
    } else if constexpr (direct::is_wrapper_v<U> || direct::is_present_v<U> ||
                         (direct::is_skip_v<U> &&
                          !direct::is_skip_deserialization_v<U>)) {
      return read_val(p, _end, _out.value(), _depth);
    } else if constexpr (rfl::internal::is_literal_v<U> &&
                         !rfl::internal::has_read_reflector<U>) {
      constexpr bool kFastSingleLit = []() consteval {
        if constexpr (direct::single_literal_info<U>::is_single_literal) {
          return is_simple_json_key(
              direct::single_literal_info<U>::kName.string_view());
        } else {
          return false;
        }
      }();
      if constexpr (kFastSingleLit) {
        constexpr std::string_view kLit =
            direct::single_literal_info<U>::kName.string_view();
        constexpr std::size_t kQLen = kLit.size() + 2U;
        static constexpr auto kQuoted = []() consteval {
          constexpr std::string_view lit =
              direct::single_literal_info<U>::kName.string_view();
          std::array<char, lit.size() + 2U> buf{};
          buf[0] = '"';
          for (std::size_t i = 0; i < lit.size(); ++i) buf[i + 1U] = lit[i];
          buf[lit.size() + 1U] = '"';
          return buf;
        }();
        if (static_cast<std::size_t>(_end - p) >= kQLen &&
            std::memcmp(p, kQuoted.data(), kQLen) == 0) [[likely]] {
          _out = U::template from_value<0>();
          return p + kQLen;
        }
        if (p >= _end || *p != '"') [[unlikely]] {
          return nullptr;
        }
        std::string_view sv;
        std::string scratch;
        p = scan_string_view_or_unescape(p, _end, sv, scratch);
        if (!p || sv != kLit) [[unlikely]]
          return nullptr;
        _out = U::template from_value<0>();
        return p;
      } else {
        std::string_view sv;
        std::string scratch;
        p = scan_string_view_or_unescape(p, _end, sv, scratch);
        if (!p) [[unlikely]]
          return nullptr;
        if constexpr (direct::DirectLiteralStrings<U>::count_ == 0) {
          return nullptr;
        } else {
          for (std::size_t i = 0; i < direct::DirectLiteralStrings<U>::count_;
               ++i) {
            if (direct::DirectLiteralStrings<U>::names_[i] == sv) {
              auto res = U::from_value(static_cast<typename U::ValueType>(i));
              if (!res) [[unlikely]]
                return nullptr;
              _out = *res;
              return p;
            }
          }
          return nullptr;
        }
      }
    } else if constexpr (direct::is_filepath_v<U>) {
      std::string tmp;
      p = scan_string_into_fast(p, _end, tmp);
      if (!p) return nullptr;
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        _out = U(std::u8string_view(
            reinterpret_cast<const char8_t*>(tmp.data()), tmp.size()));
#if RFL_HAS_EXCEPTIONS
      } catch (...) {
        return nullptr;
      }
#endif
      return p;
    } else if constexpr (rfl::internal::enums::is_non_byte_enum<U>) {
      return read_enum(p, _end, _out, _depth);
    } else if constexpr (direct::direct_std_vector_any<U>::value) {
      return read_vector(p, _end, _out, _depth);
    } else if constexpr (direct::is_direct_seq_container_v<U>) {
      return read_generic_container<false>(p, _end, _out, _depth);
    } else if constexpr (direct::is_direct_set_container_v<U>) {
      return read_generic_container<true>(p, _end, _out, _depth);
    } else if constexpr (direct::is_array_v<U> || direct::is_rfl_array_v<U>) {
      return read_array_impl<true, U>(p, _end, _out, _depth);
    } else if constexpr (direct::is_pair_v<U> || direct::is_tuple_v<U>) {
      return read_tuple_impl<true, false, U>(p, _end, _out, _depth);
    } else if constexpr (direct::is_rfl_tuple_v<U>) {
      return read_tuple_impl<true, true, U>(p, _end, _out, _depth);
    } else if constexpr (direct::is_direct_str_map_v<U>) {
      return read_string_map(p, _end, _out, _depth);
    } else if constexpr (direct::is_tagged_union_v<U>) {
      return read_tagged_union_impl<true, U>(p, _end, _out, _depth);
    } else if constexpr (direct::is_variant_v<U>) {
      return read_variant_impl<false, true, U>(p, _end, _out, _depth);
    } else if constexpr (direct::is_rfl_variant_v<U>) {
      return read_variant_impl<true, true, U>(p, _end, _out, _depth);
    } else if constexpr (is_direct_struct_v<U, ProcessorsType>) {
      using M = StructMeta<U>;
      constexpr bool kInplaceSafe =
          !direct::flat_list_member_checks<
              typename M::FlatList>::has_const_field &&
          (direct::is_default_init_safe<U>() || M::kDefaultIfMissing ||
           M::kHasDefaultVal ||
           !M::kNonExtraMask.and_not(M::kRequiredMask)
                .and_not(M::kResettableMask)
                .any());
      if constexpr (kInplaceSafe) {
        return read_struct<true, U>(p, _end, _out, _depth);
      } else if constexpr (std::is_move_assignable_v<U>) {
        direct::ScopedDirectRawSlot<U> tmp;
        p = read_struct<false, U>(p, _end, tmp.raw, _depth);
        if (!p) return nullptr;
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          _out = std::move(*tmp);
#if RFL_HAS_EXCEPTIONS
        } catch (...) {
          return signal_direct_bailout();
        }
#endif
        return p;
      } else {
        return signal_direct_bailout();
      }
    } else if constexpr (direct::is_direct_empty_struct_v<U>) {
      if (p >= _end || *p != '{') [[unlikely]]
        return nullptr;
      const char* const obj_start = p;
      p = skip_ws_fast(p + 1, _end);
      if (p < _end && *p == '}') [[likely]]
        return p + 1;
      if constexpr (!kNoExtraFields) {
        return skip_json_value_cold(obj_start, _end, _depth);
      }
      return nullptr;
    } else if constexpr (std::is_move_assignable_v<U>) {
      if constexpr (direct::is_default_init_safe<U>()) {
        return read_fallback_slice(p, _end, _out, _depth);
      } else {
        std::optional<U> tmp;
        p = read_val_opt(p, _end, tmp, _depth);
        if (!p) return nullptr;
        _out = std::move(*tmp);
        return p;
      }
    } else {
      return signal_direct_bailout();
    }
  }

  /// Computes the `_fresh_default` flag for a freshly default-constructed
  /// struct `_obj`: always `true` when defaults should be preserved or no
  /// resettable fields exist, otherwise observes runtime emptiness right after
  /// construction (constant-folded to `true` on ordinary empty defaults while
  /// remaining exact for `std::is_constant_evaluated()` runtime initializers).
  template <class U>
  RFL_ALWAYS_INLINE static bool fresh_default_flag(const U& _obj) noexcept {
    using M = StructMeta<U>;
    if constexpr (M::kDefaultIfMissing || M::kHasDefaultVal ||
                  !M::kResettableMask.any()) {
      return true;
    } else {
      return !direct::any_resettable_field_nonempty(_obj);
    }
  }

  /// Like `read_val`, but marks freshly default-constructed struct targets with
  /// `_fresh_default` so nested-default restoration and redundant empty-field
  /// resets are skipped cleanly.
  template <class T>
  RFL_ALWAYS_INLINE static const char* read_val_fresh(const char* p,
                                                      const char* const _end,
                                                      T& _out,
                                                      const int _depth) {
    using U = std::remove_cvref_t<T>;
    if constexpr (!std::is_const_v<std::remove_reference_t<T>> &&
                  !Reader::template has_custom_constructor<U> &&
                  is_direct_struct_v<U, ProcessorsType>) {
      if constexpr (!direct::flat_list_member_checks<
                        direct::flattened_field_type_list_t<U>>::
                        has_const_field) {
        return read_struct<true, U>(p, _end, _out, _depth, nullptr, nullptr,
                                    fresh_default_flag(_out));
      }
    }
    return read_val(p, _end, _out, _depth);
  }

  /// Reads a value directly into an empty `std::optional<T>` without ever
  /// default-constructing `T` first (critical for `rfl::Validator`, `rfl::Ref`,
  /// `Reflector`, `ReflectionType`, and structs containing them).
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
  template <class T>
  static const char* read_val_opt(const char* p, const char* const _end,
                                  std::optional<T>& _slot, const int _depth) {
    using U = std::remove_cvref_t<T>;
    if constexpr (is_json_raw_v<U>) {
      std::string raw_out;
      const char* const q = read_raw_json_fast(p, _end, _depth, raw_out);
      if (!q) [[unlikely]]
        return nullptr;
      _slot.emplace(U::from_trusted_string(std::move(raw_out)));
      return q;
    } else if constexpr (Reader::template has_custom_constructor<U>) {
      return read_fallback_slice_opt(p, _end, _slot, _depth);
    } else if constexpr (direct::has_effective_read_reflector_v<U>) {
      return read_via_reflector_opt(p, _end, _slot, _depth);
    } else if constexpr (direct::is_optional_v<U>) {
      using RawInner = typename U::value_type;
      using Inner = std::remove_cv_t<RawInner>;
      if constexpr (!std::is_const_v<RawInner> &&
                    !direct::is_default_init_safe<Inner>()) {
        return read_optional_nondefault_slot(p, _end, _slot, _depth);
      } else {
        if (static_cast<std::size_t>(_end - p) >= 4 &&
            std::memcmp(p, "null", 4) == 0) {
          _slot.emplace(std::nullopt);
          return p + 4;
        }
        _slot.emplace();
        if constexpr (std::is_const_v<RawInner>) {
          std::optional<Inner> tmp;
          p = read_val_opt(p, _end, tmp, _depth);
          if (!p) [[unlikely]] {
            _slot.reset();
            return nullptr;
          }
          _slot->emplace(std::move(*tmp));
          return p;
        } else {
          p = read_val_fresh(p, _end, _slot->emplace(), _depth);
          if (!p) [[unlikely]] {
            _slot.reset();
            return nullptr;
          }
          return p;
        }
      }
    } else if constexpr (direct::is_omittable_v<U>) {
      using RawInner = typename U::Type;
      using Inner = std::remove_cv_t<RawInner>;
      _slot.emplace();
      if constexpr (std::is_const_v<RawInner>) {
        std::optional<Inner> tmp;
        p = read_val_opt(p, _end, tmp, _depth);
        if (!p) [[unlikely]] {
          _slot.reset();
          return nullptr;
        }
        _slot->emplace(std::move(*tmp));
        return p;
      } else if constexpr (direct::is_default_init_safe<Inner>()) {
        p = read_val_fresh(p, _end, _slot->emplace(), _depth);
      } else {
        p = read_val_opt(p, _end, _slot->optional(), _depth);
      }
      if (!p) [[unlikely]] {
        _slot.reset();
        return nullptr;
      }
      return p;
    } else if constexpr (direct::is_default_init_safe<U>()) {
      if constexpr (is_direct_struct_v<U, ProcessorsType>) {
        if (p >= _end || *p != '{') [[unlikely]]
          return nullptr;
      }
      if constexpr (kDefaultIfMissing ||
                    rfl::internal::metadata_struct_default_if_missing_v<U> ||
                    rfl::internal::has_default_val_v<U> ||
                    rfl::internal::metadata_has_field_defaults_v<U> ||
                    rfl::internal::metadata_has_field_skip_read_v<U>) {
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          _slot.emplace();
#if RFL_HAS_EXCEPTIONS
        } catch (...) {
          return nullptr;
        }
#endif
      } else {
        _slot.emplace();
      }
      p = read_val_fresh(p, _end, *_slot, _depth);
      if (!p) [[unlikely]] {
        _slot.reset();
        return nullptr;
      }
      return p;
    } else if constexpr (direct::is_wrapper_v<U> || direct::is_present_v<U> ||
                         (direct::is_skip_v<U> &&
                          !direct::is_skip_deserialization_v<U>)) {
      using Inner = std::remove_cvref_t<direct::single_child_t<U>>;
      std::optional<Inner> inner;
      p = read_val_opt(p, _end, inner, _depth);
      if (!p) return nullptr;
      _slot.emplace(std::move(*inner));
      return p;
    } else if constexpr (direct::is_skip_v<U>) {
      p = skip_json_value_cold(p, _end, _depth);
      if (!p) return nullptr;
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        _slot.emplace();
#if RFL_HAS_EXCEPTIONS
      } catch (...) {
        return nullptr;
      }
#endif
      return p;
    } else if constexpr (rfl::internal::is_validator_v<U>) {
      using Inner = std::remove_cvref_t<typename U::ReflectionType>;
      if constexpr (requires(std::optional<U>& _s, Inner&& _v) {
                      U::emplace_validated_fast(_s, std::move(_v));
                    }) {
        if constexpr (!Reader::template has_custom_constructor<Inner> &&
                      !direct::has_effective_read_reflector_v<Inner> &&
                      (std::is_floating_point_v<Inner> ||
                       std::is_same_v<Inner, bool> ||
                       std::is_integral_v<Inner> ||
                       std::is_same_v<Inner, std::string>)) {
          Inner inner{};
          if constexpr (std::is_same_v<Inner, double>) {
            p = scan_f64_hot(p, _end, inner);
          } else if constexpr (std::is_floating_point_v<Inner>) {
            double d = 0.0;
            p = scan_f64_hot(p, _end, d);
            if (!p) [[unlikely]]
              return nullptr;
            inner = static_cast<Inner>(d);
          } else if constexpr (std::is_same_v<Inner, bool>) {
            p = scan_bool_fast(p, _end, inner);
          } else if constexpr (std::is_integral_v<Inner>) {
            p = read_val(p, _end, inner, _depth);
          } else {
            p = scan_string_into_fast(p, _end, inner);
          }
          if (!p) [[unlikely]]
            return nullptr;
          if (!U::emplace_validated_fast(_slot, std::move(inner))) [[unlikely]]
            return nullptr;
          return p;
        } else if constexpr (direct::is_default_init_safe<Inner>()) {
          Inner inner{};
          p = read_val_fresh(p, _end, inner, _depth);
          if (!p) [[unlikely]]
            return nullptr;
          if (!U::emplace_validated_fast(_slot, std::move(inner))) [[unlikely]]
            return nullptr;
          return p;
        } else {
          std::optional<Inner> inner;
          p = read_val_opt(p, _end, inner, _depth);
          if (!p) return nullptr;
          if (!U::emplace_validated_fast(_slot, std::move(*inner))) [[unlikely]]
            return nullptr;
          return p;
        }
      } else {
        std::optional<Inner> inner;
        p = read_val_opt(p, _end, inner, _depth);
        if (!p) return nullptr;
        auto res = U::from_value(std::move(*inner));
        if (!res) [[unlikely]]
          return nullptr;
        _slot.emplace(std::move(*res));
        return p;
      }
    } else if constexpr (direct::is_box_v<U> || direct::is_ref_v<U>) {
      using Inner = std::remove_cv_t<direct::single_child_t<U>>;
      if constexpr (rfl::atomic::is_atomic_v<Inner>) {
        return read_fallback_slice_opt(p, _end, _slot, _depth);
      } else {
        std::optional<Inner> inner;
        p = read_val_opt(p, _end, inner, _depth);
        if (!p) return nullptr;
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          _slot.emplace(U::make(std::move(*inner)));
#if RFL_HAS_EXCEPTIONS
        } catch (...) {
          return signal_direct_bailout();
        }
#endif
        return p;
      }
    } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
      using ReflT = std::remove_cvref_t<typename U::ReflectionType>;
      std::optional<ReflT> tmp;
      p = read_val_opt(p, _end, tmp, _depth);
      if (!p) return nullptr;
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        if constexpr (rfl::internal::HasFromReflectionMethod<U>) {
          auto converted = U::from_reflection(std::move(*tmp));
          if constexpr (direct::is_result_v<decltype(converted)>) {
            if (!converted) {
              record_definitive_error(std::move(converted).error());
              return nullptr;
            }
            _slot.emplace(std::move(*converted));
          } else {
            _slot.emplace(std::move(converted));
          }
        } else {
          _slot.emplace(U{std::move(*tmp)});
        }
#if RFL_HAS_EXCEPTIONS
      } catch (const std::exception& e) {
        record_definitive_error_msg(e.what());
        return nullptr;
      } catch (...) {
        record_definitive_error_msg(
            "Unknown exception while constructing reflected type.");
        return nullptr;
      }
#endif
      return p;
    } else if constexpr (direct::is_array_v<U> || direct::is_rfl_array_v<U>) {
      return read_array_impl<false, U>(p, _end, _slot, _depth);
    } else if constexpr (direct::is_pair_v<U> || direct::is_tuple_v<U>) {
      return read_tuple_impl<false, false, U>(p, _end, _slot, _depth);
    } else if constexpr (direct::is_rfl_tuple_v<U>) {
      return read_tuple_impl<false, true, U>(p, _end, _slot, _depth);
    } else if constexpr (direct::is_tagged_union_v<U>) {
      return read_tagged_union_impl<false, U>(p, _end, _slot, _depth);
    } else if constexpr (direct::is_variant_v<U>) {
      return read_variant_impl<false, false, U>(p, _end, _slot, _depth);
    } else if constexpr (direct::is_rfl_variant_v<U>) {
      return read_variant_impl<true, false, U>(p, _end, _slot, _depth);
    } else if constexpr (is_direct_struct_v<U, ProcessorsType>) {
      direct::ScopedDirectRawSlot<U> tmp;
      p = read_struct<false, U>(p, _end, tmp.raw, _depth);
      if (!p) return nullptr;
      _slot.emplace(std::move(*tmp));
      return p;
    } else {
      return read_fallback_slice_opt(p, _end, _slot, _depth);
    }
  }
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

  // --- Containers (RFL_NOINLINE prevents 2x Path A/B codegen blowup) ---

  template <class E, class A>
  RFL_NOINLINE static const char* read_vector(const char* p,
                                              const char* const _end,
                                              std::vector<E, A>& _vec,
                                              const int _depth) {
    if (p >= _end || *p != '[') [[unlikely]]
      return nullptr;
    if (_depth >= kMaxReadDepth) [[unlikely]]
      return signal_direct_depth_exceeded();
    _vec.clear();
    p = skip_ws_fast(p + 1, _end);
    if (p >= _end) [[unlikely]]
      return nullptr;
    if (*p == ']') return p + 1;

    if constexpr (is_direct_geojson_pair_v<E>) {
      return read_geojson_pair_vector(p, _end, _vec);
    }

    constexpr bool kCoreNeedExactReserve =
        !std::is_trivially_move_constructible_v<E> &&
        !std::is_same_v<E, Generic> && !rfl::internal::is_validator_v<E> &&
        !direct::is_wrapper_v<E> && !direct::is_skip_v<E> &&
        !rfl::internal::is_literal_v<E> &&
        (!std::is_nothrow_move_constructible_v<E> ||
         (!std::is_aggregate_v<E> && (rfl::internal::has_reflection_type_v<E> ||
                                      rfl::internal::has_read_reflector<E>)));
    constexpr bool kObserveMoves =
        DirectJsonLegacyHooks<>::template may_observe_moves_v<E,
                                                              ProcessorsType> ||
        kCoreNeedExactReserve;
    if constexpr (kObserveMoves || (!std::is_nothrow_move_constructible_v<E> &&
                                    !std::is_trivially_copyable_v<E>)) {
      if (kObserveMoves || _depth <= 3) {
        constexpr std::uint8_t kElemMask =
            direct_json_token_mask<E, ProcessorsType>();
        if ((leading_char_token_mask(*p) & kElemMask) == 0U) [[unlikely]] {
          return nullptr;
        }
        constexpr std::size_t kMaxReserveBytes =
            kObserveMoves ? (std::size_t{16U} << 20) : (std::size_t{4U} << 20);
        constexpr std::size_t kMaxCount = (kMaxReserveBytes / sizeof(E)) > 0U
                                              ? (kMaxReserveBytes / sizeof(E))
                                              : 1U;
        const std::size_t exact =
            count_json_array_elements(p, _end, kMaxCount, kElemMask);
        if constexpr (kObserveMoves) {
          if (exact == 0U) [[unlikely]]
            return nullptr;
        }
        // Guard `exact <= kMaxCount` so depth-cap sentinels (`kMaxCount + 1`)
        // never trigger multi-MiB amplification reserves on tiny nested inputs.
        if (exact > 0U && exact <= kMaxCount) {
#if RFL_HAS_EXCEPTIONS
          try {
#endif
            _vec.reserve(exact);
#if RFL_HAS_EXCEPTIONS
          } catch (...) {
            return signal_direct_bailout();
          }
#endif
        }
      }
    } else if constexpr (std::is_arithmetic_v<E> && sizeof(E) <= 8) {
      if (_vec.capacity() == 0) {
        const std::size_t rem = static_cast<std::size_t>(_end - p);
        std::size_t cap = 4U;
        if (rem >= 16U) {
          constexpr std::size_t kMaxScanBytes = 32768U;
          constexpr std::size_t kMaxElemCap = 4096U;
          const std::size_t scan_len =
              rem < kMaxScanBytes ? rem : kMaxScanBytes;
          const char* const rb =
              static_cast<const char*>(std::memchr(p, ']', scan_len));
          const std::size_t arr_bytes =
              rb ? static_cast<std::size_t>(rb - p) : scan_len;
          if (arr_bytes > 8U) {
            const std::size_t sample = arr_bytes < 128U ? arr_bytes : 128U;
            std::size_t commas = 0U;
            for (std::size_t k = 0; k < sample; ++k) commas += (p[k] == ',');
            if (commas > 0U) {
              std::size_t est = (arr_bytes * commas) / sample + 1U;
              if (rb) est += (est >> 3) + 8U;
              const std::size_t max_possible = (arr_bytes >> 1) + 1U;
              if (est > max_possible) est = max_possible;
              if (est > kMaxElemCap) est = kMaxElemCap;
              if (est > cap) cap = est;
            }
          }
        }
        _vec.reserve(cap);
      }
    } else if constexpr (sizeof(E) <= 8) {
      if (_vec.capacity() == 0) {
        const std::size_t cap = (static_cast<std::size_t>(_end - p) >= 32U &&
                                 std::memchr(p, ']', 32U) == nullptr)
                                    ? 32U
                                    : 4U;
        _vec.reserve(cap);
      }
    } else if constexpr (std::is_same_v<E, std::string>) {
      if (_vec.capacity() == 0) _vec.reserve(4U);
    }

    for (;;) {
      if constexpr (std::is_same_v<E, bool>) {
        bool bv = false;
        p = scan_bool_fast(p, _end, bv);
        if (!p) [[unlikely]]
          return nullptr;
        _vec.push_back(bv);
      } else if constexpr ((std::is_same_v<E, double> ||
                            std::is_same_v<E, float>) &&
                           !rfl::internal::has_read_reflector<E>) {
        double dv = 0.0;
        p = scan_f64_fast(p, _end, dv);
        if (!p) [[unlikely]]
          return nullptr;
        _vec.push_back(static_cast<E>(dv));
      } else if constexpr (std::is_integral_v<E> &&
                           !rfl::internal::decimal_int64_v<E, ProcessorsType> &&
                           !rfl::internal::has_read_reflector<E>) {
        E iv{};
        p = read_int_direct_inline(p, _end, iv);
        if (!p) [[unlikely]]
          return nullptr;
        _vec.push_back(iv);
      } else if constexpr (std::is_same_v<E, std::string> &&
                           !rfl::internal::has_read_reflector<std::string>) {
        auto& slot = _vec.emplace_back();
        p = scan_string_into_fast(p, _end, slot);
        if (!p) [[unlikely]]
          return nullptr;
      } else if constexpr (direct::is_default_init_safe<E>()) {
        auto& slot = _vec.emplace_back();
        p = read_val_fresh(p, _end, slot, _depth + 1);
        if (!p) [[unlikely]]
          return nullptr;
      } else {
        std::optional<E> slot;
        p = read_val_opt(p, _end, slot, _depth + 1);
        if (!p) [[unlikely]]
          return nullptr;
        _vec.push_back(std::move(*slot));
      }
      p = skip_ws_fast(p, _end);
      if (p < _end && *p == ',') [[likely]] {
        p = skip_ws_fast(p + 1, _end);
        continue;
      }
      if (p < _end && *p == ']') return p + 1;
      return nullptr;
    }
  }

  template <bool _is_set, class Container>
  RFL_NOINLINE static const char* read_generic_container(const char* p,
                                                         const char* const _end,
                                                         Container& _c,
                                                         const int _depth) {
    using E = typename Container::value_type;
    if (p >= _end || *p != '[') [[unlikely]]
      return nullptr;
    if (_depth >= kMaxReadDepth) [[unlikely]]
      return signal_direct_depth_exceeded();
    constexpr bool kStatefulAssoc = []() consteval {
      if constexpr (requires { typename Container::key_compare; }) {
        if constexpr (!std::is_empty_v<typename Container::key_compare>)
          return true;
      }
      if constexpr (requires { typename Container::hasher; }) {
        if constexpr (!std::is_empty_v<typename Container::hasher>) return true;
      }
      if constexpr (requires { typename Container::key_equal; }) {
        if constexpr (!std::is_empty_v<typename Container::key_equal>)
          return true;
      }
      return false;
    }();
    if constexpr (kStatefulAssoc) {
      _c = Container{};
    } else {
      _c.clear();
    }
    p = skip_ws_fast(p + 1, _end);
    if (p >= _end) [[unlikely]]
      return nullptr;
    if (*p == ']') return p + 1;
    for (;;) {
      if constexpr (direct::is_default_init_safe<E>()) {
        if constexpr (_is_set) {
          E slot{};
          p = read_val_fresh(p, _end, slot, _depth + 1);
          if (!p) [[unlikely]]
            return nullptr;
          _c.emplace(std::move(slot));
        } else {
          auto& slot = _c.emplace_back();
          p = read_val_fresh(p, _end, slot, _depth + 1);
          if (!p) [[unlikely]]
            return nullptr;
        }
      } else {
        std::optional<E> slot;
        p = read_val_opt(p, _end, slot, _depth + 1);
        if (!p) [[unlikely]]
          return nullptr;
        if constexpr (_is_set)
          _c.emplace(std::move(*slot));
        else
          _c.push_back(std::move(*slot));
      }
      p = skip_ws_fast(p, _end);
      if (p < _end && *p == ',') [[likely]] {
        p = skip_ws_fast(p + 1, _end);
        continue;
      }
      if (p < _end && *p == ']') return p + 1;
      return nullptr;
    }
  }

  template <bool _inplace, class ArrT>
  static const char* read_array_impl(
      const char* p, const char* const _end,
      std::conditional_t<_inplace, ArrT&, std::optional<ArrT>&> _out,
      const int _depth) {
    using InnerArr = typename decltype([]() {
      if constexpr (direct::is_rfl_array_v<ArrT>) {
        return std::type_identity<
            std::remove_cvref_t<decltype(std::declval<const ArrT&>().arr_)>>{};
      } else {
        return std::type_identity<ArrT>{};
      }
    }())::type;
    using E = std::remove_cv_t<typename InnerArr::value_type>;
    constexpr std::size_t kN = std::tuple_size_v<InnerArr>;
    if (p >= _end || *p != '[') [[unlikely]]
      return nullptr;
    if (_depth >= kMaxReadDepth) [[unlikely]]
      return signal_direct_depth_exceeded();
    p = skip_ws_fast(p + 1, _end);
    if constexpr (kN == 0U) {
      if (p >= _end || *p != ']') [[unlikely]]
        return nullptr;
      if constexpr (!_inplace) _out.emplace();
      return p + 1;
    } else {
      std::conditional_t<_inplace, int, std::array<std::optional<E>, kN>>
          elem_slots{};
      for (std::size_t i = 0U; i < kN; ++i) {
        if (i > 0U) {
          p = skip_ws_fast(p, _end);
          if (p >= _end || *p != ',') [[unlikely]]
            return nullptr;
          p = skip_ws_fast(p + 1, _end);
        }
        if constexpr (_inplace) {
          if constexpr (direct::is_rfl_array_v<ArrT>) {
            p = read_val(p, _end, _out.arr_[i], _depth + 1);
          } else {
            p = read_val(p, _end, _out[i], _depth + 1);
          }
        } else {
          p = read_val_opt(p, _end, elem_slots[i], _depth + 1);
        }
        if (!p) [[unlikely]]
          return nullptr;
      }
      p = skip_ws_fast(p, _end);
      if (p >= _end || *p != ']') [[unlikely]]
        return nullptr;
      if constexpr (!_inplace) {
        [&]<std::size_t... _is>(std::index_sequence<_is...>) {
          if constexpr (direct::is_rfl_array_v<ArrT>) {
            _out.emplace(InnerArr{std::move(*elem_slots[_is])...});
          } else {
            _out.emplace(ArrT{std::move(*elem_slots[_is])...});
          }
        }(std::make_index_sequence<kN>{});
      }
      return p + 1;
    }
  }

  template <bool _is_rfl, class Tup, std::size_t _from>
  static consteval bool tuple_tail_all_optional() noexcept {
    if constexpr (kAllRequired) {
      return false;
    } else {
      constexpr std::size_t kSize = direct::tuple_size_any_v<Tup>;
      return []<std::size_t... _is>(std::index_sequence<_is...>) consteval {
        auto elem_opt = []<std::size_t _idx>() consteval {
          if constexpr (_is_rfl) {
            return !parsing::is_required<
                std::remove_cvref_t<rfl::tuple_element_t<_idx, Tup>>, false>();
          } else {
            return !parsing::is_required<
                std::remove_cvref_t<std::tuple_element_t<_idx, Tup>>, false>();
          }
        };
        return (true && ... && elem_opt.template operator()<_from + _is>());
      }(std::make_index_sequence<kSize - _from>{});
    }
  }

  template <bool _inplace, bool _is_rfl, class Tup>
  static const char* read_tuple_impl(
      const char* p, const char* const _end,
      std::conditional_t<_inplace, Tup&, std::optional<Tup>&> _out,
      const int _depth) {
    constexpr std::size_t kSize = direct::tuple_size_any_v<Tup>;
    if (p >= _end || *p != '[') [[unlikely]]
      return nullptr;
    if (_depth >= kMaxReadDepth) [[unlikely]]
      return signal_direct_depth_exceeded();
    p = skip_ws_fast(p + 1, _end);
    if constexpr (kSize == 0U) {
      if (p >= _end || *p != ']') [[unlikely]]
        return nullptr;
      if constexpr (!_inplace) _out.emplace();
      return p + 1;
    } else {
      auto make_slots = [&]() {
        if constexpr (_inplace) {
          return 0;
        } else {
          return []<std::size_t... _is>(std::index_sequence<_is...>) {
            if constexpr (_is_rfl) {
              return std::tuple<std::optional<
                  std::remove_cvref_t<rfl::tuple_element_t<_is, Tup>>>...>{};
            } else {
              return std::tuple<std::optional<
                  std::remove_cvref_t<std::tuple_element_t<_is, Tup>>>...>{};
            }
          }(std::make_index_sequence<kSize>{});
        }
      };
      auto elem_slots = make_slots();

      auto fill_tail = [&]<std::size_t _from>() -> bool {
        return [&]<std::size_t... _is>(std::index_sequence<_is...>) {
          auto fill_one = [&]<std::size_t _j>() -> bool {
            if constexpr (_inplace) {
              auto& elem = [&]() -> auto& {
                if constexpr (_is_rfl)
                  return rfl::get<_j>(_out);
                else
                  return std::get<_j>(_out);
              }();
              using E = std::remove_cvref_t<decltype(elem)>;
              if constexpr (direct::is_optional_v<E> ||
                            direct::is_omittable_v<E> ||
                            direct::is_unique_ptr_v<E> ||
                            direct::is_shared_ptr_v<E>) {
                elem.reset();
                return true;
              } else if constexpr (std::is_default_constructible_v<E> &&
                                   std::is_move_assignable_v<E>) {
#if RFL_HAS_EXCEPTIONS
                try {
#endif
                  elem = E{};
                  return true;
#if RFL_HAS_EXCEPTIONS
                } catch (...) {
                  return false;
                }
#endif
              } else {
                return false;
              }
            } else {
              auto& s = std::get<_j>(elem_slots);
              using E =
                  typename std::remove_reference_t<decltype(s)>::value_type;
              if constexpr (std::is_default_constructible_v<E>) {
#if RFL_HAS_EXCEPTIONS
                try {
#endif
                  s.emplace();
                  return true;
#if RFL_HAS_EXCEPTIONS
                } catch (...) {
                  return false;
                }
#endif
              } else {
                return false;
              }
            }
          };
          return (true && ... && fill_one.template operator()<_from + _is>());
        }(std::make_index_sequence<kSize - _from>{});
      };

      auto commit_opt = [&]() {
        if constexpr (!_inplace) {
          [&]<std::size_t... _is>(std::index_sequence<_is...>) {
            _out.emplace(std::move(*std::get<_is>(elem_slots))...);
          }(std::make_index_sequence<kSize>{});
        }
      };

      if (p < _end && *p == ']') [[unlikely]] {
        if constexpr (tuple_tail_all_optional<_is_rfl, Tup, 0>()) {
          if (!fill_tail.template operator()<0>()) return nullptr;
          commit_opt();
          return p + 1;
        }
        return nullptr;
      }
      bool ok = true;
      bool early_done = false;
      auto read_elem = [&]<std::size_t _i>() {
        if (!ok || early_done) return;
        if constexpr (_i > 0U) {
          p = skip_ws_fast(p, _end);
          if (p >= _end || *p != ',') [[unlikely]] {
            if (p < _end && *p == ']') {
              if constexpr (tuple_tail_all_optional<_is_rfl, Tup, _i>()) {
                if (fill_tail.template operator()<_i>()) {
                  early_done = true;
                  ++p;
                  return;
                }
              }
            }
            ok = false;
            return;
          }
          p = skip_ws_fast(p + 1, _end);
        }
        if constexpr (_inplace) {
          if constexpr (_is_rfl) {
            p = read_val(p, _end, rfl::get<_i>(_out), _depth + 1);
          } else {
            p = read_val(p, _end, std::get<_i>(_out), _depth + 1);
          }
        } else {
          p = read_val_opt(p, _end, std::get<_i>(elem_slots), _depth + 1);
        }
        if (!p) [[unlikely]]
          ok = false;
      };
      [&]<std::size_t... _is>(std::index_sequence<_is...>) {
        (read_elem.template operator()<_is>(), ...);
      }(std::make_index_sequence<kSize>{});
      if (!ok) [[unlikely]]
        return nullptr;
      if (!early_done) {
        p = skip_ws_fast(p, _end);
        if (p >= _end || *p != ']') [[unlikely]]
          return nullptr;
        ++p;
      }
      commit_opt();
      return p;
    }
  }

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
  template <class MapT>
  RFL_NOINLINE static const char* read_string_map(const char* p,
                                                  const char* const _end,
                                                  MapT& _map,
                                                  const int _depth) {
    using RawV = typename MapT::mapped_type;
    using V = std::remove_cvref_t<RawV>;
    if (p >= _end || *p != '{') [[unlikely]]
      return nullptr;
    if (_depth >= kMaxReadDepth) [[unlikely]]
      return signal_direct_depth_exceeded();
    constexpr bool kStatefulAssoc = []() consteval {
      if constexpr (requires { typename MapT::key_compare; }) {
        if constexpr (!std::is_empty_v<typename MapT::key_compare>) return true;
      }
      if constexpr (requires { typename MapT::hasher; }) {
        if constexpr (!std::is_empty_v<typename MapT::hasher>) return true;
      }
      if constexpr (requires { typename MapT::key_equal; }) {
        if constexpr (!std::is_empty_v<typename MapT::key_equal>) return true;
      }
      return false;
    }();
    if constexpr (kStatefulAssoc) {
      _map = MapT{};
    } else {
      _map.clear();
    }
    p = skip_ws_fast(p + 1, _end);
    if (p >= _end) [[unlikely]]
      return nullptr;
    if (*p == '}') return p + 1;
    std::string key_scratch;
    for (;;) {
      std::string_view ksv;
      p = scan_string_view_or_unescape(p, _end, ksv, key_scratch);
      if (!p) [[unlikely]]
        return nullptr;
      p = skip_ws_fast(p, _end);
      if (p >= _end || *p != ':') [[unlikely]]
        return nullptr;
      p = skip_ws_fast(p + 1, _end);
      if constexpr (direct::direct_rfl_object<MapT>::value) {
        if constexpr (direct::is_default_init_safe<RawV>()) {
          _map.insert(std::as_const(ksv), V{});
          p = read_val_fresh(p, _end, _map.back_value(), _depth + 1);
          if (!p) [[unlikely]]
            return nullptr;
        } else {
          std::optional<V> val;
          p = read_val_opt(p, _end, val, _depth + 1);
          if (!p) [[unlikely]]
            return nullptr;
          _map.insert(std::as_const(ksv), std::move(*val));
        }
      } else {
        auto try_ins = [&](auto&&... _args) {
          if constexpr (direct::direct_std_map_str_any<MapT>::value) {
            const std::size_t prev_sz = _map.size();
            auto it = _map.try_emplace(_map.end(), std::string(ksv),
                                       std::forward<decltype(_args)>(_args)...);
            return std::pair{it, _map.size() != prev_sz};
          } else {
            return _map.try_emplace(std::string(ksv),
                                    std::forward<decltype(_args)>(_args)...);
          }
        };
        if constexpr (direct::is_default_init_safe<RawV>()) {
          auto [it, inserted] = try_ins();
          if (!inserted) [[unlikely]] {
            // First-key-wins parity with MapReader while still type-checking
            // the duplicate value without a full-document re-parse.
            V discarded{};
            p = read_val_fresh(p, _end, discarded, _depth + 1);
          } else {
            p = read_val_fresh(p, _end, it->second, _depth + 1);
          }
          if (!p) [[unlikely]]
            return nullptr;
        } else {
          std::optional<V> val;
          p = read_val_opt(p, _end, val, _depth + 1);
          if (!p) [[unlikely]]
            return nullptr;
          (void)try_ins(std::move(*val));
        }
      }
      p = skip_ws_fast(p, _end);
      if (p < _end && *p == ',') [[likely]] {
        p = skip_ws_fast(p + 1, _end);
        continue;
      }
      if (p < _end && *p == '}') return p + 1;
      return nullptr;
    }
  }
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

  // --- Struct Readers ---

  template <class S>
  struct StructMeta
      : direct::StructLayoutMeta<std::remove_cvref_t<S>, ProcessorsType> {
    using CleanS = std::remove_cvref_t<S>;
    using Base = direct::StructLayoutMeta<CleanS, ProcessorsType>;
    using KeyLookup =
        DirectStructKeyLookup<CleanS, typename Base::CasePipeline>;
    static constexpr bool kAllSimpleKeys = KeyLookup::kAllSimpleKeys;
    static constexpr bool kLeafStraightLine =
        direct_is_leaf_straight_line<typename Base::FlatList, Base::kN,
                                     kAllSimpleKeys, Base::kHasOptionalFields,
                                     Base::kPosExtra,
                                     Base::kSkipDeserMask.any()>();
  };

  using DirectFastErr = std::conditional_t<kNoExtraFields, DirectFastErrNoExtra,
                                           DirectFastErrBasic>;

  template <bool _inplace, class CleanS>
  static const char* read_struct_extra_cb(const std::string_view _ksv,
                                          const char* _p,
                                          const char* const _end,
                                          void* const _storage,
                                          const int _depth) {
    using M = StructMeta<CleanS>;
    using StorageT = std::conditional_t<
        _inplace, direct::DirectFieldPtrs<typename M::FlatList, false>,
        direct::DirectStructSlots<CleanS>>;
    constexpr auto kPos = static_cast<std::size_t>(M::kPosExtra);
    auto& storage = *static_cast<StorageT*>(_storage);
    auto& extra = [&]() -> auto& {
      if constexpr (_inplace)
        return direct::get_slot<kPos>(storage);
      else
        return *direct::get_slot<kPos>(storage);
    }();
    using RawExtraV = typename std::remove_cvref_t<decltype(extra)>::Type;
    using ExtraV = std::remove_cvref_t<RawExtraV>;
    if constexpr (_inplace && direct::is_default_init_safe<RawExtraV>()) {
      extra.insert(std::as_const(_ksv), ExtraV{});
      return read_val(_p, _end, extra.back_value(), _depth);
    } else {
      std::optional<ExtraV> ev;
      _p = read_val_opt(_p, _end, ev, _depth);
      if (!_p) [[unlikely]]
        return nullptr;
      extra.insert(std::as_const(_ksv), std::move(*ev));
      return _p;
    }
  }

  template <bool _inplace, class CleanS, std::size_t _k, class StorageT>
  RFL_ALWAYS_INLINE static const char* read_one_struct_field(
      const char* p, const char* const _end, StorageT& _storage,
      const int _depth) {
    using M = StructMeta<CleanS>;
    if constexpr (_k < M::kN && static_cast<int>(_k) != M::kPosExtra) {
      if constexpr (M::kMetaSkipReadMask.template test_c<_k>()) {
        return skip_json_value_fast(p, _end, _depth);
      } else if constexpr (_inplace) {
        return read_val(p, _end, direct::get_slot<_k>(_storage), _depth);
      } else {
        return read_val_opt(p, _end, direct::get_slot<_k>(_storage), _depth);
      }
    } else {
      return nullptr;
    }
  }

  template <bool _inplace, class CleanS, std::size_t _begin,
            std::size_t _end_idx>
  struct WideFieldDispatcher {
    template <class StorageT>
    static const char* run(const int _idx, const char* p,
                           const char* const _end, StorageT& _storage,
                           const int _depth) {
      constexpr std::size_t kSpan = _end_idx - _begin;
      if constexpr (kSpan > 16U) {
        constexpr std::size_t kMid = _begin + (kSpan / 2U);
        return (_idx < static_cast<int>(kMid))
                   ? WideFieldDispatcher<_inplace, CleanS, _begin, kMid>::run(
                         _idx, p, _end, _storage, _depth)
                   : WideFieldDispatcher<_inplace, CleanS, kMid, _end_idx>::run(
                         _idx, p, _end, _storage, _depth);
      } else {
        switch (_idx - static_cast<int>(_begin)) {
          case 0:
            return read_one_struct_field<_inplace, CleanS, _begin + 0U>(
                p, _end, _storage, _depth);
          case 1:
            return read_one_struct_field<_inplace, CleanS, _begin + 1U>(
                p, _end, _storage, _depth);
          case 2:
            return read_one_struct_field<_inplace, CleanS, _begin + 2U>(
                p, _end, _storage, _depth);
          case 3:
            return read_one_struct_field<_inplace, CleanS, _begin + 3U>(
                p, _end, _storage, _depth);
          case 4:
            return read_one_struct_field<_inplace, CleanS, _begin + 4U>(
                p, _end, _storage, _depth);
          case 5:
            return read_one_struct_field<_inplace, CleanS, _begin + 5U>(
                p, _end, _storage, _depth);
          case 6:
            return read_one_struct_field<_inplace, CleanS, _begin + 6U>(
                p, _end, _storage, _depth);
          case 7:
            return read_one_struct_field<_inplace, CleanS, _begin + 7U>(
                p, _end, _storage, _depth);
          case 8:
            return read_one_struct_field<_inplace, CleanS, _begin + 8U>(
                p, _end, _storage, _depth);
          case 9:
            return read_one_struct_field<_inplace, CleanS, _begin + 9U>(
                p, _end, _storage, _depth);
          case 10:
            return read_one_struct_field<_inplace, CleanS, _begin + 10U>(
                p, _end, _storage, _depth);
          case 11:
            return read_one_struct_field<_inplace, CleanS, _begin + 11U>(
                p, _end, _storage, _depth);
          case 12:
            return read_one_struct_field<_inplace, CleanS, _begin + 12U>(
                p, _end, _storage, _depth);
          case 13:
            return read_one_struct_field<_inplace, CleanS, _begin + 13U>(
                p, _end, _storage, _depth);
          case 14:
            return read_one_struct_field<_inplace, CleanS, _begin + 14U>(
                p, _end, _storage, _depth);
          case 15:
            return read_one_struct_field<_inplace, CleanS, _begin + 15U>(
                p, _end, _storage, _depth);
          default:
            return nullptr;
        }
      }
    }
  };

  template <bool _inplace, class CleanS>
  static consteval DirectReadExtraFn struct_extra_cb_or_null() noexcept {
    if constexpr (StructMeta<CleanS>::kPosExtra >= 0) {
      return &read_struct_extra_cb<_inplace, CleanS>;
    } else {
      return nullptr;
    }
  }

  // Class-scope slow-key descriptor (avoids long function-local mangled names,
  // deduplicates `_inplace = true/false` whenever `kPosExtra < 0`, and leaves
  // `packed_names`/`hash_table` null so callers pass typed pointers with 0 PIE
  // relocations).
  template <class CleanS, bool _slot_extra>
  struct StructSlowDescHolder {
    using M = StructMeta<CleanS>;
    static constexpr std::uint8_t kSlowFlags =
        (kNoExtraFields ? kDirectSlowNoExtraFields : 0U) |
        (kFailFast ? kDirectSlowFailFast : 0U);
    static consteval DirectStructSlowDesc make_desc() noexcept {
      using KL = typename M::KeyLookup;
      return DirectStructSlowDesc{
          rfl::internal::direct::StructKeyMatchDesc{
              nullptr,
              nullptr,
              static_cast<std::uint16_t>(M::kN),
              static_cast<std::uint16_t>(KL::kUseHashTable ? KL::kTableMask
                                                           : 0U),
              static_cast<std::int16_t>(M::kPosExtra),
              KL::kUseWordHash,
          },
          struct_extra_cb_or_null<!_slot_extra, CleanS>(),
          kSlowFlags,
      };
    }
    static constexpr DirectStructSlowDesc kDesc = make_desc();
  };

  template <bool _inplace, class CleanS, std::size_t _i>
  static consteval std::string_view table_single_literal_name() noexcept {
    if constexpr (!_inplace) {
      return {};
    } else {
      using M = StructMeta<CleanS>;
      if constexpr (M::kMetaSkipReadMask.template test_c<_i>()) {
        return {};
      } else {
        using RawF = direct_json_nth_member_t<typename M::FlatList, _i>;
        using P = direct_json_peel_inplace_field_t<RawF>;
        if constexpr (!std::is_const_v<P> && !std::is_volatile_v<P> &&
                      !Reader::template has_custom_constructor<P> &&
                      !direct::has_effective_read_reflector_v<P> &&
                      direct::single_literal_info<P>::is_single_literal) {
          constexpr std::string_view kName =
              direct::single_literal_info<P>::kName.string_view();
          if constexpr (is_simple_json_key(kName) && kName.size() + 2U <= 255U) {
            return kName;
          } else {
            return {};
          }
        } else {
          return {};
        }
      }
    }
  }

  template <bool _inplace, class CleanS, std::size_t _i, std::uint16_t _lit_off,
            std::uint8_t _lit_len>
  static consteval DirectJsonReadFieldDesc make_read_field_desc() noexcept {
    using M = StructMeta<CleanS>;
    using KL = typename M::KeyLookup;
    using RawF = direct_json_nth_member_t<typename M::FlatList, _i>;
    const std::uint16_t key_off =
        KL::kUseCursorTable ? KL::kMeta.off[_i] : std::uint16_t{0};
    const std::uint16_t key_len =
        KL::kUseCursorTable ? KL::kMeta.len[_i] : std::uint16_t{0};

    if constexpr (M::kMetaSkipReadMask.template test_c<_i>()) {
      return DirectJsonReadFieldDesc{
          nullptr, key_off, key_len, DirectJsonFieldKind::Skip, 0U, 0U};
    } else if constexpr (_inplace) {
      if constexpr (_lit_len != 0U) {
        return DirectJsonReadFieldDesc{nullptr,
                                       key_off,
                                       key_len,
                                       DirectJsonFieldKind::SingleLiteral,
                                       _lit_len,
                                       _lit_off};
      } else {
        using P = direct_json_peel_inplace_field_t<RawF>;
        constexpr auto kBase =
            direct_json_table_prim_base_kind<P, true, ProcessorsType>();
        if constexpr (kBase != DirectJsonFieldKind::Custom) {
          return make_json_prim_field_desc(
              key_off, key_len, DirectJsonFieldKind::ModeInPlace, kBase);
        } else if constexpr (!std::is_const_v<P> && !std::is_volatile_v<P> &&
                             !Reader::template has_custom_constructor<P> &&
                             !direct::has_effective_read_reflector_v<P>) {
          if constexpr (direct::is_optional_v<P>) {
            constexpr auto kOptBase =
                direct_json_table_prim_base_kind<typename P::value_type, false,
                                                 ProcessorsType>();
            if constexpr (kOptBase != DirectJsonFieldKind::Custom) {
              return make_json_prim_field_desc(
                  key_off, key_len, DirectJsonFieldKind::ModeOpt, kOptBase);
            }
          } else if constexpr (direct_json_is_table_omittable_prim<P>()) {
            constexpr auto kOmitBase =
                direct_json_table_prim_base_kind<typename P::Type, false,
                                                 ProcessorsType>();
            if constexpr (kOmitBase == DirectJsonFieldKind::Custom) {
              // The inplace table stores a pointer to the optional slot.
              return DirectJsonReadFieldDesc{
                  &tbl_read_opt<ProcessorsType, typename P::Type>,
                  key_off,
                  key_len,
                  DirectJsonFieldKind::Custom,
                  0U,
                  0U};
            } else {
              return make_json_prim_field_desc(
                  key_off, key_len, DirectJsonFieldKind::ModeSlot, kOmitBase);
            }
          }
          using FieldProc =
              direct_json_table_field_processors_t<P, ProcessorsType>;
          return DirectJsonReadFieldDesc{&tbl_read_val<FieldProc, P>,
                                         key_off,
                                         key_len,
                                         DirectJsonFieldKind::Custom,
                                         0U,
                                         0U};
        } else {
          using FieldProc =
              direct_json_table_field_processors_t<P, ProcessorsType>;
          return DirectJsonReadFieldDesc{&tbl_read_val<FieldProc, P>,
                                         key_off,
                                         key_len,
                                         DirectJsonFieldKind::Custom,
                                         0U,
                                         0U};
        }
      }
    } else {
      using U = std::remove_cvref_t<RawF>;
      constexpr auto kBase =
          direct_json_table_prim_base_kind<U, false, ProcessorsType>();
      if constexpr (kBase != DirectJsonFieldKind::Custom) {
        return make_json_prim_field_desc(
            key_off, key_len, DirectJsonFieldKind::ModeSlot, kBase);
      } else if constexpr (!Reader::template has_custom_constructor<U> &&
                           !direct::has_effective_read_reflector_v<U> &&
                           direct::is_optional_v<U>) {
        constexpr auto kOptBase =
            direct_json_table_prim_base_kind<typename U::value_type, false,
                                             ProcessorsType>();
        if constexpr (kOptBase != DirectJsonFieldKind::Custom) {
          return make_json_prim_field_desc(
              key_off, key_len, DirectJsonFieldKind::ModeSlotOpt, kOptBase);
        } else {
          using FieldProc =
              direct_json_table_field_processors_t<U, ProcessorsType>;
          return DirectJsonReadFieldDesc{&tbl_read_opt<FieldProc, U>,
                                         key_off,
                                         key_len,
                                         DirectJsonFieldKind::Custom,
                                         0U,
                                         0U};
        }
      } else {
        using FieldProc =
            direct_json_table_field_processors_t<U, ProcessorsType>;
        return DirectJsonReadFieldDesc{&tbl_read_opt<FieldProc, U>,
                                       key_off,
                                       key_len,
                                       DirectJsonFieldKind::Custom,
                                       0U,
                                       0U};
      }
    }
  }

  template <bool _inplace, class CleanS, std::size_t _kBlobBytes,
            const auto& _lit_layout, std::size_t... _is>
  static consteval DirectJsonReadPlanStorage<sizeof...(_is), _kBlobBytes>
  make_read_plan_storage(std::index_sequence<_is...>) noexcept {
    using M = StructMeta<CleanS>;
    using KL = typename M::KeyLookup;
    constexpr bool kEmbedNames =
        KL::kUseCursorTable && !KL::kSkipDeserMask.any();
    constexpr std::uint8_t kSlowFlags =
        (kNoExtraFields ? kDirectSlowNoExtraFields : 0U) |
        (kFailFast ? kDirectSlowFailFast : 0U);
    constexpr std::uint8_t kPlanFlags =
        (KL::kUseCursorTable ? kDirectPlanUseCursor : 0U) |
        (M::kHasOptionalFields ? kDirectPlanHasOptional : 0U) |
        (kNoExtraFields ? kDirectPlanNoExtraFields : 0U) |
        (kFailFast ? kDirectPlanFailFast : 0U) |
        (kEmbedNames ? kDirectPlanEmbedNames : 0U);
    constexpr rfl::internal::direct::StructKeyMatchDesc kPlanKeyMatch{
        kEmbedNames
            ? nullptr
            : rfl::internal::DirectPackedFieldNames<typename M::Names>::kData
                  .raw(),
        KL::kUseHashTable ? KL::kHashTable.data() : nullptr,
        static_cast<std::uint16_t>(sizeof...(_is)),
        static_cast<std::uint16_t>(KL::kUseHashTable ? KL::kTableMask : 0U),
        static_cast<std::int16_t>(M::kPosExtra),
        KL::kUseWordHash,
    };
    DirectJsonReadPlanStorage<sizeof...(_is), _kBlobBytes> out{
        DirectJsonReadStructPlan{
            DirectStructSlowDesc{
                kPlanKeyMatch,
                nullptr,
                kSlowFlags,
            },
            M::kRequiredMask.lo_word(),
            static_cast<std::uint16_t>(sizeof...(_is)),
            kPlanFlags,
            {},
        },
        {make_read_field_desc<_inplace, CleanS, _is, _lit_layout.off[_is],
                              _lit_layout.len[_is]>()...},
        {},
    };
    std::size_t pos = 0;
    if constexpr (KL::kUseCursorTable) {
      for (std::size_t i = 0; i < sizeof...(_is); ++i) {
        if (KL::kMeta.len[i] == 0U) continue;
        out.key_blob[pos++] = '"';
        for (const char c : M::Names::names_[i]) out.key_blob[pos++] = c;
        out.key_blob[pos++] = '"';
        out.key_blob[pos++] = ':';
      }
    }
    if constexpr (_inplace) {
      auto write_lit = [&]<std::size_t _i>() consteval {
        if constexpr (_lit_layout.len[_i] != 0U) {
          constexpr std::string_view sv =
              table_single_literal_name<_inplace, CleanS, _i>();
          std::size_t lpos = _lit_layout.off[_i];
          out.key_blob[lpos++] = '"';
          for (const char c : sv) out.key_blob[lpos++] = c;
          out.key_blob[lpos++] = '"';
        }
      };
      (write_lit.template operator()<_is>(), ...);
    }
    return out;
  }

  // Single packed constinit COMDAT plan bundle per struct (zero `_ZGV` init
  // guards under Clang and GCC; replaces separate slow_desc/kKeyColon/kFields/
  // kPlan symbols with one contiguous `.data.rel.ro` object).
  template <class CleanS, bool _inplace>
  struct ReadPlan {
    using M = StructMeta<CleanS>;
    using KL = typename M::KeyLookup;
    static constexpr std::size_t kN = M::kN;
    struct LitLayout {
      std::array<std::uint16_t, kN> off{};
      std::array<std::uint8_t, kN> len{};
      std::size_t total_bytes = 0U;
    };
    static constexpr std::size_t kKeyBytes =
        KL::kUseCursorTable ? KL::kKeyColonTotalBytes : 0U;
    static constexpr LitLayout kLitLayout = []() consteval {
      LitLayout out{};
      if constexpr (_inplace) {
        std::size_t cur = kKeyBytes;
        [&]<std::size_t... _is>(std::index_sequence<_is...>) consteval {
          auto add_one = [&]<std::size_t _i>() consteval {
            constexpr std::string_view sv =
                table_single_literal_name<_inplace, CleanS, _i>();
            if constexpr (!sv.empty()) {
              const std::size_t qlen = sv.size() + 2U;
              if (cur <= 65535U && cur + qlen <= 65535U) {
                out.off[_i] = static_cast<std::uint16_t>(cur);
                out.len[_i] = static_cast<std::uint8_t>(qlen);
                cur += qlen;
              }
            }
          };
          (add_one.template operator()<_is>(), ...);
        }(std::make_index_sequence<kN>{});
        out.total_bytes = cur - kKeyBytes;
      }
      return out;
    }();
    static constexpr std::size_t kBlobBytes =
        (kKeyBytes + kLitLayout.total_bytes > 0U)
            ? (kKeyBytes + kLitLayout.total_bytes + 8U)
            : 1U;
    static constexpr DirectJsonReadPlanStorage<kN, kBlobBytes> kData =
        make_read_plan_storage<_inplace, CleanS, kBlobBytes, kLitLayout>(
            std::make_index_sequence<kN>{});
  };

  /// Unified struct field parser (handles both `_inplace == true` into `S&`
  /// and `_inplace == false` into `DirectRawSlot<S>&` without default-init).
  /// Passes target as `void*` so dependent `std::conditional_t<...>` does not
  /// bloat every mangled symbol in `.strtab` / `.shstrtab`.
  /// Starts at `p` right after `{` (ws skipped).
  template <bool _inplace, class S>
  RFL_NOINLINE static const char* read_struct_fields(
      const char* p, const char* const _end, void* const _target_raw,
      const int _depth, const std::string_view* const _ignore_key = nullptr,
      DirectFastErrBasic* const _fast_err_out = nullptr,
      const bool _fresh_default = false) {
    using CleanS = std::remove_cvref_t<S>;
    auto get_target = [&]() -> decltype(auto) {
      if constexpr (_inplace) {
        return *static_cast<CleanS*>(_target_raw);
      } else {
        return direct::DirectRawSlotRef<CleanS>{
            *static_cast<direct::DirectRawSlotBase*>(_target_raw)};
      }
    };
    decltype(auto) _target = get_target();
    using M = StructMeta<CleanS>;
    constexpr std::size_t kN = M::kN;
    using MaskT = typename M::MaskT;

    constexpr bool kHasConstField =
        direct::flat_list_member_checks<typename M::FlatList>::has_const_field;
    if constexpr (!_inplace && (M::kDefaultIfMissing || M::kHasDefaultVal) &&
                  !kHasConstField) {
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        _target.emplace();
#if RFL_HAS_EXCEPTIONS
      } catch (...) {
        return nullptr;
      }
#endif
      struct UnwindResetGuard {
        direct::DirectRawSlotRef<CleanS>& target_ref;
        bool active = true;
        ~UnwindResetGuard() noexcept {
          if (active) target_ref.reset();
        }
      } reset_guard{_target};
      p = read_struct_fields<true, CleanS>(
          p, _end, static_cast<void*>(std::addressof(*_target)), _depth,
          _ignore_key, _fast_err_out, /*_fresh_default=*/true);
      if (!p) [[unlikely]] {
        return nullptr;
      }
      reset_guard.active = false;
      return p;
    } else if constexpr (kN >= 4U && kN <= 64U && M::kPosExtra < 0 &&
                         !(!_inplace &&
                           (M::kDefaultIfMissing || M::kHasDefaultVal) &&
                           kHasConstField)) {
      const void* const plan = &ReadPlan<CleanS, _inplace>::kData;
      auto has_deferred_err = [&]() noexcept -> bool {
        if (!_fast_err_out) return false;
        if (_fast_err_out->missing_mask != 0ULL) return true;
        if constexpr (kNoExtraFields) {
          if (static_cast<DirectFastErrNoExtra*>(_fast_err_out)->has_unused_key)
            return true;
        }
        return false;
      };
      if constexpr (_inplace) {
        DirectJsonTableReadResult res{};
        if constexpr (M::kLeafStraightLine) {
          if (p >= _end) [[unlikely]] {
            return nullptr;
          }
          if (*p == '}') {
            void* field_ptrs[kN];
            std::size_t pos = 0;
            fill_direct_json_table_inplace_ptrs(_target, field_ptrs, pos);
            const DirectJsonTableExt ext{_ignore_key, 0ULL, 0U, true, true};
            res = read_json_struct_table_ext(p + 1, _end, plan, field_ptrs,
                                             _depth, _fast_err_out, &ext);
          } else {
            MaskT seen{};
            bool finished_obj = false;
            std::size_t next_idx = 0;
            p = read_leaf_struct_seq<DirectJsonReader, CleanS>(
                p, _end, _target, seen, next_idx, finished_obj, _depth);
            if (!p) [[unlikely]] {
              return nullptr;
            }
            if (finished_obj && next_idx == kN) [[likely]] {
              return p;
            }
            void* field_ptrs[kN];
            std::size_t pos = 0;
            fill_direct_json_table_inplace_ptrs(_target, field_ptrs, pos);
            const DirectJsonTableExt ext{_ignore_key, seen.lo_word(), next_idx,
                                         true, finished_obj};
            res = read_json_struct_table_ext(p, _end, plan, field_ptrs, _depth,
                                             _fast_err_out, &ext);
          }
        } else {
          void* field_ptrs[kN];
          std::size_t pos = 0;
          fill_direct_json_table_inplace_ptrs(_target, field_ptrs, pos);
          if (_ignore_key) [[unlikely]] {
            const DirectJsonTableExt ext{_ignore_key, 0ULL, 0U, false, false};
            res = read_json_struct_table_ext(p, _end, plan, field_ptrs, _depth,
                                             _fast_err_out, &ext);
          } else {
            res = read_json_struct_table(p, _end, plan, field_ptrs, _depth,
                                         _fast_err_out);
          }
        }
        if (!res.p || has_deferred_err()) [[unlikely]] {
          return res.p;
        }
        if constexpr (!M::kDefaultIfMissing && !M::kHasDefaultVal &&
                      M::kResettableMask.any()) {
          if (!_fresh_default) {
            const std::uint64_t unseen_reset =
                M::kResettableMask.lo_word() & ~res.seen_mask;
            if (unseen_reset != 0ULL) {
              MaskT m{};
              m.w[0] = unseen_reset;
              direct::reset_unseen_fields_by_struct_cold<CleanS>(_target, m);
            }
          }
        }
        if constexpr (M::kDefaultIfMissing || M::kHasDefaultVal) {
          if (!_fresh_default && _depth > 1) {
            const std::uint64_t unseen =
                M::kNonExtraMask.lo_word() & ~res.seen_mask;
            if (unseen != 0ULL) [[unlikely]] {
              MaskT m{};
              m.w[0] = unseen;
              if (!direct::restore_nested_defaults_cold<false, CleanS,
                                                        ProcessorsType>(_target,
                                                                        m)) {
                return nullptr;
              }
            }
          }
        }
        return res.p;
      } else {
        direct::DirectStructSlots<CleanS> storage{};
        void* field_ptrs[kN];
        [&]<std::size_t... _is>(std::index_sequence<_is...>) noexcept {
          ((field_ptrs[_is] = static_cast<void*>(
                std::addressof(direct::get_slot<_is>(storage)))),
           ...);
        }(std::make_index_sequence<kN>{});
        DirectJsonTableReadResult res{};
        if (_ignore_key) [[unlikely]] {
          const DirectJsonTableExt ext{_ignore_key, 0ULL, 0U, false, false};
          res = read_json_struct_table_ext(p, _end, plan, field_ptrs, _depth,
                                           _fast_err_out, &ext);
        } else {
          res = read_json_struct_table(p, _end, plan, field_ptrs, _depth,
                                       _fast_err_out);
        }
        if (!res.p || has_deferred_err()) [[unlikely]] {
          return res.p;
        }
        constexpr std::uint64_t kFillNeededMask = []() consteval {
          std::uint64_t mask = 0ULL;
          [&]<class... Fs, std::size_t... _is>(
              rfl::internal::MemberTypeList<Fs...>,
              std::index_sequence<_is...>) consteval {
            auto mark = [&]<class F, std::size_t _i>() consteval {
              using U = std::remove_cvref_t<F>;
              if constexpr (static_cast<int>(_i) != M::kPosExtra &&
                            (!M::kRequiredMask.template test_c<_i>() ||
                             M::kMetaSkipReadMask.template test_c<_i>())) {
                if constexpr (!(direct::is_optional_v<U> ||
                                direct::is_omittable_v<U>)) {
                  mask |= (std::uint64_t{1} << _i);
                }
              }
            };
            (mark.template operator()<Fs, _is>(), ...);
          }(typename M::FlatList{}, std::make_index_sequence<kN>{});
          return mask;
        }();
        if constexpr (kFillNeededMask != 0ULL) {
          if ((kFillNeededMask & ~res.seen_mask) != 0ULL ||
              M::kMetaSkipReadMask.any()) {
            if (!direct::fill_unseen_slots_by_struct_cold<CleanS>(storage))
                [[unlikely]] {
              return nullptr;
            }
          }
        }
        direct::emplace_reconstructed_from_slots<CleanS, true>(_target,
                                                               storage);
        return res.p;
      }
    } else {
      if (p >= _end) [[unlikely]] {
        return nullptr;
      }
      MaskT seen{};
      bool finished_obj = false;
      std::size_t next_idx = 0;
      if (*p == '}') {
        ++p;
        finished_obj = true;
      } else if constexpr (_inplace && M::kLeafStraightLine) {
        p = read_leaf_struct_seq<DirectJsonReader, CleanS>(
            p, _end, _target, seen, next_idx, finished_obj, _depth);
        if (!p) [[unlikely]] {
          return nullptr;
        }
        if (finished_obj && next_idx == M::kN) [[likely]] {
          return p;
        }
      }
      auto make_storage = [&]() {
        if constexpr (_inplace)
          return direct::tie_flattened_fields(_target);
        else
          return direct::DirectStructSlots<CleanS>{};
      };
      auto storage = make_storage();
      if constexpr (_inplace && M::kPosExtra >= 0) {
        if constexpr (M::kDefaultIfMissing || M::kHasDefaultVal) {
          if (!_fresh_default) {
            if (!direct::restore_nested_defaults_cold<true, CleanS,
                                                      ProcessorsType>(
                    _target)) {
              return nullptr;
            }
          }
        } else {
          auto& ex =
              direct::get_slot<static_cast<std::size_t>(M::kPosExtra)>(storage);
          if (!ex.empty()) [[unlikely]] {
            ex = std::remove_cvref_t<decltype(ex)>{};
          }
        }
      } else if constexpr (!_inplace && M::kPosExtra >= 0) {
        direct::get_slot<static_cast<std::size_t>(M::kPosExtra)>(storage)
            .emplace();
      }

      if (!finished_obj) {
        using KL = typename M::KeyLookup;
        const auto& slow_desc =
            StructSlowDescHolder<CleanS, (M::kPosExtra >= 0 && !_inplace)>::
                kDesc;
        bool ignored_key_seen = false;
        for (;;) {
          int idx = -1;
          if constexpr (KL::kUseCursorTable) {
            while (next_idx < kN && KL::kKeyColon.len[next_idx] == 0U) {
              ++next_idx;
            }
            if (next_idx < kN) {
              const std::size_t cand = next_idx;
              const std::size_t klen = KL::kKeyColon.len[cand];
              if (static_cast<std::size_t>(_end - p) >= klen &&
                  !seen.test(cand) &&
                  direct::fast_key_colon_eq<KL::kMinKeyColonLen,
                                            KL::kMaxKeyColonLen>(
                      p, KL::kKeyColon.buf.data() + KL::kKeyColon.off[cand],
                      klen)) [[likely]] {
                idx = static_cast<int>(cand);
                p = skip_ws_fast(p + klen, _end);
                next_idx = cand + 1U;
              } else if constexpr (M::kHasOptionalFields) {
                const std::size_t skip_cand = cand + 1U;
                if (skip_cand < kN && KL::kKeyColon.len[skip_cand] != 0U &&
                    !seen.test(skip_cand) && !M::kRequiredMask.test(cand)) {
                  const std::size_t sklen = KL::kKeyColon.len[skip_cand];
                  if (static_cast<std::size_t>(_end - p) >= sklen &&
                      direct::fast_key_colon_eq<KL::kMinKeyColonLen,
                                                KL::kMaxKeyColonLen>(
                          p,
                          KL::kKeyColon.buf.data() +
                              KL::kKeyColon.off[skip_cand],
                          sklen)) {
                    idx = static_cast<int>(skip_cand);
                    p = skip_ws_fast(p + sklen, _end);
                    next_idx = skip_cand + 1U;
                  }
                }
              }
            }
          }

          if (idx < 0) [[unlikely]] {
            std::uint64_t seen_hi = 0ULL;
            if constexpr (MaskT::kWords > 1U) {
              seen_hi = seen.w[1];
            }
            DirectFastErrNoExtra* no_extra_out = nullptr;
            if constexpr (kNoExtraFields) {
              no_extra_out = static_cast<DirectFastErrNoExtra*>(_fast_err_out);
            }
            DirectStructSlowArgs slow_args{
                M::kPosExtra >= 0 ? static_cast<void*>(&storage) : nullptr,
                seen.w[0],
                seen_hi,
                _ignore_key,
                no_extra_out,
                _depth,
                ignored_key_seen,
            };
            const auto res = resolve_struct_key_slow(
                slow_desc,
                rfl::internal::DirectPackedFieldNames<typename M::Names>::kData
                    .raw(),
                KL::kUseHashTable ? KL::kHashTable.data() : nullptr, p, _end,
                slow_args);
            ignored_key_seen = slow_args.ignored_key_seen;
            p = res.p;
            if (res.idx < 0) {
              if (res.idx == -1) break;
              if (res.idx == -3) return p;
              return nullptr;
            }
            idx = res.idx;
            if constexpr (KL::kUseCursorTable) {
              next_idx = static_cast<std::size_t>(idx) + 1U;
            }
          }

          const auto uidx = static_cast<std::size_t>(idx);
          seen.set(uidx);
          if constexpr (kN == 1U) {
            p = (idx == 0) ? read_one_struct_field<_inplace, CleanS, 0U>(
                                 p, _end, storage, _depth)
                           : nullptr;
          } else if constexpr (kN <= 4U) {
            switch (idx) {
              case 0:
                p = read_one_struct_field<_inplace, CleanS, 0U>(p, _end,
                                                                storage, _depth);
                break;
              case 1:
                p = read_one_struct_field<_inplace, CleanS, 1U>(p, _end,
                                                                storage, _depth);
                break;
              case 2:
                p = read_one_struct_field<_inplace, CleanS, 2U>(p, _end,
                                                                storage, _depth);
                break;
              case 3:
                p = read_one_struct_field<_inplace, CleanS, 3U>(p, _end,
                                                                storage, _depth);
                break;
              default:
                p = nullptr;
                break;
            }
          } else if constexpr (kN <= 8U) {
            switch (idx) {
              case 0:
                p = read_one_struct_field<_inplace, CleanS, 0U>(p, _end,
                                                                storage, _depth);
                break;
              case 1:
                p = read_one_struct_field<_inplace, CleanS, 1U>(p, _end,
                                                                storage, _depth);
                break;
              case 2:
                p = read_one_struct_field<_inplace, CleanS, 2U>(p, _end,
                                                                storage, _depth);
                break;
              case 3:
                p = read_one_struct_field<_inplace, CleanS, 3U>(p, _end,
                                                                storage, _depth);
                break;
              case 4:
                p = read_one_struct_field<_inplace, CleanS, 4U>(p, _end,
                                                                storage, _depth);
                break;
              case 5:
                p = read_one_struct_field<_inplace, CleanS, 5U>(p, _end,
                                                                storage, _depth);
                break;
              case 6:
                p = read_one_struct_field<_inplace, CleanS, 6U>(p, _end,
                                                                storage, _depth);
                break;
              case 7:
                p = read_one_struct_field<_inplace, CleanS, 7U>(p, _end,
                                                                storage, _depth);
                break;
              default:
                p = nullptr;
                break;
            }
          } else if constexpr (kN <= 16U) {
            switch (idx) {
              case 0:
                p = read_one_struct_field<_inplace, CleanS, 0U>(p, _end,
                                                                storage, _depth);
                break;
              case 1:
                p = read_one_struct_field<_inplace, CleanS, 1U>(p, _end,
                                                                storage, _depth);
                break;
              case 2:
                p = read_one_struct_field<_inplace, CleanS, 2U>(p, _end,
                                                                storage, _depth);
                break;
              case 3:
                p = read_one_struct_field<_inplace, CleanS, 3U>(p, _end,
                                                                storage, _depth);
                break;
              case 4:
                p = read_one_struct_field<_inplace, CleanS, 4U>(p, _end,
                                                                storage, _depth);
                break;
              case 5:
                p = read_one_struct_field<_inplace, CleanS, 5U>(p, _end,
                                                                storage, _depth);
                break;
              case 6:
                p = read_one_struct_field<_inplace, CleanS, 6U>(p, _end,
                                                                storage, _depth);
                break;
              case 7:
                p = read_one_struct_field<_inplace, CleanS, 7U>(p, _end,
                                                                storage, _depth);
                break;
              case 8:
                p = read_one_struct_field<_inplace, CleanS, 8U>(p, _end,
                                                                storage, _depth);
                break;
              case 9:
                p = read_one_struct_field<_inplace, CleanS, 9U>(p, _end,
                                                                storage, _depth);
                break;
              case 10:
                p = read_one_struct_field<_inplace, CleanS, 10U>(p, _end,
                                                                 storage, _depth);
                break;
              case 11:
                p = read_one_struct_field<_inplace, CleanS, 11U>(p, _end,
                                                                 storage, _depth);
                break;
              case 12:
                p = read_one_struct_field<_inplace, CleanS, 12U>(p, _end,
                                                                 storage, _depth);
                break;
              case 13:
                p = read_one_struct_field<_inplace, CleanS, 13U>(p, _end,
                                                                 storage, _depth);
                break;
              case 14:
                p = read_one_struct_field<_inplace, CleanS, 14U>(p, _end,
                                                                 storage, _depth);
                break;
              case 15:
                p = read_one_struct_field<_inplace, CleanS, 15U>(p, _end,
                                                                 storage, _depth);
                break;
              default:
                p = nullptr;
                break;
            }
          } else {
            p = WideFieldDispatcher<_inplace, CleanS, 0U, kN>::run(
                idx, p, _end, storage, _depth);
          }
          if (!p) [[unlikely]] {
            wrap_definitive_field_error_packed_if_set_cold(
                rfl::internal::DirectPackedFieldNames<typename M::Names>::kData
                    .raw(),
                uidx);
            return nullptr;
          }

          p = skip_ws_fast(p, _end);
          if (p < _end && *p == ',') [[likely]] {
            p = skip_ws_fast(p + 1, _end);
            continue;
          }
          if (p < _end && *p == '}') {
            ++p;
            break;
          }
          return nullptr;
        }
      }

      const MaskT missing = M::kRequiredMask.and_not(seen);
      if constexpr (kNoExtraFields) {
        if (_fast_err_out &&
            static_cast<DirectFastErrNoExtra*>(_fast_err_out)->has_unused_key)
            [[unlikely]] {
          if (missing.any()) {
            if constexpr (kN <= 64U) {
              _fast_err_out->missing_mask = missing.lo_word();
              return p;
            }
            return nullptr;
          }
          return p;
        }
      }
      if (missing.any()) [[unlikely]] {
        if constexpr (kN <= 64U) {
          if (_fast_err_out) {
            _fast_err_out->missing_mask = missing.lo_word();
            return p;
          }
        }
        return nullptr;
      }

      if constexpr (_inplace) {
        if constexpr (!M::kDefaultIfMissing && !M::kHasDefaultVal &&
                      M::kResettableMask.any()) {
          if (!_fresh_default) {
            const MaskT unseen_reset = M::kResettableMask.and_not(seen);
            if (unseen_reset.any()) {
              direct::reset_unseen_fields_by_struct_cold<CleanS>(_target,
                                                                 unseen_reset);
            }
          }
        }
        if constexpr (M::kDefaultIfMissing || M::kHasDefaultVal) {
          if (!_fresh_default && _depth > 1) {
            const MaskT unseen = M::kNonExtraMask.and_not(seen);
            if (unseen.any()) [[unlikely]] {
              if (!direct::restore_nested_defaults_cold<false, CleanS,
                                                        ProcessorsType>(
                      _target, unseen)) {
                return nullptr;
              }
            }
          }
        }
      } else {
        if constexpr ((M::kDefaultIfMissing || M::kHasDefaultVal) &&
                      kHasConstField) {
          if (M::kNonExtraMask.and_not(seen).any() ||
              M::kMetaSkipReadMask.any()) {
#if RFL_HAS_EXCEPTIONS
            try {
#endif
              CleanS defs{};
              const auto def_refs = direct::tie_flattened_fields(defs);
              [&]<std::size_t... _is>(std::index_sequence<_is...>) {
                auto fill_def = [&]<std::size_t _i>() {
                  if constexpr (static_cast<int>(_i) != M::kPosExtra) {
                    auto& slot = direct::get_slot<_i>(storage);
                    if (!slot.has_value()) {
                      slot.emplace(direct::get_slot<_i>(def_refs));
                    }
                  }
                };
                (fill_def.template operator()<_is>(), ...);
              }(std::make_index_sequence<kN>{});
#if RFL_HAS_EXCEPTIONS
            } catch (...) {
              return nullptr;
            }
#endif
          }
        } else if (M::kNonExtraMask.and_not(seen).any() ||
                   M::kMetaSkipReadMask.any()) {
          if (!direct::fill_unseen_slots_by_struct_cold<CleanS>(storage))
              [[unlikely]] {
            return nullptr;
          }
        }
        direct::emplace_reconstructed_from_slots<CleanS>(_target, storage);
      }
      return p;
    }
  }

  template <bool _inplace, class S>
  static const char* read_struct(
      const char* p, const char* const _end,
      std::conditional_t<_inplace, std::remove_cvref_t<S>&,
                         direct::DirectRawSlot<std::remove_cvref_t<S>>&>
          _target,
      const int _depth, const std::string_view* const _ignore_key = nullptr,
      DirectFastErrBasic* const _fast_err_out = nullptr,
      const bool _fresh_default = false) {
    if (p >= _end || *p != '{') [[unlikely]]
      return nullptr;
    if (_depth >= kMaxReadDepth) [[unlikely]]
      return signal_direct_depth_exceeded();
    p = skip_ws_fast(p + 1, _end);
    void* const target_ptr = [&]() -> void* {
      if constexpr (_inplace) {
        return static_cast<void*>(std::addressof(_target));
      } else {
        return static_cast<void*>(
            static_cast<direct::DirectRawSlotBase*>(std::addressof(_target)));
      }
    }();
    return read_struct_fields<_inplace, S>(
        p, _end, target_ptr, _depth + 1, _ignore_key, _fast_err_out,
        _inplace ? _fresh_default : false);
  }

  // --- TaggedUnion & Untagged Variant Readers (DirectJsonReaderVariants.hpp)
  // ---

  template <bool _in_place, class TU, class Target>
  RFL_ALWAYS_INLINE static const char* read_tagged_union_impl(
      const char* p, const char* const _end, Target& _target,
      const int _depth) {
    return DirectJsonReaderVariants<DirectJsonReader>::
        template read_tagged_union_impl<_in_place, TU>(p, _end, _target,
                                                       _depth);
  }

  template <bool _is_rfl, bool _in_place, class Var, class Target>
  RFL_ALWAYS_INLINE static const char* read_variant_impl(const char* p,
                                                         const char* const _end,
                                                         Target& _target,
                                                         const int _depth) {
    return DirectJsonReaderVariants<DirectJsonReader>::
        template read_variant_impl<_is_rfl, _in_place, Var>(p, _end, _target,
                                                            _depth);
  }

  // --- Root Document Fast-Error Eligibility ---

  template <class T>
  static constexpr bool kCanFastErr = []() consteval {
    if constexpr (is_direct_struct_v<T, ProcessorsType>) {
      using M = StructMeta<T>;
      constexpr bool kUnseenNonReqNothrow =
          []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
            std::size_t idx = 0;
            bool ok = true;
            ((ok = ok && (M::kRequiredMask.test(idx) ||
                          rfl::internal::is_extra_fields_v<
                              std::remove_cvref_t<Fs>> ||
                          std::is_nothrow_default_constructible_v<
                              std::remove_cvref_t<Fs>>),
              ++idx),
             ...);
            return ok;
          }(typename M::FlatList{});
      constexpr bool kCanFastMissing =
          !M::kDefaultIfMissing && (M::kN <= 64U) && M::kRequiredMask.any();
      constexpr bool kCanFastUnused = kNoExtraFields && (M::kPosExtra < 0);
      return kUnseenNonReqNothrow && (kCanFastMissing || kCanFastUnused);
    } else {
      return false;
    }
  }();

  /// Low-level root parse probe (used by direct-codec unit tests; `rfl::json::read`
  /// invokes `read_direct_root` directly to avoid `std::optional<Error>` plumbing).
  template <class T, bool _strict_inf_nan = true>
  static bool try_read_str(const std::string_view _json_str,
                           std::optional<T>& _out,
                           std::optional<Error>& _fast_err) {
    DirectRootStateGuard root_guard(_strict_inf_nan);
    const char* const end = _json_str.data() + _json_str.size();
    const char* const start_p = skip_ws_fast(_json_str.data(), end);
    const char* p = start_p;
    if constexpr (kCanFastErr<T>) {
      if (p >= end || *p != '{') return false;
      DirectFastErr fast_err{};
      if constexpr (direct::is_default_init_safe<T>()) {
        _out.emplace();
        p = read_struct<true, T>(p, end, *_out, 0, nullptr, &fast_err,
                                 fresh_default_flag(*_out));
      } else {
        direct::ScopedDirectRawSlot<T> raw_tmp;
        p = read_struct<false, T>(p, end, raw_tmp.raw, 0, nullptr, &fast_err);
        if (p && raw_tmp.raw.constructed) {
          _out.emplace(std::move(*raw_tmp));
        }
      }
      if (!p) {
        if constexpr (direct::is_default_init_safe<T>()) _out.reset();
        return false;
      }
      p = skip_ws_fast(p, end);
      if (p != end) {
        _out.reset();
        return false;
      }
      if constexpr (kNoExtraFields) {
        if (fast_err.has_unused_key) {
          _out.reset();
          _fast_err.emplace(finalize_no_extra_error_cold(
              fast_err,
              rfl::internal::DirectPackedFieldNames<
                  typename StructMeta<T>::Names>::kData.raw(),
              StructMeta<T>::kN,
              StructMeta<T>::kDefaultIfMissing ||
                  StructMeta<T>::kHasDefaultVal));
          return true;
        }
      }
      if (fast_err.missing_mask != 0ULL) {
        _out.reset();
        const std::uint64_t mask =
            kFailFast ? (fast_err.missing_mask & (~fast_err.missing_mask + 1ULL))
                      : fast_err.missing_mask;
        _fast_err.emplace(Error::make_lazy_missing_fields_packed(
            rfl::internal::DirectPackedFieldNames<
                typename StructMeta<T>::Names>::kData.raw(),
            StructMeta<T>::kN, mask));
        return true;
      }
      return true;
    } else {
      p = read_val_opt(p, end, _out, 0);
      if (!p) return false;
      p = skip_ws_fast(p, end);
      if (p != end) {
        _out.reset();
        return false;
      }
      return true;
    }
  }
};

template <class ProcessorsType, class FieldT>
const char* tbl_read_val(const char* const _p, const char* const _end,
                         void* const _field_ptr, const int _depth) {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (rfl::internal::direct::is_optional_v<U> &&
                !Reader::template has_custom_constructor<U> &&
                !rfl::internal::direct::has_effective_read_reflector_v<U>) {
    using RawInner = typename U::value_type;
    if constexpr (!std::is_const_v<RawInner> &&
                  !rfl::internal::direct::is_default_init_safe<
                      std::remove_cv_t<RawInner>>()) {
      auto& out = *static_cast<U*>(_field_ptr);
      if (static_cast<std::size_t>(_end - _p) >= 4U &&
          std::memcmp(_p, "null", 4U) == 0) [[unlikely]] {
        out.reset();
        return _p + 4;
      }
      return DirectJsonReader<ProcessorsType>::read_val_opt(_p, _end, out,
                                                            _depth);
    } else {
      return DirectJsonReader<ProcessorsType>::read_val(
          _p, _end, *static_cast<FieldT*>(_field_ptr), _depth);
    }
  } else {
    return DirectJsonReader<ProcessorsType>::read_val(
        _p, _end, *static_cast<FieldT*>(_field_ptr), _depth);
  }
}

template <class ProcessorsType, class FieldT>
const char* tbl_read_opt(const char* const _p, const char* const _end,
                         void* const _field_ptr, const int _depth) {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (rfl::internal::direct::is_optional_v<U> &&
                !Reader::template has_custom_constructor<U> &&
                !rfl::internal::direct::has_effective_read_reflector_v<U>) {
    using RawInner = typename U::value_type;
    if constexpr (!std::is_const_v<RawInner> &&
                  !rfl::internal::direct::is_default_init_safe<
                      std::remove_cv_t<RawInner>>()) {
      auto& slot = *static_cast<std::optional<U>*>(_field_ptr);
      if (static_cast<std::size_t>(_end - _p) >= 4U &&
          std::memcmp(_p, "null", 4U) == 0) [[unlikely]] {
        slot.emplace(std::nullopt);
        return _p + 4;
      }
      slot.emplace();
      const char* const q = DirectJsonReader<ProcessorsType>::read_val_opt(
          _p, _end, *slot, _depth);
      if (!q) [[unlikely]] {
        slot.reset();
        return nullptr;
      }
      return q;
    } else {
      return DirectJsonReader<ProcessorsType>::read_val_opt(
          _p, _end, *static_cast<std::optional<FieldT>*>(_field_ptr), _depth);
    }
  } else {
    return DirectJsonReader<ProcessorsType>::read_val_opt(
        _p, _end, *static_cast<std::optional<FieldT>*>(_field_ptr), _depth);
  }
}

}  // namespace rfl::json::internal

#endif
