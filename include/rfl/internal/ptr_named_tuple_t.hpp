#ifndef RFL_INTERNAL_PTR_NAMED_TUPLE_T_HPP_
#define RFL_INTERNAL_PTR_NAMED_TUPLE_T_HPP_

#include <type_traits>
#include <utility>

#include "../Field.hpp"
#include "../Literal.hpp"
#include "../NamedTuple.hpp"
#include "../field_names_t.hpp"
#include "bind_to_tuple.hpp"
#include "is_field.hpp"
#include "is_flatten_field.hpp"
#include "is_named_tuple.hpp"
#include "to_ptr_named_tuple.hpp"

namespace rfl::internal {

template <class... Members>
consteval bool is_plain_aggregate_member_list(MemberTypeList<Members...>) {
  return ((!is_field<std::remove_cvref_t<Members>>::value &&
           !is_flatten_field<std::remove_cvref_t<Members>>::value) &&
          ...);
}

template <class Names, class Members>
struct DirectPtrNamedTuple;

template <StringLiteral... Names, class... Members>
struct DirectPtrNamedTuple<Literal<Names...>, MemberTypeList<Members...>> {
  using type = NamedTuple<Field<Names, std::remove_reference_t<Members>*>...>;
};

template <class T, class Members,
          bool Plain = is_plain_aggregate_member_list(Members{})>
struct PtrNamedTupleFromMembers {
  using type = decltype(to_ptr_named_tuple<T>(std::declval<T>()));
};

template <class T>
struct PtrNamedTupleFromMembers<T, MemberTypeList<>, true> {
  using type = NamedTuple<>;
};

template <class T, class... Members>
struct PtrNamedTupleFromMembers<T, MemberTypeList<Members...>, true>
    : DirectPtrNamedTuple<field_names_t<T>, MemberTypeList<Members...>> {};

template <class T>
struct PtrNamedTupleImpl {
  using type = decltype(to_ptr_named_tuple<T>(std::declval<T>()));
};

// For plain aggregate DTOs without rfl::Field or rfl::Flatten members, pair
// field names and member pointer types directly instead of instantiating
// to_ptr_named_tuple, has_fields, to_ptr_tuple, copy_flattened_tuple_to_named_tuple,
// and per-field make_field / make_named_tuple helper calls.
template <class T>
  requires(std::is_class_v<T> && std::is_aggregate_v<T> && !is_named_tuple_v<T>)
struct PtrNamedTupleImpl<T>
    : PtrNamedTupleFromMembers<T, member_type_list_t<T>> {};

template <class T>
using ptr_named_tuple_t = typename PtrNamedTupleImpl<T>::type;

}  // namespace rfl::internal

#endif
