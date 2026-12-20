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

template <class T, class Members,
          bool Plain = is_plain_aggregate_member_list(Members{})>
struct DirectNamedTupleFromMembers {
  using type = typename remove_ptrs_nt<ptr_named_tuple_t<T>>::NamedTupleType;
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
