#ifndef RFL_INTERNAL_TUPLE_CONCAT_HPP_
#define RFL_INTERNAL_TUPLE_CONCAT_HPP_

#include <array>
#include <cstddef>
#include <type_traits>
#include <utility>

#include "../../Tuple.hpp"

namespace rfl::internal::tuple {

template <class T>
inline constexpr bool is_rfl_tuple_v = false;

template <class... Ts>
inline constexpr bool is_rfl_tuple_v<rfl::Tuple<Ts...>> = true;

template <class T>
inline constexpr bool is_movable_non_empty_tuple_v =
    (rfl::tuple_size_v<T> > 0) && !std::is_lvalue_reference_v<T> &&
    !std::is_const_v<std::remove_reference_t<T>>;

struct ConcatIndex {
  std::size_t outer;
  std::size_t inner;
};

template <std::size_t... _sizes>
consteval auto calc_concat_indices() {
  constexpr std::size_t total = (std::size_t{0} + ... + _sizes);
  std::array<ConcatIndex, total> indices{};
  constexpr std::array<std::size_t, sizeof...(_sizes)> sizes{_sizes...};
  std::size_t pos = 0;
  for (std::size_t outer = 0; outer < sizeof...(_sizes); ++outer) {
    for (std::size_t inner = 0; inner < sizes[outer]; ++inner) {
      indices[pos++] = ConcatIndex{outer, inner};
    }
  }
  return indices;
}

template <std::size_t _i, class T>
struct IndexedRef {
  T&& ref_;
};

template <class Seq, class... Ts>
struct TupleRefs;

template <std::size_t... _is, class... Ts>
struct TupleRefs<std::index_sequence<_is...>, Ts...> : IndexedRef<_is, Ts>... {
  constexpr explicit TupleRefs(Ts&&... _ts) noexcept
      : IndexedRef<_is, Ts>{std::forward<Ts>(_ts)}... {}
};

template <std::size_t _i, class T>
constexpr T&& get_ref(IndexedRef<_i, T>& _r) noexcept {
  return std::forward<T>(_r.ref_);
}

template <std::size_t _outer, std::size_t _inner, bool _all_copy, class Refs>
decltype(auto) extract_concat_element(Refs& _refs) {
  auto&& tup = rfl::internal::tuple::get_ref<_outer>(_refs);
  if constexpr (_all_copy) {
    return rfl::get<static_cast<int>(_inner)>(tup);
  } else {
    using TupRef = decltype(rfl::internal::tuple::get_ref<_outer>(_refs));
    constexpr bool can_move =
        !std::is_lvalue_reference_v<TupRef> &&
        !std::is_const_v<std::remove_reference_t<TupRef>>;
    if constexpr (can_move) {
      return std::move(rfl::get<static_cast<int>(_inner)>(tup));
    } else {
      using ElemType = rfl::tuple_element_t<static_cast<int>(_inner), TupRef>;
      return ElemType(rfl::get<static_cast<int>(_inner)>(tup));
    }
  }
}

template <bool _all_copy, class Refs, std::size_t... _sizes,
          std::size_t... _ks>
auto concat_impl(Refs& _refs, std::index_sequence<_sizes...>,
                 std::index_sequence<_ks...>) {
  constexpr auto indices = calc_concat_indices<_sizes...>();
  return rfl::Tuple<rfl::tuple_element_t<
      static_cast<int>(indices[_ks].inner),
      decltype(rfl::internal::tuple::get_ref<indices[_ks].outer>(_refs))>...>(
      rfl::internal::tuple::extract_concat_element<
          indices[_ks].outer, indices[_ks].inner, _all_copy>(_refs)...);
}

template <class... Tuples>
  requires((std::size_t{0} + ... + rfl::tuple_size_v<Tuples>) == 0)
inline auto concat(Tuples&&...) {
  return rfl::Tuple<>();
}

template <class T>
  requires(is_rfl_tuple_v<std::remove_cvref_t<T>> && rfl::tuple_size_v<T> > 0)
auto concat(T&& _tuple) {
  return std::remove_cvref_t<T>(std::forward<T>(_tuple));
}

template <class... Tuples>
  requires((std::size_t{0} + ... + rfl::tuple_size_v<Tuples>) > 0 &&
           !(sizeof...(Tuples) == 1 &&
             (is_rfl_tuple_v<std::remove_cvref_t<Tuples>> && ...)))
auto concat(Tuples&&... _tuples) {
  constexpr bool all_copy =
      !(false || ... || is_movable_non_empty_tuple_v<Tuples>);
  TupleRefs<std::index_sequence_for<Tuples...>, Tuples...> refs(
      std::forward<Tuples>(_tuples)...);
  return rfl::internal::tuple::concat_impl<all_copy>(
      refs, std::index_sequence<rfl::tuple_size_v<Tuples>...>{},
      std::make_index_sequence<
          (std::size_t{0} + ... + rfl::tuple_size_v<Tuples>)>{});
}

}  // namespace rfl::internal::tuple

#endif
