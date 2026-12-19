#ifndef RFL_MSGPACK_INTERNAL_DIRECTMSGPACKREAD_HPP_
#define RFL_MSGPACK_INTERNAL_DIRECTMSGPACKREAD_HPP_

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "../../Bytestring.hpp"
#include "../../Generic.hpp"
#include "../../Omittable.hpp"
#include "../../Present.hpp"
#include "../../Processors.hpp"
#include "../../Result.hpp"
#include "../../TaggedUnion.hpp"
#include "../../Tuple.hpp"
#include "../../Variant.hpp"
#include "../../Vectorstring.hpp"
#include "../../enums.hpp"
#include "../../internal/FastBuiltinValidator.hpp"
#include "../../internal/HasFromReflectionMethod.hpp"
#include "../../internal/PackedFieldNames.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/default_if_missing_v.hpp"
#include "../../internal/default_tag.hpp"
#include "../../internal/direct/KeyHash.hpp"
#include "../../internal/direct/StructMeta.hpp"
#include "../../internal/direct/TypeTraits.hpp"
#include "../../internal/enum_name_transform_v.hpp"
#include "../../internal/enum_names_only_v.hpp"
#include "../../internal/enums/from_string.hpp"
#include "../../internal/enums/is_flag_enum.hpp"
#include "../../internal/enums/is_scoped_enum.hpp"
#include "../../internal/exceptions.hpp"
#include "../../internal/fail_fast_v.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/is_default_val_v.hpp"
#include "../../internal/is_extra_fields.hpp"
#include "../../internal/is_literal.hpp"
#include "../../internal/is_validator.hpp"
#include "../../internal/no_extra_fields_v.hpp"
#include "../../internal/no_optionals_v.hpp"
#include "../../internal/noinline.hpp"
#include "../../internal/nth_element_t.hpp"
#include "../../internal/underlying_enums_v.hpp"
#include "../../parsing/Parser_base.hpp"
#include "../../parsing/cold_errors.hpp"
#include "../../parsing/to_single_error_message.hpp"
#include "../../parsing/wrap_error.hpp"
#include "../Raw.hpp"
#include "DirectMsgPackBuf.hpp"
#include "DirectMsgPackTraits.hpp"
#include "NativeMsgPack.hpp"

namespace rfl::msgpack::native::internal {

namespace direct = rfl::internal::direct;

template <class T, bool _slots_mode>
consteval MpFieldKind mp_read_field_kind() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (rfl::internal::is_extra_fields_v<U>) {
    return MpFieldKind::ExtraFields;
  } else if constexpr (std::is_same_v<U, rfl::msgpack::Raw>) {
    return MpFieldKind::Raw;
  } else if constexpr (has_direct_codec_read_v<U> ||
                       Reader::template has_custom_constructor<U> ||
                       direct::has_effective_read_reflector_v<U>) {
    return MpFieldKind::Custom;
  } else if constexpr (std::is_same_v<U, bool>) {
    return MpFieldKind::Bool;
  } else if constexpr (!_slots_mode && std::is_integral_v<U>) {
    // In-place mode writes scalars via std::memcpy, so any integral alias
    // (int, long, long long, char, etc.) is strict-aliasing safe.
    if constexpr (std::is_unsigned_v<U>) {
      if constexpr (sizeof(U) == 1U) return MpFieldKind::U8;
      if constexpr (sizeof(U) == 2U) return MpFieldKind::U16;
      if constexpr (sizeof(U) == 4U) return MpFieldKind::U32;
      if constexpr (sizeof(U) == 8U) return MpFieldKind::U64;
      return MpFieldKind::Custom;
    } else {
      if constexpr (sizeof(U) == 1U) return MpFieldKind::I8;
      if constexpr (sizeof(U) == 2U) return MpFieldKind::I16;
      if constexpr (sizeof(U) == 4U) return MpFieldKind::I32;
      if constexpr (sizeof(U) == 8U) return MpFieldKind::I64;
      return MpFieldKind::Custom;
    }
  } else if constexpr (std::is_same_v<U, std::int8_t>) {
    return MpFieldKind::I8;
  } else if constexpr (std::is_same_v<U, std::int16_t>) {
    return MpFieldKind::I16;
  } else if constexpr (std::is_same_v<U, std::int32_t>) {
    return MpFieldKind::I32;
  } else if constexpr (std::is_same_v<U, std::int64_t>) {
    return MpFieldKind::I64;
  } else if constexpr (std::is_same_v<U, std::uint8_t>) {
    return MpFieldKind::U8;
  } else if constexpr (std::is_same_v<U, std::uint16_t>) {
    return MpFieldKind::U16;
  } else if constexpr (std::is_same_v<U, std::uint32_t>) {
    return MpFieldKind::U32;
  } else if constexpr (std::is_same_v<U, std::uint64_t>) {
    return MpFieldKind::U64;
  } else if constexpr (std::is_same_v<U, float>) {
    return MpFieldKind::F32;
  } else if constexpr (std::is_same_v<U, double>) {
    return MpFieldKind::F64;
  } else if constexpr (std::is_same_v<U, std::string>) {
    return MpFieldKind::String;
  } else if constexpr (std::is_same_v<U, std::optional<bool>>) {
    return MpFieldKind::OptBool;
  } else if constexpr (std::is_same_v<U, std::optional<std::int8_t>>) {
    return MpFieldKind::OptI8;
  } else if constexpr (std::is_same_v<U, std::optional<std::int16_t>>) {
    return MpFieldKind::OptI16;
  } else if constexpr (std::is_same_v<U, std::optional<std::int32_t>>) {
    return MpFieldKind::OptI32;
  } else if constexpr (std::is_same_v<U, std::optional<std::int64_t>>) {
    return MpFieldKind::OptI64;
  } else if constexpr (std::is_same_v<U, std::optional<std::uint8_t>>) {
    return MpFieldKind::OptU8;
  } else if constexpr (std::is_same_v<U, std::optional<std::uint16_t>>) {
    return MpFieldKind::OptU16;
  } else if constexpr (std::is_same_v<U, std::optional<std::uint32_t>>) {
    return MpFieldKind::OptU32;
  } else if constexpr (std::is_same_v<U, std::optional<std::uint64_t>>) {
    return MpFieldKind::OptU64;
  } else if constexpr (std::is_same_v<U, std::optional<float>>) {
    return MpFieldKind::OptF32;
  } else if constexpr (std::is_same_v<U, std::optional<double>>) {
    return MpFieldKind::OptF64;
  } else if constexpr (std::is_same_v<U, std::optional<std::string>>) {
    return MpFieldKind::OptString;
  } else if constexpr (std::is_same_v<U, std::optional<rfl::msgpack::Raw>>) {
    return MpFieldKind::OptRaw;
  } else if constexpr (std::is_same_v<U, Omittable<bool>>) {
    return MpFieldKind::OmitBool;
  } else if constexpr (std::is_same_v<U, Omittable<std::int32_t>>) {
    return MpFieldKind::OmitI32;
  } else if constexpr (std::is_same_v<U, Omittable<std::int64_t>>) {
    return MpFieldKind::OmitI64;
  } else if constexpr (std::is_same_v<U, Omittable<std::uint32_t>>) {
    return MpFieldKind::OmitU32;
  } else if constexpr (std::is_same_v<U, Omittable<std::uint64_t>>) {
    return MpFieldKind::OmitU64;
  } else if constexpr (std::is_same_v<U, Omittable<double>>) {
    return MpFieldKind::OmitF64;
  } else if constexpr (std::is_same_v<U, Omittable<std::string>>) {
    return MpFieldKind::OmitString;
  } else if constexpr (std::is_same_v<U, Omittable<rfl::msgpack::Raw>>) {
    return MpFieldKind::OmitRaw;
  } else if constexpr (std::is_same_v<U, Present<std::optional<bool>>>) {
    return MpFieldKind::PresOptBool;
  } else if constexpr (std::is_same_v<U,
                                      Present<std::optional<std::int64_t>>>) {
    return MpFieldKind::PresOptI64;
  } else if constexpr (std::is_same_v<U,
                                      Present<std::optional<std::uint64_t>>>) {
    return MpFieldKind::PresOptU64;
  } else if constexpr (std::is_same_v<U, Present<std::optional<std::string>>>) {
    return MpFieldKind::PresOptString;
  } else if constexpr (std::is_same_v<U, std::vector<double>>) {
    return MpFieldKind::VecF64;
  } else if constexpr (std::is_same_v<U, std::vector<std::string>>) {
    return MpFieldKind::VecString;
  } else if constexpr (std::is_same_v<U, std::vector<std::vector<double>>>) {
    return MpFieldKind::VecVecF64;
  } else if constexpr (rfl::internal::DirectKnownValidatorTrait<U>::value ==
                           rfl::internal::DirectKnownValidatorKind::
                               NonEmptyString &&
                       !has_direct_codec_read_v<std::string> &&
                       !Reader::template has_custom_constructor<std::string> &&
                       !direct::has_effective_read_reflector_v<std::string>) {
    return MpFieldKind::NonEmptyString;
  } else if constexpr (rfl::internal::DirectKnownValidatorTrait<U>::value ==
                           rfl::internal::DirectKnownValidatorKind::NonNegI64 &&
                       !has_direct_codec_read_v<std::int64_t> &&
                       !Reader::template has_custom_constructor<std::int64_t> &&
                       !direct::has_effective_read_reflector_v<std::int64_t>) {
    return MpFieldKind::NonNegI64;
  } else if constexpr (direct::is_optional_v<U>) {
    using Inner = typename U::value_type;
    if constexpr (rfl::internal::DirectKnownValidatorTrait<Inner>::value ==
                      rfl::internal::DirectKnownValidatorKind::NonEmptyString &&
                  !has_direct_codec_read_v<Inner> &&
                  !Reader::template has_custom_constructor<Inner> &&
                  !direct::has_effective_read_reflector_v<Inner> &&
                  !has_direct_codec_read_v<std::string> &&
                  !Reader::template has_custom_constructor<std::string> &&
                  !direct::has_effective_read_reflector_v<std::string>) {
      return MpFieldKind::OptNonEmptyString;
    } else if constexpr (rfl::internal::DirectKnownValidatorTrait<Inner>::
                                 value ==
                             rfl::internal::DirectKnownValidatorKind::
                                 NonNegI64 &&
                         !has_direct_codec_read_v<Inner> &&
                         !Reader::template has_custom_constructor<Inner> &&
                         !direct::has_effective_read_reflector_v<Inner> &&
                         !has_direct_codec_read_v<std::int64_t> &&
                         !Reader::template has_custom_constructor<
                             std::int64_t> &&
                         !direct::has_effective_read_reflector_v<
                             std::int64_t>) {
      return MpFieldKind::OptNonNegI64;
    } else {
      return MpFieldKind::Custom;
    }
  } else {
    return MpFieldKind::Custom;
  }
}

// ---------------------------------------------------------------------------
// ProcessorsType-Independent DirectCodec & Slots-Mode Helpers
// ---------------------------------------------------------------------------

template <class U>
inline bool read_direct_codec_opt(MpReadCtx& _ctx, std::optional<U>& _out) {
  rfl::msgpack::Raw raw;
  if (!mp_read_raw(_ctx, raw)) return false;
  constexpr bool kNothrow =
      noexcept(DirectCodec<U>::from_raw(std::move(raw))) &&
      std::is_nothrow_move_constructible_v<U>;
  auto apply = [&]() -> bool {
    auto converted = DirectCodec<U>::from_raw(std::move(raw));
    if constexpr (direct::is_result_v<decltype(converted)>) {
      if (!converted) [[unlikely]] {
        return mp_fail_err(_ctx, std::move(converted).error());
      }
      _out.emplace(std::move(*converted));
    } else {
      _out.emplace(std::move(converted));
    }
    return true;
  };
  if constexpr (kNothrow) {
    return apply();
  } else {
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      return apply();
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return mp_fail_msg(_ctx, e.what());
    } catch (...) {
      return mp_fail_msg(
          _ctx, "Unknown exception while constructing DirectCodec type.");
    }
#endif
  }
}

template <class U>
inline bool read_direct_codec_in_place(MpReadCtx& _ctx, U& _out) {
  rfl::msgpack::Raw raw;
  if (!mp_read_raw(_ctx, raw)) return false;
  constexpr bool kNothrow =
      noexcept(DirectCodec<U>::from_raw(std::move(raw))) &&
      std::is_nothrow_move_assignable_v<U>;
  auto apply = [&]() -> bool {
    auto converted = DirectCodec<U>::from_raw(std::move(raw));
    if constexpr (direct::is_result_v<decltype(converted)>) {
      if (!converted) [[unlikely]] {
        return mp_fail_err(_ctx, std::move(converted).error());
      }
      _out = std::move(*converted);
    } else {
      _out = std::move(converted);
    }
    return true;
  };
  if constexpr (kNothrow) {
    return apply();
  } else {
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      return apply();
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return mp_fail_msg(_ctx, e.what());
    } catch (...) {
      return mp_fail_msg(
          _ctx, "Unknown exception while constructing DirectCodec type.");
    }
#endif
  }
}

template <class U, class Inner>
RFL_COLD RFL_NOINLINE bool mp_fail_validator_cold(MpReadCtx& _ctx,
                                                  Inner&& _val) noexcept {
  auto res = U::from_value(std::move(_val));
  return mp_fail_err(_ctx, std::move(res).error());
}

template <class FieldT>
inline constexpr bool mp_slot_is_unwrapped_v =
    direct::is_optional_v<std::remove_cvref_t<FieldT>> ||
    direct::is_omittable_v<std::remove_cvref_t<FieldT>>;

template <class FieldT>
using mp_slot_storage_t =
    std::conditional_t<mp_slot_is_unwrapped_v<FieldT>,
                       std::remove_cvref_t<FieldT>,
                       std::optional<std::remove_cvref_t<FieldT>>>;

template <std::size_t _i, class T>
struct MpFlatSlotElem {
  mp_slot_storage_t<T> value{};
};

template <class FlatList, class Seq>
struct MpFlatSlotsImpl;

template <class... Fs, std::size_t... _is>
struct MpFlatSlotsImpl<rfl::internal::MemberTypeList<Fs...>,
                       std::index_sequence<_is...>>
    : MpFlatSlotElem<_is, Fs>... {
  template <std::size_t _k>
  RFL_ALWAYS_INLINE auto& get() noexcept {
    using FT = rfl::internal::nth_element_t<_k, Fs...>;
    return static_cast<MpFlatSlotElem<_k, FT>&>(*this).value;
  }
};

template <class FlatList>
struct MpFlatSlots;

template <class... Fs>
struct MpFlatSlots<rfl::internal::MemberTypeList<Fs...>>
    : MpFlatSlotsImpl<rfl::internal::MemberTypeList<Fs...>,
                      std::make_index_sequence<sizeof...(Fs)>> {};

template <class CleanS>
using MpDirectStructSlots =
    MpFlatSlots<direct::flattened_field_type_list_t<CleanS>>;

template <class T>
RFL_NOINLINE T mp_move_wrapped_slot(std::optional<T>& _slot) noexcept {
  T out(std::move(*_slot));
  _slot.reset();
  return out;
}

template <class T>
RFL_NOINLINE T mp_move_unwrapped_slot(T& _slot) noexcept {
  T out(std::move(_slot));
  _slot.reset();
  return out;
}

template <class T>
RFL_NOINLINE T mp_take_destroy_wrapped_slot(void* _p) noexcept {
  auto* const sl = std::launder(static_cast<std::optional<T>*>(_p));
  T out(std::move(**sl));
  sl->~optional();
  return out;
}

template <class T>
RFL_NOINLINE T mp_take_destroy_unwrapped_slot(void* _p) noexcept {
  auto* const sl = std::launder(static_cast<T*>(_p));
  T out(std::move(*sl));
  sl->~T();
  return out;
}

template <class FieldT, class SlotT>
RFL_ALWAYS_INLINE FieldT mp_extract_typed_slot(SlotT& _sl) noexcept(
    std::is_nothrow_move_constructible_v<FieldT>) {
  if constexpr (mp_slot_is_unwrapped_v<FieldT>) {
    if constexpr (!std::is_trivially_copyable_v<FieldT> &&
                  std::is_nothrow_move_constructible_v<FieldT>) {
      return mp_move_unwrapped_slot<FieldT>(_sl);
    } else {
      return std::move(_sl);
    }
  } else {
    if constexpr (!std::is_trivially_copyable_v<FieldT> &&
                  std::is_nothrow_move_constructible_v<FieldT>) {
      return mp_move_wrapped_slot<FieldT>(_sl);
    } else {
      return std::move(*_sl);
    }
  }
}

template <class FieldT>
RFL_ALWAYS_INLINE FieldT mp_extract_destroy_raw_slot(void* _p) noexcept {
  using SlotT = mp_slot_storage_t<FieldT>;
  if constexpr (mp_slot_is_unwrapped_v<FieldT>) {
    if constexpr (std::is_trivially_copyable_v<FieldT>) {
      auto* const sl = std::launder(static_cast<SlotT*>(_p));
      FieldT out(*sl);
      sl->~SlotT();
      return out;
    } else {
      return mp_take_destroy_unwrapped_slot<FieldT>(_p);
    }
  } else {
    if constexpr (std::is_trivially_copyable_v<FieldT>) {
      auto* const sl = std::launder(static_cast<SlotT*>(_p));
      FieldT out(**sl);
      sl->~SlotT();
      return out;
    } else {
      return mp_take_destroy_wrapped_slot<FieldT>(_p);
    }
  }
}

template <class S, std::size_t _offset, class SlotsT>
RFL_ALWAYS_INLINE S mp_reconstruct_from_slots(SlotsT& _slots);

template <class Sub, std::size_t _offset, class SlotsT>
struct MpReconstructSubFromSlots {
  SlotsT& slots_;
  RFL_ALWAYS_INLINE Sub operator()() const {
    return mp_reconstruct_from_slots<Sub, _offset>(slots_);
  }
};

template <class FieldT, std::size_t _offset, class SlotsT>
RFL_ALWAYS_INLINE std::remove_cvref_t<FieldT> mp_reconstruct_one_member(
    SlotsT& _slots) {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (rfl::internal::is_flatten_field<U>::value) {
    using Sub = std::remove_cvref_t<typename U::Type>;
    return U::emplace_from(MpReconstructSubFromSlots<Sub, _offset, SlotsT>{
        _slots});
  } else {
    return mp_extract_typed_slot<U>(_slots.template get<_offset>());
  }
}

template <class S, std::size_t _offset, class SlotsT, class... Ms,
          std::size_t... _is>
RFL_ALWAYS_INLINE S mp_reconstruct_from_slots_impl(
    SlotsT& _slots, rfl::internal::MemberTypeList<Ms...>,
    std::index_sequence<_is...>) {
  constexpr auto kOffsets =
      direct::compute_member_slot_offsets(rfl::internal::MemberTypeList<Ms...>{});
  return S{mp_reconstruct_one_member<Ms, _offset + kOffsets[_is]>(_slots)...};
}

template <class S, std::size_t _offset, class SlotsT>
RFL_ALWAYS_INLINE S mp_reconstruct_from_slots(SlotsT& _slots) {
  using CleanS = std::remove_cvref_t<S>;
  using Members = rfl::internal::member_type_list_t<CleanS>;
  return mp_reconstruct_from_slots_impl<CleanS, _offset>(
      _slots, Members{},
      std::make_index_sequence<rfl::num_fields<CleanS>>{});
}

template <class S, std::size_t _offset>
RFL_ALWAYS_INLINE S mp_reconstruct_from_raw_slots(void* const* _ptrs) noexcept;

template <class Sub, std::size_t _offset>
struct MpReconstructSubFromRawSlots {
  void* const* ptrs_;
  RFL_ALWAYS_INLINE Sub operator()() const noexcept {
    return mp_reconstruct_from_raw_slots<Sub, _offset>(ptrs_);
  }
};

template <class FieldT, std::size_t _offset>
RFL_ALWAYS_INLINE std::remove_cvref_t<FieldT> mp_reconstruct_one_raw_member(
    void* const* _ptrs) noexcept {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (rfl::internal::is_flatten_field<U>::value) {
    using Sub = std::remove_cvref_t<typename U::Type>;
    return U::emplace_from(MpReconstructSubFromRawSlots<Sub, _offset>{_ptrs});
  } else {
    return mp_extract_destroy_raw_slot<U>(_ptrs[_offset]);
  }
}

template <class S, std::size_t _offset, class... Ms, std::size_t... _is>
RFL_ALWAYS_INLINE S mp_reconstruct_from_raw_slots_impl(
    void* const* _ptrs, rfl::internal::MemberTypeList<Ms...>,
    std::index_sequence<_is...>) noexcept {
  constexpr auto kOffsets =
      direct::compute_member_slot_offsets(rfl::internal::MemberTypeList<Ms...>{});
  return S{mp_reconstruct_one_raw_member<Ms, _offset + kOffsets[_is]>(_ptrs)...};
}

template <class S, std::size_t _offset>
RFL_ALWAYS_INLINE S mp_reconstruct_from_raw_slots(void* const* _ptrs) noexcept {
  using CleanS = std::remove_cvref_t<S>;
  using Members = rfl::internal::member_type_list_t<CleanS>;
  return mp_reconstruct_from_raw_slots_impl<CleanS, _offset>(
      _ptrs, Members{},
      std::make_index_sequence<rfl::num_fields<CleanS>>{});
}

template <class S>
consteval bool mp_raw_reconstruct_is_nothrow() noexcept;

template <class FieldT>
consteval bool mp_raw_member_is_nothrow() noexcept {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (rfl::internal::is_flatten_field<U>::value) {
    using Sub = std::remove_cvref_t<typename U::Type>;
    return mp_raw_reconstruct_is_nothrow<Sub>();
  } else {
    return std::is_nothrow_move_constructible_v<U>;
  }
}

template <class S>
consteval bool mp_raw_reconstruct_is_nothrow() noexcept {
  using CleanS = std::remove_cvref_t<S>;
  using Members = rfl::internal::member_type_list_t<CleanS>;
  return []<class... Ms>(rfl::internal::MemberTypeList<Ms...>) consteval {
    return (true && ... && mp_raw_member_is_nothrow<Ms>());
  }(Members{});
}

template <class FlatList>
struct MpRawSlotLayout;

template <class... Fs>
struct MpRawSlotLayout<rfl::internal::MemberTypeList<Fs...>> {
  static constexpr std::size_t kN = sizeof...(Fs);
  struct Info {
    std::array<std::size_t, kN> offsets{};
    std::size_t total_bytes = 1U;
    std::size_t max_align = 1U;
  };
  static constexpr Info kInfo = []() consteval {
    Info out{};
    std::size_t pos = 0U;
    std::size_t idx = 0U;
    auto add = [&]<class F>() {
      using SlotT = mp_slot_storage_t<F>;
      constexpr std::size_t a = alignof(SlotT);
      if (a > out.max_align) out.max_align = a;
      pos = (pos + (a - 1U)) & ~(a - 1U);
      out.offsets[idx++] = pos;
      pos += sizeof(SlotT);
    };
    (add.template operator()<Fs>(), ...);
    out.total_bytes = pos > 0U ? pos : 1U;
    return out;
  }();
};

template <class CleanS>
consteval bool mp_can_use_builtin_raw_slots() noexcept {
  using FlatList = direct::flattened_field_type_list_t<CleanS>;
  if constexpr (direct::extra_fields_info<FlatList>::pos_ >= 0) {
    return false;
  } else if constexpr (!mp_raw_reconstruct_is_nothrow<CleanS>()) {
    return false;
  } else {
    return []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
      auto ok_one = []<class F>() consteval {
        using CleanF = std::remove_cvref_t<F>;
        if constexpr (direct::is_skip_deserialization_v<CleanF> ||
                      rfl::internal::is_extra_fields_v<CleanF>) {
          return false;
        } else {
          constexpr MpFieldKind k = mp_read_field_kind<CleanF, true>();
          return k != MpFieldKind::Custom && k != MpFieldKind::SkipField &&
                 k != MpFieldKind::ExtraFields;
        }
      };
      return (true && ... && ok_one.template operator()<Fs>());
    }(FlatList{});
  }
}

template <class CleanS, class F, std::size_t _i>
consteval bool mp_slot_field_needs_fill() noexcept {
  using M = direct::StructLayoutMeta<CleanS, Processors<>>;
  using FT = std::remove_cvref_t<F>;
  return static_cast<int>(_i) != M::kPosExtra &&
         !M::kRequiredMask.template test_c<_i>() &&
         !direct::is_optional_v<FT> && !direct::is_omittable_v<FT>;
}

template <class CleanS, class ProcessorsType>
consteval bool mp_struct_slots_need_fill() noexcept {
  using M = direct::StructLayoutMeta<CleanS, ProcessorsType>;
  return []<class... Fs, std::size_t... _is>(
             rfl::internal::MemberTypeList<Fs...>,
             std::index_sequence<_is...>) consteval {
    return (false || ... ||
            (static_cast<int>(_is) != M::kPosExtra &&
             !M::kRequiredMask.template test_c<_is>() &&
             !direct::is_optional_v<std::remove_cvref_t<Fs>> &&
             !direct::is_omittable_v<std::remove_cvref_t<Fs>>));
  }(typename M::FlatList{}, std::make_index_sequence<M::kN>{});
}

template <class CleanS>
inline bool fill_unseen_mp_slots(MpDirectStructSlots<CleanS>& _slots) {
  using M = direct::StructLayoutMeta<CleanS, Processors<>>;
  constexpr std::size_t kN = M::kN;
  constexpr bool kAnyMayFail =
      []<class... Fs, std::size_t... _is>(
          rfl::internal::MemberTypeList<Fs...>,
          std::index_sequence<_is...>) consteval {
        return (false || ... ||
                (mp_slot_field_needs_fill<CleanS, Fs, _is>() &&
                 !std::is_nothrow_default_constructible_v<
                     std::remove_cvref_t<Fs>>));
      }(typename M::FlatList{}, std::make_index_sequence<kN>{});
  bool init_ok = true;
  [&]<class... Fs, std::size_t... _is>(rfl::internal::MemberTypeList<Fs...>,
                                       std::index_sequence<_is...>) {
    auto fill_one = [&]<std::size_t _i>() {
      using FT = std::remove_cvref_t<rfl::internal::nth_element_t<_i, Fs...>>;
      if constexpr (mp_slot_field_needs_fill<CleanS, FT, _i>()) {
        auto& sl = _slots.template get<_i>();
        if constexpr (std::is_nothrow_default_constructible_v<FT>) {
          if (!sl.has_value()) {
            sl.emplace();
          }
        } else if constexpr (std::is_default_constructible_v<FT>) {
          if (init_ok && !sl.has_value()) {
#if RFL_HAS_EXCEPTIONS
            try {
#endif
              sl.emplace();
#if RFL_HAS_EXCEPTIONS
            } catch (...) {
              init_ok = false;
            }
#endif
          }
        } else {
          if (!sl.has_value()) {
            init_ok = false;
          }
        }
      }
    };
    (fill_one.template operator()<_is>(), ...);
  }(typename M::FlatList{}, std::make_index_sequence<kN>{});
  if constexpr (kAnyMayFail) {
    return init_ok;
  } else {
    return true;
  }
}

template <class CleanS, bool _fill_optional>
RFL_NOINLINE bool read_struct_slots_into_raw(
    MpReadCtx& _ctx, const MpReadPlanRef* _plan, void* _raw_out,
    const std::string_view* _ignored_key) {
  using FlatList = direct::flattened_field_type_list_t<CleanS>;
  constexpr std::size_t kN =
      rfl::internal::direct_flattened_field_count_v<CleanS>;
  constexpr int kPosExtra = direct::extra_fields_info<FlatList>::pos_;
  if constexpr (!_fill_optional && mp_can_use_builtin_raw_slots<CleanS>()) {
    using Layout = MpRawSlotLayout<FlatList>;
    alignas(Layout::kInfo.max_align) std::byte storage[Layout::kInfo.total_bytes];
    void* ptrs[kN];
    [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      ((ptrs[_is] = storage + Layout::kInfo.offsets[_is]), ...);
    }(std::make_index_sequence<kN>{});
    if (!mp_read_struct_slots_builtin(_ctx, _plan, ptrs, _ignored_key)) {
      return false;
    }
    ::new (_raw_out) CleanS(mp_reconstruct_from_raw_slots<CleanS, 0>(ptrs));
    return true;
  } else {
    MpDirectStructSlots<CleanS> flat_slots;
    void* ptrs[kN];
    [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      ((ptrs[_is] = std::addressof(flat_slots.template get<_is>())), ...);
    }(std::make_index_sequence<kN>{});
    const bool ok =
        _ignored_key
            ? mp_read_struct_table_ignored(_ctx, _plan->blob,
                                           _plan->packed_names, ptrs,
                                           _plan->custom, _plan->aux,
                                           _ignored_key)
            : mp_read_struct_table(_ctx, _plan->blob, _plan->packed_names, ptrs,
                                   _plan->custom, _plan->aux);
    if (!ok) {
      return false;
    }
    if constexpr (_fill_optional) {
      if (!fill_unseen_mp_slots<CleanS>(flat_slots)) [[unlikely]] {
        mp_set_default_opt_err(_ctx);
        return false;
      }
    }
    if constexpr (kPosExtra >= 0) {
      auto& ex = flat_slots.template get<static_cast<std::size_t>(kPosExtra)>();
      if (!ex.has_value()) ex.emplace();
    }
    constexpr bool kNothrowReconstruct =
        mp_raw_reconstruct_is_nothrow<CleanS>();
    if constexpr (kNothrowReconstruct) {
      ::new (_raw_out) CleanS(mp_reconstruct_from_slots<CleanS, 0>(flat_slots));
    } else {
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        ::new (_raw_out)
            CleanS(mp_reconstruct_from_slots<CleanS, 0>(flat_slots));
#if RFL_HAS_EXCEPTIONS
      } catch (const std::exception& e) {
        return mp_fail_msg(_ctx, e.what());
      } catch (...) {
        mp_set_default_opt_err(_ctx);
        return false;
      }
#endif
    }
    return true;
  }
}

template <class NT>
struct DirectNamedTupleSlots : MpFlatSlots<named_tuple_value_list_t<NT>> {};

template <class NT>
RFL_COLD inline bool fill_unseen_named_tuple_slots_cold(
    DirectNamedTupleSlots<NT>& _nt_slots) {
  constexpr std::size_t kN = NT::size();
  constexpr int kPosExtra = NT::pos_extra_fields();
  bool init_ok = true;
  [&]<class... Fs, std::size_t... _is>(rfl::internal::MemberTypeList<Fs...>,
                                       std::index_sequence<_is...>) {
    auto fill_one = [&]<std::size_t _i>() {
      if (!init_ok) return;
      using FT = std::remove_cvref_t<rfl::internal::nth_element_t<_i, Fs...>>;
      if constexpr (static_cast<int>(_i) != kPosExtra &&
                    !mp_slot_is_unwrapped_v<FT>) {
        auto& sl = _nt_slots.template get<_i>();
        if (!sl.has_value()) {
          if constexpr (std::is_default_constructible_v<FT>) {
#if RFL_HAS_EXCEPTIONS
            try {
#endif
              sl.emplace();
#if RFL_HAS_EXCEPTIONS
            } catch (...) {
              init_ok = false;
            }
#endif
          } else {
            init_ok = false;
          }
        }
      }
    };
    (fill_one.template operator()<_is>(), ...);
  }(named_tuple_value_list_t<NT>{}, std::make_index_sequence<kN>{});
  return init_ok;
}

template <class... FieldTypes, std::size_t... _is>
RFL_ALWAYS_INLINE void emplace_named_tuple_from_slots_impl(
    void* _raw_out,
    DirectNamedTupleSlots<rfl::NamedTuple<FieldTypes...>>& _nt_slots,
    std::index_sequence<_is...>) {
  if constexpr (sizeof...(FieldTypes) == 1U) {
    ::new (_raw_out) rfl::NamedTuple<FieldTypes...>(
        std::remove_cvref_t<FieldTypes>(
            mp_extract_typed_slot<
                std::remove_cvref_t<typename std::remove_cvref_t<
                    FieldTypes>::Type>>(_nt_slots.template get<_is>()))...);
  } else {
    ::new (_raw_out) rfl::NamedTuple<FieldTypes...>(
        mp_extract_typed_slot<
            std::remove_cvref_t<typename std::remove_cvref_t<
                FieldTypes>::Type>>(_nt_slots.template get<_is>())...);
  }
}

template <class NT, bool _fill_optional>
RFL_NOINLINE bool read_named_tuple_slots_into_raw(
    MpReadCtx& _ctx, const MpReadPlanRef* _plan, void* _raw_out,
    const std::string_view* _ignored_key) {
  constexpr std::size_t kN = NT::size();
  constexpr int kPosExtra = NT::pos_extra_fields();
  DirectNamedTupleSlots<NT> nt_slots;
  void* ptrs[kN];
  [&]<std::size_t... _is>(std::index_sequence<_is...>) {
    ((ptrs[_is] = std::addressof(nt_slots.template get<_is>())), ...);
  }(std::make_index_sequence<kN>{});
  const bool ok =
      _ignored_key
          ? mp_read_struct_table_ignored(_ctx, _plan->blob, _plan->packed_names,
                                         ptrs, _plan->custom, _plan->aux,
                                         _ignored_key)
          : mp_read_struct_table(_ctx, _plan->blob, _plan->packed_names, ptrs,
                                 _plan->custom, _plan->aux);
  if (!ok) {
    return false;
  }
  if constexpr (_fill_optional) {
    if (!fill_unseen_named_tuple_slots_cold<NT>(nt_slots)) {
      mp_set_default_opt_err(_ctx);
      return false;
    }
  }
  if constexpr (kPosExtra >= 0) {
    auto& ex = nt_slots.template get<static_cast<std::size_t>(kPosExtra)>();
    if (!ex.has_value()) ex.emplace();
  }
  constexpr bool kNothrowReconstruct =
      []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
        return (true && ... &&
                std::is_nothrow_move_constructible_v<std::remove_cvref_t<Fs>>);
      }(named_tuple_value_list_t<NT>{});
  if constexpr (kNothrowReconstruct) {
    emplace_named_tuple_from_slots_impl(_raw_out, nt_slots,
                                        std::make_index_sequence<kN>{});
  } else {
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      emplace_named_tuple_from_slots_impl(_raw_out, nt_slots,
                                          std::make_index_sequence<kN>{});
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return mp_fail_msg(_ctx, e.what());
    } catch (...) {
      mp_set_default_opt_err(_ctx);
      return false;
    }
#endif
  }
  return true;
}

template <class E>
struct DirectMpEnumTable {
  static constexpr auto kArr = rfl::get_enumerator_array<E>();
  static constexpr std::size_t kN = kArr.size();
  static constexpr std::size_t kPackedSize = []() consteval {
    std::size_t total = 0U;
    for (std::size_t i = 0U; i < kN; ++i) {
      const std::size_t len = kArr[i].first.size();
      total += (len < 255U ? 1U : 3U) + len;
    }
    return total > 0U ? total : 1U;
  }();
  static constexpr std::array<std::uint8_t, kPackedSize> kPackedNames =
      []() consteval {
        std::array<std::uint8_t, kPackedSize> out{};
        std::size_t pos = 0U;
        for (std::size_t i = 0U; i < kN; ++i) {
          const std::string_view sv = kArr[i].first;
          const std::size_t len = sv.size();
          if (len < 255U) {
            out[pos++] = static_cast<std::uint8_t>(len);
          } else {
            out[pos++] = 255U;
            out[pos++] = static_cast<std::uint8_t>(len & 0xffU);
            out[pos++] = static_cast<std::uint8_t>((len >> 8U) & 0xffU);
          }
          for (const char c : sv) {
            out[pos++] = static_cast<std::uint8_t>(c);
          }
        }
        return out;
      }();
  static constexpr bool kContiguousZero = []() consteval {
    using RawT = std::underlying_type_t<E>;
    for (std::size_t i = 0U; i < kN; ++i) {
      if (static_cast<RawT>(kArr[i].second) != static_cast<RawT>(i)) {
        return false;
      }
    }
    return true;
  }();
};

template <class E>
struct DirectMpEnumValues {
  static constexpr std::size_t kN = DirectMpEnumTable<E>::kN;
  static constexpr std::array<E, kN> kValues = []() consteval {
    std::array<E, kN> out{};
    for (std::size_t i = 0U; i < kN; ++i) {
      out[i] = DirectMpEnumTable<E>::kArr[i].second;
    }
    return out;
  }();
};

struct MpFreshEmptyGuard {
  bool& flag;
  bool prev;
  RFL_ALWAYS_INLINE MpFreshEmptyGuard(bool& _flag, const bool _val) noexcept
      : flag(_flag), prev(_flag) {
    flag = _val;
  }
  RFL_ALWAYS_INLINE ~MpFreshEmptyGuard() noexcept { flag = prev; }
};

// ---------------------------------------------------------------------------
// Table-Driven Zero-DOM Direct MessagePack Reader
// ---------------------------------------------------------------------------

template <class T>
consteval bool mp_is_default_init_safe() noexcept {
  using RawT = std::remove_reference_t<T>;
  if constexpr (std::is_const_v<RawT> || std::is_volatile_v<RawT> ||
                std::is_reference_v<T> ||
                std::is_array_v<std::remove_cv_t<RawT>>) {
    return false;
  } else {
    using U = std::remove_cv_t<RawT>;
    if constexpr (std::is_same_v<U, rfl::msgpack::Raw>) {
      return true;
    } else if constexpr (direct::is_default_init_safe<U>()) {
      return true;
    } else if constexpr (!std::is_nothrow_default_constructible_v<U> ||
                         direct::has_effective_read_reflector_v<U> ||
                         rfl::internal::is_validator_v<U> ||
                         direct::is_ref_v<U> || direct::is_box_v<U> ||
                         direct::is_skip_v<U> || has_direct_codec_read_v<U> ||
                         Reader::template has_custom_constructor<U>) {
      return false;
    } else if constexpr (direct::is_wrapper_v<U>) {
      return mp_is_default_init_safe<
          typename direct::is_wrapper<U>::inner_type>();
    } else if constexpr (direct::is_present_v<U>) {
      return mp_is_default_init_safe<typename U::Type>();
    } else if constexpr (rfl::internal::is_flatten_field<U>::value) {
      return mp_is_default_init_safe<typename U::Type>();
    } else if constexpr (direct::is_array_v<U>) {
      return mp_is_default_init_safe<
          typename direct::is_array<U>::element_type>();
    } else if constexpr (direct::is_rfl_array_v<U>) {
      return mp_is_default_init_safe<typename U::StdArrayType>();
    } else if constexpr (direct::is_direct_plain_struct_base_v<U,
                                                               Processors<>>) {
      using FlatList = direct::flattened_field_type_list_t<U>;
      return std::is_nothrow_default_constructible_v<U> &&
             !direct::flat_list_member_checks<FlatList>::has_const_field &&
             []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
               return (true && ... && mp_is_default_init_safe<Fs>());
             }(FlatList{});
    } else if constexpr (direct::is_zero_field_aggregate_v<U>) {
      return std::is_nothrow_default_constructible_v<U>;
    } else {
      return false;
    }
  }
}

template <class ProcessorsType>
struct DirectMsgPackRead {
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
  static constexpr bool kIsDirectStruct =
      direct::is_direct_struct_base_v<T, ProcessorsType> &&
      !Reader::template has_custom_constructor<std::remove_cvref_t<T>> &&
      !has_direct_codec_read_v<std::remove_cvref_t<T>>;

  template <class T>
  static constexpr bool kIsDirectNamedTuple =
      is_direct_mp_named_tuple_base_v<T> &&
      !direct::has_effective_read_reflector_v<std::remove_cvref_t<T>> &&
      !Reader::template has_custom_constructor<std::remove_cvref_t<T>> &&
      !has_direct_codec_read_v<std::remove_cvref_t<T>>;

  template <class CleanS>
  static constexpr bool kUseInPlaceStruct = []() consteval {
    if constexpr (!kIsDirectStruct<CleanS>) {
      return false;
    } else {
      using M = direct::StructLayoutMeta<CleanS, ProcessorsType>;
      if constexpr (M::kDefaultIfMissing || M::kHasDefaultVal) {
        return true;
      } else {
        return mp_is_default_init_safe<CleanS>();
      }
    }
  }();

  /// Observes at runtime whether any resettable field (`std::optional`,
  /// `rfl::Omittable`, `std::unique_ptr`, `std::shared_ptr`) of a freshly
  /// default-constructed object — or any direct nested in-place struct member
  /// — is currently non-empty. Constant-folds to `false` (0 instructions) on
  /// ordinary empty-default DTOs while remaining 100% sound for non-empty
  /// member initializers and `std::is_constant_evaluated()`-dependent defaults.
  template <class FieldT>
  RFL_ALWAYS_INLINE static bool field_has_nonempty_resettable_deep(
      const FieldT& _f) noexcept {
    using U = std::remove_cvref_t<FieldT>;
    if constexpr (direct::is_optional_v<U> || direct::is_omittable_v<U>) {
      return _f.has_value();
    } else if constexpr (direct::is_unique_ptr_v<U> ||
                         direct::is_shared_ptr_v<U>) {
      return static_cast<bool>(_f);
    } else if constexpr (std::is_arithmetic_v<U> || std::is_enum_v<U> ||
                         std::is_pointer_v<U> || std::is_array_v<U> ||
                         std::is_same_v<U, std::string> ||
                         std::is_same_v<U, Bytestring> ||
                         std::is_same_v<U, rfl::msgpack::Raw> ||
                         std::is_same_v<U, Generic> ||
                         direct::direct_std_vector_any<U>::value ||
                         rfl::internal::is_extra_fields_v<U>) {
      return false;
    } else if constexpr (rfl::internal::is_flatten_field<U>::value) {
      bool any = false;
      rfl::internal::apply_to_fields(
          _f.value_, [&any](const auto&... _refs) noexcept {
            any = (false || ... ||
                   field_has_nonempty_resettable_deep(_refs));
          });
      return any;
    } else if constexpr (direct::is_wrapper_v<U> || direct::is_present_v<U>) {
      return field_has_nonempty_resettable_deep(_f.value());
    } else if constexpr (direct::is_skip_v<U>) {
      if constexpr (U::skip_deserialization_) {
        return false;
      } else {
        return field_has_nonempty_resettable_deep(_f.value());
      }
    } else if constexpr (DirectMsgPackRead<
                             direct_mp_reader_field_processors_t<
                                 U, ProcessorsType>>::template kIsDirectStruct<U> &&
                         DirectMsgPackRead<
                             direct_mp_reader_field_processors_t<
                                 U, ProcessorsType>>::template kUseInPlaceStruct<U>) {
      using FR = DirectMsgPackRead<
          direct_mp_reader_field_processors_t<U, ProcessorsType>>;
      bool any = false;
      rfl::internal::apply_to_fields(_f, [&any](const auto&... _refs) noexcept {
        any = (false || ... || FR::field_has_nonempty_resettable_deep(_refs));
      });
      return any;
    } else {
      return false;
    }
  }

  template <class CleanS>
  RFL_ALWAYS_INLINE static bool fresh_empty_flag(const CleanS& _obj) noexcept {
    return !field_has_nonempty_resettable_deep(_obj);
  }

  /// Single-leaf DOM fallback for custom Parser specializations (e.g. OBS
  /// `WireRaw`, `std::bitset`, `std::chrono::duration`, `from_native_msgpack_obj`)
  /// while keeping all enclosing structs 100% zero-DOM.
  template <class U>
  RFL_COLD static bool read_fallback_opt(MpReadCtx& _ctx,
                                         std::optional<U>& _out) {
    const std::byte* const val_start = _ctx.p;
    if (!mp_skip_value(_ctx)) return false;
    const std::span<const std::byte> slice(
        val_start, static_cast<std::size_t>(_ctx.p - val_start));
    ReadOptions leaf_opts = _ctx.opts;
    leaf_opts.max_depth = std::max(1, _ctx.opts.max_depth - _ctx.depth);
    MsgPackDoc doc;
    if (auto err = parse_doc(slice, leaf_opts, doc, true)) {
      return mp_fail_err(_ctx, std::move(*err));
    }
    const Reader r{};
    auto res = parsing::Parser<Reader, Writer, U, ProcessorsType>::read(
        r, Reader::InputVarType{&doc, doc.root});
    if (!res) {
      return mp_fail_err(_ctx, std::move(res).error());
    }
    _out.emplace(std::move(*res));
    return true;
  }

  template <class U>
  RFL_COLD static bool read_fallback_in_place(MpReadCtx& _ctx, U& _out) {
    std::optional<U> tmp;
    if (!read_fallback_opt(_ctx, tmp)) return false;
    _out = std::move(*tmp);
    return true;
  }

  template <class FieldT>
  static bool read_custom_in_place_fn(MpReadCtx& _ctx, void* _ptr) {
    return read_val_in_place(_ctx, *static_cast<FieldT*>(_ptr));
  }

  template <class FieldT>
  static bool read_custom_opt_fn(MpReadCtx& _ctx, void* _ptr) {
    return read_val_opt(_ctx, *static_cast<std::optional<FieldT>*>(_ptr));
  }

  template <class CleanF, bool _slots_mode>
  static consteval MpReadCustomFn select_custom_field_read_fn() noexcept {
    using FieldCanonPs =
        direct_mp_reader_field_processors_t<CleanF, ProcessorsType>;
    using FR = DirectMsgPackRead<FieldCanonPs>;
    if constexpr (_slots_mode && !mp_slot_is_unwrapped_v<CleanF>) {
      return &FR::template read_custom_opt_fn<CleanF>;
    } else if constexpr (FR::template kIsDirectStruct<CleanF> &&
                         FR::template kUseInPlaceStruct<CleanF>) {
      return &FR::template read_struct_in_place_fn<CleanF>;
    } else {
      return &FR::template read_custom_in_place_fn<CleanF>;
    }
  }

  template <class ExtraT, bool _slots_mode>
  static bool extra_read_fn(MpReadCtx& _ctx, void* _ptr,
                            const std::string_view _key) {
    using ValT = std::remove_cvref_t<typename ExtraT::Type>;
    std::optional<ValT> val;
    if (!read_val_opt(_ctx, val)) return false;
    if constexpr (!_slots_mode) {
      (*static_cast<ExtraT*>(_ptr))[std::string(_key)] = std::move(*val);
    } else {
      auto& sl = *static_cast<std::optional<ExtraT>*>(_ptr);
      if (!sl.has_value()) sl.emplace();
      (*sl)[std::string(_key)] = std::move(*val);
    }
    return true;
  }

  template <class CleanS, bool _slots_mode>
  struct ReadPlanHolder {
    using M = direct::StructLayoutMeta<CleanS, ProcessorsType>;
    using Names = typename M::Names;
    using FlatList = typename M::FlatList;
    using KeyTbl = direct::StructKeyTable<CleanS, typename M::CasePipeline>;
    static constexpr std::size_t kN = M::kN;
    static constexpr int kPosExtra = M::kPosExtra;

    static_assert(sizeof(typename KeyTbl::HashSlot) == 2U &&
                      alignof(typename KeyTbl::HashSlot) == 1U,
                  "StructKeyTable::HashSlot layout mismatch");

    static constexpr bool kAllNamesAscii = []() consteval {
      for (std::size_t i = 0; i < kN; ++i) {
        if (static_cast<int>(i) == kPosExtra) continue;
        for (const char c : Names::names_[i]) {
          if (static_cast<unsigned char>(c) >= 0x80U) return false;
        }
      }
      return true;
    }();

    template <std::size_t _i>
    static consteval bool is_custom_resettable() noexcept {
      if constexpr (_slots_mode || !M::kResettableMask.template test_c<_i>()) {
        return false;
      } else {
        using CleanF = std::remove_cvref_t<
            typename direct::DirectFieldPtrs<FlatList, false>::template elem_t<
                _i>>;
        return !M::kSkipDeserMask.template test_c<_i>() &&
               !rfl::internal::is_extra_fields_v<CleanF> &&
               mp_read_field_kind<CleanF, false>() == MpFieldKind::Custom;
      }
    }

    static constexpr bool kHasCustomResettable =
        []<std::size_t... _is>(std::index_sequence<_is...>) consteval {
          return (false || ... || is_custom_resettable<_is>());
        }(std::make_index_sequence<kN>{});

    RFL_COLD static void reset_custom_unseen(
        void* const* _ptrs, const std::uint64_t* _words) noexcept {
      [&]<class... Fs, std::size_t... _is>(
          rfl::internal::MemberTypeList<Fs...>, std::index_sequence<_is...>) {
        auto reset_one = [&]<std::size_t _i>() {
          if constexpr (is_custom_resettable<_i>()) {
            if ((_words[_i >> 6] & (std::uint64_t{1} << (_i & 63U))) != 0ULL) {
              using CleanF = std::remove_cvref_t<
                  rfl::internal::nth_element_t<_i, Fs...>>;
              direct::reset_unseen_field(*static_cast<CleanF*>(_ptrs[_i]));
            }
          }
        };
        (reset_one.template operator()<_is>(), ...);
      }(FlatList{}, std::make_index_sequence<kN>{});
    }

    static constexpr MpExtraReadFn kExtraReadFn = []() consteval {
      if constexpr (kPosExtra >= 0) {
        using ExtraT = std::remove_cvref_t<typename direct::DirectFieldPtrs<
            FlatList, false>::template elem_t<static_cast<std::size_t>(
            kPosExtra)>>;
        return &extra_read_fn<ExtraT, _slots_mode>;
      } else {
        return MpExtraReadFn{nullptr};
      }
    }();

    static constexpr MpResetUnseenFn kResetUnseenFn =
        kHasCustomResettable ? &reset_custom_unseen : MpResetUnseenFn{nullptr};

    static constexpr std::uint64_t mask_word(const typename M::MaskT& _m,
                                             const std::size_t _w) noexcept {
      return (_w < M::MaskT::kWords) ? _m.w[_w] : 0ULL;
    }

    static constexpr auto kFieldLayout =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          struct Layout {
            std::array<MpReadFieldDesc, kN> descs{};
            std::array<bool, kN> is_first_custom{};
            std::size_t num_custom = 0;
          };
          constexpr std::array<const char*, kN> kTags{
              &kMpTypeTag<std::remove_cvref_t<Fs>>...};
          Layout l{};
          (([&]() {
             using CleanF = std::remove_cvref_t<Fs>;
             MpReadFieldDesc d{};
             if constexpr (M::kSkipDeserMask.template test_c<_is>()) {
               d.kind = MpFieldKind::SkipField;
             } else if constexpr (rfl::internal::is_extra_fields_v<CleanF>) {
               d.kind = MpFieldKind::ExtraFields;
             } else {
               constexpr MpFieldKind kKind =
                   mp_read_field_kind<CleanF, _slots_mode>();
               d.kind = kKind;
               if constexpr (kKind == MpFieldKind::Custom) {
                 std::size_t prior = kN;
                 for (std::size_t j = 0U; j < _is; ++j) {
                   if (l.descs[j].kind == MpFieldKind::Custom &&
                       kTags[j] == kTags[_is]) {
                     prior = j;
                     break;
                   }
                 }
                 if (prior < kN) {
                   d.custom_idx = l.descs[prior].custom_idx;
                 } else {
                   d.custom_idx = static_cast<std::uint8_t>(l.num_custom++);
                   l.is_first_custom[_is] = true;
                 }
               }
             }
             l.descs[_is] = d;
           }()),
           ...);
          return l;
        }(FlatList{}, std::make_index_sequence<kN>{});

    static constexpr bool kHasCustom = (kFieldLayout.num_custom > 0U);
    static constexpr bool kUseSingleReadFn = (kFieldLayout.num_custom == 1U);
    static constexpr bool kHasCustomArr = (kFieldLayout.num_custom > 1U);
    static constexpr bool kDirectResetFn =
        (kPosExtra < 0) && (kN <= 64U) && kHasCustomResettable;
    static constexpr bool kHasAuxStruct = (kPosExtra >= 0) || (kN > 64U);
    static constexpr std::size_t kHashSlots =
        KeyTbl::kUseHashTable ? KeyTbl::kTableCap : 0U;
    static constexpr std::size_t kPlanBlobSize =
        sizeof(MpReadPlan) + kN * sizeof(MpReadFieldDesc) +
        kHashSlots * sizeof(typename KeyTbl::HashSlot);

    alignas(8) static constexpr std::array<std::byte, kPlanBlobSize> kPlanBlob =
        []() consteval {
          std::array<std::byte, kPlanBlobSize> out{};
          MpReadPlan hdr{};
          hdr.required_mask = mask_word(M::kRequiredMask, 0U);
          hdr.resettable_mask = mask_word(M::kResettableMask, 0U);
          hdr.hash_mask = KeyTbl::kUseHashTable
                              ? static_cast<std::uint16_t>(KeyTbl::kTableMask)
                              : std::uint16_t{0};
          hdr.num_fields = static_cast<std::uint8_t>(kN);
          hdr.pos_extra = static_cast<std::int8_t>(kPosExtra);
          hdr.flags = static_cast<std::uint8_t>(
              (KeyTbl::kUseWordHash ? kMpReadPlanUseWordHash : 0U) |
              (kAllNamesAscii ? kMpReadPlanAllNamesAscii : 0U) |
              (kNoExtraFields ? kMpReadPlanNoExtraFields : 0U) |
              (kFailFast ? kMpReadPlanFailFast : 0U) |
              ((M::kDefaultIfMissing || M::kHasDefaultVal)
                   ? kMpReadPlanHasDefaultOrDim
                   : 0U) |
              (_slots_mode ? kMpReadPlanSlotsMode : 0U) |
              (kDirectResetFn ? kMpReadPlanDirectResetFn : 0U) |
              (rfl::internal::DirectPackedFieldNames<Names>::kWide
                   ? kMpReadPlanWideNames
                   : 0U));
          hdr.has_custom =
              kUseSingleReadFn ? 2U : (kHasCustomArr ? 1U : 0U);
          mp_pack_trivially_copyable_into(out.data(), hdr);
          std::size_t off = sizeof(MpReadPlan);
          for (std::size_t i = 0; i < kN; ++i) {
            mp_pack_trivially_copyable_into(out.data() + off,
                                            kFieldLayout.descs[i]);
            off += sizeof(MpReadFieldDesc);
          }
          if constexpr (KeyTbl::kUseHashTable) {
            for (std::size_t i = 0; i < KeyTbl::kTableCap; ++i) {
              out[off++] = static_cast<std::byte>(KeyTbl::kHashTable[i].idx);
              out[off++] = static_cast<std::byte>(KeyTbl::kHashTable[i].tag);
            }
          }
          return out;
        }();

    static constexpr MpReadCustomFn kSingleReadFn =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          MpReadCustomFn fn = nullptr;
          if constexpr (kUseSingleReadFn) {
            (([&]() {
               if constexpr (kFieldLayout.is_first_custom[_is]) {
                 using CleanF = std::remove_cvref_t<Fs>;
                 fn = select_custom_field_read_fn<CleanF, _slots_mode>();
               }
             }()),
             ...);
          }
          return fn;
        }(FlatList{}, std::make_index_sequence<kN>{});

    static constexpr auto kCustomFns =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          if constexpr (kHasCustomArr) {
            std::array<MpReadCustomFn, kFieldLayout.num_custom> fns{};
            (([&]() {
               if constexpr (kFieldLayout.is_first_custom[_is]) {
                 using CleanF = std::remove_cvref_t<Fs>;
                 fns[kFieldLayout.descs[_is].custom_idx] =
                     select_custom_field_read_fn<CleanF, _slots_mode>();
               }
             }()),
             ...);
            return fns;
          } else {
            return std::byte{0};
          }
        }(FlatList{}, std::make_index_sequence<kN>{});

    static constexpr auto kAuxOps = []() consteval {
      if constexpr (kHasAuxStruct) {
        MpReadAuxOps ops{};
        ops.extra_read_fn = kExtraReadFn;
        ops.reset_unseen_fn = kResetUnseenFn;
        ops.required_mask_hi = mask_word(M::kRequiredMask, 1U);
        ops.resettable_mask_hi = mask_word(M::kResettableMask, 1U);
        return ops;
      } else {
        return std::byte{0};
      }
    }();

    RFL_ALWAYS_INLINE static constexpr MpReadCustomArg
    custom_arg() noexcept {
      if constexpr (kUseSingleReadFn) {
        return MpReadCustomArg(kSingleReadFn);
      } else if constexpr (kHasCustomArr) {
        return MpReadCustomArg(kCustomFns.data());
      } else {
        return MpReadCustomArg{};
      }
    }

    RFL_ALWAYS_INLINE static constexpr MpReadAuxArg aux_arg() noexcept {
      if constexpr (kDirectResetFn) {
        return MpReadAuxArg(kResetUnseenFn);
      } else if constexpr (kHasAuxStruct) {
        return MpReadAuxArg(&kAuxOps);
      } else {
        return MpReadAuxArg{};
      }
    }

    RFL_ALWAYS_INLINE static constexpr const void* packed_names_ptr() noexcept {
      return rfl::internal::DirectPackedFieldNames<Names>::kData.data;
    }

    RFL_ALWAYS_INLINE static constexpr MpReadPlanRef plan_ref(
        const bool _fresh_empty = false) noexcept {
      return MpReadPlanRef{
          kPlanBlob.data(),
          packed_names_ptr(),
          custom_arg(),
          aux_arg(),
          _fresh_empty,
      };
    }
  };

  template <class NT>
  struct NamedTupleReadPlanHolder;

  template <class... FieldTypes>
  struct NamedTupleReadPlanHolder<rfl::NamedTuple<FieldTypes...>> {
    using NT = rfl::NamedTuple<FieldTypes...>;
    using ValueList = named_tuple_value_list_t<NT>;
    static constexpr std::size_t kN = sizeof...(FieldTypes);
    static constexpr int kPosExtra = NT::pos_extra_fields();
    using MaskT = direct::FieldMask<kN>;
    using HashSlot = direct::StructKeyHashSlot;
    static constexpr std::uint8_t kEmptySlot = 0xFFU;
    static constexpr bool kUseHashTable = (kN >= 5U);

    static constexpr std::array<std::string_view, kN> kNames{
        std::remove_cvref_t<FieldTypes>::name()...};

    static constexpr bool kAllNamesAscii = []() consteval {
      for (std::size_t i = 0; i < kN; ++i) {
        if (static_cast<int>(i) == kPosExtra) continue;
        for (const char c : kNames[i]) {
          if (static_cast<unsigned char>(c) >= 0x80U) return false;
        }
      }
      return true;
    }();

    static constexpr auto kWordHashes =
        direct::compute_word_field_hashes(kNames);
    static constexpr bool kUseWordHash =
        kUseHashTable && (std::endian::native == std::endian::little) &&
        direct::field_hashes_unique(kWordHashes, kPosExtra);
    static constexpr auto kHashes =
        kUseWordHash ? kWordHashes : direct::compute_field_hashes(kNames);
    static constexpr std::size_t kTableCap =
        !kUseHashTable
            ? std::size_t{1}
            : (kN <= 64U ? std::bit_ceil(kN * 4U) : std::bit_ceil(kN * 2U));
    static constexpr std::size_t kTableMask = kTableCap - 1U;

    static constexpr MaskT kSkipDeserMask =
        direct::skip_deser_mask_v<ValueList>;

    template <class CleanF>
    static consteval bool nt_field_is_required() noexcept {
      if constexpr (rfl::internal::is_extra_fields_v<CleanF>) {
        return false;
      } else if constexpr (direct::is_default_val_v<CleanF>) {
        using Inner = typename rfl::internal::default_val_t<CleanF>::Type;
        return !(std::is_default_constructible_v<Inner> &&
                 std::is_default_constructible_v<CleanF>);
      } else {
        return kAllRequired ||
               (!direct::is_skip_v<CleanF> &&
                !direct::is_skip_deserialization_v<CleanF> &&
                parsing::is_required<CleanF, false>());
      }
    }

    static constexpr MaskT kRequiredMask =
        []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
          return direct::mask_from_flags(std::array<bool, sizeof...(Fs)>{
              nt_field_is_required<std::remove_cvref_t<Fs>>()...});
        }(ValueList{});

    static constexpr MaskT kNonExtraMask = []() consteval {
      MaskT m = MaskT::all_low();
      if constexpr (kPosExtra >= 0) m.clear(static_cast<std::size_t>(kPosExtra));
      return m;
    }();

    static constexpr bool kHasOptionalFields =
        kNonExtraMask.and_not(kRequiredMask).any();

    static constexpr MpExtraReadFn kExtraReadFn = []() consteval {
      if constexpr (kPosExtra >= 0) {
        using ExtraT = std::remove_cvref_t<
            rfl::internal::nth_element_t<static_cast<std::size_t>(kPosExtra),
                                         typename std::remove_cvref_t<
                                             FieldTypes>::Type...>>;
        return &extra_read_fn<ExtraT, true>;
      } else {
        return MpExtraReadFn{nullptr};
      }
    }();

    static constexpr std::uint64_t mask_word(const MaskT& _m,
                                             const std::size_t _w) noexcept {
      return (_w < MaskT::kWords) ? _m.w[_w] : 0ULL;
    }

    static constexpr auto kFieldLayout =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          struct Layout {
            std::array<MpReadFieldDesc, kN> descs{};
            std::array<bool, kN> is_first_custom{};
            std::size_t num_custom = 0;
          };
          constexpr std::array<const char*, kN> kTags{
              &kMpTypeTag<std::remove_cvref_t<Fs>>...};
          Layout l{};
          (([&]() {
             using CleanF = std::remove_cvref_t<Fs>;
             MpReadFieldDesc d{};
             if constexpr (kSkipDeserMask.template test_c<_is>()) {
               d.kind = MpFieldKind::SkipField;
             } else if constexpr (rfl::internal::is_extra_fields_v<CleanF>) {
               d.kind = MpFieldKind::ExtraFields;
             } else {
               constexpr MpFieldKind kKind = mp_read_field_kind<CleanF, true>();
               d.kind = kKind;
               if constexpr (kKind == MpFieldKind::Custom) {
                 std::size_t prior = kN;
                 for (std::size_t j = 0U; j < _is; ++j) {
                   if (l.descs[j].kind == MpFieldKind::Custom &&
                       kTags[j] == kTags[_is]) {
                     prior = j;
                     break;
                   }
                 }
                 if (prior < kN) {
                   d.custom_idx = l.descs[prior].custom_idx;
                 } else {
                   d.custom_idx = static_cast<std::uint8_t>(l.num_custom++);
                   l.is_first_custom[_is] = true;
                 }
               }
             }
             l.descs[_is] = d;
           }()),
           ...);
          return l;
        }(ValueList{}, std::make_index_sequence<kN>{});

    static constexpr bool kHasCustom = (kFieldLayout.num_custom > 0U);
    static constexpr bool kUseSingleReadFn = (kFieldLayout.num_custom == 1U);
    static constexpr bool kHasCustomArr = (kFieldLayout.num_custom > 1U);
    static constexpr bool kHasAuxStruct = (kPosExtra >= 0) || (kN > 64U);
    static constexpr std::size_t kNamesBlobBytes = []() consteval {
      std::size_t total = 0U;
      for (std::size_t i = 0U; i < kN; ++i) {
        total += kNames[i].size();
      }
      return total;
    }();
    static constexpr std::size_t kHashSlots = kUseHashTable ? kTableCap : 0U;
    static constexpr std::size_t kPlanBlobSize =
        sizeof(MpReadPlan) + kN * sizeof(MpReadFieldDesc) +
        kHashSlots * sizeof(HashSlot);

    static constexpr auto kPackedNames =
        rfl::internal::make_packed_field_names<kN, kNamesBlobBytes>(
            [](const std::size_t _i) constexpr { return kNames[_i]; });

    alignas(8) static constexpr std::array<std::byte, kPlanBlobSize> kPlanBlob =
        []() consteval {
          std::array<std::byte, kPlanBlobSize> out{};
          MpReadPlan hdr{};
          hdr.required_mask = mask_word(kRequiredMask, 0U);
          hdr.hash_mask = kUseHashTable
                              ? static_cast<std::uint16_t>(kTableMask)
                              : std::uint16_t{0};
          hdr.num_fields = static_cast<std::uint8_t>(kN);
          hdr.pos_extra = static_cast<std::int8_t>(kPosExtra);
          hdr.flags = static_cast<std::uint8_t>(
              (kUseWordHash ? kMpReadPlanUseWordHash : 0U) |
              (kAllNamesAscii ? kMpReadPlanAllNamesAscii : 0U) |
              (kNoExtraFields ? kMpReadPlanNoExtraFields : 0U) |
              (kFailFast ? kMpReadPlanFailFast : 0U) | kMpReadPlanSlotsMode |
              ((kNamesBlobBytes > 65535U) ? kMpReadPlanWideNames : 0U));
          hdr.has_custom =
              kUseSingleReadFn ? 2U : (kHasCustomArr ? 1U : 0U);
          mp_pack_trivially_copyable_into(out.data(), hdr);
          std::size_t off = sizeof(MpReadPlan);
          for (std::size_t i = 0; i < kN; ++i) {
            mp_pack_trivially_copyable_into(out.data() + off,
                                            kFieldLayout.descs[i]);
            off += sizeof(MpReadFieldDesc);
          }
          if constexpr (kUseHashTable) {
            std::array<HashSlot, kTableCap> hash_tbl{};
            for (std::size_t i = 0; i < kN; ++i) {
              if (static_cast<int>(i) == kPosExtra) continue;
              const std::uint32_t h = kHashes[i];
              std::size_t slot_idx = static_cast<std::size_t>(h) & kTableMask;
              while (hash_tbl[slot_idx].idx != kEmptySlot) {
                slot_idx = (slot_idx + 1U) & kTableMask;
              }
              hash_tbl[slot_idx] = HashSlot{static_cast<std::uint8_t>(i),
                                            static_cast<std::uint8_t>(h >> 24)};
            }
            for (std::size_t i = 0; i < kTableCap; ++i) {
              out[off++] = static_cast<std::byte>(hash_tbl[i].idx);
              out[off++] = static_cast<std::byte>(hash_tbl[i].tag);
            }
          }
          return out;
        }();

    static constexpr MpReadCustomFn kSingleReadFn =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          MpReadCustomFn fn = nullptr;
          if constexpr (kUseSingleReadFn) {
            (([&]() {
               if constexpr (kFieldLayout.is_first_custom[_is]) {
                 using CleanF = std::remove_cvref_t<Fs>;
                 fn = select_custom_field_read_fn<CleanF, true>();
               }
             }()),
             ...);
          }
          return fn;
        }(ValueList{}, std::make_index_sequence<kN>{});

    static constexpr auto kCustomFns =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          if constexpr (kHasCustomArr) {
            std::array<MpReadCustomFn, kFieldLayout.num_custom> fns{};
            (([&]() {
               if constexpr (kFieldLayout.is_first_custom[_is]) {
                 using CleanF = std::remove_cvref_t<Fs>;
                 fns[kFieldLayout.descs[_is].custom_idx] =
                     select_custom_field_read_fn<CleanF, true>();
               }
             }()),
             ...);
            return fns;
          } else {
            return std::byte{0};
          }
        }(ValueList{}, std::make_index_sequence<kN>{});

    static constexpr auto kAuxOps = []() consteval {
      if constexpr (kHasAuxStruct) {
        MpReadAuxOps ops{};
        ops.extra_read_fn = kExtraReadFn;
        ops.required_mask_hi = mask_word(kRequiredMask, 1U);
        return ops;
      } else {
        return std::byte{0};
      }
    }();

    RFL_ALWAYS_INLINE static constexpr MpReadCustomArg
    custom_arg() noexcept {
      if constexpr (kUseSingleReadFn) {
        return MpReadCustomArg(kSingleReadFn);
      } else if constexpr (kHasCustomArr) {
        return MpReadCustomArg(kCustomFns.data());
      } else {
        return MpReadCustomArg{};
      }
    }

    RFL_ALWAYS_INLINE static constexpr MpReadAuxArg aux_arg() noexcept {
      if constexpr (kHasAuxStruct) {
        return MpReadAuxArg(&kAuxOps);
      } else {
        return MpReadAuxArg{};
      }
    }

    RFL_ALWAYS_INLINE static constexpr MpReadPlanRef plan_ref() noexcept {
      return MpReadPlanRef{
          kPlanBlob.data(),
          kPackedNames.data,
          custom_arg(),
          aux_arg(),
          false,
      };
    }
  };

  template <class CleanS>
  RFL_NOINLINE static bool read_struct_in_place_fn(MpReadCtx& _ctx,
                                                   void* _ptr) {
    using Holder = ReadPlanHolder<CleanS, false>;
    const auto refs =
        direct::tie_flattened_fields(*static_cast<CleanS*>(_ptr));
    return mp_read_struct_table(_ctx, Holder::kPlanBlob.data(),
                                Holder::packed_names_ptr(), refs.ptrs,
                                Holder::custom_arg(), Holder::aux_arg());
  }

  template <class CleanS>
  RFL_NOINLINE static bool read_struct_in_place_ignored(
      MpReadCtx& _ctx, CleanS& _out, const std::string_view* _ignored_key) {
    using Holder = ReadPlanHolder<CleanS, false>;
    const auto refs = direct::tie_flattened_fields(_out);
    return mp_read_struct_table_ignored(
        _ctx, Holder::kPlanBlob.data(), Holder::packed_names_ptr(), refs.ptrs,
        Holder::custom_arg(), Holder::aux_arg(), _ignored_key);
  }

  template <class CleanS>
  static bool read_struct_slots(
      MpReadCtx& _ctx, std::optional<CleanS>& _out,
      const std::string_view* _ignored_key = nullptr) {
    using M = direct::StructLayoutMeta<CleanS, ProcessorsType>;
    using Holder = ReadPlanHolder<CleanS, true>;
    constexpr bool kNeedFill =
        mp_struct_slots_need_fill<CleanS, ProcessorsType>();
    if constexpr (std::is_move_constructible_v<CleanS>) {
      const MpReadPlanRef plan_ref = Holder::plan_ref();
      direct::ScopedDirectRawSlot<CleanS> raw_tmp;
      if (!read_struct_slots_into_raw<CleanS, kNeedFill>(
              _ctx, &plan_ref, raw_tmp.raw.ptr, _ignored_key)) {
        return false;
      }
      raw_tmp.raw.constructed = true;
      _out.emplace(std::move(*raw_tmp));
      return true;
    } else {
      MpDirectStructSlots<CleanS> flat_slots;
      void* ptrs[M::kN];
      [&]<std::size_t... _is>(std::index_sequence<_is...>) {
        ((ptrs[_is] = std::addressof(flat_slots.template get<_is>())), ...);
      }(std::make_index_sequence<M::kN>{});
      const bool ok =
          _ignored_key
              ? mp_read_struct_table_ignored(
                    _ctx, Holder::kPlanBlob.data(), Holder::packed_names_ptr(),
                    ptrs, Holder::custom_arg(), Holder::aux_arg(), _ignored_key)
              : mp_read_struct_table(_ctx, Holder::kPlanBlob.data(),
                                     Holder::packed_names_ptr(), ptrs,
                                     Holder::custom_arg(), Holder::aux_arg());
      if (!ok) {
        return false;
      }
      if constexpr (kNeedFill) {
        if (!fill_unseen_mp_slots<CleanS>(flat_slots)) [[unlikely]] {
          mp_set_default_opt_err(_ctx);
          return false;
        }
      }
      if constexpr (M::kPosExtra >= 0) {
        auto& ex =
            flat_slots.template get<static_cast<std::size_t>(M::kPosExtra)>();
        if (!ex.has_value()) ex.emplace();
      }
      struct EmplaceHelper {
        MpDirectStructSlots<CleanS>& slots_ref;
        RFL_ALWAYS_INLINE operator CleanS() const {
          return mp_reconstruct_from_slots<CleanS, 0>(slots_ref);
        }
      };
      if constexpr (requires { _out.emplace(EmplaceHelper{flat_slots}); }) {
        _out.emplace(EmplaceHelper{flat_slots});
      } else {
        _out.emplace(mp_reconstruct_from_slots<CleanS, 0>(flat_slots));
      }
      return true;
    }
  }

  template <class NT>
  static bool read_named_tuple_opt(
      MpReadCtx& _ctx, std::optional<NT>& _out,
      const std::string_view* _ignored_key = nullptr) {
    using NTPlan = NamedTupleReadPlanHolder<NT>;
    direct::ScopedDirectRawSlot<NT> raw_tmp;
    const MpReadPlanRef plan_ref = NTPlan::plan_ref();
    if (!read_named_tuple_slots_into_raw<NT, NTPlan::kHasOptionalFields>(
            _ctx, &plan_ref, raw_tmp.raw.ptr, _ignored_key)) {
      return false;
    }
    raw_tmp.raw.constructed = true;
    _out.emplace(std::move(*raw_tmp));
    return true;
  }

  template <class E>
  static bool read_enum(MpReadCtx& _ctx, E& _out) {
    if constexpr (rfl::internal::has_read_reflector<E>) {
      std::optional<E> tmp;
      if (!read_via_reflector_opt(_ctx, tmp)) return false;
      _out = std::move(*tmp);
      return true;
    } else if constexpr (rfl::internal::underlying_enums_v<ProcessorsType>) {
      static_assert(rfl::internal::enums::is_scoped_enum<E>,
                    "The enum must be a scoped enum in order to retrieve "
                    "the underlying value.");
      using RawT = std::underlying_type_t<E>;
      RawT raw{};
      if (!read_val_in_place(_ctx, raw)) return false;
      _out = static_cast<E>(raw);
      return true;
    } else {
      constexpr auto kEnumTransform =
          rfl::internal::enum_name_transform_v<ProcessorsType>;
      if constexpr (!rfl::internal::enums::is_flag_enum<E> &&
                    !rfl::internal::has_custom_enum_names_v<E,
                                                            ProcessorsType> &&
                    kEnumTransform == rfl::EnumNameTransform::none) {
        using ET = DirectMpEnumTable<E>;
        const std::uint8_t* const packed_names =
            ET::kN > 0U ? ET::kPackedNames.data() : nullptr;
        std::string_view sv{};
        const std::int32_t idx = mp_read_enum_name_index(
            _ctx, packed_names, ET::kN, kEnumNamesOnly,
            kEnumNamesOnly ? nullptr : &sv);
        if (idx >= 0) [[likely]] {
          if constexpr (ET::kContiguousZero) {
            _out = static_cast<E>(idx);
          } else {
            _out = DirectMpEnumValues<E>::kValues[static_cast<std::size_t>(
                idx)];
          }
          return true;
        }
        if constexpr (kEnumNamesOnly) {
          return false;
        } else {
          if (idx == -2) [[unlikely]] {
            return false;
          }
          using Underlying = std::underlying_type_t<E>;
          using ParseType = std::conditional_t<
              (sizeof(Underlying) < sizeof(int)), int,
              std::conditional_t<
                  std::is_signed_v<Underlying>,
                  std::conditional_t<
                      (sizeof(Underlying) <= sizeof(int)), int,
                      std::conditional_t<(sizeof(Underlying) <= sizeof(long)),
                                         long, long long>>,
                  std::conditional_t<
                      (sizeof(Underlying) <= sizeof(unsigned int)),
                      unsigned int,
                      std::conditional_t<
                          (sizeof(Underlying) <= sizeof(unsigned long)),
                          unsigned long, unsigned long long>>>>;
          if constexpr (std::is_signed_v<ParseType>) {
            std::int64_t val = 0;
            if (!mp_parse_enum_signed_cold(
                    _ctx, sv,
                    static_cast<std::int64_t>(
                        std::numeric_limits<ParseType>::min()),
                    static_cast<std::int64_t>(
                        std::numeric_limits<ParseType>::max()),
                    packed_names, ET::kN, val)) {
              return false;
            }
            _out = static_cast<E>(static_cast<ParseType>(val));
            return true;
          } else {
            std::uint64_t val = 0;
            if (!mp_parse_enum_unsigned_cold(
                    _ctx, sv,
                    static_cast<std::uint64_t>(
                        std::numeric_limits<ParseType>::max()),
                    packed_names, ET::kN, val)) {
              return false;
            }
            _out = static_cast<E>(static_cast<ParseType>(val));
            return true;
          }
        }
      } else {
        std::string_view sv;
        if (!mp_read_str_view(_ctx, sv)) return false;
        auto res = rfl::internal::string_to_enum_with_transform_noexcept<
            E, kEnumNamesOnly, kEnumTransform>(sv);
        if (!res) [[unlikely]] {
          return mp_fail_err(_ctx, std::move(res).error());
        }
        _out = *res;
        return true;
      }
    }
  }

  template <class U>
  static bool read_via_reflector_opt(MpReadCtx& _ctx, std::optional<U>& _slot) {
    using ReflT = std::remove_cvref_t<typename Reflector<U>::ReflType>;
    std::optional<ReflT> tmp;
    if (!read_val_opt(_ctx, tmp)) return false;
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      auto converted = Reflector<U>::to(std::move(*tmp));
      if constexpr (direct::is_result_v<decltype(converted)>) {
        if (!converted) {
          return mp_fail_err(_ctx, std::move(converted).error());
        }
        _slot.emplace(std::move(*converted));
      } else {
        _slot.emplace(std::move(converted));
      }
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return mp_fail_msg(_ctx, e.what());
    } catch (...) {
      return mp_fail_msg(
          _ctx, "Unknown exception while constructing reflected type.");
    }
#endif
    return true;
  }

  template <class U>
  static bool read_via_reflection_type_opt(MpReadCtx& _ctx,
                                           std::optional<U>& _slot) {
    using ReflT = std::remove_cvref_t<typename U::ReflectionType>;
    std::optional<ReflT> tmp;
    if (!read_val_opt(_ctx, tmp)) return false;
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      if constexpr (rfl::internal::HasFromReflectionMethod<U>) {
        auto res = U::from_reflection(std::move(*tmp));
        if constexpr (direct::is_result_v<decltype(res)>) {
          if (!res) {
            return mp_fail_err(_ctx, std::move(res).error());
          }
          _slot.emplace(std::move(*res));
        } else {
          _slot.emplace(std::move(res));
        }
      } else {
        _slot.emplace(std::move(*tmp));
      }
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return mp_fail_msg(_ctx, e.what());
    } catch (...) {
      return mp_fail_msg(
          _ctx, "Unknown exception while constructing reflected type.");
    }
#endif
    return true;
  }

  template <class U>
  static bool read_tagged_union_opt(MpReadCtx& _ctx, std::optional<U>& _out) {
    using Info = direct::TaggedUnionInfo<U>;
    using Lookup = typename Info::Lookup;
    constexpr std::string_view kDisc = Info::kDisc.string_view();
    constexpr bool kHasDefaultTag =
        rfl::internal::has_default_tag_v<ProcessorsType, Info::kDisc>;

    const std::byte* const map_start = _ctx.p;
    std::optional<std::string_view> found_disc;
    if (!mp_find_tagged_union_disc(_ctx, kDisc, found_disc)) return false;
    _ctx.p = map_start;

    std::string_view tag_sv;
    if (found_disc.has_value()) {
      tag_sv = *found_disc;
    } else if constexpr (kHasDefaultTag) {
      tag_sv =
          rfl::internal::default_tag_literal_v<ProcessorsType, Info::kDisc>
              .string_view();
    } else {
      _ctx.err =
          parsing::make_tagged_union_missing_discriminator_error(kDisc, false);
      return false;
    }

    const int alt_idx = Lookup::find(tag_sv);
    if (alt_idx < 0) {
      std::vector<std::string> allowed;
      allowed.reserve(Lookup::total_tags_);
      for (std::size_t i = 0; i < Lookup::total_tags_; ++i) {
        allowed.emplace_back(Lookup::sorted_table_[i].name);
      }
      _ctx.err = parsing::make_tagged_union_unknown_tag_error(kDisc, tag_sv,
                                                              false, allowed);
      return false;
    }

    bool ok = false;
    [&]<class... Alts, std::size_t... _is>(
        rfl::internal::MemberTypeList<Alts...>, std::index_sequence<_is...>) {
      auto parse_alt = [&]<std::size_t _i>() {
        if (static_cast<int>(_i) != alt_idx) return;
        using CleanAlt =
            std::remove_cvref_t<rfl::internal::nth_element_t<_i, Alts...>>;
        constexpr bool kIsDirect = kIsDirectStruct<CleanAlt>;
        constexpr bool kOwnsDisc =
            direct::tagged_union_owns_disc_v<CleanAlt, Info::kDisc, kIsDirect>;
        const std::string_view* const ignored = kOwnsDisc ? nullptr : &kDisc;

        std::optional<CleanAlt> alt_val;
        if constexpr (kIsDirect) {
          if constexpr (kUseInPlaceStruct<CleanAlt>) {
            alt_val.emplace();
            const MpFreshEmptyGuard fg(_ctx.fresh_empty,
                                       fresh_empty_flag(*alt_val));
            ok = ignored ? read_struct_in_place_ignored(_ctx, *alt_val, ignored)
                         : read_struct_in_place_fn<CleanAlt>(
                               _ctx, std::addressof(*alt_val));
          } else {
            ok = read_struct_slots(_ctx, alt_val, ignored);
          }
        } else if constexpr (kIsDirectNamedTuple<CleanAlt>) {
          ok = read_named_tuple_opt(_ctx, alt_val, ignored);
        } else if constexpr (direct::is_direct_empty_struct_v<CleanAlt> ||
                             is_direct_mp_empty_named_tuple_v<CleanAlt>) {
          ok = mp_read_empty_struct(_ctx, kNoExtraFields, kFailFast, ignored);
          if (ok) alt_val.emplace();
        } else {
          ok = read_val_opt(_ctx, alt_val);
        }

        if (ok) {
          _out.emplace(std::move(*alt_val));
        } else if (!_ctx.hit_msgpackr_record && _ctx.err) {
          _ctx.err = parsing::make_tagged_union_alternative_error(
              kDisc, tag_sv, std::move(*_ctx.err));
        }
      };
      (parse_alt.template operator()<_is>(), ...);
    }(typename Info::AltsList{}, std::make_index_sequence<Info::kNumAlts>{});
    return ok;
  }

  template <class Var>
  static bool read_variant_opt(MpReadCtx& _ctx, std::optional<Var>& _out) {
    if constexpr (direct::all_fields_pack_v<Var>) {
      return read_fallback_opt(_ctx, _out);
    } else {
      using Pack = direct::type_pack_t<Var>;
      const std::byte* const start_p = _ctx.p;
      std::vector<Error> errs;
      bool matched = false;
      [&]<class... Alts, std::size_t... _is>(
          rfl::internal::MemberTypeList<Alts...>, std::index_sequence<_is...>) {
        auto try_alt = [&]<std::size_t _i>() {
          if (matched || _ctx.hit_msgpackr_record) return;
          using Alt =
              std::remove_cvref_t<rfl::internal::nth_element_t<_i, Alts...>>;
          _ctx.p = start_p;
          _ctx.err.reset();
          std::optional<Alt> tmp;
          if (read_val_opt(_ctx, tmp)) {
            if constexpr (direct::is_rfl_variant_v<Var>) {
              _out.emplace(Var(std::move(*tmp)));
            } else {
              _out.emplace(std::in_place_index<_i>, std::move(*tmp));
            }
            matched = true;
          } else if (!_ctx.hit_msgpackr_record && _ctx.err) {
            errs.push_back(std::move(*_ctx.err));
            _ctx.err.reset();
          }
        };
        (try_alt.template operator()<_is>(), ...);
      }(Pack{}, std::make_index_sequence<[]<class... Ts>(
                    rfl::internal::MemberTypeList<Ts...>) consteval {
                  return sizeof...(Ts);
                }(Pack{})>{});
      if (matched) return true;
      if (_ctx.hit_msgpackr_record) return false;
      _ctx.p = start_p;
      _ctx.err = errs.empty() ? Error("Could not parse variant.")
                              : parsing::to_single_error(std::move(errs));
      return false;
    }
  }

  template <class Tup>
  static bool read_tuple_opt(MpReadCtx& _ctx, std::optional<Tup>& _out) {
    constexpr std::size_t kSz = direct::tuple_size_any_v<Tup>;
    std::uint32_t count = 0;
    if (!mp_read_array_header(_ctx, count)) return false;
    if (count > kSz) {
      _ctx.err = parsing::make_tuple_too_many_fields_error(kSz);
      return false;
    }
    ++_ctx.depth;
    struct PopDepth {
      int& d;
      ~PopDepth() noexcept { --d; }
    } guard{_ctx.depth};

    using Pack = direct::type_pack_t<Tup>;
    bool ok = true;
    auto parse_all = [&]<class... Ts, std::size_t... _is>(
                         rfl::internal::MemberTypeList<Ts...>,
                         std::index_sequence<_is...>) {
      std::tuple<std::optional<std::remove_cvref_t<Ts>>...> elem_slots;
      auto read_one = [&]<std::size_t _i>() {
        if (!ok) return;
        using ElemT =
            std::remove_cvref_t<rfl::internal::nth_element_t<_i, Ts...>>;
        if (_i < count) {
          if (!read_val_opt(_ctx, std::get<_i>(elem_slots))) {
            ok = false;
            if (!_ctx.hit_msgpackr_record && _ctx.err) {
              _ctx.err = parsing::make_tuple_element_parse_error(
                  _i, std::move(*_ctx.err));
            }
          }
        } else if constexpr (kDefaultIfMissing ||
                             !parsing::is_required<ElemT, false>()) {
          if constexpr (std::is_default_constructible_v<ElemT>) {
            std::get<_i>(elem_slots).emplace();
          } else {
            ok = false;
            _ctx.err = parsing::make_tuple_missing_required_error(_i);
          }
        } else {
          ok = false;
          _ctx.err = parsing::make_tuple_missing_required_error(_i);
        }
      };
      (read_one.template operator()<_is>(), ...);
      if (ok) {
        _out.emplace(std::move(*std::get<_is>(elem_slots))...);
      }
    };
    parse_all(Pack{}, std::make_index_sequence<kSz>{});
    return ok;
  }

  template <class T>
  static bool read_val_in_place(MpReadCtx& _ctx, T& _out) {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, rfl::msgpack::Raw>) {
      return mp_read_raw(_ctx, _out);
    } else if constexpr (has_direct_codec_read_v<U>) {
      return read_direct_codec_in_place(_ctx, _out);
    } else if constexpr (Reader::template has_custom_constructor<U>) {
      return read_fallback_in_place(_ctx, _out);
    } else if constexpr (direct::has_effective_read_reflector_v<U>) {
      std::optional<U> tmp;
      if (!read_via_reflector_opt(_ctx, tmp)) return false;
      _out = std::move(*tmp);
      return true;
    } else if constexpr (std::is_same_v<U, bool>) {
      return mp_read_bool(_ctx, _out);
    } else if constexpr (std::is_floating_point_v<U>) {
      double d = 0.0;
      if (!mp_read_f64_fast(_ctx, d)) return false;
      _out = static_cast<U>(d);
      return true;
    } else if constexpr (std::is_unsigned_v<U>) {
      std::uint64_t u = 0;
      if (!mp_read_u64_fast(_ctx, u,
                            static_cast<std::uint64_t>(
                                std::numeric_limits<U>::max()))) {
        return false;
      }
      _out = static_cast<U>(u);
      return true;
    } else if constexpr (std::is_integral_v<U>) {
      std::int64_t v = 0;
      if (!mp_read_i64_fast(
              _ctx, v, static_cast<std::int64_t>(std::numeric_limits<U>::min()),
              static_cast<std::int64_t>(std::numeric_limits<U>::max()))) {
        return false;
      }
      _out = static_cast<U>(v);
      return true;
    } else if constexpr (std::is_same_v<U, std::string>) {
      return mp_read_string(_ctx, _out);
    } else if constexpr (direct::is_bytestring_v<U> ||
                         direct::is_vectorstring_v<U>) {
      using Elem = typename U::value_type;
      std::span<const std::byte> sp;
      if (!mp_read_bin_span(_ctx, sp)) return false;
      const auto* data = rfl::internal::ptr_cast<const Elem*>(sp.data());
      _out.assign(data, data + sp.size());
      return true;
    } else if constexpr (std::is_same_v<U, Generic>) {
      return mp_read_generic(_ctx, _out);
    } else if constexpr (direct::is_optional_v<U>) {
      _out.reset();
      if (mp_is_nil_fast(_ctx)) {
        return true;
      }
      return read_val_opt(_ctx, _out);
    } else if constexpr (direct::is_omittable_v<U>) {
      _out.reset();
      return read_val_opt(_ctx, _out.optional());
    } else if constexpr (direct::is_unique_ptr_v<U> ||
                         direct::is_shared_ptr_v<U>) {
      if (mp_is_nil_fast(_ctx)) {
        _out.reset();
        return true;
      }
      using Inner = typename U::element_type;
      std::optional<Inner> tmp;
      if (!read_val_opt(_ctx, tmp)) return false;
      if constexpr (direct::is_unique_ptr_v<U>) {
        _out = std::make_unique<Inner>(std::move(*tmp));
      } else {
        _out = std::make_shared<Inner>(std::move(*tmp));
      }
      return true;
    } else if constexpr (direct::is_box_v<U> || direct::is_ref_v<U>) {
      std::optional<U> tmp;
      if (!read_val_opt(_ctx, tmp)) return false;
      _out = std::move(*tmp);
      return true;
    } else if constexpr (direct::is_wrapper_v<U> || direct::is_present_v<U>) {
      return read_val_in_place(_ctx, _out.value());
    } else if constexpr (direct::is_skip_v<U>) {
      if constexpr (U::skip_deserialization_) {
        return mp_skip_value(_ctx);
      } else {
        return read_val_in_place(_ctx, _out.value());
      }
    } else if constexpr (rfl::internal::is_validator_v<U>) {
      using Inner = typename U::ValueType;
      if constexpr (requires(U& _dst, Inner&& _v) {
                      U::assign_validated_fast(_dst, std::move(_v));
                    } && direct::is_default_init_safe<Inner>()) {
        Inner val{};
        const MpFreshEmptyGuard fg(_ctx.fresh_empty, fresh_empty_flag(val));
        if (!read_val_in_place(_ctx, val)) return false;
        if (U::assign_validated_fast(_out, std::move(val))) [[likely]] {
          return true;
        }
        return mp_fail_validator_cold<U>(_ctx, std::move(val));
      } else {
        std::optional<U> tmp;
        if (!read_val_opt(_ctx, tmp)) return false;
        _out = std::move(*tmp);
        return true;
      }
    } else if constexpr (rfl::internal::is_literal_v<U> &&
                         !rfl::internal::has_read_reflector<U>) {
      std::optional<U> tmp;
      if (!read_val_opt(_ctx, tmp)) return false;
      _out = std::move(*tmp);
      return true;
    } else if constexpr (direct::is_filepath_v<U>) {
      std::string s;
      if (!mp_read_string(_ctx, s)) return false;
      _out = U(std::u8string_view(reinterpret_cast<const char8_t*>(s.data()),
                                  s.size()));
      return true;
    } else if constexpr (rfl::internal::enums::is_non_byte_enum<U>) {
      return read_enum(_ctx, _out);
    } else if constexpr (direct::direct_std_vector_any<U>::value) {
      using E = typename direct::direct_std_vector_any<U>::elem_type;
      if constexpr (std::is_same_v<E, double>) {
        return mp_read_vec_f64(_ctx, _out);
      } else if constexpr (std::is_same_v<E, float>) {
        return mp_read_vec_f32(_ctx, _out);
      } else if constexpr (std::is_same_v<E, std::int32_t>) {
        return mp_read_vec_i32(_ctx, _out);
      } else if constexpr (std::is_same_v<E, std::int64_t>) {
        return mp_read_vec_i64(_ctx, _out);
      } else if constexpr (std::is_same_v<E, std::uint32_t>) {
        return mp_read_vec_u32(_ctx, _out);
      } else if constexpr (std::is_same_v<E, std::uint64_t>) {
        return mp_read_vec_u64(_ctx, _out);
      } else if constexpr (std::is_same_v<E, std::string>) {
        return mp_read_vec_str(_ctx, _out);
      } else if constexpr (std::is_same_v<E, bool>) {
        return mp_read_vec_bool(_ctx, _out);
      } else if constexpr (std::is_same_v<E, std::vector<double>>) {
        return mp_read_vec_vec_f64(_ctx, _out);
      } else {
        std::uint32_t count = 0;
        if (!mp_read_array_header(_ctx, count)) return false;
        ++_ctx.depth;
        struct PopDepth {
          int& d;
          ~PopDepth() noexcept { --d; }
        } guard{_ctx.depth};
        _out.clear();
        _out.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
          if constexpr (mp_is_default_init_safe<E>()) {
            _out.emplace_back();
            const MpFreshEmptyGuard fg(_ctx.fresh_empty,
                                       fresh_empty_flag(_out.back()));
            if (!read_val_in_place(_ctx, _out.back())) {
              mp_wrap_elem_err(_ctx, i);
              return false;
            }
          } else {
            std::optional<E> elem;
            if (!read_val_opt(_ctx, elem)) {
              mp_wrap_elem_err(_ctx, i);
              return false;
            }
            _out.emplace_back(std::move(*elem));
          }
        }
        return true;
      }
    } else if constexpr (direct::is_direct_seq_container_v<U> ||
                         direct::is_direct_set_container_v<U>) {
      using E = std::remove_cvref_t<typename U::value_type>;
      std::uint32_t count = 0;
      if (!mp_read_array_header(_ctx, count)) return false;
      ++_ctx.depth;
      struct PopDepth {
        int& d;
        ~PopDepth() noexcept { --d; }
      } guard{_ctx.depth};
      _out.clear();
      for (std::uint32_t i = 0; i < count; ++i) {
        std::optional<E> elem;
        if (!read_val_opt(_ctx, elem)) {
          mp_wrap_elem_err(_ctx, i);
          return false;
        }
        if constexpr (direct::is_direct_set_container_v<U>) {
          _out.insert(std::move(*elem));
        } else {
          _out.emplace_back(std::move(*elem));
        }
      }
      return true;
    } else if constexpr (direct::is_array_v<U>) {
      constexpr std::size_t kN = std::tuple_size_v<U>;
      std::uint32_t count = 0;
      if (!mp_read_array_header(_ctx, count)) return false;
      if (count != kN) {
        if (count > kN) {
          _ctx.err = parsing::make_tuple_too_many_fields_error(kN);
        } else {
          _ctx.err = parsing::make_tuple_missing_required_error(count);
        }
        return false;
      }
      ++_ctx.depth;
      struct PopDepth {
        int& d;
        ~PopDepth() noexcept { --d; }
      } guard{_ctx.depth};
      const MpFreshEmptyGuard fg(_ctx.fresh_empty, false);
      for (std::size_t i = 0; i < kN; ++i) {
        if (!read_val_in_place(_ctx, _out[i])) {
          if (!_ctx.hit_msgpackr_record && _ctx.err) {
            _ctx.err =
                parsing::make_tuple_element_parse_error(i, std::move(*_ctx.err));
          }
          return false;
        }
      }
      return true;
    } else if constexpr (direct::is_rfl_array_v<U>) {
      return read_val_in_place(_ctx, _out.arr_);
    } else if constexpr (direct::is_direct_str_map_v<U>) {
      using ValT = std::remove_cvref_t<typename U::mapped_type>;
      std::uint32_t count = 0;
      if (!mp_read_map_header(_ctx, count)) return false;
      ++_ctx.depth;
      struct PopDepth {
        int& d;
        ~PopDepth() noexcept { --d; }
      } guard{_ctx.depth};
      _out.clear();
      for (std::uint32_t i = 0; i < count; ++i) {
        std::string_view ksv;
        if (!mp_read_map_key_str(_ctx, i, ksv)) return false;
        if (mp_is_undefined_consume(_ctx)) continue;
        std::optional<ValT> val;
        if (!read_val_opt(_ctx, val)) {
          mp_wrap_field_err(_ctx, ksv);
          return false;
        }
        _out[std::string(ksv.data(), ksv.size())] = std::move(*val);
      }
      return true;
    } else if constexpr (direct::is_pair_v<U> || direct::is_tuple_v<U> ||
                         direct::is_rfl_tuple_v<U>) {
      std::optional<U> tmp;
      if (!read_tuple_opt(_ctx, tmp)) return false;
      _out = std::move(*tmp);
      return true;
    } else if constexpr (direct::is_tagged_union_v<U>) {
      std::optional<U> tmp;
      if (!read_tagged_union_opt(_ctx, tmp)) return false;
      _out = std::move(*tmp);
      return true;
    } else if constexpr (direct::is_variant_v<U> ||
                         direct::is_rfl_variant_v<U>) {
      std::optional<U> tmp;
      if (!read_variant_opt(_ctx, tmp)) return false;
      _out = std::move(*tmp);
      return true;
    } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
      std::optional<U> tmp;
      if (!read_via_reflection_type_opt(_ctx, tmp)) return false;
      _out = std::move(*tmp);
      return true;
    } else if constexpr (kIsDirectStruct<U>) {
      if constexpr (kUseInPlaceStruct<U>) {
        return read_struct_in_place_fn<U>(_ctx, std::addressof(_out));
      } else if constexpr (std::is_move_assignable_v<U>) {
        std::optional<U> tmp;
        if (!read_struct_slots(_ctx, tmp, nullptr)) return false;
        _out = std::move(*tmp);
        return true;
      } else {
        return read_fallback_in_place(_ctx, _out);
      }
    } else if constexpr (kIsDirectNamedTuple<U>) {
      if constexpr (std::is_move_assignable_v<U>) {
        std::optional<U> tmp;
        if (!read_named_tuple_opt(_ctx, tmp, nullptr)) return false;
        _out = std::move(*tmp);
        return true;
      } else {
        return read_fallback_in_place(_ctx, _out);
      }
    } else if constexpr (direct::is_direct_empty_struct_v<U> ||
                         is_direct_mp_empty_named_tuple_v<U>) {
      return mp_read_empty_struct(_ctx, kNoExtraFields, kFailFast, nullptr);
    } else {
      return read_fallback_in_place(_ctx, _out);
    }
  }

  template <class T>
  static bool read_val_opt(MpReadCtx& _ctx, std::optional<T>& _out) {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, rfl::msgpack::Raw>) {
      return mp_read_raw(_ctx, _out.emplace());
    } else if constexpr (std::is_same_v<U, Generic>) {
      return mp_read_generic(_ctx, _out.emplace());
    } else if constexpr (has_direct_codec_read_v<U>) {
      return read_direct_codec_opt(_ctx, _out);
    } else if constexpr (Reader::template has_custom_constructor<U>) {
      return read_fallback_opt(_ctx, _out);
    } else if constexpr (direct::has_effective_read_reflector_v<U>) {
      return read_via_reflector_opt(_ctx, _out);
    } else if constexpr (direct::is_optional_v<U>) {
      auto& inner_opt = _out.emplace(std::nullopt);
      if (mp_is_nil_fast(_ctx)) {
        return true;
      }
      if (!read_val_opt(_ctx, inner_opt)) [[unlikely]] {
        _out.reset();
        return false;
      }
      return true;
    } else if constexpr (direct::is_omittable_v<U>) {
      auto& om = _out.emplace();
      if (!read_val_opt(_ctx, om.optional())) [[unlikely]] {
        _out.reset();
        return false;
      }
      return true;
    } else if constexpr (direct::is_box_v<U>) {
      using Inner = typename direct::is_box<U>::element_type;
      std::optional<Inner> tmp;
      if (!read_val_opt(_ctx, tmp)) return false;
      _out.emplace(U::make(std::move(*tmp)));
      return true;
    } else if constexpr (direct::is_ref_v<U>) {
      using Inner = typename direct::is_ref<U>::element_type;
      std::optional<Inner> tmp;
      if (!read_val_opt(_ctx, tmp)) return false;
      _out.emplace(U::make(std::move(*tmp)));
      return true;
    } else if constexpr (direct::is_wrapper_v<U>) {
      using Inner = typename direct::is_wrapper<U>::inner_type;
      std::optional<Inner> tmp;
      if (!read_val_opt(_ctx, tmp)) return false;
      _out.emplace(std::move(*tmp));
      return true;
    } else if constexpr (direct::is_present_v<U>) {
      using Inner = typename U::Type;
      if constexpr (direct::is_optional_v<Inner>) {
        auto& pres = _out.emplace();
        if (mp_is_nil_fast(_ctx)) {
          return true;
        }
        if (!read_val_opt(_ctx, pres.value())) [[unlikely]] {
          _out.reset();
          return false;
        }
        return true;
      } else if constexpr (direct::is_omittable_v<Inner>) {
        auto& pres = _out.emplace();
        if (!read_val_opt(_ctx, pres.value().optional())) [[unlikely]] {
          _out.reset();
          return false;
        }
        return true;
      } else {
        std::optional<Inner> tmp;
        if (!read_val_opt(_ctx, tmp)) return false;
        _out.emplace(std::move(*tmp));
        return true;
      }
    } else if constexpr (direct::is_skip_v<U>) {
      if constexpr (U::skip_deserialization_) {
        if (!mp_skip_value(_ctx)) return false;
        if constexpr (std::is_default_constructible_v<U>) {
          _out.emplace();
          return true;
        } else {
          return read_fallback_opt(_ctx, _out);
        }
      } else {
        using Inner = typename U::Type;
        std::optional<Inner> tmp;
        if (!read_val_opt(_ctx, tmp)) return false;
        _out.emplace(std::move(*tmp));
        return true;
      }
    } else if constexpr (rfl::internal::is_validator_v<U>) {
      using Inner = typename U::ValueType;
      if constexpr (requires(std::optional<U>& _s, Inner&& _v) {
                      U::emplace_validated_fast(_s, std::move(_v));
                    } && direct::is_default_init_safe<Inner>()) {
        Inner val{};
        const MpFreshEmptyGuard fg(_ctx.fresh_empty, fresh_empty_flag(val));
        if (!read_val_in_place(_ctx, val)) return false;
        if (U::emplace_validated_fast(_out, std::move(val))) [[likely]] {
          return true;
        }
        return mp_fail_validator_cold<U>(_ctx, std::move(val));
      } else if constexpr (direct::is_default_init_safe<Inner>()) {
        Inner val{};
        const MpFreshEmptyGuard fg(_ctx.fresh_empty, fresh_empty_flag(val));
        if (!read_val_in_place(_ctx, val)) return false;
        auto res = U::from_value(std::move(val));
        if (!res) [[unlikely]] {
          return mp_fail_err(_ctx, std::move(res).error());
        }
        _out.emplace(std::move(*res));
        return true;
      } else {
        std::optional<Inner> tmp;
        if (!read_val_opt(_ctx, tmp)) return false;
        if constexpr (requires(std::optional<U>& _s, Inner&& _v) {
                        U::emplace_validated_fast(_s, std::move(_v));
                      }) {
          if (U::emplace_validated_fast(_out, std::move(*tmp))) [[likely]] {
            return true;
          }
          return mp_fail_validator_cold<U>(_ctx, std::move(*tmp));
        } else {
          auto res = U::from_value(std::move(*tmp));
          if (!res) [[unlikely]] {
            return mp_fail_err(_ctx, std::move(res).error());
          }
          _out.emplace(std::move(*res));
          return true;
        }
      }
    } else if constexpr (rfl::internal::is_literal_v<U> &&
                         !rfl::internal::has_read_reflector<U>) {
      std::string_view sv;
      if (!mp_read_str_view(_ctx, sv)) return false;
      for (std::size_t i = 0; i < direct::DirectLiteralStrings<U>::count_;
           ++i) {
        if (direct::DirectLiteralStrings<U>::names_[i] == sv) [[likely]] {
          auto res = U::from_value(static_cast<typename U::ValueType>(i));
          _out.emplace(std::move(*res));
          return true;
        }
      }
      auto res = U::from_string(std::string(sv));
      return mp_fail_err(_ctx, std::move(res).error());
    } else if constexpr (direct::is_pair_v<U> || direct::is_tuple_v<U> ||
                         direct::is_rfl_tuple_v<U>) {
      return read_tuple_opt(_ctx, _out);
    } else if constexpr (direct::is_tagged_union_v<U>) {
      return read_tagged_union_opt(_ctx, _out);
    } else if constexpr (direct::is_variant_v<U> ||
                         direct::is_rfl_variant_v<U>) {
      return read_variant_opt(_ctx, _out);
    } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
      return read_via_reflection_type_opt(_ctx, _out);
    } else if constexpr (kIsDirectStruct<U>) {
      if constexpr (kUseInPlaceStruct<U>) {
        if constexpr (std::is_nothrow_default_constructible_v<U>) {
          _out.emplace();
        } else {
#if RFL_HAS_EXCEPTIONS
          try {
#endif
            _out.emplace();
#if RFL_HAS_EXCEPTIONS
          } catch (const std::exception& e) {
            return mp_fail_msg(_ctx, e.what());
          } catch (...) {
            return mp_fail_msg(
                _ctx, "Unknown exception constructing default value.");
          }
#endif
        }
        const MpFreshEmptyGuard fg(_ctx.fresh_empty, fresh_empty_flag(*_out));
        return read_struct_in_place_fn<U>(_ctx, std::addressof(*_out));
      } else {
        return read_struct_slots(_ctx, _out, nullptr);
      }
    } else if constexpr (kIsDirectNamedTuple<U>) {
      return read_named_tuple_opt(_ctx, _out, nullptr);
    } else if constexpr (direct::is_direct_empty_struct_v<U> ||
                         is_direct_mp_empty_named_tuple_v<U>) {
      if (!mp_read_empty_struct(_ctx, kNoExtraFields, kFailFast, nullptr)) {
        return false;
      }
      _out.emplace();
      return true;
    } else if constexpr (mp_is_default_init_safe<U>()) {
      auto& v = _out.emplace();
      const MpFreshEmptyGuard fg(_ctx.fresh_empty, fresh_empty_flag(v));
      return read_val_in_place(_ctx, v);
    } else {
      return read_fallback_opt(_ctx, _out);
    }
  }
};

}  // namespace rfl::msgpack::native::internal

#endif
