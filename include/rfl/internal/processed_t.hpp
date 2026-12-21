#ifndef RFL_INTERNAL_PROCESSED_T_HPP_
#define RFL_INTERNAL_PROCESSED_T_HPP_

#include <type_traits>
#include <utility>

#include "../Field.hpp"
#include "../Literal.hpp"
#include "../Metadata.hpp"
#include "../NamedTuple.hpp"
#include "../Processors.hpp"
#include "../field_names_t.hpp"
#include "bind_to_tuple.hpp"
#include "has_reflection_type_v.hpp"
#include "has_reflector.hpp"
#include "is_named_tuple.hpp"
#include "ptr_named_tuple_t.hpp"
#include "remove_ptrs_nt.hpp"
#include "wrap_in_rfl_array_t.hpp"

namespace rfl::internal {

template <class P>
struct IsMarkerOrMarkerPack : std::bool_constant<is_marker_processor_v<P>> {};

template <class... Ps>
struct IsMarkerOrMarkerPack<Processors<Ps...>>
    : std::bool_constant<(IsMarkerOrMarkerPack<Ps>::value && ...)> {};

template <class... Ps>
inline constexpr bool all_marker_processors_v =
    (IsMarkerOrMarkerPack<Ps>::value && ...);

template <class Names, class Members>
struct DirectNamedTuple;

template <StringLiteral... Names, class... Members>
struct DirectNamedTuple<Literal<Names...>, MemberTypeList<Members...>> {
  using type = NamedTuple<
      Field<Names, wrap_in_rfl_array_t<std::remove_cvref_t<Members>>>...>;
};

template <class Names, class Members>
inline constexpr bool direct_named_tuple_counts_match_v = false;

template <StringLiteral... Names, class... Members>
inline constexpr bool direct_named_tuple_counts_match_v<
    Literal<Names...>, MemberTypeList<Members...>> =
    (sizeof...(Names) == sizeof...(Members));

template <class A, class B>
struct ConcatMemberTypeLists;

template <class... As, class... Bs>
struct ConcatMemberTypeLists<MemberTypeList<As...>, MemberTypeList<Bs...>> {
  using type = MemberTypeList<As..., Bs...>;
};

template <class MemberList, int _depth = 0>
struct DirectFlattenMembers {
  static constexpr bool ok = false;
  using type = MemberTypeList<>;
};

template <int _depth>
struct DirectFlattenMembers<MemberTypeList<>, _depth> {
  static constexpr bool ok = true;
  using type = MemberTypeList<>;
};

template <class S, int _depth, bool _can>
struct DirectFlattenExpandSub {
  static constexpr bool ok = false;
  using type = MemberTypeList<>;
};

template <class S, int _depth>
struct DirectFlattenExpandSub<S, _depth, true> {
  using SubResult = DirectFlattenMembers<member_type_list_t<S>, _depth + 1>;
  static constexpr bool ok =
      SubResult::ok &&
      !std::is_same_v<typename SubResult::type, MemberTypeList<>>;
  using type = typename SubResult::type;
};

template <class M, int _depth>
struct DirectFlattenOneMember {
  using CleanM = std::remove_cvref_t<M>;
  static constexpr bool ok =
      !is_field<CleanM>::value && !is_flatten_field<CleanM>::value;
  using type = MemberTypeList<M>;
};

template <class M, int _depth>
  requires(is_flatten_field<std::remove_cvref_t<M>>::value)
struct DirectFlattenOneMember<M, _depth> {
  using Sub = typename std::remove_cvref_t<M>::Type;
  static constexpr bool kCanFlattenSub =
      _depth < 8 && !std::is_const_v<M> && !std::is_volatile_v<M> &&
      !std::is_reference_v<M> && std::is_class_v<Sub> &&
      std::is_aggregate_v<Sub> && !std::is_union_v<Sub> &&
      !std::is_const_v<Sub> && !std::is_volatile_v<Sub> &&
      !std::is_pointer_v<Sub> && !std::is_reference_v<Sub> &&
      !is_named_tuple_v<Sub> && !requires { typename Sub::RflReadonlyTag; } &&
      !std::is_empty_v<Sub> && !has_reflection_type_v<Sub> &&
      !has_read_reflector<Sub> && !has_write_reflector<Sub> &&
      !metadata_has_field_wire_traits_v<metadata_target_t<Sub>>;
  using Expanded = DirectFlattenExpandSub<Sub, _depth, kCanFlattenSub>;
  static constexpr bool ok = Expanded::ok;
  using type = typename Expanded::type;
};

template <class HeadRes, class TailList, int _depth, bool _ok = HeadRes::ok>
struct DirectFlattenTailStep {
  static constexpr bool ok = false;
  using type = MemberTypeList<>;
};

template <class HeadRes, class TailList, int _depth>
struct DirectFlattenTailStep<HeadRes, TailList, _depth, true> {
  using TailRes = DirectFlattenMembers<TailList, _depth>;
  static constexpr bool ok = TailRes::ok;
  using type = typename ConcatMemberTypeLists<typename HeadRes::type,
                                              typename TailRes::type>::type;
};

template <class Head, class... Tail, int _depth>
struct DirectFlattenMembers<MemberTypeList<Head, Tail...>, _depth>
    : DirectFlattenTailStep<DirectFlattenOneMember<Head, _depth>,
                            MemberTypeList<Tail...>, _depth> {};

template <class T, class FlatMembers, bool _use_direct>
struct DirectFlattenedNamedTupleSelect {
  using type = typename remove_ptrs_nt<ptr_named_tuple_t<T>>::NamedTupleType;
};

template <class T, class FlatMembers>
struct DirectFlattenedNamedTupleSelect<T, FlatMembers, true> {
  using type = typename DirectNamedTuple<field_names_t<T>, FlatMembers>::type;
  static_assert(no_duplicate_field_names<typename type::Fields>(),
                "Flattening created duplicate field names.");
};

template <class T, class FlatRes, bool _ok = FlatRes::ok>
struct DirectFlattenMatchesNames : std::false_type {};

template <class T, class FlatRes>
struct DirectFlattenMatchesNames<T, FlatRes, true>
    : std::bool_constant<direct_named_tuple_counts_match_v<
          field_names_t<T>, typename FlatRes::type>> {};

template <class T, class Members,
          bool Plain = is_plain_aggregate_member_list(Members{})>
struct DirectNamedTupleFromMembers {
  using FlatRes = DirectFlattenMembers<Members>;
  using type = typename DirectFlattenedNamedTupleSelect<
      T, typename FlatRes::type,
      DirectFlattenMatchesNames<T, FlatRes>::value>::type;
};

template <class T>
struct DirectNamedTupleFromMembers<T, MemberTypeList<>, true> {
  using type = NamedTuple<>;
};

template <class T, class... Members>
struct DirectNamedTupleFromMembers<T, MemberTypeList<Members...>, true>
    : DirectNamedTuple<field_names_t<T>, MemberTypeList<Members...>> {};

template <class StructType, class ProcessorsType>
struct Processed;

template <class StructType, class... Ps>
struct Processed<StructType, Processors<Ps...>> {
  using PtrNamedTupleType = ptr_named_tuple_t<StructType>;
  using type = typename remove_ptrs_nt<
      decltype(Processors<Ps...>::template process<StructType,
                                                   PtrNamedTupleType>(
          std::declval<PtrNamedTupleType>()))>::NamedTupleType;
};

// Marker processors leave the tuple type unchanged unless out-of-band
// rfl::WireMetadata<T> / rfl::Metadata<T> specifies field wire traits
// (rename, default_if_missing, skip_read, or skip_write), which
// Processors::process applies and validates.
// For plain aggregate DTOs without field wire traits we only need the
// resulting NamedTuple type, so pair field names and member types directly
// without instantiating a pointer view, Processors::process, or remove_ptrs_nt.
template <class T, class... Ps>
  requires(all_marker_processors_v<Ps...> && std::is_class_v<T> &&
           std::is_aggregate_v<T> && !is_named_tuple_v<T> &&
           !metadata_needs_wire_processing_v<metadata_target_t<T>>)
struct Processed<T, Processors<Ps...>>
    : DirectNamedTupleFromMembers<T, member_type_list_t<T>> {};

template <class StructType, class ProcessorsType>
using processed_t = typename Processed<StructType, ProcessorsType>::type;

}  // namespace rfl::internal

#endif
