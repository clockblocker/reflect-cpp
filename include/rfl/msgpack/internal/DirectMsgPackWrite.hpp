#ifndef RFL_MSGPACK_INTERNAL_DIRECTMSGPACKWRITE_HPP_
#define RFL_MSGPACK_INTERNAL_DIRECTMSGPACKWRITE_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../../Bytestring.hpp"
#include "../../Generic.hpp"
#include "../../Omittable.hpp"
#include "../../Present.hpp"
#include "../../Processors.hpp"
#include "../../TaggedUnion.hpp"
#include "../../Tuple.hpp"
#include "../../Variant.hpp"
#include "../../concepts.hpp"
#include "../../enums.hpp"
#include "../../internal/DirectFieldNames.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/direct/KeyHash.hpp"
#include "../../internal/direct/StructMeta.hpp"
#include "../../internal/direct/TypeTraits.hpp"
#include "../../internal/enum_name_transform_v.hpp"
#include "../../internal/enums/is_flag_enum.hpp"
#include "../../internal/enums/is_scoped_enum.hpp"
#include "../../internal/has_reflection_method_v.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/has_tag_v.hpp"
#include "../../internal/is_extra_fields.hpp"
#include "../../internal/is_literal.hpp"
#include "../../internal/is_validator.hpp"
#include "../../internal/make_tag.hpp"
#include "../../internal/no_optionals_v.hpp"
#include "../../internal/noinline.hpp"
#include "../../internal/underlying_enums_v.hpp"
#include "../../parsing/Parent.hpp"
#include "../../parsing/Parser_base.hpp"
#include "../../parsing/TaggedUnionWrapper.hpp"
#include "../../parsing/is_empty.hpp"
#include "../../visit.hpp"
#include "../Raw.hpp"
#include "DirectMsgPackBuf.hpp"
#include "DirectMsgPackTraits.hpp"
#include "NativeMsgPack.hpp"

namespace rfl::msgpack::native::internal {

namespace direct = rfl::internal::direct;

// ---------------------------------------------------------------------------
// Consteval MessagePack String Key Pre-Encoder
// ---------------------------------------------------------------------------

consteval std::size_t mp_encoded_str_size(const std::size_t _len) noexcept {
  if (_len <= 31U) return 1U + _len;
  if (_len <= 0xffU) return 2U + _len;
  if (_len <= 0xffffU) return 3U + _len;
  return 5U + _len;
}

constexpr void mp_encode_str_into(std::byte* _dst,
                                  const std::string_view _sv) noexcept {
  const std::size_t n = _sv.size();
  std::size_t off = 0;
  if (n <= 31U) {
    _dst[0] = static_cast<std::byte>(0xa0U | n);
    off = 1U;
  } else if (n <= 0xffU) {
    _dst[0] = std::byte{0xd9};
    _dst[1] = static_cast<std::byte>(n);
    off = 2U;
  } else if (n <= 0xffffU) {
    _dst[0] = std::byte{0xda};
    _dst[1] = static_cast<std::byte>((n >> 8U) & 0xffU);
    _dst[2] = static_cast<std::byte>(n & 0xffU);
    off = 3U;
  } else {
    _dst[0] = std::byte{0xdb};
    _dst[1] = static_cast<std::byte>((n >> 24U) & 0xffU);
    _dst[2] = static_cast<std::byte>((n >> 16U) & 0xffU);
    _dst[3] = static_cast<std::byte>((n >> 8U) & 0xffU);
    _dst[4] = static_cast<std::byte>(n & 0xffU);
    off = 5U;
  }
  for (std::size_t i = 0; i < n; ++i) {
    _dst[off + i] = static_cast<std::byte>(static_cast<unsigned char>(_sv[i]));
  }
}

template <std::size_t _kLen>
struct PackedMpStr {
  static constexpr std::size_t kSize = mp_encoded_str_size(_kLen);
  std::array<std::byte, kSize> data{};
};

template <std::size_t _kLen>
consteval PackedMpStr<_kLen> make_packed_mp_str(
    const std::string_view _sv) noexcept {
  PackedMpStr<_kLen> out{};
  mp_encode_str_into(out.data.data(), _sv);
  return out;
}

template <class T>
consteval MpFieldKind mp_write_field_kind() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (rfl::internal::is_extra_fields_v<U>) {
    return MpFieldKind::ExtraFields;
  } else if constexpr (has_direct_codec_write_v<U> ||
                       direct::has_effective_write_reflector_v<U>) {
    return MpFieldKind::Custom;
  } else if constexpr (std::is_same_v<U, bool>) {
    return MpFieldKind::Bool;
  } else if constexpr (std::is_integral_v<U>) {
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
  } else if constexpr (std::is_same_v<U, float>) {
    return MpFieldKind::F32;
  } else if constexpr (std::is_same_v<U, double>) {
    return MpFieldKind::F64;
  } else if constexpr (std::is_same_v<U, std::string>) {
    return MpFieldKind::String;
  } else if constexpr (std::is_same_v<U, Bytestring>) {
    return MpFieldKind::Bytestring;
  } else if constexpr (std::is_same_v<U, rfl::msgpack::Raw>) {
    return MpFieldKind::Raw;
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

template <class T>
consteval bool mp_write_can_unwrap_step() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (has_direct_codec_write_v<U> ||
                direct::has_effective_write_reflector_v<U> ||
                mp_write_field_kind<U>() != MpFieldKind::Custom) {
    return false;
  } else if constexpr (direct::is_wrapper_v<U> || direct::is_present_v<U> ||
                       rfl::internal::is_validator_v<U> ||
                       direct::is_box_v<U> || direct::is_ref_v<U>) {
    return true;
  } else if constexpr (direct::is_skip_v<U>) {
    return !U::skip_serialization_;
  } else {
    return false;
  }
}

template <class T>
consteval auto mp_write_unwrap_value_id() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (!mp_write_can_unwrap_step<U>()) {
    return std::type_identity<U>{};
  } else if constexpr (direct::is_wrapper_v<U>) {
    return mp_write_unwrap_value_id<
        typename direct::is_wrapper<U>::inner_type>();
  } else if constexpr (direct::is_present_v<U>) {
    return mp_write_unwrap_value_id<typename U::Type>();
  } else if constexpr (rfl::internal::is_validator_v<U>) {
    return mp_write_unwrap_value_id<typename U::ValueType>();
  } else if constexpr (direct::is_skip_v<U>) {
    return mp_write_unwrap_value_id<typename U::Type>();
  } else if constexpr (direct::is_box_v<U>) {
    return mp_write_unwrap_value_id<
        typename direct::is_box<U>::element_type>();
  } else {
    return mp_write_unwrap_value_id<
        typename direct::is_ref<U>::element_type>();
  }
}

template <class T>
using mp_write_unwrap_value_t =
    typename decltype(mp_write_unwrap_value_id<T>())::type;

template <class T>
RFL_ALWAYS_INLINE const void* mp_write_unwrap_value_ptr(const T& _v) noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (!mp_write_can_unwrap_step<U>()) {
    return std::addressof(_v);
  } else if constexpr (direct::is_box_v<U> || direct::is_ref_v<U>) {
    return mp_write_unwrap_value_ptr(*_v);
  } else {
    return mp_write_unwrap_value_ptr(_v.value());
  }
}

template <class T>
consteval bool mp_write_is_nullable_type() noexcept {
  using U = std::remove_cvref_t<T>;
  return direct::is_optional_v<U> || direct::is_omittable_v<U> ||
         direct::is_unique_ptr_v<U> || direct::is_shared_ptr_v<U>;
}

template <class T, MpFieldKind _direct_kind = mp_write_field_kind<T>()>
struct MpWriteFieldSpec {
  using CleanT = std::remove_cvref_t<T>;
  using Unwrapped = CleanT;
  using LeafT = CleanT;
  static constexpr bool kUnwrappedValue = false;
  static constexpr MpFieldKind kDirectKind = _direct_kind;
  static constexpr bool kNullablePtr = false;
  static constexpr MpFieldKind kKind = _direct_kind;
  static constexpr bool kNeedsPtrAdjust = false;
};

template <class T>
struct MpWriteFieldSpec<T, MpFieldKind::Custom> {
  using CleanT = std::remove_cvref_t<T>;
  using Unwrapped = mp_write_unwrap_value_t<CleanT>;
  static constexpr bool kUnwrappedValue = !std::is_same_v<CleanT, Unwrapped>;
  static constexpr MpFieldKind kDirectKind = mp_write_field_kind<Unwrapped>();

  static consteval bool can_peel_nullable() noexcept {
    if constexpr (kDirectKind != MpFieldKind::Custom ||
                  has_direct_codec_write_v<Unwrapped> ||
                  has_direct_codec_is_empty_v<Unwrapped> ||
                  direct::has_effective_write_reflector_v<Unwrapped> ||
                  !mp_write_is_nullable_type<Unwrapped>()) {
      return false;
    } else if constexpr (!requires(const Unwrapped& _u) { *_u; }) {
      return false;
    } else {
      using RawInner =
          std::remove_cvref_t<decltype(*std::declval<const Unwrapped&>())>;
      if constexpr (std::is_array_v<RawInner> ||
                    direct::is_skip_serialization_v<RawInner>) {
        return false;
      } else {
        using Leaf = mp_write_unwrap_value_t<RawInner>;
        return !mp_write_is_nullable_type<Leaf>() &&
               !direct::is_skip_serialization_v<Leaf> &&
               mp_write_field_kind<Leaf>() != MpFieldKind::ExtraFields;
      }
    }
  }

  static constexpr bool kNullablePtr = can_peel_nullable();

  static consteval auto leaf_type_id() noexcept {
    if constexpr (kNullablePtr) {
      using RawInner =
          std::remove_cvref_t<decltype(*std::declval<const Unwrapped&>())>;
      return std::type_identity<mp_write_unwrap_value_t<RawInner>>{};
    } else {
      return std::type_identity<Unwrapped>{};
    }
  }

  using LeafT = typename decltype(leaf_type_id())::type;
  static constexpr MpFieldKind kKind =
      kNullablePtr ? mp_write_field_kind<LeafT>() : kDirectKind;
  static constexpr bool kNeedsPtrAdjust = kUnwrappedValue || kNullablePtr;
};

template <class T>
RFL_ALWAYS_INLINE const void* mp_write_field_ptr(const T& _f) noexcept {
  using Spec = MpWriteFieldSpec<std::remove_cvref_t<T>>;
  if constexpr (!Spec::kNeedsPtrAdjust) {
    return std::addressof(_f);
  } else if constexpr (!Spec::kNullablePtr) {
    return mp_write_unwrap_value_ptr(_f);
  } else {
    using Unwrapped = typename Spec::Unwrapped;
    const auto& u =
        *static_cast<const Unwrapped*>(mp_write_unwrap_value_ptr(_f));
    if constexpr (direct::is_optional_v<Unwrapped> ||
                  direct::is_omittable_v<Unwrapped>) {
      return u.has_value() ? mp_write_unwrap_value_ptr(*u) : nullptr;
    } else {
      return u ? mp_write_unwrap_value_ptr(*u) : nullptr;
    }
  }
}

consteval std::uint32_t mp_field_max_fixed_val_bytes(
    const MpFieldKind _k) noexcept {
  switch (_k) {
    case MpFieldKind::SkipField:
    case MpFieldKind::Bool:
    case MpFieldKind::OptBool:
    case MpFieldKind::OmitBool:
    case MpFieldKind::PresOptBool:
    case MpFieldKind::OptString:
    case MpFieldKind::OmitString:
    case MpFieldKind::PresOptString:
    case MpFieldKind::OptRaw:
    case MpFieldKind::OmitRaw:
    case MpFieldKind::OptGeneric:
      return 1U;
    case MpFieldKind::I8:
    case MpFieldKind::U8:
    case MpFieldKind::OptI8:
    case MpFieldKind::OptU8:
      return 2U;
    case MpFieldKind::I16:
    case MpFieldKind::U16:
    case MpFieldKind::OptI16:
    case MpFieldKind::OptU16:
      return 3U;
    case MpFieldKind::I32:
    case MpFieldKind::U32:
    case MpFieldKind::F32:
    case MpFieldKind::OptI32:
    case MpFieldKind::OptU32:
    case MpFieldKind::OptF32:
    case MpFieldKind::OmitI32:
    case MpFieldKind::OmitU32:
      return 5U;
    case MpFieldKind::I64:
    case MpFieldKind::U64:
    case MpFieldKind::F64:
    case MpFieldKind::OptI64:
    case MpFieldKind::OptU64:
    case MpFieldKind::OptF64:
    case MpFieldKind::OmitI64:
    case MpFieldKind::OmitU64:
    case MpFieldKind::OmitF64:
    case MpFieldKind::PresOptI64:
    case MpFieldKind::PresOptU64:
      return 9U;
    default:
      return 0U;
  }
}

template <class T>
struct is_std_array_of_f32 : std::false_type {
  static constexpr std::size_t size = 0U;
};
template <std::size_t _N>
struct is_std_array_of_f32<std::array<float, _N>> : std::true_type {
  static constexpr std::size_t size = _N;
};

template <class T>
struct is_std_array_of_f64 : std::false_type {
  static constexpr std::size_t size = 0U;
};
template <std::size_t _N>
struct is_std_array_of_f64<std::array<double, _N>> : std::true_type {
  static constexpr std::size_t size = _N;
};

template <class FieldT>
inline bool mp_is_empty_custom_field_fn(const void* _ptr) {
  if constexpr (has_direct_codec_is_empty_v<FieldT>) {
    return DirectCodec<FieldT>::is_empty(*static_cast<const FieldT*>(_ptr));
  } else {
    return parsing::is_empty(*static_cast<const FieldT*>(_ptr));
  }
}

template <class ExtraT>
inline std::size_t mp_extra_count_fn(const void* _ptr) {
  return static_cast<const ExtraT*>(_ptr)->size();
}

template <class ExtraT>
inline void mp_extra_keys_fn(DirectMsgPackBuf& _buf, const void* _ptr) {
  for (const auto& [ek, _] : *static_cast<const ExtraT*>(_ptr)) {
    _buf.write_str(ek.data(), ek.size());
  }
}

// ---------------------------------------------------------------------------
// Table-Driven Layer-A Direct MessagePack Writer
// ---------------------------------------------------------------------------

template <class T>
consteval void mp_pack_trivially_copyable_into(std::byte* _dst,
                                               const T& _v) noexcept {
  const auto bytes = std::bit_cast<std::array<std::byte, sizeof(T)>>(_v);
  for (std::size_t i = 0; i < sizeof(T); ++i) {
    _dst[i] = bytes[i];
  }
}

template <class ProcessorsType>
struct DirectMsgPackWrite {
  static constexpr bool kAllRequired =
      rfl::internal::no_optionals_v<ProcessorsType>;

  template <class T>
  static constexpr bool kIsDirectStruct =
      direct::is_direct_struct_base_v<T, ProcessorsType> &&
      !has_direct_codec_write_v<std::remove_cvref_t<T>>;

  template <class T>
  static constexpr bool kIsDirectNamedTuple =
      is_direct_mp_named_tuple_base_v<T> &&
      !direct::has_effective_write_reflector_v<std::remove_cvref_t<T>> &&
      !has_direct_codec_write_v<std::remove_cvref_t<T>>;

  template <class T>
  RFL_COLD static void write_fallback(DirectMsgPackBuf& _buf, const T& _v) {
    using U = std::remove_cvref_t<T>;
    using ParentType = parsing::Parent<Writer>;
    NativeWriterState state{};
    state.direct_buf = &_buf;
    state.opts.msgpackr_records = _buf.msgpackr_records;
    const Writer w(&state);
    parsing::Parser<Reader, Writer, U, ProcessorsType>::write(
        w, _v, typename ParentType::Root{});
  }

  template <class FieldT>
  static void write_custom_field_fn(DirectMsgPackBuf& _buf, const void* _ptr) {
    write_val(_buf, *static_cast<const FieldT*>(_ptr));
  }

  template <class CleanF>
  static consteval MpWriteCustomFn select_custom_field_write_fn() noexcept {
    using FieldCanonPs =
        direct_mp_writer_field_processors_t<CleanF, ProcessorsType>;
    using FW = DirectMsgPackWrite<FieldCanonPs>;
    if constexpr (FW::template kIsDirectStruct<CleanF>) {
      return &FW::template write_struct_fn<CleanF>;
    } else if constexpr (FW::template kIsDirectNamedTuple<CleanF>) {
      return &FW::template write_named_tuple_fn<CleanF>;
    } else {
      return &FW::template write_custom_field_fn<CleanF>;
    }
  }

  template <class ExtraT>
  static void extra_pairs_fn(DirectMsgPackBuf& _buf, const void* _ptr) {
    for (const auto& [ek, ev] : *static_cast<const ExtraT*>(_ptr)) {
      _buf.write_str(ek.data(), ek.size());
      write_val(_buf, ev);
    }
  }

  template <class ExtraT>
  static void extra_vals_fn(DirectMsgPackBuf& _buf, const void* _ptr) {
    for (const auto& [_, ev] : *static_cast<const ExtraT*>(_ptr)) {
      write_val(_buf, ev);
    }
  }

  template <class CleanS>
  struct PlanHolder {
    using M = direct::StructLayoutMeta<CleanS, ProcessorsType>;
    using Names = typename M::Names;
    using FlatList = typename M::FlatList;
    static constexpr std::size_t kN = M::kN;
    static constexpr int kPosExtra = M::kPosExtra;

    static constexpr auto kFieldInfo =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          struct Entry {
            std::uint32_t key_offset = 0;
            std::size_t key_size = 0;
            MpFieldKind kind = MpFieldKind::Custom;
            std::uint8_t flags = 0;
            std::uint8_t custom_idx = 0;
            bool skip_completely = false;
            bool is_first_custom = false;
            bool needs_is_empty = false;
          };
          std::array<Entry, kN> arr{};
          std::array<const char*, kN> leaf_tags{};
          std::size_t blob_off = 0;
          std::size_t num_custom = 0;
          bool any_ptr_adjust = false;
          bool key_overflow = false;
          (([&]() {
             using CleanF = std::remove_cvref_t<Fs>;
             if constexpr (M::kMetaSkipWriteMask.template test_c<_is>()) {
               arr[_is].kind = MpFieldKind::SkipField;
               arr[_is].skip_completely = true;
             } else if constexpr (rfl::internal::is_extra_fields_v<CleanF>) {
               arr[_is].kind = MpFieldKind::ExtraFields;
             } else {
               using Spec = MpWriteFieldSpec<CleanF>;
               constexpr bool kAlways =
                   kAllRequired
                       ? M::kAlwaysEmitArr[_is]
                       : (M::kAlwaysEmitArr[_is] &&
                          !has_direct_codec_is_empty_v<CleanF> &&
                          !has_direct_codec_is_empty_v<
                              typename Spec::Unwrapped>);
               constexpr bool kIsSkipSer =
                   direct::is_skip_serialization_v<CleanF>;
               if constexpr (kIsSkipSer && !kAlways) {
                 arr[_is].kind = MpFieldKind::SkipField;
                 arr[_is].skip_completely = true;
               } else {
                 const std::size_t name_len = Names::names_[_is].size();
                 const std::size_t ksz = mp_encoded_str_size(name_len);
                 constexpr std::size_t kU32Max =
                     (std::numeric_limits<std::uint32_t>::max)();
                 if (name_len > kU32Max || ksz > kU32Max ||
                     blob_off > kU32Max - ksz) {
                   key_overflow = true;
                 } else {
                   arr[_is].key_offset = static_cast<std::uint32_t>(blob_off);
                   arr[_is].key_size = ksz;
                   blob_off += ksz;
                 }
                 if constexpr (kIsSkipSer) {
                   arr[_is].kind = MpFieldKind::SkipField;
                   arr[_is].flags = kMpWriteAlwaysEmit | kMpWriteNullInstead;
                 } else {
                   arr[_is].kind = Spec::kKind;
                   arr[_is].flags = static_cast<std::uint8_t>(
                       (kAlways ? kMpWriteAlwaysEmit : 0U) |
                       (Spec::kNullablePtr ? kMpWriteNullablePtr : 0U) |
                       ((kAlways && Spec::kNullablePtr) ? kMpWriteNullInstead
                                                        : 0U));
                   if constexpr (Spec::kNeedsPtrAdjust) {
                     any_ptr_adjust = true;
                   }
                   if constexpr (Spec::kKind == MpFieldKind::Custom) {
                     const char* const tag = &kMpTypeTag<typename Spec::LeafT>;
                     constexpr bool kNeedsIsEmpty =
                         !Spec::kNullablePtr && !kAlways;
                     leaf_tags[_is] = tag;
                     arr[_is].needs_is_empty = kNeedsIsEmpty;
                     std::size_t prior = kN;
                     for (std::size_t j = 0U; j < _is; ++j) {
                       if (arr[j].kind == MpFieldKind::Custom &&
                           leaf_tags[j] == tag &&
                           arr[j].needs_is_empty == kNeedsIsEmpty) {
                         prior = j;
                         break;
                       }
                     }
                     if (prior < kN) {
                       arr[_is].custom_idx = arr[prior].custom_idx;
                     } else {
                       arr[_is].custom_idx =
                           static_cast<std::uint8_t>(num_custom++);
                       arr[_is].is_first_custom = true;
                     }
                   }
                 }
               }
             }
           }()),
           ...);
          struct Result {
            std::array<Entry, kN> entries{};
            std::uint32_t total_key_bytes = 0;
            std::uint32_t max_fixed_bytes = 0;
            std::size_t num_custom = 0;
            std::uint16_t fixed_emit_count = 0;
            bool all_fixed_emit = true;
            bool any_ptr_adjust = false;
            bool size_overflow = false;
          };
          Result r{};
          r.entries = arr;
          r.total_key_bytes = static_cast<std::uint32_t>(blob_off);
          r.num_custom = num_custom;
          r.all_fixed_emit = (kPosExtra < 0);
          r.any_ptr_adjust = any_ptr_adjust;
          r.size_overflow = key_overflow;
          std::uint16_t cnt = 0;
          std::size_t max_fixed = 0;
          constexpr std::size_t kU32Max =
              (std::numeric_limits<std::uint32_t>::max)();
          for (std::size_t i = 0; i < kN; ++i) {
            if (arr[i].skip_completely ||
                arr[i].kind == MpFieldKind::ExtraFields) {
              continue;
            }
            ++cnt;
            std::uint32_t val_fixed = mp_field_max_fixed_val_bytes(arr[i].kind);
            if ((arr[i].flags & kMpWriteNullablePtr) != 0U && val_fixed < 1U) {
              val_fixed = 1U;
            }
            const std::size_t add = arr[i].key_size + val_fixed;
            if (add > kU32Max - 64U || max_fixed > (kU32Max - 64U) - add) {
              r.size_overflow = true;
            } else {
              max_fixed += add;
            }
            if ((arr[i].flags & kMpWriteAlwaysEmit) == 0U) {
              r.all_fixed_emit = false;
            }
          }
          r.max_fixed_bytes = static_cast<std::uint32_t>(max_fixed);
          r.fixed_emit_count = cnt;
          return r;
        }(FlatList{}, std::make_index_sequence<kN>{});

    static_assert(!kFieldInfo.size_overflow,
                  "Direct MessagePack struct key/plan byte size exceeds "
                  "32-bit MessagePack limits.");

    static constexpr bool kAnyPtrAdjust = kFieldInfo.any_ptr_adjust;

    static constexpr std::size_t kBlobCap =
        kFieldInfo.total_key_bytes > 0U ? kFieldInfo.total_key_bytes : 1U;
    static constexpr std::size_t kPlanBlobSize =
        sizeof(MpWritePlan) + kN * sizeof(MpWriteFieldDesc) + kBlobCap;

    static constexpr bool kUseSingleWriteFn = []() consteval {
      if (kFieldInfo.num_custom != 1U) return false;
      for (std::size_t i = 0; i < kN; ++i) {
        if (kFieldInfo.entries[i].is_first_custom) {
          return !kFieldInfo.entries[i].needs_is_empty;
        }
      }
      return false;
    }();

    alignas(8) static constexpr std::array<std::byte, kPlanBlobSize> kPlanBlob =
        []() consteval {
          std::array<std::byte, kPlanBlobSize> out{};
          MpWritePlan hdr{};
          hdr.all_keys_size = kFieldInfo.total_key_bytes;
          hdr.max_fixed_bytes = kFieldInfo.max_fixed_bytes;
          hdr.num_fields = static_cast<std::uint16_t>(kN);
          hdr.fixed_emit_count = kFieldInfo.fixed_emit_count;
          hdr.pos_extra = static_cast<std::int16_t>(kPosExtra);
          hdr.all_fixed_emit = kFieldInfo.all_fixed_emit ? 1U : 0U;
          hdr.has_custom = kUseSingleWriteFn
                               ? 2U
                               : ((kFieldInfo.num_custom > 0U) ? 1U : 0U);
          mp_pack_trivially_copyable_into(out.data(), hdr);
          std::size_t desc_off = sizeof(MpWritePlan);
          const std::size_t keys_base =
              sizeof(MpWritePlan) + kN * sizeof(MpWriteFieldDesc);
          for (std::size_t i = 0; i < kN; ++i) {
            const auto& e = kFieldInfo.entries[i];
            const std::uint8_t stored_ksz =
                (e.key_size >= kMpWriteWideKeySize)
                    ? kMpWriteWideKeySize
                    : static_cast<std::uint8_t>(e.key_size);
            const MpWriteFieldDesc fd{e.key_offset, stored_ksz, e.kind, e.flags,
                                      e.custom_idx};
            mp_pack_trivially_copyable_into(out.data() + desc_off, fd);
            desc_off += sizeof(MpWriteFieldDesc);
            if (e.key_size > 0U) {
              mp_encode_str_into(out.data() + keys_base + e.key_offset,
                                 Names::names_[i]);
            }
          }
          return out;
        }();

    static constexpr MpWriteCustomFn kSingleWriteFn =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          MpWriteCustomFn fn = nullptr;
          if constexpr (kUseSingleWriteFn) {
            (([&]() {
               if constexpr (kFieldInfo.entries[_is].is_first_custom) {
                 using CleanF = std::remove_cvref_t<Fs>;
                 using Spec = MpWriteFieldSpec<CleanF>;
                 fn = select_custom_field_write_fn<typename Spec::LeafT>();
               }
             }()),
             ...);
          }
          return fn;
        }(FlatList{}, std::make_index_sequence<kN>{});

    static constexpr auto kCustomOps =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          if constexpr (kFieldInfo.num_custom > 0U && !kUseSingleWriteFn) {
            std::array<MpWriteCustomOps, kFieldInfo.num_custom> ops{};
            (([&]() {
               if constexpr (kFieldInfo.entries[_is].is_first_custom) {
                 using CleanF = std::remove_cvref_t<Fs>;
                 using Spec = MpWriteFieldSpec<CleanF>;
                 using LeafT = typename Spec::LeafT;
                 auto& entry = ops[kFieldInfo.entries[_is].custom_idx];
                 entry.write_fn = select_custom_field_write_fn<LeafT>();
                 if constexpr (kFieldInfo.entries[_is].needs_is_empty) {
                   entry.is_empty_fn = &mp_is_empty_custom_field_fn<LeafT>;
                 }
               }
             }()),
             ...);
            return ops;
          } else {
            return std::byte{0};
          }
        }(FlatList{}, std::make_index_sequence<kN>{});

    static constexpr auto kExtraOps = []() consteval {
      if constexpr (kPosExtra >= 0) {
        using ExtraT = std::remove_cvref_t<typename direct::DirectFieldPtrs<
            FlatList, true>::template elem_t<static_cast<std::size_t>(
            kPosExtra)>>;
        MpWriteExtraOps ops{};
        ops.extra_count_fn = &mp_extra_count_fn<ExtraT>;
        ops.extra_pairs_fn = &extra_pairs_fn<ExtraT>;
        ops.extra_keys_fn = &mp_extra_keys_fn<ExtraT>;
        ops.extra_vals_fn = &extra_vals_fn<ExtraT>;
        return ops;
      } else {
        return std::byte{0};
      }
    }();

    RFL_ALWAYS_INLINE static constexpr MpWriteCustomArg
    custom_arg() noexcept {
      if constexpr (kUseSingleWriteFn) {
        return MpWriteCustomArg(kSingleWriteFn);
      } else if constexpr (kFieldInfo.num_custom > 0U) {
        return MpWriteCustomArg(kCustomOps.data());
      } else {
        return MpWriteCustomArg{};
      }
    }

    RFL_ALWAYS_INLINE static constexpr const MpWriteExtraOps*
    extra_ops_ptr() noexcept {
      if constexpr (kPosExtra >= 0) {
        return &kExtraOps;
      } else {
        return nullptr;
      }
    }
  };

  template <class NT>
  struct NamedTuplePlanHolder;

  template <class... FieldTypes>
  struct NamedTuplePlanHolder<rfl::NamedTuple<FieldTypes...>> {
    using NT = rfl::NamedTuple<FieldTypes...>;
    using ValueList = named_tuple_value_list_t<NT>;
    static constexpr std::size_t kN = sizeof...(FieldTypes);
    static constexpr int kPosExtra = NT::pos_extra_fields();
    static constexpr std::array<std::string_view, kN> kNames{
        std::remove_cvref_t<FieldTypes>::name()...};

    static constexpr auto kFieldInfo =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          struct Entry {
            std::uint32_t key_offset = 0;
            std::size_t key_size = 0;
            MpFieldKind kind = MpFieldKind::Custom;
            std::uint8_t flags = 0;
            std::uint8_t custom_idx = 0;
            bool skip_completely = false;
            bool is_first_custom = false;
            bool needs_is_empty = false;
          };
          std::array<Entry, kN> arr{};
          std::array<const char*, kN> leaf_tags{};
          std::size_t blob_off = 0;
          std::size_t num_custom = 0;
          bool key_overflow = false;
          (([&]() {
             using CleanF = std::remove_cvref_t<Fs>;
             if constexpr (rfl::internal::is_extra_fields_v<CleanF>) {
               arr[_is].kind = MpFieldKind::ExtraFields;
             } else {
               using Spec = MpWriteFieldSpec<CleanF>;
               constexpr bool kIsSkipSer =
                   direct::is_skip_serialization_v<CleanF>;
               constexpr bool kAlways =
                   kAllRequired ||
                   (!kIsSkipSer && !has_direct_codec_is_empty_v<CleanF> &&
                    !has_direct_codec_is_empty_v<typename Spec::Unwrapped> &&
                    parsing::is_required<const CleanF*, false>());
               if constexpr (kIsSkipSer && !kAlways) {
                 arr[_is].kind = MpFieldKind::SkipField;
                 arr[_is].skip_completely = true;
               } else {
                 const std::size_t name_len = kNames[_is].size();
                 const std::size_t ksz = mp_encoded_str_size(name_len);
                 constexpr std::size_t kU32Max =
                     (std::numeric_limits<std::uint32_t>::max)();
                 if (name_len > kU32Max || ksz > kU32Max ||
                     blob_off > kU32Max - ksz) {
                   key_overflow = true;
                 } else {
                   arr[_is].key_offset = static_cast<std::uint32_t>(blob_off);
                   arr[_is].key_size = ksz;
                   blob_off += ksz;
                 }
                 if constexpr (kIsSkipSer) {
                   arr[_is].kind = MpFieldKind::SkipField;
                   arr[_is].flags = kMpWriteAlwaysEmit | kMpWriteNullInstead;
                 } else {
                   arr[_is].kind = Spec::kKind;
                   arr[_is].flags = static_cast<std::uint8_t>(
                       (kAlways ? kMpWriteAlwaysEmit : 0U) |
                       (Spec::kNullablePtr ? kMpWriteNullablePtr : 0U) |
                       ((kAlways && Spec::kNullablePtr) ? kMpWriteNullInstead
                                                        : 0U));
                   if constexpr (Spec::kKind == MpFieldKind::Custom) {
                     const char* const tag = &kMpTypeTag<typename Spec::LeafT>;
                     constexpr bool kNeedsIsEmpty =
                         !Spec::kNullablePtr && !kAlways;
                     leaf_tags[_is] = tag;
                     arr[_is].needs_is_empty = kNeedsIsEmpty;
                     std::size_t prior = kN;
                     for (std::size_t j = 0U; j < _is; ++j) {
                       if (arr[j].kind == MpFieldKind::Custom &&
                           leaf_tags[j] == tag &&
                           arr[j].needs_is_empty == kNeedsIsEmpty) {
                         prior = j;
                         break;
                       }
                     }
                     if (prior < kN) {
                       arr[_is].custom_idx = arr[prior].custom_idx;
                     } else {
                       arr[_is].custom_idx =
                           static_cast<std::uint8_t>(num_custom++);
                       arr[_is].is_first_custom = true;
                     }
                   }
                 }
               }
             }
           }()),
           ...);
          struct Result {
            std::array<Entry, kN> entries{};
            std::uint32_t total_key_bytes = 0;
            std::uint32_t max_fixed_bytes = 0;
            std::size_t num_custom = 0;
            std::uint16_t fixed_emit_count = 0;
            bool all_fixed_emit = true;
            bool size_overflow = false;
          };
          Result r{};
          r.entries = arr;
          r.total_key_bytes = static_cast<std::uint32_t>(blob_off);
          r.num_custom = num_custom;
          r.all_fixed_emit = (kPosExtra < 0);
          r.size_overflow = key_overflow;
          std::uint16_t cnt = 0;
          std::size_t max_fixed = 0;
          constexpr std::size_t kU32Max =
              (std::numeric_limits<std::uint32_t>::max)();
          for (std::size_t i = 0; i < kN; ++i) {
            if (arr[i].skip_completely ||
                arr[i].kind == MpFieldKind::ExtraFields) {
              continue;
            }
            ++cnt;
            std::uint32_t val_fixed = mp_field_max_fixed_val_bytes(arr[i].kind);
            if ((arr[i].flags & kMpWriteNullablePtr) != 0U && val_fixed < 1U) {
              val_fixed = 1U;
            }
            const std::size_t add = arr[i].key_size + val_fixed;
            if (add > kU32Max - 64U || max_fixed > (kU32Max - 64U) - add) {
              r.size_overflow = true;
            } else {
              max_fixed += add;
            }
            if ((arr[i].flags & kMpWriteAlwaysEmit) == 0U) {
              r.all_fixed_emit = false;
            }
          }
          r.max_fixed_bytes = static_cast<std::uint32_t>(max_fixed);
          r.fixed_emit_count = cnt;
          return r;
        }(ValueList{}, std::make_index_sequence<kN>{});

    static_assert(!kFieldInfo.size_overflow,
                  "Direct MessagePack NamedTuple key/plan byte size exceeds "
                  "32-bit MessagePack limits.");

    static constexpr std::size_t kBlobCap =
        kFieldInfo.total_key_bytes > 0U ? kFieldInfo.total_key_bytes : 1U;
    static constexpr std::size_t kPlanBlobSize =
        sizeof(MpWritePlan) + kN * sizeof(MpWriteFieldDesc) + kBlobCap;

    static constexpr bool kUseSingleWriteFn = []() consteval {
      if (kFieldInfo.num_custom != 1U) return false;
      for (std::size_t i = 0; i < kN; ++i) {
        if (kFieldInfo.entries[i].is_first_custom) {
          return !kFieldInfo.entries[i].needs_is_empty;
        }
      }
      return false;
    }();

    alignas(8) static constexpr std::array<std::byte, kPlanBlobSize> kPlanBlob =
        []() consteval {
          std::array<std::byte, kPlanBlobSize> out{};
          MpWritePlan hdr{};
          hdr.all_keys_size = kFieldInfo.total_key_bytes;
          hdr.max_fixed_bytes = kFieldInfo.max_fixed_bytes;
          hdr.num_fields = static_cast<std::uint16_t>(kN);
          hdr.fixed_emit_count = kFieldInfo.fixed_emit_count;
          hdr.pos_extra = static_cast<std::int16_t>(kPosExtra);
          hdr.all_fixed_emit = kFieldInfo.all_fixed_emit ? 1U : 0U;
          hdr.has_custom = kUseSingleWriteFn
                               ? 2U
                               : ((kFieldInfo.num_custom > 0U) ? 1U : 0U);
          mp_pack_trivially_copyable_into(out.data(), hdr);
          std::size_t desc_off = sizeof(MpWritePlan);
          const std::size_t keys_base =
              sizeof(MpWritePlan) + kN * sizeof(MpWriteFieldDesc);
          for (std::size_t i = 0; i < kN; ++i) {
            const auto& e = kFieldInfo.entries[i];
            const std::uint8_t stored_ksz =
                (e.key_size >= kMpWriteWideKeySize)
                    ? kMpWriteWideKeySize
                    : static_cast<std::uint8_t>(e.key_size);
            const MpWriteFieldDesc fd{e.key_offset, stored_ksz, e.kind, e.flags,
                                      e.custom_idx};
            mp_pack_trivially_copyable_into(out.data() + desc_off, fd);
            desc_off += sizeof(MpWriteFieldDesc);
            if (e.key_size > 0U) {
              mp_encode_str_into(out.data() + keys_base + e.key_offset,
                                 kNames[i]);
            }
          }
          return out;
        }();

    static constexpr MpWriteCustomFn kSingleWriteFn =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          MpWriteCustomFn fn = nullptr;
          if constexpr (kUseSingleWriteFn) {
            (([&]() {
               if constexpr (kFieldInfo.entries[_is].is_first_custom) {
                 using CleanF = std::remove_cvref_t<Fs>;
                 using Spec = MpWriteFieldSpec<CleanF>;
                 fn = select_custom_field_write_fn<typename Spec::LeafT>();
               }
             }()),
             ...);
          }
          return fn;
        }(ValueList{}, std::make_index_sequence<kN>{});

    static constexpr auto kCustomOps =
        []<class... Fs, std::size_t... _is>(
            rfl::internal::MemberTypeList<Fs...>,
            std::index_sequence<_is...>) consteval {
          if constexpr (kFieldInfo.num_custom > 0U && !kUseSingleWriteFn) {
            std::array<MpWriteCustomOps, kFieldInfo.num_custom> ops{};
            (([&]() {
               if constexpr (kFieldInfo.entries[_is].is_first_custom) {
                 using CleanF = std::remove_cvref_t<Fs>;
                 using Spec = MpWriteFieldSpec<CleanF>;
                 using LeafT = typename Spec::LeafT;
                 auto& entry = ops[kFieldInfo.entries[_is].custom_idx];
                 entry.write_fn = select_custom_field_write_fn<LeafT>();
                 if constexpr (kFieldInfo.entries[_is].needs_is_empty) {
                   entry.is_empty_fn = &mp_is_empty_custom_field_fn<LeafT>;
                 }
               }
             }()),
             ...);
            return ops;
          } else {
            return std::byte{0};
          }
        }(ValueList{}, std::make_index_sequence<kN>{});

    static constexpr auto kExtraOps = []() consteval {
      if constexpr (kPosExtra >= 0) {
        using ExtraT = std::remove_cvref_t<
            rfl::internal::nth_element_t<static_cast<std::size_t>(kPosExtra),
                                         typename std::remove_cvref_t<
                                             FieldTypes>::Type...>>;
        MpWriteExtraOps ops{};
        ops.extra_count_fn = &mp_extra_count_fn<ExtraT>;
        ops.extra_pairs_fn = &extra_pairs_fn<ExtraT>;
        ops.extra_keys_fn = &mp_extra_keys_fn<ExtraT>;
        ops.extra_vals_fn = &extra_vals_fn<ExtraT>;
        return ops;
      } else {
        return std::byte{0};
      }
    }();

    RFL_ALWAYS_INLINE static constexpr MpWriteCustomArg
    custom_arg() noexcept {
      if constexpr (kUseSingleWriteFn) {
        return MpWriteCustomArg(kSingleWriteFn);
      } else if constexpr (kFieldInfo.num_custom > 0U) {
        return MpWriteCustomArg(kCustomOps.data());
      } else {
        return MpWriteCustomArg{};
      }
    }

    RFL_ALWAYS_INLINE static constexpr const MpWriteExtraOps*
    extra_ops_ptr() noexcept {
      if constexpr (kPosExtra >= 0) {
        return &kExtraOps;
      } else {
        return nullptr;
      }
    }
  };

  template <class CleanS>
  RFL_ALWAYS_INLINE static void write_struct_impl(
      DirectMsgPackBuf& _buf, const CleanS& _s,
      const MpTaggedPrefix* _prefix) {
    using Holder = PlanHolder<CleanS>;
    auto refs = direct::tie_flattened_fields(_s);
    if constexpr (Holder::kAnyPtrAdjust) {
      [&]<std::size_t... _is>(std::index_sequence<_is...>) {
        auto set_one = [&]<std::size_t _i>() {
          constexpr auto& e = Holder::kFieldInfo.entries[_i];
          if constexpr (!e.skip_completely &&
                        e.kind != MpFieldKind::ExtraFields &&
                        !(e.kind == MpFieldKind::SkipField &&
                          (e.flags & kMpWriteNullInstead) != 0U)) {
            using FieldT = std::remove_cvref_t<decltype(direct::get_slot<_i>(
                refs))>;
            if constexpr (MpWriteFieldSpec<FieldT>::kNeedsPtrAdjust) {
              refs.ptrs[_i] = mp_write_field_ptr(direct::get_slot<_i>(refs));
            }
          }
        };
        (set_one.template operator()<_is>(), ...);
      }(std::make_index_sequence<Holder::kN>{});
    }
    mp_write_struct_table(_buf, Holder::kPlanBlob.data(), refs.ptrs,
                          Holder::custom_arg(), Holder::extra_ops_ptr(),
                          _prefix);
  }

  template <class CleanS>
  RFL_NOINLINE static void write_struct_fn(DirectMsgPackBuf& _buf,
                                           const void* _ptr) {
    write_struct_impl(_buf, *static_cast<const CleanS*>(_ptr), nullptr);
  }

  template <class CleanS>
  RFL_NOINLINE static void write_struct_prefixed(
      DirectMsgPackBuf& _buf, const CleanS& _s,
      const MpTaggedPrefix* _prefix) {
    write_struct_impl(_buf, _s, _prefix);
  }

  template <class NT>
  RFL_NOINLINE static void write_named_tuple_fn(DirectMsgPackBuf& _buf,
                                                const void* _ptr) {
    using Holder = NamedTuplePlanHolder<NT>;
    const auto& vals = static_cast<const NT*>(_ptr)->values();
    const void* ptrs[NT::size()];
    [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      auto set_one = [&]<std::size_t _i>() {
        constexpr auto& e = Holder::kFieldInfo.entries[_i];
        if constexpr (e.skip_completely ||
                      e.kind == MpFieldKind::ExtraFields ||
                      (e.kind == MpFieldKind::SkipField &&
                       (e.flags & kMpWriteNullInstead) != 0U)) {
          ptrs[_i] = std::addressof(rfl::get<_i>(vals));
        } else {
          ptrs[_i] = mp_write_field_ptr(rfl::get<_i>(vals));
        }
      };
      (set_one.template operator()<_is>(), ...);
    }(std::make_index_sequence<NT::size()>{});
    mp_write_struct_table(_buf, Holder::kPlanBlob.data(), ptrs,
                          Holder::custom_arg(), Holder::extra_ops_ptr(),
                          nullptr);
  }

  template <rfl::internal::StringLiteral _disc, class Alt>
  static void write_tagged_union_alt(DirectMsgPackBuf& _buf, const Alt& _v) {
    using CleanAlt = std::remove_cvref_t<Alt>;
    constexpr bool kIsDirect = kIsDirectStruct<CleanAlt>;
    constexpr bool kOwnsDisc =
        direct::tagged_union_owns_disc_v<CleanAlt, _disc, kIsDirect>;
    if constexpr (kOwnsDisc) {
      write_val(_buf, _v);
    } else if constexpr (!rfl::internal::has_reflection_type_v<CleanAlt> &&
                         !rfl::internal::has_write_reflector<CleanAlt> &&
                         (kIsDirect ||
                          (direct::is_zero_field_aggregate_v<CleanAlt> &&
                           !direct::is_builtin_before_reflector_v<CleanAlt>))) {
      constexpr std::string_view kDisc = _disc.string_view();
      static constexpr auto kTagHolder = []() consteval {
        if constexpr (rfl::internal::has_tag_v<CleanAlt>) {
          return CleanAlt::Tag::template name_of<0>();
        } else {
          return rfl::internal::remove_namespaces<
              rfl::internal::get_type_name<CleanAlt>()>();
        }
      }();
      constexpr std::string_view kTagName = []() consteval {
        if constexpr (rfl::internal::has_tag_v<CleanAlt>) {
          return decltype(kTagHolder)::name_view();
        } else {
          return kTagHolder.string_view();
        }
      }();
      static constexpr auto kPackedDisc =
          make_packed_mp_str<kDisc.size()>(kDisc);
      static constexpr auto kPackedTag =
          make_packed_mp_str<kTagName.size()>(kTagName);
      static_assert(
          kDisc.size() <= (std::numeric_limits<std::uint32_t>::max)() &&
              kTagName.size() <= (std::numeric_limits<std::uint32_t>::max)() &&
              kPackedDisc.kSize <=
                  (std::numeric_limits<std::uint32_t>::max)() &&
              kPackedTag.kSize <= (std::numeric_limits<std::uint32_t>::max)(),
          "Direct MessagePack tagged union discriminator/tag exceeds 32-bit "
          "MessagePack limits.");
      static constexpr MpTaggedPrefix kPrefix{
          kPackedDisc.data.data(),
          static_cast<std::uint32_t>(kPackedDisc.kSize),
          kPackedTag.data.data(),
          static_cast<std::uint32_t>(kPackedTag.kSize),
      };
      if constexpr (kIsDirect) {
        write_struct_prefixed(_buf, _v, &kPrefix);
      } else {
        mp_write_tagged_empty(_buf, &kPrefix);
      }
    } else {
      using ParentType = parsing::Parent<Writer>;
      NativeWriterState state{};
      state.direct_buf = &_buf;
      state.opts.msgpackr_records = _buf.msgpackr_records;
      const Writer w(&state);
      const auto root = typename ParentType::Root{};
      const auto tag = rfl::internal::make_tag<_disc, CleanAlt>(_v);
      using TagType = std::remove_cvref_t<decltype(tag)>;
      if constexpr (rfl::internal::has_fields<CleanAlt>()) {
        using WrapperType =
            parsing::TaggedUnionWrapperWithFields<CleanAlt, TagType, _disc>;
        const WrapperType wrapped{.tag = tag, .fields = &_v};
        parsing::Parser<Reader, Writer, WrapperType, ProcessorsType>::write(
            w, wrapped, root);
      } else {
        using WrapperType =
            parsing::TaggedUnionWrapperNoFields<CleanAlt, TagType, _disc>;
        const WrapperType wrapped{.tag = tag, .fields = &_v};
        parsing::Parser<Reader, Writer, WrapperType, ProcessorsType>::write(
            w, wrapped, root);
      }
    }
  }

  template <class T>
  static void write_val(DirectMsgPackBuf& _buf, const T& _v) {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, rfl::msgpack::Raw>) {
      _buf.write_raw_bytes(_v.bytes().data(), _v.bytes().size(),
                           _v.is_record_encoded());
    } else if constexpr (has_direct_codec_write_v<U>) {
      DirectWriter dw(_buf);
      DirectCodec<U>::write(_v, dw);
    } else if constexpr (direct::has_effective_write_reflector_v<U>) {
      if constexpr (requires { typename Reflector<U>::ReflType; }) {
        using ReflT = std::remove_cvref_t<typename Reflector<U>::ReflType>;
        const ReflT& reflected = Reflector<U>::from(_v);
        write_val(_buf, reflected);
      } else {
        write_val(_buf, Reflector<U>::from(_v));
      }
    } else if constexpr (std::is_same_v<U, bool>) {
      _buf.write_bool(_v);
    } else if constexpr (std::is_same_v<U, float>) {
      _buf.write_float32(_v);
    } else if constexpr (std::is_floating_point_v<U>) {
      _buf.write_float64(static_cast<double>(_v));
    } else if constexpr (std::is_unsigned_v<U>) {
      _buf.write_uint(static_cast<std::uint64_t>(_v));
    } else if constexpr (std::is_integral_v<U>) {
      _buf.write_int(static_cast<std::int64_t>(_v));
    } else if constexpr (std::is_same_v<U, std::string> ||
                         std::is_same_v<U, std::string_view>) {
      _buf.write_str(_v.data(), _v.size());
    } else if constexpr (direct::is_bytestring_v<U> ||
                         direct::is_vectorstring_v<U>) {
      _buf.write_bin(_v.data(), _v.size());
    } else if constexpr (std::is_same_v<U, Generic>) {
      _buf.write_generic(_v);
    } else if constexpr (direct::is_optional_v<U> ||
                         direct::is_omittable_v<U>) {
      if (!_v.has_value())
        _buf.write_nil();
      else
        write_val(_buf, *_v);
    } else if constexpr (direct::is_unique_ptr_v<U> ||
                         direct::is_shared_ptr_v<U>) {
      if (!_v)
        _buf.write_nil();
      else
        write_val(_buf, *_v);
    } else if constexpr (direct::is_box_v<U> || direct::is_ref_v<U>) {
      write_val(_buf, *_v);
    } else if constexpr (direct::is_wrapper_v<U> || direct::is_present_v<U> ||
                         rfl::internal::is_validator_v<U>) {
      write_val(_buf, _v.value());
    } else if constexpr (direct::is_skip_v<U>) {
      if constexpr (U::skip_serialization_)
        _buf.write_nil();
      else
        write_val(_buf, _v.value());
    } else if constexpr (rfl::internal::is_literal_v<U> &&
                         !rfl::internal::has_write_reflector<U>) {
      if constexpr (direct::DirectLiteralStrings<U>::count_ == 0) {
        _buf.write_str_fast("", 0U);
      } else {
        const auto idx = static_cast<std::size_t>(_v.value());
        const auto sv = idx < direct::DirectLiteralStrings<U>::count_
                            ? direct::DirectLiteralStrings<U>::names_[idx]
                            : std::string_view{};
        _buf.write_str_fast(sv.data(), sv.size());
      }
    } else if constexpr (direct::is_filepath_v<U>) {
      const auto u8 = _v.u8string();
      _buf.write_str(reinterpret_cast<const char*>(u8.data()), u8.size());
    } else if constexpr (rfl::internal::enums::is_non_byte_enum<U>) {
      if constexpr (rfl::internal::underlying_enums_v<ProcessorsType>) {
        using RawT = std::underlying_type_t<U>;
        if constexpr (std::is_same_v<RawT, bool>) {
          _buf.write_bool(static_cast<bool>(_v));
        } else if constexpr (std::is_unsigned_v<RawT>) {
          _buf.write_uint(static_cast<std::uint64_t>(_v));
        } else {
          _buf.write_int(static_cast<std::int64_t>(_v));
        }
      } else if constexpr (!rfl::internal::enums::is_flag_enum<U> &&
                           !rfl::internal::has_custom_enum_names_v<
                               U, ProcessorsType>) {
        if (const auto sv = direct::lookup_enum_single_wire_name<U>(_v);
            sv.has_value()) [[likely]] {
          _buf.write_str_fast(sv->data(), sv->size());
        } else if constexpr (std::is_signed_v<std::underlying_type_t<U>>) {
          _buf.write_enum_int_str_cold(static_cast<std::int64_t>(_v));
        } else {
          _buf.write_enum_uint_str_cold(static_cast<std::uint64_t>(_v));
        }
      } else {
        const auto s = rfl::internal::enum_to_string_with_transform<
            U, rfl::internal::enum_name_transform_v<ProcessorsType>>(_v);
        _buf.write_str(s.data(), s.size());
      }
    } else if constexpr (direct::direct_std_vector_any<U>::value) {
      using E = typename direct::direct_std_vector_any<U>::elem_type;
      if constexpr (std::is_same_v<E, double>) {
        mp_write_vec_f64(_buf, _v.data(), _v.size());
      } else if constexpr (std::is_same_v<E, float>) {
        mp_write_vec_f32(_buf, _v.data(), _v.size());
      } else if constexpr (std::is_same_v<E, std::int32_t>) {
        mp_write_vec_i32(_buf, _v.data(), _v.size());
      } else if constexpr (std::is_same_v<E, std::int64_t>) {
        mp_write_vec_i64(_buf, _v.data(), _v.size());
      } else if constexpr (std::is_same_v<E, std::uint32_t>) {
        mp_write_vec_u32(_buf, _v.data(), _v.size());
      } else if constexpr (std::is_same_v<E, std::uint64_t>) {
        mp_write_vec_u64(_buf, _v.data(), _v.size());
      } else if constexpr (std::is_same_v<E, std::string>) {
        mp_write_vec_str(_buf, _v.data(), _v.size());
      } else if constexpr (std::is_same_v<E, bool>) {
        mp_write_vec_bool(_buf, _v);
      } else if constexpr (is_std_array_of_f32<E>::value &&
                           sizeof(E) ==
                               is_std_array_of_f32<E>::size * sizeof(float) &&
                           is_std_array_of_f32<E>::size > 0U) {
        mp_write_vec_arr_f32(_buf, _v.empty() ? nullptr : _v[0].data(),
                             _v.size(), is_std_array_of_f32<E>::size);
      } else if constexpr (is_std_array_of_f64<E>::value &&
                           sizeof(E) ==
                               is_std_array_of_f64<E>::size * sizeof(double) &&
                           is_std_array_of_f64<E>::size > 0U) {
        mp_write_vec_arr_f64(_buf, _v.empty() ? nullptr : _v[0].data(),
                             _v.size(), is_std_array_of_f64<E>::size);
      } else {
        const std::size_t n = _v.size();
        _buf.write_array_header(n);
        for (std::size_t i = 0; i < n; ++i) {
          write_val(_buf, _v[i]);
        }
      }
    } else if constexpr (direct::is_array_v<U>) {
      using E = typename U::value_type;
      if constexpr (std::is_same_v<E, double>) {
        mp_write_vec_f64(_buf, _v.data(), _v.size());
      } else if constexpr (std::is_same_v<E, float>) {
        mp_write_vec_f32(_buf, _v.data(), _v.size());
      } else if constexpr (std::is_same_v<E, std::int32_t>) {
        mp_write_vec_i32(_buf, _v.data(), _v.size());
      } else if constexpr (std::is_same_v<E, std::int64_t>) {
        mp_write_vec_i64(_buf, _v.data(), _v.size());
      } else if constexpr (std::is_same_v<E, std::uint32_t>) {
        mp_write_vec_u32(_buf, _v.data(), _v.size());
      } else if constexpr (std::is_same_v<E, std::uint64_t>) {
        mp_write_vec_u64(_buf, _v.data(), _v.size());
      } else {
        _buf.write_array_header(_v.size());
        for (const auto& elem : _v) {
          write_val(_buf, elem);
        }
      }
    } else if constexpr (direct::is_direct_seq_container_v<U> ||
                         direct::is_direct_set_container_v<U>) {
      _buf.write_array_header(_v.size());
      for (const auto& elem : _v) {
        write_val(_buf, elem);
      }
    } else if constexpr (direct::is_rfl_array_v<U>) {
      write_val(_buf, _v.arr_);
    } else if constexpr (direct::is_pair_v<U> || direct::is_tuple_v<U> ||
                         direct::is_rfl_tuple_v<U>) {
      constexpr std::size_t kSz = direct::tuple_size_any_v<U>;
      _buf.write_array_header(kSz);
      [&]<std::size_t... _is>(std::index_sequence<_is...>) {
        auto emit_one = [&]<std::size_t _i>() {
          if constexpr (direct::is_rfl_tuple_v<U>) {
            write_val(_buf, rfl::get<_i>(_v));
          } else {
            write_val(_buf, std::get<_i>(_v));
          }
        };
        (emit_one.template operator()<_is>(), ...);
      }(std::make_index_sequence<kSz>{});
    } else if constexpr (direct::is_direct_str_map_v<U>) {
      if (_buf.msgpackr_records) {
        _buf.write_record_prefix(_v.size());
        for (const auto& [k, _] : _v) {
          _buf.write_str(k.data(), k.size());
        }
        for (const auto& [_, elem] : _v) {
          write_val(_buf, elem);
        }
      } else {
        _buf.write_map_header(_v.size());
        for (const auto& [k, elem] : _v) {
          _buf.write_str(k.data(), k.size());
          write_val(_buf, elem);
        }
      }
    } else if constexpr (direct::is_tagged_union_v<U>) {
      rfl::visit(
          [&](const auto& _alt) {
            write_tagged_union_alt<direct::TaggedUnionInfo<U>::kDisc>(_buf,
                                                                      _alt);
          },
          _v.variant());
    } else if constexpr (direct::is_variant_v<U> ||
                         direct::is_rfl_variant_v<U>) {
      if constexpr (direct::all_fields_pack_v<U>) {
        write_fallback(_buf, _v);
      } else if constexpr (direct::is_rfl_variant_v<U>) {
        rfl::visit([&](const auto& _alt) { write_val(_buf, _alt); }, _v);
      } else {
        std::visit([&](const auto& _alt) { write_val(_buf, _alt); }, _v);
      }
    } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
      using ReflT = std::remove_cvref_t<typename U::ReflectionType>;
      if constexpr (rfl::internal::has_reflection_method_v<U>) {
        const ReflT& reflected = _v.reflection();
        write_val(_buf, reflected);
      } else {
        const auto& [r] = _v;
        const ReflT& reflected = r;
        write_val(_buf, reflected);
      }
    } else if constexpr (kIsDirectStruct<U>) {
      write_struct_fn<U>(_buf, std::addressof(_v));
    } else if constexpr (kIsDirectNamedTuple<U>) {
      write_named_tuple_fn<U>(_buf, std::addressof(_v));
    } else if constexpr (direct::is_direct_empty_struct_v<U> ||
                         is_direct_mp_empty_named_tuple_v<U>) {
      mp_write_empty_struct(_buf);
    } else {
      write_fallback(_buf, _v);
    }
  }
};

}  // namespace rfl::msgpack::native::internal

#endif
