#ifndef RFL_MSGPACK_INTERNAL_DIRECTMSGPACKREAD_HPP_
#define RFL_MSGPACK_INTERNAL_DIRECTMSGPACKREAD_HPP_

#include <algorithm>
#include <array>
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
#include "../../internal/HasFromReflectionMethod.hpp"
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
  } else if constexpr (Reader::template has_custom_constructor<U> ||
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
  } else if constexpr (std::is_same_v<U, Bytestring>) {
    return MpFieldKind::Bytestring;
  } else if constexpr (std::is_same_v<U, Generic>) {
    return MpFieldKind::Generic;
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
  } else if constexpr (std::is_same_v<U, std::optional<Generic>>) {
    return MpFieldKind::OptGeneric;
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
  } else if constexpr (std::is_same_v<U, std::vector<bool>>) {
    return MpFieldKind::VecBool;
  } else if constexpr (std::is_same_v<U, std::vector<std::int32_t>>) {
    return MpFieldKind::VecI32;
  } else if constexpr (std::is_same_v<U, std::vector<std::int64_t>>) {
    return MpFieldKind::VecI64;
  } else if constexpr (std::is_same_v<U, std::vector<std::uint32_t>>) {
    return MpFieldKind::VecU32;
  } else if constexpr (std::is_same_v<U, std::vector<std::uint64_t>>) {
    return MpFieldKind::VecU64;
  } else if constexpr (std::is_same_v<U, std::vector<float>>) {
    return MpFieldKind::VecF32;
  } else if constexpr (std::is_same_v<U, std::vector<double>>) {
    return MpFieldKind::VecF64;
  } else if constexpr (std::is_same_v<U, std::vector<std::string>>) {
    return MpFieldKind::VecString;
  } else if constexpr (std::is_same_v<U, std::vector<std::vector<double>>>) {
    return MpFieldKind::VecVecF64;
  } else {
    return MpFieldKind::Custom;
  }
}

// ---------------------------------------------------------------------------
// Table-Driven Zero-DOM Direct MessagePack Reader
// ---------------------------------------------------------------------------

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
      !Reader::template has_custom_constructor<std::remove_cvref_t<T>>;

  template <class CleanS>
  static constexpr bool kUseInPlaceStruct = []() consteval {
    using M = direct::StructLayoutMeta<CleanS, ProcessorsType>;
    if constexpr (M::kDefaultIfMissing || M::kHasDefaultVal) {
      return true;
    } else {
      return direct::is_default_init_safe<CleanS>();
    }
  }();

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
      _ctx.err = std::move(*err);
      return false;
    }
    const Reader r{};
    auto res = parsing::Parser<Reader, Writer, U, ProcessorsType>::read(
        r, Reader::InputVarType{&doc, doc.root});
    if (!res) {
      _ctx.err = std::move(res).error();
      return false;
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

    static constexpr std::array<MpReadFieldDesc, kN> kDescs =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          std::array<MpReadFieldDesc, kN> out{};
          (([&]() {
             using CleanF = std::remove_cvref_t<Fs>;
             MpReadFieldDesc d{};
             if constexpr (M::kSkipDeserMask.template test_c<_is>()) {
               d.kind = MpFieldKind::SkipField;
               d.flags = kMpReadSkipDeser;
             } else if constexpr (rfl::internal::is_extra_fields_v<CleanF>) {
               d.kind = MpFieldKind::ExtraFields;
             } else {
               constexpr MpFieldKind kKind =
                   mp_read_field_kind<CleanF, _slots_mode>();
               d.kind = kKind;
               if constexpr (kKind == MpFieldKind::Custom) {
                 if constexpr (_slots_mode) {
                   d.read_fn = &read_custom_opt_fn<CleanF>;
                 } else {
                   d.read_fn = &read_custom_in_place_fn<CleanF>;
                 }
               }
             }
             out[_is] = d;
           }()),
           ...);
          return out;
        }(FlatList{}, std::make_index_sequence<kN>{});

    static constexpr bool kHasCustomResettable = []() consteval {
      if constexpr (_slots_mode) return false;
      for (std::size_t i = 0; i < kN; ++i) {
        if (M::kResettableMask.test(i) &&
            kDescs[i].kind == MpFieldKind::Custom) {
          return true;
        }
      }
      return false;
    }();

    RFL_COLD static void reset_custom_unseen(
        void* const* _ptrs, const std::uint64_t* _words) noexcept {
      [&]<class... Fs, std::size_t... _is>(
          rfl::internal::MemberTypeList<Fs...>, std::index_sequence<_is...>) {
        auto reset_one = [&]<std::size_t _i>() {
          if constexpr (M::kResettableMask.template test_c<_i>() &&
                        kDescs[_i].kind == MpFieldKind::Custom) {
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

    static constexpr MpReadPlan kPlan{
        Names::names_.data(),
        KeyTbl::kUseHashTable
            ? static_cast<const void*>(KeyTbl::kHashTable.data())
            : nullptr,
        static_cast<std::uint32_t>(KeyTbl::kTableMask),
        static_cast<std::uint16_t>(kN),
        static_cast<std::int16_t>(kPosExtra),
        {mask_word(M::kRequiredMask, 0U), mask_word(M::kRequiredMask, 1U)},
        {mask_word(M::kResettableMask, 0U), mask_word(M::kResettableMask, 1U)},
        {mask_word(M::kSkipDeserMask, 0U), mask_word(M::kSkipDeserMask, 1U)},
        KeyTbl::kUseWordHash,
        kAllNamesAscii,
        kNoExtraFields,
        kFailFast,
        M::kDefaultIfMissing || M::kHasDefaultVal,
        _slots_mode,
        kDescs.data(),
        kExtraReadFn,
        kResetUnseenFn,
    };
  };

  template <class CleanS>
  RFL_NOINLINE static bool read_struct_in_place(
      MpReadCtx& _ctx, CleanS& _out,
      const std::string_view* _ignored_key = nullptr) {
    const auto refs = direct::tie_flattened_fields(_out);
    return mp_read_struct_table(_ctx, &ReadPlanHolder<CleanS, false>::kPlan,
                                refs.ptrs, _ignored_key);
  }

  template <class CleanS>
  RFL_NOINLINE static bool read_struct_slots(
      MpReadCtx& _ctx, std::optional<CleanS>& _out,
      const std::string_view* _ignored_key = nullptr) {
    using M = direct::StructLayoutMeta<CleanS, ProcessorsType>;
    direct::DirectFlatSlots<typename M::FlatList> flat_slots;
    void* ptrs[M::kN];
    [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      ((ptrs[_is] = std::addressof(direct::get_slot<_is>(flat_slots))), ...);
    }(std::make_index_sequence<M::kN>{});
    if (!mp_read_struct_table(_ctx, &ReadPlanHolder<CleanS, true>::kPlan, ptrs,
                              _ignored_key)) {
      return false;
    }
    if constexpr (M::kHasOptionalFields) {
      if (!direct::fill_unseen_slots_cold<CleanS, ProcessorsType>(flat_slots)) {
        _ctx.err = Error("Failed to default-construct optional field.");
        return false;
      }
    }
    if constexpr (M::kPosExtra >= 0) {
      auto& ex =
          direct::get_slot<static_cast<std::size_t>(M::kPosExtra)>(flat_slots);
      if (!ex.has_value()) ex.emplace();
    }
    direct::emplace_reconstructed_from_slots<CleanS>(_out, flat_slots);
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
      std::string_view sv;
      if (!mp_read_str_view(_ctx, sv)) return false;
      constexpr auto kEnumTransform =
          rfl::internal::enum_name_transform_v<ProcessorsType>;
      if constexpr (!rfl::internal::enums::is_flag_enum<E> &&
                    !rfl::internal::has_custom_enum_names_v<E,
                                                            ProcessorsType>) {
        if (const auto r = rfl::internal::enums::from_string<E>(sv); r)
            [[likely]] {
          _out = *r;
          return true;
        }
      }
      auto res = rfl::internal::string_to_enum_with_transform_noexcept<
          E, kEnumNamesOnly, kEnumTransform>(sv);
      if (!res) [[unlikely]] {
        _ctx.err = std::move(res).error();
        return false;
      }
      _out = *res;
      return true;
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
          _ctx.err = std::move(converted).error();
          return false;
        }
        _slot.emplace(std::move(*converted));
      } else {
        _slot.emplace(std::move(converted));
      }
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      _ctx.err = Error(e.what());
      return false;
    } catch (...) {
      _ctx.err = Error("Unknown exception while constructing reflected type.");
      return false;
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
            _ctx.err = std::move(res).error();
            return false;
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
      _ctx.err = Error(e.what());
      return false;
    } catch (...) {
      _ctx.err = Error("Unknown exception while constructing reflected type.");
      return false;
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
            ok = read_struct_in_place(_ctx, *alt_val, ignored);
          } else {
            ok = read_struct_slots(_ctx, alt_val, ignored);
          }
        } else if constexpr (direct::is_direct_empty_struct_v<CleanAlt>) {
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
      if (mp_is_nil_fast(_ctx)) {
        _out.reset();
        return true;
      }
      using Inner = typename U::value_type;
      if constexpr (direct::is_default_init_safe<Inner>()) {
        return read_val_in_place(_ctx, _out.emplace());
      } else {
        std::optional<Inner> tmp;
        if (!read_val_opt(_ctx, tmp)) return false;
        _out.emplace(std::move(*tmp));
        return true;
      }
    } else if constexpr (direct::is_omittable_v<U>) {
      using Inner = typename U::value_type;
      if constexpr (direct::is_default_init_safe<Inner>()) {
        return read_val_in_place(_ctx, _out.emplace());
      } else {
        std::optional<Inner> tmp;
        if (!read_val_opt(_ctx, tmp)) return false;
        _out.emplace(std::move(*tmp));
        return true;
      }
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
      std::optional<U> tmp;
      if (!read_val_opt(_ctx, tmp)) return false;
      _out = std::move(*tmp);
      return true;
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
          if constexpr (direct::is_default_init_safe<E>()) {
            _out.emplace_back();
            if (!read_val_in_place(_ctx, _out.back())) {
              if (!_ctx.hit_msgpackr_record && _ctx.err) {
                _ctx.err = parsing::wrap_error("", i, std::move(*_ctx.err));
              }
              return false;
            }
          } else {
            std::optional<E> elem;
            if (!read_val_opt(_ctx, elem)) {
              if (!_ctx.hit_msgpackr_record && _ctx.err) {
                _ctx.err = parsing::wrap_error("", i, std::move(*_ctx.err));
              }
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
          if (!_ctx.hit_msgpackr_record && _ctx.err) {
            _ctx.err = parsing::wrap_error("", i, std::move(*_ctx.err));
          }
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
          if (!_ctx.hit_msgpackr_record && _ctx.err) {
            _ctx.err = parsing::wrap_field_error(ksv, std::move(*_ctx.err));
          }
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
        return read_struct_in_place(_ctx, _out, nullptr);
      } else if constexpr (std::is_move_assignable_v<U>) {
        std::optional<U> tmp;
        if (!read_struct_slots(_ctx, tmp, nullptr)) return false;
        _out = std::move(*tmp);
        return true;
      } else {
        return read_fallback_in_place(_ctx, _out);
      }
    } else if constexpr (direct::is_direct_empty_struct_v<U>) {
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
    } else if constexpr (Reader::template has_custom_constructor<U>) {
      return read_fallback_opt(_ctx, _out);
    } else if constexpr (direct::has_effective_read_reflector_v<U>) {
      return read_via_reflector_opt(_ctx, _out);
    } else if constexpr (direct::is_optional_v<U>) {
      if (mp_is_nil_fast(_ctx)) {
        _out.emplace(std::nullopt);
        return true;
      }
      using Inner = typename U::value_type;
      std::optional<Inner> tmp;
      if (!read_val_opt(_ctx, tmp)) return false;
      _out.emplace(std::move(*tmp));
      return true;
    } else if constexpr (direct::is_omittable_v<U>) {
      using Inner = typename U::value_type;
      std::optional<Inner> tmp;
      if (!read_val_opt(_ctx, tmp)) return false;
      _out.emplace(std::move(*tmp));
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
      std::optional<Inner> tmp;
      if (!read_val_opt(_ctx, tmp)) return false;
      _out.emplace(std::move(*tmp));
      return true;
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
      if constexpr (direct::is_default_init_safe<Inner>()) {
        Inner val{};
        if (!read_val_in_place(_ctx, val)) return false;
        auto res = U::from_value(std::move(val));
        if (!res) [[unlikely]] {
          _ctx.err = std::move(res).error();
          return false;
        }
        _out.emplace(std::move(*res));
        return true;
      } else {
        std::optional<Inner> tmp;
        if (!read_val_opt(_ctx, tmp)) return false;
        auto res = U::from_value(std::move(*tmp));
        if (!res) [[unlikely]] {
          _ctx.err = std::move(res).error();
          return false;
        }
        _out.emplace(std::move(*res));
        return true;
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
      _ctx.err = std::move(res).error();
      return false;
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
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          _out.emplace();
#if RFL_HAS_EXCEPTIONS
        } catch (const std::exception& e) {
          _ctx.err = Error(e.what());
          return false;
        } catch (...) {
          _ctx.err = Error("Unknown exception constructing default value.");
          return false;
        }
#endif
        return read_struct_in_place(_ctx, *_out, nullptr);
      } else {
        return read_struct_slots(_ctx, _out, nullptr);
      }
    } else if constexpr (direct::is_direct_empty_struct_v<U>) {
      if (!mp_read_empty_struct(_ctx, kNoExtraFields, kFailFast, nullptr)) {
        return false;
      }
      _out.emplace();
      return true;
    } else if constexpr (direct::is_default_init_safe<U>()) {
      return read_val_in_place(_ctx, _out.emplace());
    } else {
      return read_fallback_opt(_ctx, _out);
    }
  }
};

}  // namespace rfl::msgpack::native::internal

#endif
