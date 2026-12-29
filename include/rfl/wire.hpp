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
#include "internal/no_field_names_v.hpp"
#include "internal/no_optionals_v.hpp"
#include "internal/nth_element_t.hpp"
#include "internal/processed_t.hpp"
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
        constexpr std::array<bool, kN> owner_flags{skip_input<U, Ns>...};
        for (std::size_t i = 0; i < Prefix; ++i) {
          out[i] = owner_flags[i];
        }
      }
      fill_skip_input_flags<NamesLiteral, kN, OwnerList<U>, U, Prefix>(out);
    } else {
      // Non-binding-preserving processor (reorder / append / filter):
      // compute exact per-leaf ancestry on U's raw leaf names and map
      // each surviving/reordered output field by exact name match.
      out = std::array<bool, kN>{skip_input<U, Ns>...};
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

template <class Owner, class NamesLiteral, bool PreservesBindings,
          std::size_t Prefix>
inline constexpr std::array<bool, literal_size_v<NamesLiteral>>
    kSkipInputFlags = SkipInputFlagsCalc<
        std::remove_cvref_t<Owner>, NamesLiteral, PreservesBindings, Prefix,
        (!std::is_void_v<std::remove_cvref_t<Owner>> &&
         (literal_size_v<NamesLiteral> > 0U) &&
         wire_owner_has_flatten<std::remove_cvref_t<Owner>>())>::value;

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
    static constexpr bool skip_read =
        Base::skip_read || skip_input_at<T, NamedTupleType, I, Pack>();
    static constexpr bool required = Base::required && !skip_read;
    template <Direction D>
    using Representation = representation_t<Type, D>;

    static constexpr FieldMeta meta() noexcept {
      return FieldMeta{
          .name = name,
          .index = index,
          .required = required,
          .nullable = Base::nullable,
          .defaulted = Base::defaulted,
          .skip_read = skip_read,
          .skip_write = Base::skip_write,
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
