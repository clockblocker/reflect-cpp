#ifndef RFL_INTERNAL_DIRECT_STRUCTMETA_HPP_
#define RFL_INTERNAL_DIRECT_STRUCTMETA_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../../Flatten.hpp"
#include "../../Generic.hpp"
#include "../../Metadata.hpp"
#include "../../Processors.hpp"
#include "../../enums.hpp"
#include "../../num_fields.hpp"
#include "../../parsing/is_required.hpp"
#include "../DirectFieldNames.hpp"
#include "../always_inline.hpp"
#include "../bind_to_tuple.hpp"
#include "../cold.hpp"
#include "../default_if_missing_v.hpp"
#include "../exceptions.hpp"
#include "../enums/is_scoped_enum.hpp"
#include "../has_default_val_v.hpp"
#include "../has_reflection_type_v.hpp"
#include "../has_reflector.hpp"
#include "../is_basic_type.hpp"
#include "../is_deprecated.hpp"
#include "../is_description.hpp"
#include "../is_extra_fields.hpp"
#include "../is_field.hpp"
#include "../is_flatten_field.hpp"
#include "../is_literal.hpp"
#include "../is_validator.hpp"
#include "../no_optionals_v.hpp"
#include "../noinline.hpp"
#include "../nth_element_t.hpp"
#include "KeyMatch.hpp"
#include "TypeTraits.hpp"

namespace rfl::internal::direct {

// ---------------------------------------------------------------------------
// Plain aggregate struct & flattened field helpers
// ---------------------------------------------------------------------------

template <class T>
consteval bool direct_plain_fields_supported();

template <class FieldT>
consteval bool direct_single_plain_field_supported() {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (rfl::internal::is_field_v<U>) {
    return false;
  } else if constexpr (rfl::internal::is_flatten_field<U>::value) {
    using Sub = std::remove_cvref_t<typename U::Type>;
    if constexpr (std::is_pointer_v<Sub> || !std::is_class_v<Sub> ||
                  !std::is_aggregate_v<Sub> || std::is_union_v<Sub> ||
                  is_array_v<Sub> || is_rfl_array_v<Sub> ||
                  rfl::internal::is_named_tuple_spec<Sub>::value ||
                  rfl::internal::has_reflection_type_v<Sub> ||
                  rfl::internal::has_read_reflector<Sub> ||
                  rfl::internal::has_write_reflector<Sub>) {
      return false;
    } else {
      return direct_plain_fields_supported<Sub>();
    }
  } else {
    return true;
  }
}

template <class MemberList>
struct direct_member_list_supported;

template <class... Fields>
struct direct_member_list_supported<rfl::internal::MemberTypeList<Fields...>>
    : std::bool_constant<(true && ... &&
                          direct_single_plain_field_supported<Fields>())> {};

template <class T>
consteval bool direct_plain_fields_supported() {
  return direct_member_list_supported<
      rfl::internal::member_type_list_t<std::remove_cvref_t<T>>>::value;
}

/// Format-agnostic eligibility check for whether `T` is a plain aggregate
/// struct eligible for direct streaming codecs (format codecs add any
/// format-specific checks such as `Reader::has_custom_constructor`).
template <class T, class ProcessorsType>
inline constexpr bool is_direct_plain_struct_base_v = [] {
  using U = std::remove_cvref_t<T>;
  if constexpr (!std::is_class_v<U> || !std::is_aggregate_v<U> ||
                std::is_union_v<U> ||
                !is_direct_processor_pack_v<ProcessorsType>) {
    return false;
  } else if constexpr (is_builtin_before_reflector_v<U> || std::is_enum_v<U> ||
                       is_atomic_v<U> || is_atomic_flag_v<U> ||
                       rfl::internal::has_read_reflector<U> ||
                       rfl::internal::has_write_reflector<U> ||
                       rfl::internal::has_reflection_type_v<U> ||
                       std::is_same_v<U, Generic> ||
                       rfl::internal::is_named_tuple_spec<U>::value ||
                       rfl::internal::is_description_v<U> ||
                       rfl::internal::is_deprecated_v<U>) {
    return false;
  } else if constexpr (!direct_plain_fields_supported<U>()) {
    return false;
  } else {
    return rfl::internal::direct_flattened_field_count_v<U> > 0;
  }
}();

template <class... Lists>
struct concat_member_lists;
template <>
struct concat_member_lists<> {
  using type = rfl::internal::MemberTypeList<>;
};
template <class L>
struct concat_member_lists<L> {
  using type = L;
};
template <class... As, class... Bs, class... Rest>
struct concat_member_lists<rfl::internal::MemberTypeList<As...>,
                           rfl::internal::MemberTypeList<Bs...>, Rest...>
    : concat_member_lists<rfl::internal::MemberTypeList<As..., Bs...>,
                          Rest...> {};

template <class T>
struct flattened_field_type_list;

template <class FieldT>
struct single_flat_member_list {
  using type = rfl::internal::MemberTypeList<FieldT>;
};
template <class Sub>
struct single_flat_member_list<Flatten<Sub>>
    : flattened_field_type_list<typename Flatten<Sub>::Type> {};
template <class Sub>
struct single_flat_member_list<const Flatten<Sub>>
    : flattened_field_type_list<const typename Flatten<Sub>::Type> {};

template <class MemberList, bool _has_flatten>
struct flatten_member_list {
  using type = MemberList;
};
template <class... Fields>
struct flatten_member_list<rfl::internal::MemberTypeList<Fields...>, true>
    : concat_member_lists<typename single_flat_member_list<Fields>::type...> {};

template <class T>
struct flattened_field_type_list {
  using Members = rfl::internal::member_type_list_t<T>;
  using type = typename flatten_member_list<
      Members, rfl::internal::member_list_has_flatten<Members>::value>::type;
};

template <class T>
using flattened_field_type_list_t = typename flattened_field_type_list<T>::type;

template <class FieldList>
struct extra_fields_info;

template <class... Fields>
struct extra_fields_info<rfl::internal::MemberTypeList<Fields...>> {
  static constexpr int count_ =
      (0 + ... +
       (rfl::internal::is_extra_fields_v<std::remove_cvref_t<Fields>> ? 1 : 0));

  static constexpr int pos_ = []() consteval {
    int result = -1, idx = 0;
    ((rfl::internal::is_extra_fields_v<std::remove_cvref_t<Fields>>
          ? (result = idx)
          : 0,
      ++idx),
     ...);
    return result;
  }();
};

// ---------------------------------------------------------------------------
// O(1)-depth flat field pointer & optional-slot storage (zero std::_Tuple_impl)
// ---------------------------------------------------------------------------

template <class FieldList, bool _kConst>
struct DirectFieldPtrs;

template <class... Fields, bool _kConst>
struct DirectFieldPtrs<rfl::internal::MemberTypeList<Fields...>, _kConst> {
  static constexpr std::size_t kN = sizeof...(Fields);
  using PtrT = std::conditional_t<_kConst, const void*, void*>;
  PtrT ptrs[kN > 0U ? kN : 1U]{};

  template <std::size_t _i>
  using elem_t = rfl::internal::nth_element_t<_i, Fields...>;

  template <std::size_t _i>
  RFL_ALWAYS_INLINE decltype(auto) get() const noexcept {
    using RawF = std::remove_reference_t<elem_t<_i>>;
    using TargetF = std::conditional_t<_kConst, const RawF, RawF>;
    return *static_cast<TargetF*>(ptrs[_i]);
  }
};

template <std::size_t _i, class FieldList, bool _kConst>
RFL_ALWAYS_INLINE decltype(auto) get_slot(
    const DirectFieldPtrs<FieldList, _kConst>& _p) noexcept {
  return _p.template get<_i>();
}

template <class PtrT, class T>
inline void fill_flattened_field_ptrs(T& _t, PtrT* _out,
                                      std::size_t& _pos) noexcept;

template <class PtrT, class FieldT>
RFL_ALWAYS_INLINE void fill_one_flat_ptr(FieldT& _ref, PtrT* _out,
                                         std::size_t& _pos) noexcept {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (rfl::internal::is_flatten_field<U>::value) {
    fill_flattened_field_ptrs(_ref.value_, _out, _pos);
  } else if constexpr (std::is_same_v<PtrT, const void*>) {
    _out[_pos++] = static_cast<const void*>(std::addressof(_ref));
  } else {
    _out[_pos++] =
        const_cast<void*>(static_cast<const void*>(std::addressof(_ref)));
  }
}

template <class PtrT, class T>
inline void fill_flattened_field_ptrs(T& _t, PtrT* _out,
                                      std::size_t& _pos) noexcept {
  rfl::internal::apply_to_fields(_t, [_out, &_pos](auto&... _refs) noexcept {
    if constexpr (!rfl::internal::has_direct_flatten_fields_v<
                      std::remove_cvref_t<T>>) {
      if constexpr (std::is_same_v<PtrT, const void*>) {
        ((_out[_pos++] = static_cast<const void*>(std::addressof(_refs))), ...);
      } else {
        ((_out[_pos++] = const_cast<void*>(
              static_cast<const void*>(std::addressof(_refs)))),
         ...);
      }
    } else {
      (fill_one_flat_ptr(_refs, _out, _pos), ...);
    }
  });
}

template <class T>
RFL_ALWAYS_INLINE DirectFieldPtrs<
    flattened_field_type_list_t<std::remove_cvref_t<T>>, std::is_const_v<T>>
tie_flattened_fields(T& _t) noexcept {
  constexpr bool kConst = std::is_const_v<T>;
  using CleanS = std::remove_cvref_t<T>;
  using FlatList = flattened_field_type_list_t<CleanS>;
  DirectFieldPtrs<FlatList, kConst> out;
  std::size_t pos = 0;
  fill_flattened_field_ptrs(_t, out.ptrs, pos);
  return out;
}

template <std::size_t _i, class T>
struct DirectSlotLeaf {
  std::optional<T> value;
};

template <class FieldList, class Seq>
struct DirectFlatSlotsImpl;

template <class... Fields, std::size_t... _is>
struct DirectFlatSlotsImpl<rfl::internal::MemberTypeList<Fields...>,
                           std::index_sequence<_is...>>
    : DirectSlotLeaf<_is, std::remove_cvref_t<Fields>>... {
  static constexpr bool kTrivialDtor =
      (std::is_trivially_destructible_v<
           std::optional<std::remove_cvref_t<Fields>>> &&
       ...);

  DirectFlatSlotsImpl() = default;
  DirectFlatSlotsImpl(const DirectFlatSlotsImpl&) = delete;
  DirectFlatSlotsImpl& operator=(const DirectFlatSlotsImpl&) = delete;
  ~DirectFlatSlotsImpl()
    requires(kTrivialDtor || sizeof...(Fields) <= 1U)
  = default;
  RFL_NOINLINE ~DirectFlatSlotsImpl() noexcept {}

  template <std::size_t _i>
  using value_t =
      std::remove_cvref_t<rfl::internal::nth_element_t<_i, Fields...>>;

  template <std::size_t _i>
  RFL_ALWAYS_INLINE std::optional<value_t<_i>>& get() noexcept {
    return static_cast<DirectSlotLeaf<_i, value_t<_i>>&>(*this).value;
  }

  template <std::size_t _i>
  RFL_ALWAYS_INLINE const std::optional<value_t<_i>>& get() const noexcept {
    return static_cast<const DirectSlotLeaf<_i, value_t<_i>>&>(*this).value;
  }
};

template <class FieldList>
struct DirectFlatSlots;

template <class... Fields>
struct DirectFlatSlots<rfl::internal::MemberTypeList<Fields...>>
    : DirectFlatSlotsImpl<rfl::internal::MemberTypeList<Fields...>,
                          std::index_sequence_for<Fields...>> {};

/// Compact-mangled named wrapper around `DirectFlatSlots` keyed only by
/// `CleanS` so unseen-slot cold helpers do not embed expanded
/// `MemberTypeList<...>` types in `.strtab` / `.shstrtab`.
template <class CleanS>
struct DirectStructSlots
    : DirectFlatSlots<flattened_field_type_list_t<CleanS>> {};

template <std::size_t _i, class FieldList>
RFL_ALWAYS_INLINE auto& get_slot(DirectFlatSlots<FieldList>& _s) noexcept {
  return _s.template get<_i>();
}

template <std::size_t _i, class FieldList>
RFL_ALWAYS_INLINE const auto& get_slot(
    const DirectFlatSlots<FieldList>& _s) noexcept {
  return _s.template get<_i>();
}

template <std::size_t _i, class CleanS>
RFL_ALWAYS_INLINE auto& get_slot(DirectStructSlots<CleanS>& _s) noexcept {
  return _s.template get<_i>();
}

template <std::size_t _i, class CleanS>
RFL_ALWAYS_INLINE const auto& get_slot(
    const DirectStructSlots<CleanS>& _s) noexcept {
  return _s.template get<_i>();
}

template <class FieldList>
struct flat_list_member_checks;

template <class... Fields>
struct flat_list_member_checks<rfl::internal::MemberTypeList<Fields...>> {
  static constexpr bool has_c_array_or_ref =
      (false || ... ||
       (std::is_array_v<std::remove_cvref_t<Fields>> ||
        std::is_reference_v<Fields>));
  static constexpr bool has_const_field =
      (false || ... || std::is_const_v<std::remove_reference_t<Fields>>);
  static constexpr bool has_volatile_field =
      (false || ... || std::is_volatile_v<std::remove_reference_t<Fields>>);
};

/// True only for aggregates with zero reflected fields (`rfl::num_fields<U> ==
/// 0`), rejecting C++20 `[[no_unique_address]]` non-zero-field structs for
/// which `std::is_empty_v<U>` is true while avoiding `num_fields` instantiation
/// on non-empty aggregates.
template <class T>
inline constexpr bool is_zero_field_aggregate_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (std::is_class_v<U> && std::is_aggregate_v<U> &&
                !std::is_union_v<U> && std::is_empty_v<U>) {
    return rfl::num_fields<U> == 0;
  } else {
    return false;
  }
}();

template <class T>
inline constexpr bool is_direct_empty_struct_v =
    is_zero_field_aggregate_v<T> && !is_builtin_before_reflector_v<T> &&
    !rfl::internal::has_reflection_type_v<std::remove_cvref_t<T>> &&
    !rfl::internal::has_read_reflector<std::remove_cvref_t<T>> &&
    !rfl::internal::has_write_reflector<std::remove_cvref_t<T>>;

// ---------------------------------------------------------------------------
// Default-init safety & aggregate reconstruction eligibility
// ---------------------------------------------------------------------------

template <class T>
consteval bool is_default_init_safe() noexcept;

template <class Pack>
consteval bool pack_all_default_init_safe() noexcept {
  return []<class... Ts>(rfl::internal::MemberTypeList<Ts...>) consteval {
    return (true && ... && is_default_init_safe<Ts>());
  }(type_pack_t<Pack>{});
}

template <class Pack>
consteval bool pack_first_default_init_safe() noexcept {
  return []<class First, class... Rest>(
             rfl::internal::MemberTypeList<First, Rest...>) consteval {
    return is_default_init_safe<First>() &&
           (true && ... && std::is_move_constructible_v<Rest>);
  }(type_pack_t<Pack>{});
}

/// True when `U{}` is guaranteed not to throw and not heap-allocate (excludes
/// `rfl::Validator`, `rfl::Ref`, `rfl::Box`, `rfl::Skip`, `const`/`volatile`
/// members, non-default-constructible types, and Reflector/ReflectionType).
template <class T>
consteval bool is_default_init_safe() noexcept {
  using Raw = std::remove_reference_t<T>;
  if constexpr (std::is_const_v<Raw> || std::is_volatile_v<Raw> ||
                std::is_reference_v<T> ||
                std::is_array_v<std::remove_cv_t<Raw>>) {
    return false;
  } else {
    using U = std::remove_cv_t<Raw>;
    if constexpr (!std::is_nothrow_default_constructible_v<U> ||
                  has_effective_read_reflector_v<U> ||
                  rfl::internal::is_validator_v<U> || is_ref_v<U> ||
                  is_box_v<U> || is_skip_v<U>) {
      return false;
    } else if constexpr (rfl::internal::is_basic_type_v<U> ||
                         std::is_same_v<U, Generic> || is_optional_v<U> ||
                         is_omittable_v<U> || is_unique_ptr_v<U> ||
                         is_shared_ptr_v<U> || is_direct_any_container_v<U> ||
                         rfl::internal::is_extra_fields_v<U> ||
                         rfl::internal::is_literal_v<U> || is_filepath_v<U> ||
                         rfl::internal::enums::is_non_byte_enum<U>) {
      return true;
    } else if constexpr (is_wrapper_v<U>) {
      return is_default_init_safe<typename is_wrapper<U>::inner_type>();
    } else if constexpr (is_present_v<U>) {
      return is_default_init_safe<typename U::Type>();
    } else if constexpr (is_array_v<U>) {
      return is_default_init_safe<typename is_array<U>::element_type>();
    } else if constexpr (is_rfl_array_v<U>) {
      return is_default_init_safe<typename U::StdArrayType>();
    } else if constexpr (is_tuple_v<U> || is_rfl_tuple_v<U> || is_pair_v<U>) {
      return pack_all_default_init_safe<U>();
    } else if constexpr (is_variant_v<U> || is_rfl_variant_v<U> ||
                         is_tagged_union_v<U>) {
      return pack_first_default_init_safe<U>();
    } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
      return false;
    } else if constexpr (is_direct_plain_struct_base_v<U, Processors<>>) {
      using FlatList = flattened_field_type_list_t<U>;
      return std::is_nothrow_default_constructible_v<U> &&
             !flat_list_member_checks<FlatList>::has_const_field &&
             pack_all_default_init_safe<FlatList>();
    } else if constexpr (is_zero_field_aggregate_v<U>) {
      return std::is_nothrow_default_constructible_v<U>;
    } else {
      return false;
    }
  }
}

template <class S, class MemberList>
struct is_aggregate_brace_init_from_members : std::false_type {};

template <class S, class... Members>
    struct is_aggregate_brace_init_from_members<
        S, rfl::internal::MemberTypeList<Members...>> : std::bool_constant <
                                                        requires {
  S{std::declval<std::remove_cvref_t<Members>>()...};
}>{};

template <class S>
consteval bool is_recursively_brace_reconstructible() noexcept;

template <class FieldT>
consteval bool single_member_brace_reconstructible() noexcept {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (rfl::internal::is_flatten_field<U>::value) {
    return is_recursively_brace_reconstructible<
        std::remove_cvref_t<typename U::Type>>();
  } else {
    return std::is_move_constructible_v<U>;
  }
}

template <class S>
consteval bool is_recursively_brace_reconstructible() noexcept {
  using CleanS = std::remove_cvref_t<S>;
  using Members = rfl::internal::member_type_list_t<CleanS>;
  return is_aggregate_brace_init_from_members<CleanS, Members>::value &&
         []<class... Ms>(rfl::internal::MemberTypeList<Ms...>) consteval {
           return (true && ... && single_member_brace_reconstructible<Ms>());
         }(Members{});
}

/// Format-agnostic eligibility check for direct streaming struct *readers* and
/// diagnostics. Capped at `kMaxStructFields` (128) flattened fields because
/// readers maintain 128-bit `seen` masks and compact key-hash tables, and
/// requires default-init safety or aggregate brace-reconstruction.
template <class T, class ProcessorsType>
inline constexpr bool is_direct_struct_base_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (!is_direct_processor_pack_v<ProcessorsType> ||
                !is_direct_plain_struct_base_v<U, ProcessorsType>) {
    return false;
  } else {
    constexpr std::size_t kN = rfl::internal::direct_flattened_field_count_v<U>;
    if constexpr (kN == 0 || kN > kMaxStructFields) {
      return false;
    } else {
      using FlatList = flattened_field_type_list_t<U>;
      using Checks = flat_list_member_checks<FlatList>;
      if constexpr (Checks::has_c_array_or_ref || Checks::has_volatile_field ||
                    extra_fields_info<FlatList>::count_ > 1) {
        return false;
      } else if constexpr (rfl::internal::default_if_missing_v<
                               ProcessorsType> ||
                           rfl::internal::metadata_struct_default_if_missing_v<
                               U> ||
                           rfl::internal::has_default_val_v<U>) {
        return !Checks::has_const_field && std::is_default_constructible_v<U>;
      } else if constexpr ((rfl::internal::metadata_has_field_defaults_v<U> ||
                            rfl::internal::metadata_has_field_skip_read_v<U>) &&
                           std::is_default_constructible_v<U>) {
        return !Checks::has_const_field;
      } else {
        return is_default_init_safe<U>() ||
               is_recursively_brace_reconstructible<U>();
      }
    }
  }
}();

/// Format-agnostic eligibility check for direct streaming struct *writers*.
/// Decoupled from `is_direct_struct_base_v`: writers do not maintain 128-bit
/// `seen` masks or reconstruct structs, so they support
/// `1..kMaxWriteStructFields` (256) flattened fields and do not require
/// default-constructibility, move-constructibility, or non-const members.
template <class T, class ProcessorsType>
inline constexpr bool is_direct_write_struct_base_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (!is_direct_processor_pack_v<ProcessorsType> ||
                !is_direct_plain_struct_base_v<U, ProcessorsType>) {
    return false;
  } else {
    constexpr std::size_t kN = rfl::internal::direct_flattened_field_count_v<U>;
    if constexpr (kN == 0 || kN > kMaxWriteStructFields) {
      return false;
    } else {
      using FlatList = flattened_field_type_list_t<U>;
      using Checks = flat_list_member_checks<FlatList>;
      return !Checks::has_c_array_or_ref && !Checks::has_volatile_field &&
             extra_fields_info<FlatList>::count_ <= 1;
    }
  }
}();

// ---------------------------------------------------------------------------
// Optional-slot aggregate reconstruction
// ---------------------------------------------------------------------------

template <class S, std::size_t _offset, bool _allow_empty_opt = false,
          class SlotsT>
RFL_ALWAYS_INLINE S reconstruct_from_slots(SlotsT& _slots);

template <class Sub, std::size_t _offset, bool _allow_empty_opt, class SlotsT>
struct ReconstructSubFromSlots {
  SlotsT& slots_;

  RFL_ALWAYS_INLINE Sub operator()() const {
    return reconstruct_from_slots<Sub, _offset, _allow_empty_opt>(slots_);
  }
};

template <class FieldT, std::size_t _offset, bool _allow_empty_opt,
          class SlotsT>
RFL_ALWAYS_INLINE std::remove_cvref_t<FieldT> reconstruct_one_member(
    SlotsT& _slots) {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (rfl::internal::is_flatten_field<U>::value) {
    using Sub = std::remove_cvref_t<typename U::Type>;
    return U::emplace_from(
        ReconstructSubFromSlots<Sub, _offset, _allow_empty_opt, SlotsT>{
            _slots});
  } else if constexpr (_allow_empty_opt &&
                       (is_optional_v<U> || is_omittable_v<U>)) {
    auto& sl = get_slot<_offset>(_slots);
    if (sl.has_value()) {
      return std::move(*sl);
    }
    return U{};
  } else {
    return std::move(*get_slot<_offset>(_slots));
  }
}

template <class... Members>
consteval std::array<std::size_t, sizeof...(Members)>
compute_member_slot_offsets(
    rfl::internal::MemberTypeList<Members...>) noexcept {
  std::array<std::size_t, sizeof...(Members)> out{};
  std::size_t pos = 0;
  std::size_t idx = 0;
  ((out[idx++] = pos,
    pos += rfl::internal::direct_single_field_count<Members>()),
   ...);
  return out;
}

template <class S, std::size_t _offset, bool _allow_empty_opt, class SlotsT,
          class... Ms, std::size_t... _is>
RFL_ALWAYS_INLINE S reconstruct_from_slots_impl(
    SlotsT& _slots, rfl::internal::MemberTypeList<Ms...>,
    std::index_sequence<_is...>) {
  constexpr auto kOffsets =
      compute_member_slot_offsets(rfl::internal::MemberTypeList<Ms...>{});
  return S{reconstruct_one_member<Ms, _offset + kOffsets[_is],
                                  _allow_empty_opt>(_slots)...};
}

template <class S, std::size_t _offset, bool _allow_empty_opt, class SlotsT>
RFL_ALWAYS_INLINE S reconstruct_from_slots(SlotsT& _slots) {
  using Members = rfl::internal::member_type_list_t<std::remove_cvref_t<S>>;
  return reconstruct_from_slots_impl<S, _offset, _allow_empty_opt>(
      _slots, Members{},
      std::make_index_sequence<rfl::num_fields<std::remove_cvref_t<S>>>{});
}

template <class S, bool _allow_empty_opt = false>
struct EmplaceReconstructedFromSlots {
  using SlotsT = DirectFlatSlots<flattened_field_type_list_t<S>>;
  SlotsT& slots_;

  RFL_ALWAYS_INLINE operator S() const {
    return reconstruct_from_slots<S, 0, _allow_empty_opt>(slots_);
  }
};

template <class Helper, class MemberList>
inline constexpr bool single_member_accepts_emplace_helper_v = false;

template <class Helper, class OnlyMember>
inline constexpr bool single_member_accepts_emplace_helper_v<
    Helper, rfl::internal::MemberTypeList<OnlyMember>> =
    std::is_constructible_v<std::remove_cvref_t<OnlyMember>, Helper>;

/// Raw placement-construction target for direct non-default-init struct
/// decoding directly into caller storage (e.g. `Result<T>`), avoiding an
/// intermediate `std::optional<T>` and move construction.
template <class T>
struct DirectRawSlot : DirectRawSlotBase {
  DirectRawSlot() noexcept = default;
  DirectRawSlot(void* _ptr, const bool _constructed = false) noexcept
      : DirectRawSlotBase{_ptr, _constructed} {}

  RFL_ALWAYS_INLINE void emplace() {
    ::new (ptr) T();
    constructed = true;
  }

  template <class Arg>
  RFL_ALWAYS_INLINE void emplace(Arg&& _arg) {
    ::new (ptr) T(std::forward<Arg>(_arg));
    constructed = true;
  }

  RFL_ALWAYS_INLINE T& operator*() noexcept {
    return *std::launder(static_cast<T*>(ptr));
  }

  RFL_ALWAYS_INLINE void reset() noexcept {
    if (constructed) {
      (**this).~T();
      constructed = false;
    }
  }
};

/// Strict-aliasing-safe typed view over a `DirectRawSlotBase&` passed through
/// type-erased out-of-line drivers.
template <class T>
struct DirectRawSlotRef {
  DirectRawSlotBase& base;

  RFL_ALWAYS_INLINE void emplace() {
    ::new (base.ptr) T();
    base.constructed = true;
  }

  template <class Arg>
  RFL_ALWAYS_INLINE void emplace(Arg&& _arg) {
    ::new (base.ptr) T(std::forward<Arg>(_arg));
    base.constructed = true;
  }

  RFL_ALWAYS_INLINE T& operator*() noexcept {
    return *std::launder(static_cast<T*>(base.ptr));
  }

  RFL_ALWAYS_INLINE void reset() noexcept {
    if (base.constructed) {
      (**this).~T();
      base.constructed = false;
    }
  }
};

/// Stack-backed RAII wrapper owning a `DirectRawSlot<T>` for non-root callers
/// that transfer the reconstructed value into an `std::optional<T>` or variant.
template <class T>
struct ScopedDirectRawSlot {
  alignas(T) unsigned char storage[sizeof(T)];
  DirectRawSlot<T> raw{storage, false};

  ScopedDirectRawSlot() noexcept = default;
  ~ScopedDirectRawSlot() noexcept { raw.reset(); }
  ScopedDirectRawSlot(const ScopedDirectRawSlot&) = delete;
  ScopedDirectRawSlot& operator=(const ScopedDirectRawSlot&) = delete;

  RFL_ALWAYS_INLINE T& operator*() noexcept { return *raw; }
};

template <class S, bool _allow_empty_opt = false, class Target, class SlotsT>
RFL_ALWAYS_INLINE void emplace_reconstructed_from_slots(Target& _target,
                                                        SlotsT& _slots) {
  using CleanS = std::remove_cvref_t<S>;
  if constexpr (std::is_same_v<std::remove_cvref_t<Target>,
                               DirectRawSlot<CleanS>>) {
    ::new (_target.ptr)
        CleanS(reconstruct_from_slots<CleanS, 0, _allow_empty_opt>(_slots));
    _target.constructed = true;
  } else if constexpr (std::is_same_v<std::remove_cvref_t<Target>,
                                      DirectRawSlotRef<CleanS>>) {
    ::new (_target.base.ptr)
        CleanS(reconstruct_from_slots<CleanS, 0, _allow_empty_opt>(_slots));
    _target.base.constructed = true;
  } else {
    using ExpectedSlots = DirectFlatSlots<flattened_field_type_list_t<CleanS>>;
    using Helper = EmplaceReconstructedFromSlots<CleanS, _allow_empty_opt>;
    using Members = rfl::internal::member_type_list_t<CleanS>;
    if constexpr (std::is_same_v<std::remove_cvref_t<SlotsT>, ExpectedSlots> &&
                  !single_member_accepts_emplace_helper_v<Helper, Members> &&
                  requires { _target.emplace(Helper{_slots}); }) {
      _target.emplace(Helper{_slots});
    } else {
      _target.emplace(
          reconstruct_from_slots<CleanS, 0, _allow_empty_opt>(_slots));
    }
  }
}

template <std::size_t _kN>
constexpr FieldMask<_kN> mask_from_flags(
    const std::array<bool, _kN>& _flags) noexcept {
  FieldMask<_kN> mask{};
  for (std::size_t i = 0; i < _kN; ++i) {
    if (_flags[i]) mask.set(i);
  }
  return mask;
}

template <class FlatList>
struct skip_deser_mask_helper;

template <class... Fs>
struct skip_deser_mask_helper<rfl::internal::MemberTypeList<Fs...>> {
  static constexpr FieldMask<sizeof...(Fs)> value = mask_from_flags(
      std::array<bool, sizeof...(Fs)>{is_skip_deserialization_v<Fs>...});
};

template <class FlatList>
inline constexpr auto skip_deser_mask_v =
    skip_deser_mask_helper<FlatList>::value;

template <class Fs, bool _kAllRequired>
constexpr bool field_is_required() noexcept {
  return !rfl::internal::is_extra_fields_v<std::remove_cvref_t<Fs>> &&
         !is_default_val_v<Fs> &&
         (_kAllRequired ||
          (!is_skip_v<Fs> && !is_skip_deserialization_v<Fs> &&
           parsing::is_required<std::remove_cvref_t<Fs>, false>()));
}

template <class Fs>
constexpr bool field_is_resettable() noexcept {
  return !rfl::internal::is_extra_fields_v<std::remove_cvref_t<Fs>> &&
         !is_default_val_v<Fs> && !is_skip_v<Fs> &&
         !is_skip_deserialization_v<Fs> && should_reset_unseen_v<Fs>;
}

/// Under `rfl::FailFast`, bypass speculative direct parsing if `T` (or its
/// direct flattened members) uses a custom `ReflectionType` or `Reflector` so
/// partial-object constructor counts match DOM fallback on first-error bailout.
template <class T>
consteval bool fail_fast_has_user_reflection() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (rfl::internal::has_reflection_type_v<U> ||
                rfl::internal::has_read_reflector<U>) {
    return true;
  } else if constexpr (is_direct_plain_struct_base_v<U, Processors<>>) {
    return []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
      return (false || ... ||
              (rfl::internal::has_reflection_type_v<std::remove_cvref_t<Fs>> ||
               rfl::internal::has_read_reflector<std::remove_cvref_t<Fs>>));
    }(flattened_field_type_list_t<U>{});
  } else {
    return false;
  }
}

// ---------------------------------------------------------------------------
// Canonical unified struct layout metadata, binary dispatch & finalizers
// ---------------------------------------------------------------------------

/// Lightweight writer-only struct layout metadata supporting
/// `1..kMaxWriteStructFields` (256) flattened fields without instantiating
/// reader-only masks (`kRequiredMask`, `kResettableMask`, `kSkipDeserMask`) or
/// read-side default-constructibility checks.
template <class CleanS, class ProcessorsType>
struct StructWriteLayoutMeta {
  using CasePipeline = rfl::internal::direct_case_pipeline_t<ProcessorsType>;
  using FlatList = flattened_field_type_list_t<CleanS>;
  using Names = rfl::internal::DirectFieldNames<CleanS, CasePipeline>;
  static constexpr std::size_t kN =
      rfl::internal::direct_flattened_field_count_v<CleanS>;
  static constexpr bool kHasMetaSkipWrite =
      rfl::internal::metadata_has_field_skip_write_v<CleanS>;
  static constexpr bool kAllRequired =
      rfl::internal::no_optionals_v<ProcessorsType>;
  using MaskT = FieldMask<kN>;

  static constexpr MaskT kMetaSkipWriteMask =
      mask_from_flags(Names::meta_skip_write_);

  static constexpr auto kAlwaysEmitArr =
      []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
        std::array<bool, sizeof...(Fs)> arr{};
        std::size_t idx = 0;
        (([&]() {
           const std::size_t cur = idx++;
           arr[cur] =
               !rfl::internal::is_extra_fields_v<std::remove_cvref_t<Fs>> &&
               !Names::meta_skip_write_[cur] &&
               (kAllRequired ||
                (!is_skip_serialization_v<std::remove_cvref_t<Fs>> &&
                 parsing::is_required<const std::remove_cvref_t<Fs>*,
                                      false>()));
         }()),
         ...);
        return arr;
      }(FlatList{});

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

template <class CleanS, class ProcessorsType>
struct StructLayoutMeta : StructWriteLayoutMeta<CleanS, ProcessorsType> {
  using WriteBase = StructWriteLayoutMeta<CleanS, ProcessorsType>;
  using typename WriteBase::CasePipeline;
  using typename WriteBase::FlatList;
  using typename WriteBase::MaskT;
  using typename WriteBase::Names;
  using WriteBase::kAllRequired;
  using WriteBase::kAlwaysEmitArr;
  using WriteBase::kHasMetaSkipWrite;
  using WriteBase::kMetaSkipWriteMask;
  using WriteBase::kN;

  using ExtraInfo = extra_fields_info<FlatList>;
  static constexpr int kPosExtra = ExtraInfo::pos_;
  static constexpr bool kStructMetaDefaultIfMissing =
      rfl::internal::metadata_struct_default_if_missing_v<CleanS>;
  static constexpr bool kHasMetaFieldDefaults =
      rfl::internal::metadata_has_field_defaults_v<CleanS>;
  static constexpr bool kHasMetaSkipRead =
      rfl::internal::metadata_has_field_skip_read_v<CleanS>;
  static_assert(
      !kStructMetaDefaultIfMissing || std::is_default_constructible_v<CleanS>,
      "A struct with rfl::WireMetadata<T>::default_if_missing = true or "
      "rfl::Metadata<T>::default_if_missing = true must be "
      "default-constructible.");
  static constexpr bool kHasDefaultVal =
      rfl::internal::has_default_val_v<CleanS> ||
      ((kHasMetaFieldDefaults || kHasMetaSkipRead) &&
       std::is_default_constructible_v<CleanS>);
  static constexpr bool kDefaultIfMissing =
      rfl::internal::default_if_missing_v<ProcessorsType> ||
      kStructMetaDefaultIfMissing;

  static constexpr MaskT kMetaSkipReadMask =
      mask_from_flags(Names::meta_skip_read_);

  static constexpr MaskT kSkipDeserMask = []() consteval {
    MaskT m = skip_deser_mask_v<FlatList>;
    for (std::size_t i = 0; i < kN; ++i) {
      if (Names::meta_skip_read_[i]) m.set(i);
    }
    return m;
  }();

  static_assert(
      std::is_default_constructible_v<CleanS> ||
          (!kHasMetaFieldDefaults && !kHasMetaSkipRead) ||
          []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
            std::size_t idx = 0;
            bool ok = true;
            ((ok = ok &&
                   (!(Names::meta_default_if_missing_[idx] ||
                      Names::meta_skip_read_[idx]) ||
                    std::is_default_constructible_v<std::remove_cvref_t<Fs>>),
              ++idx),
             ...);
            return ok;
          }(FlatList{}),
      "rfl::WireMetadata<T> / rfl::Metadata<T> marks a field as "
      "default_if_missing or skip_read, so either T or that field must be "
      "default-constructible.");

  static constexpr MaskT kRequiredMask =
      []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) constexpr {
        if constexpr (kDefaultIfMissing) return MaskT{};
        std::array<bool, sizeof...(Fs)> req{
            field_is_required<Fs, kAllRequired>()...};
        for (std::size_t i = 0; i < sizeof...(Fs); ++i) {
          if (Names::meta_default_if_missing_[i] || Names::meta_skip_read_[i]) {
            req[i] = false;
          }
        }
        return mask_from_flags(req);
      }(FlatList{});

  static constexpr MaskT kResettableMask =
      []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) constexpr {
        if constexpr (kDefaultIfMissing || kAllRequired || kHasDefaultVal) {
          return MaskT{};
        }
        std::array<bool, sizeof...(Fs)> rst{field_is_resettable<Fs>()...};
        for (std::size_t i = 0; i < sizeof...(Fs); ++i) {
          if (Names::meta_default_if_missing_[i] || Names::meta_skip_read_[i]) {
            rst[i] = false;
          }
        }
        return mask_from_flags(rst);
      }(FlatList{});

  static constexpr MaskT kNonExtraMask = []() consteval {
    MaskT m = MaskT::all_low();
    if constexpr (kPosExtra >= 0) m.clear(static_cast<std::size_t>(kPosExtra));
    return m;
  }();

  static constexpr bool kHasOptionalFields =
      kNonExtraMask.and_not(kRequiredMask).any();
};

template <class FieldT>
RFL_ALWAYS_INLINE bool resettable_field_is_nonempty(
    const FieldT& _f) noexcept {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (rfl::internal::is_flatten_field<U>::value) {
    bool any = false;
    rfl::internal::apply_to_fields(
        _f.value_, [&any](const auto&... _refs) noexcept {
          any = (false || ... || resettable_field_is_nonempty(_refs));
        });
    return any;
  } else if constexpr (is_optional_v<U> || is_omittable_v<U>) {
    return _f.has_value();
  } else if constexpr (is_unique_ptr_v<U> || is_shared_ptr_v<U>) {
    return static_cast<bool>(_f);
  } else if constexpr (non_default_wrapper<U>::value) {
    return resettable_field_is_nonempty(_f.value_);
  } else {
    return false;
  }
}

/// Observes at runtime whether any resettable field (`std::optional`,
/// `rfl::Omittable`, `std::unique_ptr`, `std::shared_ptr`) of a freshly
/// constructed struct is currently non-empty. When invoked immediately after
/// default construction of ordinary structs, Clang and GCC constant-fold this
/// to `false` (zero runtime instructions) while remaining 100% sound for
/// non-empty or `std::is_constant_evaluated()`-dependent runtime initializers.
template <class CleanS>
RFL_ALWAYS_INLINE bool any_resettable_field_nonempty(
    const CleanS& _obj) noexcept {
  bool any = false;
  rfl::internal::apply_to_fields(_obj, [&any](const auto&... _refs) noexcept {
    any = (false || ... || resettable_field_is_nonempty(_refs));
  });
  return any;
}

/// Generic 16-way recursive binary field-index dispatcher usable by any direct
/// streaming reader. Intentionally `inline` (not `RFL_ALWAYS_INLINE`) so wide
/// 64..128-field structs do not trigger mega-inlining OptModule blowup.
template <std::size_t _begin, std::size_t _end_idx, class Fn>
inline decltype(auto) dispatch_field_index(const int _idx, Fn&& _fn) {
  constexpr std::size_t kSpan = _end_idx - _begin;
  if constexpr (kSpan > 16U) {
    constexpr std::size_t kMid = _begin + (kSpan / 2U);
    return (_idx < static_cast<int>(kMid))
               ? dispatch_field_index<_begin, kMid>(_idx, _fn)
               : dispatch_field_index<kMid, _end_idx>(_idx, _fn);
  } else {
    using Ret = decltype(_fn.template operator()<_begin>());
    auto call_one = [&]<std::size_t _off>() -> Ret {
      if constexpr (_off < kSpan) {
        return _fn.template operator()<_begin + _off>();
      } else {
        if constexpr (!std::is_void_v<Ret>) return Ret{};
      }
    };
    switch (_idx - static_cast<int>(_begin)) {
      case 0:
        return call_one.template operator()<0U>();
      case 1:
        return call_one.template operator()<1U>();
      case 2:
        return call_one.template operator()<2U>();
      case 3:
        return call_one.template operator()<3U>();
      case 4:
        return call_one.template operator()<4U>();
      case 5:
        return call_one.template operator()<5U>();
      case 6:
        return call_one.template operator()<6U>();
      case 7:
        return call_one.template operator()<7U>();
      case 8:
        return call_one.template operator()<8U>();
      case 9:
        return call_one.template operator()<9U>();
      case 10:
        return call_one.template operator()<10U>();
      case 11:
        return call_one.template operator()<11U>();
      case 12:
        return call_one.template operator()<12U>();
      case 13:
        return call_one.template operator()<13U>();
      case 14:
        return call_one.template operator()<14U>();
      case 15:
        return call_one.template operator()<15U>();
      default:
        if constexpr (!std::is_void_v<Ret>) {
          return Ret{};
        } else {
          return;
        }
    }
  }
}

/// Compact-mangled unseen-field reset helper keyed solely by `CleanS` (no
/// `ProcessorsType` or expanded `DirectFieldPtrs<MemberTypeList<...>>` in the
/// symbol name). Caller pre-masks `_unseen` with `M::kResettableMask`.
template <class CleanS>
RFL_COLD inline void reset_unseen_fields_by_struct_cold(
    CleanS& _target,
    const FieldMask<rfl::internal::direct_flattened_field_count_v<CleanS>>
        _unseen) noexcept {
  using FlatList = flattened_field_type_list_t<CleanS>;
  constexpr std::size_t kN =
      rfl::internal::direct_flattened_field_count_v<CleanS>;
  auto refs = tie_flattened_fields(_target);
  [&]<class... Fs, std::size_t... _is>(rfl::internal::MemberTypeList<Fs...>,
                                       std::index_sequence<_is...>) {
    auto reset_one = [&]<class F, std::size_t _i>() {
      if constexpr (field_is_resettable<F>()) {
        if (_unseen.template test_c<_i>()) {
          reset_unseen_field(get_slot<_i>(refs));
        }
      }
    };
    (reset_one.template operator()<Fs, _is>(), ...);
  }(FlatList{}, std::make_index_sequence<kN>{});
}

/// Compact-mangled unseen-slot default-filler keyed solely by `CleanS` (no
/// `ProcessorsType` or expanded `MemberTypeList<...>` in the symbol name).
template <class CleanS>
RFL_COLD inline bool fill_unseen_slots_by_struct_cold(
    DirectStructSlots<CleanS>& _slots) {
  using FlatList = flattened_field_type_list_t<CleanS>;
  constexpr std::size_t kN =
      rfl::internal::direct_flattened_field_count_v<CleanS>;
  constexpr int kPosExtra = extra_fields_info<FlatList>::pos_;
  bool init_ok = true;
  [&]<std::size_t... _is>(std::index_sequence<_is...>) {
    auto fill_one = [&]<std::size_t _i>() {
      if (!init_ok) return;
      if constexpr (static_cast<int>(_i) != kPosExtra) {
        auto& sl = get_slot<_i>(_slots);
        if (!sl.has_value()) {
          using FT = typename std::remove_cvref_t<decltype(sl)>::value_type;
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
  }(std::make_index_sequence<kN>{});
  return init_ok;
}

template <class S, class ProcessorsType, class StorageT>
RFL_COLD inline void reset_unseen_fields_cold(
    StorageT& _storage,
    const typename StructLayoutMeta<std::remove_cvref_t<S>,
                                    ProcessorsType>::MaskT _unseen) noexcept {
  using M = StructLayoutMeta<std::remove_cvref_t<S>, ProcessorsType>;
  [&]<std::size_t... _is>(std::index_sequence<_is...>) {
    auto reset_one = [&]<std::size_t _i>() {
      if constexpr (M::kResettableMask.template test_c<_i>()) {
        if (_unseen.template test_c<_i>()) {
          reset_unseen_field(get_slot<_i>(_storage));
        }
      }
    };
    (reset_one.template operator()<_is>(), ...);
  }(std::make_index_sequence<M::kN>{});
}

template <class S, class ProcessorsType, class SlotsT>
RFL_COLD inline bool fill_unseen_slots_cold(SlotsT& _slots) {
  using M = StructLayoutMeta<std::remove_cvref_t<S>, ProcessorsType>;
  bool init_ok = true;
  [&]<std::size_t... _is>(std::index_sequence<_is...>) {
    auto fill_one = [&]<std::size_t _i>() {
      if (!init_ok) return;
      if constexpr (static_cast<int>(_i) != M::kPosExtra) {
        auto& sl = get_slot<_i>(_slots);
        if (!sl.has_value()) {
          using FT = typename std::remove_cvref_t<decltype(sl)>::value_type;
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
  }(std::make_index_sequence<M::kN>{});
  return init_ok;
}

template <bool _extra_only, class S, class ProcessorsType>
RFL_COLD inline bool restore_nested_defaults_cold(
    S& _out,
    const typename StructLayoutMeta<std::remove_cvref_t<S>,
                                    ProcessorsType>::MaskT _unseen = {}) {
  using M = StructLayoutMeta<std::remove_cvref_t<S>, ProcessorsType>;
  if constexpr (std::is_default_constructible_v<S> &&
                (!_extra_only || M::kPosExtra >= 0)) {
    std::optional<S> def_opt;
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      def_opt.emplace();
#if RFL_HAS_EXCEPTIONS
    } catch (...) {
      return false;
    }
#endif
    const DirectFieldPtrs<typename M::FlatList, false> refs =
        tie_flattened_fields(_out);
    const DirectFieldPtrs<typename M::FlatList, false> def_refs =
        tie_flattened_fields(*def_opt);
    if constexpr (_extra_only) {
      constexpr auto kPos = static_cast<std::size_t>(M::kPosExtra);
      get_slot<kPos>(refs) = std::move(get_slot<kPos>(def_refs));
      return true;
    } else {
      bool ok = true;
      [&]<std::size_t... _is>(std::index_sequence<_is...>) {
        auto copy_one = [&]<std::size_t _i>() {
          if constexpr (static_cast<int>(_i) != M::kPosExtra) {
            if (_unseen.template test_c<_i>()) {
              using FT = std::remove_cvref_t<typename DirectFieldPtrs<
                  typename M::FlatList, false>::template elem_t<_i>>;
              if constexpr (std::is_move_assignable_v<FT>) {
                get_slot<_i>(refs) = std::move(get_slot<_i>(def_refs));
              } else {
                ok = false;
              }
            }
          }
        };
        (copy_one.template operator()<_is>(), ...);
      }(std::make_index_sequence<M::kN>{});
      return ok;
    }
  } else {
    return false;
  }
}

// ---------------------------------------------------------------------------
// O(1) consteval enum single-value wire-name lookup
// ---------------------------------------------------------------------------

template <class EnumType>
inline std::optional<std::string_view> lookup_enum_single_wire_name(
    const EnumType _enum) noexcept {
  using E = std::remove_cvref_t<EnumType>;
  static constexpr auto kArr = rfl::get_enumerator_array<E>();
  if constexpr (kArr.empty()) {
    return std::nullopt;
  } else {
    using Underlying = std::underlying_type_t<E>;
    using Wide = std::conditional_t<std::is_signed_v<Underlying>, std::int64_t,
                                    std::uint64_t>;
    constexpr auto kMinMax = []() consteval {
      Wide mn = static_cast<Wide>(static_cast<Underlying>(kArr[0].second));
      Wide mx = mn;
      for (const auto& kv : kArr) {
        const Wide v = static_cast<Wide>(static_cast<Underlying>(kv.second));
        if (v < mn) mn = v;
        if (v > mx) mx = v;
      }
      return std::pair{mn, mx};
    }();
    constexpr std::uint64_t kSpan = static_cast<std::uint64_t>(kMinMax.second) -
                                    static_cast<std::uint64_t>(kMinMax.first);
    if constexpr (kSpan < 256ULL) {
      constexpr std::size_t kLutSlots = static_cast<std::size_t>(kSpan) + 1U;
      constexpr std::size_t kLutBlobBytes = []() consteval {
        std::size_t tot = 0U;
        std::array<bool, kLutSlots> seen{};
        for (const auto& kv : kArr) {
          const auto idx = static_cast<std::size_t>(
              static_cast<std::uint64_t>(
                  static_cast<Wide>(static_cast<Underlying>(kv.second))) -
              static_cast<std::uint64_t>(kMinMax.first));
          if (!seen[idx] && !kv.first.empty()) {
            seen[idx] = true;
            tot += kv.first.size();
          }
        }
        return tot;
      }();
      if constexpr (kLutBlobBytes <= 65535U) {
        struct PackedEnumLut {
          std::array<std::uint16_t, kLutSlots> off{};
          std::array<std::uint16_t, kLutSlots> len{};
          char blob[kLutBlobBytes > 0U ? kLutBlobBytes : 1U]{};
        };
        static constexpr PackedEnumLut kLut = []() consteval {
          PackedEnumLut out{};
          std::size_t pos = 0U;
          for (const auto& kv : kArr) {
            const auto idx = static_cast<std::size_t>(
                static_cast<std::uint64_t>(
                    static_cast<Wide>(static_cast<Underlying>(kv.second))) -
                static_cast<std::uint64_t>(kMinMax.first));
            if (out.len[idx] == 0U && !kv.first.empty()) {
              out.off[idx] = static_cast<std::uint16_t>(pos);
              out.len[idx] = static_cast<std::uint16_t>(kv.first.size());
              for (const char c : kv.first) out.blob[pos++] = c;
            }
          }
          return out;
        }();
        const Wide v = static_cast<Wide>(static_cast<Underlying>(_enum));
        if (v >= kMinMax.first && v <= kMinMax.second) [[likely]] {
          const auto idx = static_cast<std::size_t>(
              static_cast<std::uint64_t>(v) -
              static_cast<std::uint64_t>(kMinMax.first));
          const std::size_t l = kLut.len[idx];
          if (l != 0U) [[likely]] {
            return std::string_view(kLut.blob + kLut.off[idx], l);
          }
        }
        return std::nullopt;
      } else {
        for (const auto& kv : kArr) {
          if (kv.second == _enum) return kv.first;
        }
        return std::nullopt;
      }
    } else {
      for (const auto& kv : kArr) {
        if (kv.second == _enum) return kv.first;
      }
      return std::nullopt;
    }
  }
}

}  // namespace rfl::internal::direct

#endif
