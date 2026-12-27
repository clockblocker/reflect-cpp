#ifndef RFL_WIRE_HPP_
#define RFL_WIRE_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>
#include <utility>

#include "internal/NameIndex.hpp"
#include "internal/bind_to_tuple.hpp"
#include "internal/default_if_missing_v.hpp"
#include "internal/has_reflector.hpp"
#include "internal/is_extra_fields.hpp"
#include "internal/is_field.hpp"
#include "internal/is_flatten_field.hpp"
#include "internal/is_named_tuple.hpp"
#include "internal/metadata_fwd.hpp"
#include "internal/no_field_names_v.hpp"
#include "internal/no_optionals_v.hpp"
#include "internal/nth_element_t.hpp"
#include "internal/processed_t.hpp"
#include "internal/ptr_named_tuple_t.hpp"
#include "internal/tag_t.hpp"
#include "internal/unwrap_field.hpp"
#include "parsing/is_required.hpp"

namespace rfl {
template <internal::StringLiteral _discriminator, class... Ts>
struct TaggedUnion;
}  // namespace rfl

namespace rfl::wire {

/// Specialize for a processed name when an aggregate member must always
/// retain its initializer, even if a key is supplied.
template <class T, internal::StringLiteral Name>
inline constexpr bool skip_input = false;

namespace detail {

template <class... Ts>
struct OwnerList {};

template <class List, internal::StringLiteral Name>
inline constexpr bool any_skip_input_v = false;

template <class... Owners, internal::StringLiteral Name>
inline constexpr bool any_skip_input_v<OwnerList<Owners...>, Name> =
    (false || ... || skip_input<Owners, Name>);

template <class Member>
consteval std::size_t wire_member_leaf_count() noexcept;

template <class Members>
struct WireMemberListLeafCount;

template <class... Ms>
struct WireMemberListLeafCount<internal::MemberTypeList<Ms...>> {
  static constexpr std::size_t value =
      (std::size_t{0} + ... + wire_member_leaf_count<Ms>());
};

template <class Target>
consteval std::size_t wire_owner_leaf_count() noexcept {
  using U = std::remove_cvref_t<Target>;
  if constexpr (internal::is_named_tuple_v<U>) {
    return U::size();
  } else if constexpr (std::is_class_v<U> && std::is_aggregate_v<U> &&
                       !internal::is_field_v<U>) {
    return WireMemberListLeafCount<internal::member_type_list_t<U>>::value;
  } else {
    return 1U;
  }
}

template <class Member>
consteval std::size_t wire_member_leaf_count() noexcept {
  using Raw = std::remove_cvref_t<Member>;
  if constexpr (internal::is_flatten_field<Raw>::value) {
    return wire_owner_leaf_count<internal::unwrap_flatten_t<Raw>>();
  } else {
    return 1U;
  }
}

template <class Members>
struct WireMemberListHasFlatten;

template <class... Ms>
struct WireMemberListHasFlatten<internal::MemberTypeList<Ms...>> {
  static constexpr bool value =
      (false || ... ||
       internal::is_flatten_field<std::remove_cvref_t<Ms>>::value);
};

template <class Target>
consteval bool wire_owner_has_flatten() noexcept {
  using U = std::remove_cvref_t<Target>;
  if constexpr (std::is_class_v<U> && std::is_aggregate_v<U> &&
                !internal::is_named_tuple_v<U> && !internal::is_field_v<U>) {
    return WireMemberListHasFlatten<internal::member_type_list_t<U>>::value;
  } else {
    return false;
  }
}

template <internal::StringLiteral S>
struct NameTag {
  static constexpr auto value = S;
};

template <class NamesLiteral>
struct LiteralSize;

template <internal::StringLiteral... Ns>
struct LiteralSize<Literal<Ns...>> {
  static constexpr std::size_t value = sizeof...(Ns);
};

template <class NamesLiteral>
inline constexpr std::size_t literal_size_v =
    LiteralSize<NamesLiteral>::value;

template <class NamesLiteral>
struct LiteralNameTags;

template <internal::StringLiteral... Ns>
struct LiteralNameTags<Literal<Ns...>> {
  static constexpr std::size_t size = sizeof...(Ns);
  template <std::size_t I>
  static constexpr auto at = internal::nth_element_t<I, NameTag<Ns>...>::value;
};

template <class Member>
consteval bool wire_member_has_flatten_pointer() noexcept;

template <class Members>
struct WireMemberListHasFlattenPointer;

template <class... Ms>
struct WireMemberListHasFlattenPointer<internal::MemberTypeList<Ms...>> {
  static constexpr bool value =
      (false || ... || wire_member_has_flatten_pointer<Ms>());
};

template <class Target>
consteval bool wire_owner_has_flatten_pointer() noexcept {
  using U = std::remove_cvref_t<Target>;
  if constexpr (std::is_class_v<U> && std::is_aggregate_v<U> &&
                !internal::is_named_tuple_v<U> && !internal::is_field_v<U>) {
    return WireMemberListHasFlattenPointer<
        internal::member_type_list_t<U>>::value;
  } else {
    return false;
  }
}

template <class Member>
consteval bool wire_member_has_flatten_pointer() noexcept {
  using Raw = std::remove_cvref_t<Member>;
  if constexpr (internal::is_flatten_field<Raw>::value) {
    if constexpr (std::is_pointer_v<typename Raw::Type>) {
      return true;
    } else if constexpr (internal::is_flatten_field<
                             std::remove_cvref_t<typename Raw::Type>>::value) {
      return wire_member_has_flatten_pointer<typename Raw::Type>();
    } else {
      return wire_owner_has_flatten_pointer<typename Raw::Type>();
    }
  } else {
    return false;
  }
}

template <class NamesLiteral, std::size_t N, class Ancestors, class Target,
          std::size_t BaseIdx>
consteval void fill_skip_input_flags(std::array<bool, N>& out) noexcept;

template <class NamesLiteral, std::size_t N, class Ancestors, class Member,
          std::size_t Idx>
consteval void fill_member_skip_flags(std::array<bool, N>& out) noexcept {
  using Raw = std::remove_cvref_t<Member>;
  if constexpr (internal::is_flatten_field<Raw>::value) {
    using Inner = internal::unwrap_flatten_t<Raw>;
    using NextAncestors = decltype([]<class... As>(OwnerList<As...>) {
      return OwnerList<As..., Inner>{};
    }(Ancestors{}));
    if constexpr (internal::is_named_tuple_v<Inner>) {
      constexpr std::size_t kCnt = Inner::size();
      [&]<std::size_t... K>(std::index_sequence<K...>) consteval {
        ((out[Idx + K] = any_skip_input_v<
              NextAncestors, LiteralNameTags<NamesLiteral>::template at<Idx + K>>),
         ...);
      }(std::make_index_sequence<kCnt>{});
    } else {
      fill_skip_input_flags<NamesLiteral, N, NextAncestors, Inner, Idx>(out);
    }
  } else if constexpr (Idx < N) {
    out[Idx] =
        any_skip_input_v<Ancestors,
                         LiteralNameTags<NamesLiteral>::template at<Idx>>;
  }
}

template <class NamesLiteral, std::size_t N, class Ancestors, class Target,
          std::size_t BaseIdx>
consteval void fill_skip_input_flags(std::array<bool, N>& out) noexcept {
  using U = std::remove_cvref_t<Target>;
  if constexpr (!(std::is_class_v<U> && std::is_aggregate_v<U> &&
                  !internal::is_named_tuple_v<U> && !internal::is_field_v<U>)) {
    if constexpr (BaseIdx < N) {
      out[BaseIdx] = any_skip_input_v<
          Ancestors, LiteralNameTags<NamesLiteral>::template at<BaseIdx>>;
    }
  } else if constexpr (!wire_owner_has_flatten<U>()) {
    using Members = internal::member_type_list_t<U>;
    constexpr std::size_t kCnt = []<class... Ms>(
                                     internal::MemberTypeList<Ms...>) consteval {
      return sizeof...(Ms);
    }(Members{});
    [&]<std::size_t... K>(std::index_sequence<K...>) consteval {
      ((out[BaseIdx + K] = any_skip_input_v<
            Ancestors,
            LiteralNameTags<NamesLiteral>::template at<BaseIdx + K>>),
       ...);
    }(std::make_index_sequence<kCnt>{});
  } else {
    using Members = internal::member_type_list_t<U>;
    [&]<class... Ms>(internal::MemberTypeList<Ms...>) consteval {
      constexpr std::size_t kM = sizeof...(Ms);
      constexpr std::array<std::size_t, kM> sizes{
          wire_member_leaf_count<Ms>()...};
      constexpr auto offsets = [&]() consteval {
        std::array<std::size_t, kM> res{};
        std::size_t cur = BaseIdx;
        for (std::size_t k = 0; k < kM; ++k) {
          res[k] = cur;
          cur += sizes[k];
        }
        return res;
      }();
      [&]<std::size_t... K>(std::index_sequence<K...>) consteval {
        (fill_member_skip_flags<NamesLiteral, N, Ancestors,
                                internal::nth_element_t<K, Ms...>,
                                offsets[K]>(out),
         ...);
      }(std::make_index_sequence<kM>{});
    }(Members{});
  }
}

/// Extracts `Literal<Field::name_...>` directly from `NamedTuple<Field...>`
/// without instantiating `NamedTuple<Field...>`'s class body.
template <class NamedTupleType>
struct NamedTupleNames {
  using type = typename NamedTupleType::Names;
};

template <class... FieldTypes>
struct NamedTupleNames<NamedTuple<FieldTypes...>> {
  using type = Literal<std::remove_cvref_t<FieldTypes>::name_...>;
};

template <class NamedTupleType>
using named_tuple_names_t =
    typename NamedTupleNames<std::remove_cvref_t<NamedTupleType>>::type;

// Direct pack expansion for non-flattened structs, empty Literals, and void
// owners: zero generic lambdas, zero index_sequence, zero LiteralNameTags /
// NameTag / nth_element_t, and no rfl::Literal<Ns...> class completion.
template <class U, class NamesLiteral>
struct OwnerOnlySkipFlags;

template <class U, internal::StringLiteral... Ns>
struct OwnerOnlySkipFlags<U, Literal<Ns...>> {
  static constexpr std::array<bool, sizeof...(Ns)> value{
      skip_input<U, Ns>...};
};

template <class U, internal::StringLiteral... Ns>
  requires internal::HasReadonlyNamedTuple<U>
struct OwnerOnlySkipFlags<U, Literal<Ns...>> {
  using Underlying = internal::readonly_named_tuple_t<U>;
  static constexpr std::array<bool, sizeof...(Ns)> value{
      (skip_input<U, Ns> || skip_input<Underlying, Ns>)...};
};

template <internal::StringLiteral... Ns>
struct OwnerOnlySkipFlags<void, Literal<Ns...>> {
  static constexpr std::array<bool, sizeof...(Ns)> value{};
};

template <class U, class NamesLiteral, bool PreservesBindings,
          std::size_t Prefix, bool HasFlatten>
struct SkipInputFlagsCalc : OwnerOnlySkipFlags<U, NamesLiteral> {};

template <class U, internal::StringLiteral... Ns, bool PreservesBindings,
          std::size_t Prefix>
struct SkipInputFlagsCalc<U, Literal<Ns...>, PreservesBindings, Prefix, true> {
  using NamesLiteral = Literal<Ns...>;
  static constexpr std::size_t kN = sizeof...(Ns);

  static consteval std::array<bool, kN> compute() noexcept {
    std::array<bool, kN> out{};
    constexpr std::size_t kLeaves = wire_owner_leaf_count<U>();
    if constexpr (PreservesBindings && kN == kLeaves + Prefix) {
      if constexpr (Prefix > 0U) {
        constexpr auto owner_flags =
            OwnerOnlySkipFlags<U, NamesLiteral>::value;
        for (std::size_t i = 0; i < Prefix; ++i) {
          out[i] = owner_flags[i];
        }
      }
      fill_skip_input_flags<NamesLiteral, kN, OwnerList<U>, U, Prefix>(out);
    } else {
      // Non-binding-preserving processor (reorder / append / filter):
      // compute exact per-leaf ancestry on U's raw leaf names and map
      // each surviving/reordered output field by exact name match.
      out = OwnerOnlySkipFlags<U, NamesLiteral>::value;
      if constexpr (kLeaves > 0U) {
        using RawNames = named_tuple_names_t<named_tuple_t<U>>;
        if constexpr (literal_size_v<RawNames> == kLeaves) {
          std::array<bool, kLeaves> raw_flags{};
          fill_skip_input_flags<RawNames, kLeaves, OwnerList<U>, U, 0U>(
              raw_flags);
          constexpr auto out_names = NamesLiteral::kNames;
          constexpr auto raw_names = RawNames::kNames;
          for (std::size_t i = 0; i < kN; ++i) {
            for (std::size_t j = 0; j < kLeaves; ++j) {
              if (out_names[i] == raw_names[j]) {
                out[i] = out[i] || raw_flags[j];
                break;
              }
            }
          }
        }
      }
    }
    return out;
  }

  static constexpr std::array<bool, kN> value = compute();
};

template <class Owner, class NamesLiteral>
consteval bool wire_skip_input_uses_flatten() noexcept {
  using U = std::remove_cvref_t<Owner>;
  if constexpr (std::is_void_v<U> || internal::HasReadonlyNamedTuple<U> ||
                literal_size_v<NamesLiteral> == 0U) {
    return false;
  } else {
    return wire_owner_has_flatten<U>();
  }
}

template <class Owner, class NamesLiteral, bool PreservesBindings,
          std::size_t Prefix>
inline constexpr std::array<bool, literal_size_v<NamesLiteral>>
    kSkipInputFlags = SkipInputFlagsCalc<
        std::remove_cvref_t<Owner>, NamesLiteral, PreservesBindings, Prefix,
        wire_skip_input_uses_flatten<Owner, NamesLiteral>()>::value;

using internal::effective_meta_target_t;

template <class U>
struct BindingRawNamedTuple {
  using Unwrapped = internal::readonly_unwrap_t<U>;
  using type = std::conditional_t<internal::is_named_tuple_v<Unwrapped>,
                                  Unwrapped, internal::ptr_named_tuple_t<U>>;
};

template <class U>
  requires internal::HasReadonlyNamedTuple<U>
struct BindingRawNamedTuple<U> {
  using type = internal::readonly_named_tuple_t<U>;
};

template <class Owner, class NamedTupleType, bool PreservesBindings,
          std::size_t Prefix>
consteval std::array<std::string_view, NamedTupleType::size()>
resolve_raw_bindings() noexcept {
  constexpr std::size_t kN = NamedTupleType::size();
  std::array<std::string_view, kN> out{};
  using U = std::remove_cvref_t<Owner>;
  if constexpr (kN == 0U || std::is_void_v<U>) {
    return out;
  } else {
    using RawNT = typename BindingRawNamedTuple<U>::type;
    constexpr std::size_t kRawN = RawNT::size();
    if constexpr (kRawN == 0U) {
      return out;
    } else if constexpr (PreservesBindings && kN == kRawN + Prefix) {
      constexpr auto raw_names = RawNT::Names::kNames;
      for (std::size_t r = 0U; r < kRawN; ++r) {
        out[Prefix + r] = raw_names[r];
      }
      return out;
    } else {
      // Non-binding-preserving processors (reorder/filter/append): match each
      // processed field name against the effective wire name (post
      // WireMetadata/Metadata rename) so swap/chain renames never bind onto
      // the wrong slot (SIMP-105).
      using MetaTarget = effective_meta_target_t<U>;
      constexpr std::size_t kOffset = internal::metadata_field_offset_v<U>;
      constexpr auto proc_names = NamedTupleType::Names::kNames;
      constexpr auto raw_names = RawNT::Names::kNames;
      std::array<std::string_view, kRawN> eff_names{};
      for (std::size_t r = kOffset; r < kRawN; ++r) {
        const auto rn = raw_names[r];
        const auto entry = internal::metadata_find_wire_entry<MetaTarget>(rn);
        eff_names[r] =
            (entry.found && !entry.rename.empty()) ? entry.rename : rn;
      }
      for (std::size_t j = 0U; j < kN; ++j) {
        for (std::size_t r = kOffset; r < kRawN; ++r) {
          if (proc_names[j] == eff_names[r]) {
            out[j] = raw_names[r];
            break;
          }
        }
      }
      return out;
    }
  }
}

template <class NT>
struct RawAsConstPtrNT;

template <class... Fs>
struct RawAsConstPtrNT<NamedTuple<Fs...>> {
  using type = NamedTuple<Field<
      Fs::name_,
      std::conditional_t<
          std::is_pointer_v<std::remove_cvref_t<typename Fs::Type>>,
          typename Fs::Type,
          const std::remove_reference_t<typename Fs::Type>*>>...>;
};

template <class Owner, class NamedTupleType, class ProcessorsType>
consteval std::array<std::string_view, NamedTupleType::size()>
resolve_raw_bindings_exact() noexcept {
  constexpr std::size_t kN = NamedTupleType::size();
  using U = std::remove_cvref_t<Owner>;
  constexpr bool kPreserves = ProcessorsType::preserves_bindings;
  constexpr std::size_t kPrefix = ProcessorsType::added_prefix_fields;
  if constexpr (kN == 0U || std::is_void_v<U>) {
    return {};
  } else {
    using RawNT = typename BindingRawNamedTuple<U>::type;
    constexpr std::size_t kRawN = RawNT::size();
    if constexpr (kRawN == 0U) {
      return {};
    } else if constexpr (kPreserves && kN == kRawN + kPrefix) {
      return resolve_raw_bindings<U, NamedTupleType, true, kPrefix>();
    } else if constexpr ((internal::is_named_tuple_v<U> ||
                          internal::HasReadonlyNamedTuple<U>) &&
                         std::is_same_v<typename NamedTupleType::Names,
                                        typename RawNT::Names>) {
      return RawNT::Names::kNames;
    } else {
      using ProbeRawNT = typename RawAsConstPtrNT<RawNT>::type;
      if constexpr (requires {
                      ProcessorsType::template process<U>(
                          std::declval<ProbeRawNT>());
                    }) {
        using ProcessedRawNT = std::remove_cvref_t<decltype(
            ProcessorsType::template process<U>(std::declval<ProbeRawNT>()))>;
        if constexpr (std::is_same_v<typename ProcessedRawNT::Names,
                                     typename NamedTupleType::Names>) {
          constexpr auto origins = internal::resolve_processor_raw_origins<
              U, ProbeRawNT, ProcessorsType>();
          static_assert(origins.size() == kN);
          std::array<std::string_view, kN> out{};
          constexpr auto raw_names = RawNT::Names::kNames;
          for (std::size_t j = 0U; j < kN; ++j) {
            if (origins[j] < kRawN) {
              out[j] = raw_names[origins[j]];
            }
          }
          return out;
        } else {
          return resolve_raw_bindings<U, NamedTupleType, false, kPrefix>();
        }
      } else {
        return resolve_raw_bindings<U, NamedTupleType, false, kPrefix>();
      }
    }
  }
}

}  // namespace detail

/// Single shared binding-identity projection mapping every processed field slot
/// of `(Owner, NamedTupleType, ProcessorsType)` back to its pre-processor raw
/// field name and binding offset across `wire::Record`, `schema::make`,
/// `for_each_field`, and `rpc::wire_name`.
template <class Owner, class NamedTupleType,
          class ProcessorsType = Processors<>>
struct BindingProjection {
  using U = std::remove_cvref_t<Owner>;
  static constexpr std::size_t size = NamedTupleType::size();
  static constexpr bool preserves_bindings = ProcessorsType::preserves_bindings;
  static constexpr std::size_t prefix = ProcessorsType::added_prefix_fields;
  static constexpr bool has_positional_bindings = []() consteval {
    if constexpr (size == 0U || std::is_void_v<U> || !preserves_bindings) {
      return false;
    } else {
      return size == detail::BindingRawNamedTuple<U>::type::size() + prefix;
    }
  }();
  static constexpr std::size_t field_offset =
      has_positional_bindings ? (prefix + internal::metadata_field_offset_v<U>)
                              : 0U;
  static constexpr std::array<std::string_view, size> raw_names =
      detail::resolve_raw_bindings_exact<U, NamedTupleType, ProcessorsType>();

  static constexpr std::string_view raw_name_at(const std::size_t _i) noexcept {
    return _i < size ? raw_names[_i] : std::string_view{};
  }

  static constexpr std::size_t find_raw_field(
      const std::string_view _raw_name) noexcept {
    if (_raw_name.empty()) return size;
    for (std::size_t i = 0U; i < size; ++i) {
      if (raw_names[i] == _raw_name) return i;
    }
    return size;
  }

  static constexpr std::string_view wire_name_for_raw(
      const std::string_view _raw_name) noexcept {
    const std::size_t idx = find_raw_field(_raw_name);
    if (idx < size) {
      if constexpr (size > 0U) {
        return NamedTupleType::Names::kNames[idx];
      }
    }
    return {};
  }
};

namespace detail {

template <class Owner, class NamedTupleType, class ProcessorsType,
          bool HasMeta = internal::metadata_owner_needs_meta_flags_v<Owner>>
struct MetaFlags {
  static constexpr std::size_t kN = NamedTupleType::size();
  static constexpr internal::MetadataFieldFlagsTable<kN> kFlags{};
  static constexpr bool struct_default_if_missing = false;
  static constexpr bool any_default_or_skip_read = false;
  static constexpr bool any_skip_write = false;
};

template <class Owner, class NamedTupleType, class ProcessorsType>
struct MetaFlags<Owner, NamedTupleType, ProcessorsType, true> {
  using U = std::remove_cvref_t<Owner>;
  using MetaTarget = internal::effective_meta_target_t<U>;
  using RawNT = typename BindingRawNamedTuple<U>::type;
  static constexpr std::size_t kRawOffset =
      internal::metadata_field_offset_v<U>;
  static_assert(
      !internal::is_metadata_named_tuple_or_readonly_v<
          internal::metadata_target_t<U>> ||
          !internal::metadata_has_field_renames_v<MetaTarget>,
      "rfl::WireMetadata<T>::fields / rfl::Metadata<T>::fields cannot use "
      "`rename` on rfl::NamedTuple or rfl::Readonly / structural-view types "
      "(their rfl::Field<\"name\", ...> types already define wire names; "
      "attach `rename` to the source aggregate struct before projecting).");
  static_assert(
      kRawOffset > RawNT::size() ||
          internal::metadata_validate_wire_trait_names<MetaTarget>(
              RawNT::Names::kNames, kRawOffset),
      "rfl::WireMetadata<T>::fields / rfl::Metadata<T>::fields specifies a "
      "wire trait (rename/default_if_missing/skip_read/skip_write) for an "
      "unknown field name.");
  using Bindings = BindingProjection<U, NamedTupleType, ProcessorsType>;
  static constexpr std::size_t kN = NamedTupleType::size();
  static constexpr internal::MetadataFieldFlagsTable<kN> kFlags =
      []() consteval {
        if constexpr (kN == 0U) {
          return internal::metadata_extract_field_flags<U>(
              std::array<std::string_view, 0>{}, 0U);
        } else {
          return internal::metadata_extract_field_flags<U>(
              Bindings::raw_names, Bindings::field_offset);
        }
      }();
  static constexpr bool struct_default_if_missing =
      kFlags.struct_default_if_missing;
  static constexpr bool any_default_or_skip_read =
      kFlags.any_default_if_missing || kFlags.any_skip_read;
  static constexpr bool any_skip_write = kFlags.any_skip_write;
};

/// Single authoritative check for whether any leaf of aggregate `U` is skipped
/// on input via `rfl::wire::skip_input` under processor stack `P`. Inspects
/// only `U` (and any `Flatten` owners), never non-flattened member types.
template <class U, class P>
consteval bool aggregate_has_wire_skip_input() noexcept {
  using ProcessedNT = internal::processed_t<U, P>;
  const auto& flags = kSkipInputFlags<
      U, named_tuple_names_t<ProcessedNT>, P::preserves_bindings,
      P::added_prefix_fields>;
  for (const bool f : flags) {
    if (f) return true;
  }
  return false;
}

}  // namespace detail

/// Exact per-field `wire::skip_input` lookup along field `I`'s own `Flatten`
/// ancestry chain (cached once per `(Owner, NamesLiteral, PreservesBindings,
/// Prefix)` so value and view tuples share one instantiation — D17 / SIMP-64).
template <class Owner, class NamedTupleType, std::size_t I,
          class ProcessorsType = Processors<>>
consteval bool skip_input_at() noexcept {
  return detail::kSkipInputFlags<std::remove_cvref_t<Owner>,
                                 detail::named_tuple_names_t<NamedTupleType>,
                                 ProcessorsType::preserves_bindings,
                                 ProcessorsType::added_prefix_fields>[I];
}

/// Exact per-field out-of-band `WireMetadata` / `Metadata` flags resolved once
/// per `(Owner, NamedTupleType, ProcessorsType)` (D3 single owner across read,
/// write, schema — SIMP-92).
template <class Owner, class NamedTupleType, std::size_t I,
          class ProcessorsType = Processors<>>
consteval bool meta_default_at() noexcept {
  return detail::MetaFlags<std::remove_cvref_t<Owner>, NamedTupleType,
                           ProcessorsType>::kFlags.default_if_missing[I];
}

template <class Owner, class NamedTupleType, std::size_t I,
          class ProcessorsType = Processors<>>
consteval bool meta_skip_read_at() noexcept {
  return detail::MetaFlags<std::remove_cvref_t<Owner>, NamedTupleType,
                           ProcessorsType>::kFlags.skip_read[I];
}

template <class Owner, class NamedTupleType, std::size_t I,
          class ProcessorsType = Processors<>>
consteval bool meta_skip_write_at() noexcept {
  return detail::MetaFlags<std::remove_cvref_t<Owner>, NamedTupleType,
                           ProcessorsType>::kFlags.skip_write[I];
}

template <class Owner, class NamedTupleType,
          class ProcessorsType = Processors<>>
inline constexpr bool meta_struct_default_if_missing_v =
    detail::MetaFlags<std::remove_cvref_t<Owner>, NamedTupleType,
                      ProcessorsType>::struct_default_if_missing;

template <class Owner, class NamedTupleType,
          class ProcessorsType = Processors<>>
inline constexpr bool meta_any_default_or_skip_read_v =
    detail::MetaFlags<std::remove_cvref_t<Owner>, NamedTupleType,
                      ProcessorsType>::any_default_or_skip_read;

template <class Owner, class NamedTupleType,
          class ProcessorsType = Processors<>>
inline constexpr bool meta_any_skip_write_v =
    detail::MetaFlags<std::remove_cvref_t<Owner>, NamedTupleType,
                      ProcessorsType>::any_skip_write;

enum class Direction { input, output };

/// One edge, deliberately lazy so recursive declarations terminate. A converter
/// with an explicitly declared signature need not be defined for discovery.
template <class T, Direction D>
consteval auto representation() {
  using Raw = std::remove_cvref_t<T>;
  if constexpr ((D == Direction::input && internal::has_read_reflector<Raw>) ||
                (D == Direction::output && internal::has_write_reflector<Raw>)) {
    return std::type_identity<typename Reflector<Raw>::ReflType>{};
  } else if constexpr (!std::is_same_v<
                           Raw,
                           typename internal::UnwrapField<Raw>::ValueType> &&
                       requires { typename Raw::Type; }) {
    // Peel one wrapper edge at a time (including presence wrappers) so
    // intermediate reflectors (e.g. Rename<"x", Attribute<Custom>>) stop at
    // Reflector<Attribute<Custom>>.
    return representation<typename Raw::Type, D>();
  } else if constexpr (internal::has_reflection_type_v<Raw>) {
    return std::type_identity<typename Raw::ReflectionType>{};
  } else {
    return std::type_identity<Raw>{};
  }
}

template <class T, Direction D>
using representation_t = typename decltype(representation<T, D>())::type;

/// Facts about a processed field. Required presence and explicit null are
/// independent. A default is a declaration, never an evaluated initializer.
template <class T, class P, bool All = internal::no_optionals_v<P>,
          bool IgnoreEmpty = false>
struct Rules {
  using U = std::remove_cvref_t<T>;
  using Unwrapped = internal::UnwrapField<U>;
  using Inner = typename Unwrapped::Inner;
  static constexpr bool extra = internal::is_extra_fields_v<Inner>;
  static constexpr bool defaulted =
      Unwrapped::defaulted || internal::default_if_missing_v<P>;
  static constexpr bool skip_read = Unwrapped::skip_read;
  static constexpr bool skip_write = Unwrapped::skip_write;
  static constexpr bool presence_optional =
      (Unwrapped::presence == internal::PresenceMode::omittable) ||
      (Unwrapped::presence == internal::PresenceMode::inherent &&
       !parsing::is_required<Inner, IgnoreEmpty>());
  using ReprInner =
      typename internal::UnwrapField<representation_t<U, Direction::input>>::ValueType;
  static constexpr bool nullable = !parsing::is_required<ReprInner, false>();
  static constexpr bool required =
      !extra && !defaulted && !skip_read && (All || !presence_optional);
  static constexpr bool omit_omittable =
      (Unwrapped::presence == internal::PresenceMode::omittable) &&
      !internal::no_optionals_v<P>;
  static constexpr bool omit_empty =
      (!All && presence_optional &&
       Unwrapped::presence != internal::PresenceMode::omittable) ||
      omit_omittable;
};

/// Format-independent runtime-accessible field descriptor for schema, DTO, RPC
/// and introspection consumers without instantiating any codec.
struct FieldMeta {
  std::string_view name{};
  std::size_t index = 0;
  bool required = false;
  bool nullable = false;
  bool defaulted = false;
  bool skip_read = false;
  bool skip_write = false;
  bool omit_empty = false;
  bool extra = false;
};

namespace detail {

/// Shared compile-time wire-name provider keyed purely by `(SkipIdx, Names...)`
/// so `wire::Record`, `NamedTupleParser` (extras), and `FieldVariantReader`
/// share the exact same `.rodata` index instantiation.
template <std::size_t SkipIdx, internal::StringLiteral... Names>
struct WireNamesProvider {
  static constexpr std::size_t kRawCount = sizeof...(Names);
  static constexpr std::size_t kEntryCount =
      (SkipIdx < kRawCount) ? (kRawCount - 1U) : kRawCount;
  static constexpr std::array<internal::NameEntry, kEntryCount> kEntries =
      []() consteval {
        constexpr std::array<std::string_view, kRawCount> raw{
            Names.string_view()...};
        std::array<internal::NameEntry, kEntryCount> out{};
        std::size_t pos = 0;
        for (std::size_t i = 0; i < kRawCount; ++i) {
          if (i == SkipIdx) continue;
          out[pos++] =
              internal::NameEntry{raw[i], static_cast<std::uint32_t>(i)};
        }
        return out;
      }();
};

template <std::size_t SkipIdx, std::size_t LinearThreshold,
          internal::StringLiteral... Names>
using WireNamesIndex =
    internal::NameIndex<WireNamesProvider<SkipIdx, Names...>, LinearThreshold>;

template <class NamedTupleType>
struct NamedTupleIndexTraits;

template <class... FieldTypes>
struct NamedTupleIndexTraits<NamedTuple<FieldTypes...>> {
  static constexpr std::size_t kSize = sizeof...(FieldTypes);
  static constexpr std::size_t kExtraIndex = []() consteval {
    constexpr std::array<bool, kSize> is_extra{
        internal::is_extra_fields_v<typename internal::UnwrapField<
            std::remove_pointer_t<std::remove_cvref_t<
                typename FieldTypes::Type>>>::Inner>...};
    for (std::size_t i = 0; i < kSize; ++i) {
      if (is_extra[i]) return i;
    }
    return kSize;
  }();

  template <std::size_t LinearThreshold = 5U>
  using Index =
      WireNamesIndex<kExtraIndex, LinearThreshold, FieldTypes::name_...>;
};

}  // namespace detail

template <class T, class... Ps>
struct Record {
  using Pack = Processors<Ps...>;
  using NamedTupleType = internal::processed_t<T, Pack>;
  using Fields = typename NamedTupleType::Fields;
  static constexpr size_t size = rfl::tuple_size_v<Fields>;
  static constexpr bool positional = internal::no_field_names_v<Pack>;
  static constexpr size_t extra_index =
      detail::NamedTupleIndexTraits<NamedTupleType>::kExtraIndex;

  template <size_t I>
  struct Field : Rules<typename tuple_element_t<I, Fields>::Type, Pack> {
    using Type = typename tuple_element_t<I, Fields>::Type;
    static constexpr std::string_view name = tuple_element_t<I, Fields>::name();
    static constexpr size_t index = I;
    using Base = Rules<Type, Pack>;
    static constexpr bool meta_default =
        meta_default_at<T, NamedTupleType, I, Pack>();
    static constexpr bool meta_skip_read =
        meta_skip_read_at<T, NamedTupleType, I, Pack>();
    static constexpr bool meta_skip_write =
        meta_skip_write_at<T, NamedTupleType, I, Pack>();
    static constexpr bool defaulted = Base::defaulted || meta_default;
    static constexpr bool skip_read =
        Base::skip_read || skip_input_at<T, NamedTupleType, I, Pack>() ||
        meta_skip_read;
    static constexpr bool skip_write = Base::skip_write || meta_skip_write;
    static constexpr bool required = Base::required && !meta_default && !skip_read;
    template <Direction D>
    using Representation = representation_t<Type, D>;

    static constexpr FieldMeta meta() noexcept {
      return FieldMeta{
          .name = name,
          .index = index,
          .required = required,
          .nullable = Base::nullable,
          .defaulted = defaulted,
          .skip_read = skip_read,
          .skip_write = skip_write,
          .omit_empty = Base::omit_empty,
          .extra = Base::extra,
      };
    }
  };

  static constexpr std::array<FieldMeta, size> fields = []() consteval {
    return []<std::size_t... I>(std::index_sequence<I...>) consteval {
      return std::array<FieldMeta, size>{Field<I>::meta()...};
    }(std::make_index_sequence<size>{});
  }();

  static constexpr std::array<std::string_view, size> names = []() consteval {
    return []<std::size_t... I>(std::index_sequence<I...>) consteval {
      return std::array<std::string_view, size>{Field<I>::name...};
    }(std::make_index_sequence<size>{});
  }();

  /// Lazy shared static name index over all non-extra effective wire names.
  /// Never instantiated by writer-only callers unless explicitly queried.
  template <std::size_t LinearThreshold = 5U>
  using NameLookup =
      typename detail::NamedTupleIndexTraits<NamedTupleType>::template Index<
          LinearThreshold>;

  /// Look up an effective wire name and return its field index, or `size` on a
  /// miss. Excludes any `ExtraFields` collector slot.
  static std::size_t find_field(const std::string_view key) noexcept {
    const std::uint32_t idx = NameLookup<>::find(key);
    return idx == NameLookup<>::kNotFound ? size : static_cast<std::size_t>(idx);
  }

  /// Returns true if `key` matches any declared non-extra wire field name.
  static bool has_declared_name(const std::string_view key) noexcept {
    return NameLookup<>::contains(key);
  }
};

/// Codec-free metadata & shared static name lookup for `rfl::Literal<...>`,
/// directly reusing `Literal<Fs...>`'s own table and index with zero duplicate
/// providers.
template <class LiteralType>
struct LiteralInfo;

template <internal::StringLiteral... Fs>
struct LiteralInfo<Literal<Fs...>> {
  using LiteralT = Literal<Fs...>;
  static constexpr std::size_t size = sizeof...(Fs);
  static constexpr std::array<std::string_view, size> names = LiteralT::kNames;

  template <std::size_t LinearThreshold = 5U>
  using NameLookup = typename LiteralT::template NameLookup<LinearThreshold>;

  static std::size_t find(const std::string_view key) noexcept {
    const std::uint32_t idx = NameLookup<>::find(key);
    return idx == NameLookup<>::kNotFound ? size : static_cast<std::size_t>(idx);
  }

  static bool contains(const std::string_view key) noexcept {
    return LiteralT::contains(key);
  }
};

/// Codec-free metadata & shared static discriminator index for
/// `rfl::TaggedUnion<Discriminator, AlternativeTypes...>`.
template <class TaggedUnionType>
struct TaggedUnionInfo;

template <internal::StringLiteral Discriminator, class... AlternativeTypes>
struct TaggedUnionInfo<TaggedUnion<Discriminator, AlternativeTypes...>> {
  static constexpr std::string_view discriminator = Discriminator.string_view();
  static constexpr std::size_t num_alternatives = sizeof...(AlternativeTypes);

 private:
  struct TagProvider {
    static constexpr std::size_t kEntryCount =
        (internal::tag_t<Discriminator, AlternativeTypes>::size() + ... +
         std::size_t{0});

    static constexpr std::array<internal::NameEntry, kEntryCount> kEntries =
        []() consteval {
          std::array<internal::NameEntry, kEntryCount> out{};
          std::size_t pos = 0;
          std::uint32_t alt = 0;
          (([&]() {
             using TagT = internal::tag_t<Discriminator, AlternativeTypes>;
             for (std::size_t i = 0; i < TagT::size(); ++i) {
               out[pos++] = internal::NameEntry{TagT::kNames[i], alt};
             }
             ++alt;
           }()),
           ...);
          return out;
        }();
  };

 public:
  static constexpr std::size_t num_tags = TagProvider::kEntryCount;
  static constexpr std::array<internal::NameEntry, num_tags> entries =
      TagProvider::kEntries;

  template <std::size_t LinearThreshold = 5U>
  using TagLookup = internal::NameIndex<TagProvider, LinearThreshold>;

  /// Resolves a discriminator string to its alternative index in
  /// `[0, num_alternatives)`, or `num_alternatives` on a miss.
  static std::size_t find_alternative(const std::string_view tag) noexcept {
    const std::uint32_t idx = TagLookup<>::find(tag);
    return idx == TagLookup<>::kNotFound ? num_alternatives
                                         : static_cast<std::size_t>(idx);
  }
};

}  // namespace rfl::wire
#endif
