#ifndef RFL_INTERNAL_TUPLE_CONCAT_HPP_
#define RFL_INTERNAL_TUPLE_CONCAT_HPP_

#include <array>
#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

#include "../../Tuple.hpp"
#include "../always_inline.hpp"

namespace rfl::internal::tuple {

template <class T>
inline constexpr bool is_movable_non_empty_tuple_v =
    (rfl::tuple_size_v<T> > 0) && !std::is_lvalue_reference_v<T> &&
    !std::is_const_v<std::remove_reference_t<T>>;

template <class T>
struct ToRflTuple;

template <class... Ts>
struct ToRflTuple<rfl::Tuple<Ts...>> {
  using Type = rfl::Tuple<Ts...>;
};

template <class... Ts>
struct ToRflTuple<std::tuple<Ts...>> {
  using Type = rfl::Tuple<Ts...>;
};

template <class... Tuples>
struct ConcatTupleTypes;

template <>
struct ConcatTupleTypes<> {
  using Type = rfl::Tuple<>;
};

template <class... T0>
struct ConcatTupleTypes<rfl::Tuple<T0...>> {
  using Type = rfl::Tuple<T0...>;
};

template <class... T0, class... T1>
struct ConcatTupleTypes<rfl::Tuple<T0...>, rfl::Tuple<T1...>> {
  using Type = rfl::Tuple<T0..., T1...>;
};

template <class... T0, class... T1, class... T2>
struct ConcatTupleTypes<rfl::Tuple<T0...>, rfl::Tuple<T1...>,
                        rfl::Tuple<T2...>> {
  using Type = rfl::Tuple<T0..., T1..., T2...>;
};

template <class... T0, class... T1, class... T2, class... T3>
struct ConcatTupleTypes<rfl::Tuple<T0...>, rfl::Tuple<T1...>, rfl::Tuple<T2...>,
                        rfl::Tuple<T3...>> {
  using Type = rfl::Tuple<T0..., T1..., T2..., T3...>;
};

template <class... T0, class... T1, class... T2, class... T3, class... T4>
struct ConcatTupleTypes<rfl::Tuple<T0...>, rfl::Tuple<T1...>, rfl::Tuple<T2...>,
                        rfl::Tuple<T3...>, rfl::Tuple<T4...>> {
  using Type = rfl::Tuple<T0..., T1..., T2..., T3..., T4...>;
};

template <class... T0, class... T1, class... T2, class... T3, class... T4,
          class... T5>
struct ConcatTupleTypes<rfl::Tuple<T0...>, rfl::Tuple<T1...>, rfl::Tuple<T2...>,
                        rfl::Tuple<T3...>, rfl::Tuple<T4...>,
                        rfl::Tuple<T5...>> {
  using Type = rfl::Tuple<T0..., T1..., T2..., T3..., T4..., T5...>;
};

template <class... T0, class... T1, class... T2, class... T3, class... T4,
          class... T5, class... T6>
struct ConcatTupleTypes<rfl::Tuple<T0...>, rfl::Tuple<T1...>, rfl::Tuple<T2...>,
                        rfl::Tuple<T3...>, rfl::Tuple<T4...>, rfl::Tuple<T5...>,
                        rfl::Tuple<T6...>> {
  using Type = rfl::Tuple<T0..., T1..., T2..., T3..., T4..., T5..., T6...>;
};

template <class... T0, class... T1, class... T2, class... T3, class... T4,
          class... T5, class... T6, class... T7>
struct ConcatTupleTypes<rfl::Tuple<T0...>, rfl::Tuple<T1...>, rfl::Tuple<T2...>,
                        rfl::Tuple<T3...>, rfl::Tuple<T4...>, rfl::Tuple<T5...>,
                        rfl::Tuple<T6...>, rfl::Tuple<T7...>> {
  using Type =
      rfl::Tuple<T0..., T1..., T2..., T3..., T4..., T5..., T6..., T7...>;
};

template <class... T0, class... T1, class... T2, class... T3, class... T4,
          class... T5, class... T6, class... T7, class T8, class... Rest>
struct ConcatTupleTypes<rfl::Tuple<T0...>, rfl::Tuple<T1...>, rfl::Tuple<T2...>,
                        rfl::Tuple<T3...>, rfl::Tuple<T4...>, rfl::Tuple<T5...>,
                        rfl::Tuple<T6...>, rfl::Tuple<T7...>, T8, Rest...> {
  using Head =
      rfl::Tuple<T0..., T1..., T2..., T3..., T4..., T5..., T6..., T7...>;
  using Type = typename ConcatTupleTypes<
      Head, typename ConcatTupleTypes<T8, Rest...>::Type>::Type;
};

template <class... Tuples>
using concat_tuple_types_t = typename ConcatTupleTypes<Tuples...>::Type;

struct RflConcatPlanEntry {
  std::size_t outer;
  std::size_t offset;
  bool can_move;
};

template <class CleanTuple>
consteval void append_rfl_concat_plan(RflConcatPlanEntry* _plan,
                                      std::size_t& _pos,
                                      const std::size_t _outer,
                                      const bool _movable) noexcept {
  constexpr std::size_t kSize = rfl::tuple_size_v<CleanTuple>;
  if constexpr (kSize > 0) {
    constexpr auto& positions = StorageAccess<CleanTuple>::positions;
    for (std::size_t inner = 0; inner < kSize; ++inner) {
      _plan[_pos++] = RflConcatPlanEntry{_outer, positions[inner], _movable};
    }
  }
}

template <class... CleanTuples, std::size_t... _os>
consteval auto calc_rfl_concat_plan(
    std::index_sequence<_os...>,
    std::array<bool, sizeof...(CleanTuples)> _can_move) noexcept {
  constexpr std::size_t kTotal =
      (std::size_t{0} + ... + rfl::tuple_size_v<CleanTuples>);
  std::array<RflConcatPlanEntry, kTotal> plan{};
  std::size_t pos = 0;
  (rfl::internal::tuple::append_rfl_concat_plan<CleanTuples>(
       plan.data(), pos, _os, _can_move[_os]),
   ...);
  return plan;
}

template <class TupleType>
RFL_ALWAYS_INLINE constexpr unsigned char* mutable_data_or_null(
    TupleType& _tup) noexcept {
  if constexpr (std::is_const_v<TupleType> ||
                rfl::tuple_size_v<TupleType> == 0) {
    return nullptr;
  } else {
    return StorageAccess<TupleType>::data(_tup);
  }
}

template <class ElemType, bool _can_move>
RFL_ALWAYS_INLINE decltype(auto) extract_mixed_element(
    unsigned char* _mut_data, const unsigned char* _const_data,
    const std::size_t _offset) {
  if constexpr (_can_move) {
    return std::move(
        rfl::internal::tuple::element_at<ElemType>(_mut_data, _offset));
  } else {
    return ElemType(
        rfl::internal::tuple::element_at<ElemType>(_const_data, _offset));
  }
}

template <bool _all_copy, bool _all_move, class... ResultTypes,
          std::size_t... _ks, class... Tuples>
auto concat_rfl_impl(rfl::Tuple<ResultTypes...>*, std::index_sequence<_ks...>,
                     Tuples&&... _tuples) {
  constexpr std::array<bool, sizeof...(Tuples)> kMovable{
      is_movable_non_empty_tuple_v<Tuples>...};
  constexpr auto kPlan = rfl::internal::tuple::calc_rfl_concat_plan<
      std::remove_cvref_t<Tuples>...>(std::index_sequence_for<Tuples...>{},
                                      kMovable);
  if constexpr (_all_copy) {
    const std::array<const unsigned char*, sizeof...(Tuples)> ptrs{
        StorageAccess<std::remove_cvref_t<Tuples>>::data(_tuples)...};
    return rfl::Tuple<ResultTypes...>(
        rfl::internal::tuple::element_at<ResultTypes>(
            ptrs[kPlan[_ks].outer], kPlan[_ks].offset)...);
  } else if constexpr (_all_move) {
    const std::array<unsigned char*, sizeof...(Tuples)> ptrs{
        rfl::internal::tuple::mutable_data_or_null(_tuples)...};
    return rfl::Tuple<ResultTypes...>(
        std::move(rfl::internal::tuple::element_at<ResultTypes>(
            ptrs[kPlan[_ks].outer], kPlan[_ks].offset))...);
  } else {
    const std::array<unsigned char*, sizeof...(Tuples)> mut_ptrs{
        rfl::internal::tuple::mutable_data_or_null(_tuples)...};
    const std::array<const unsigned char*, sizeof...(Tuples)> const_ptrs{
        StorageAccess<std::remove_cvref_t<Tuples>>::data(_tuples)...};
    return rfl::Tuple<ResultTypes...>(
        rfl::internal::tuple::extract_mixed_element<ResultTypes,
                                                    kPlan[_ks].can_move>(
            mut_ptrs[kPlan[_ks].outer], const_ptrs[kPlan[_ks].outer],
            kPlan[_ks].offset)...);
  }
}

struct ConcatIndex {
  std::size_t outer;
  std::size_t inner;
};

template <std::size_t... _sizes>
consteval auto calc_concat_indices() noexcept {
  constexpr std::size_t kTotal = (std::size_t{0} + ... + _sizes);
  std::array<ConcatIndex, kTotal> indices{};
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
decltype(auto) extract_generic_element(Refs& _refs) {
  auto&& tup = rfl::internal::tuple::get_ref<_outer>(_refs);
  if constexpr (_all_copy) {
    return rfl::get<static_cast<int>(_inner)>(tup);
  } else {
    using TupRef = decltype(rfl::internal::tuple::get_ref<_outer>(_refs));
    constexpr bool kCanMove =
        !std::is_lvalue_reference_v<TupRef> &&
        !std::is_const_v<std::remove_reference_t<TupRef>>;
    if constexpr (kCanMove) {
      return std::move(rfl::get<static_cast<int>(_inner)>(tup));
    } else {
      using ElemType = rfl::tuple_element_t<static_cast<int>(_inner), TupRef>;
      return ElemType(rfl::get<static_cast<int>(_inner)>(tup));
    }
  }
}

template <bool _all_copy, class Refs, class... ResultTypes,
          std::size_t... _sizes, std::size_t... _ks>
auto concat_generic_impl(Refs& _refs, rfl::Tuple<ResultTypes...>*,
                         std::index_sequence<_sizes...>,
                         std::index_sequence<_ks...>) {
  constexpr auto indices =
      rfl::internal::tuple::calc_concat_indices<_sizes...>();
  return rfl::Tuple<ResultTypes...>(
      rfl::internal::tuple::extract_generic_element<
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
  constexpr bool kAllCopy =
      !(false || ... || is_movable_non_empty_tuple_v<Tuples>);
  using ResultTuple = concat_tuple_types_t<
      typename ToRflTuple<std::remove_cvref_t<Tuples>>::Type...>;
  constexpr std::size_t kTotal =
      (std::size_t{0} + ... + rfl::tuple_size_v<Tuples>);
  if constexpr ((is_rfl_tuple_v<std::remove_cvref_t<Tuples>> && ...)) {
    constexpr bool kAllMove =
        !kAllCopy && (true && ... &&
                      (rfl::tuple_size_v<Tuples> == 0 ||
                       is_movable_non_empty_tuple_v<Tuples>));
    return rfl::internal::tuple::concat_rfl_impl<kAllCopy, kAllMove>(
        static_cast<ResultTuple*>(nullptr), std::make_index_sequence<kTotal>{},
        std::forward<Tuples>(_tuples)...);
  } else {
    TupleRefs<std::index_sequence_for<Tuples...>, Tuples...> refs(
        std::forward<Tuples>(_tuples)...);
    return rfl::internal::tuple::concat_generic_impl<kAllCopy>(
        refs, static_cast<ResultTuple*>(nullptr),
        std::index_sequence<rfl::tuple_size_v<Tuples>...>{},
        std::make_index_sequence<kTotal>{});
  }
}

}  // namespace rfl::internal::tuple

#endif
