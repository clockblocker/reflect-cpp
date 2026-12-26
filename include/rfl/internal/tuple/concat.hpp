#ifndef RFL_INTERNAL_TUPLE_CONCAT_HPP_
#define RFL_INTERNAL_TUPLE_CONCAT_HPP_

#include <array>
#include <cstddef>
#include <type_traits>
#include <utility>

#include "../../Tuple.hpp"
#include "../nth_element_t.hpp"

namespace rfl::internal::tuple {

struct ConcatSlot {
  std::size_t tuple_idx = 0;
  std::size_t elem_idx = 0;
};

template <std::size_t _total, std::size_t _num_tuples>
consteval std::array<ConcatSlot, (_total > 0 ? _total : 1)> make_concat_map(
    [[maybe_unused]] const std::array<std::size_t,
                                      (_num_tuples > 0 ? _num_tuples : 1)>&
        _sizes) noexcept {
  std::array<ConcatSlot, (_total > 0 ? _total : 1)> map{};
  if constexpr (_total > 0) {
    std::size_t out = 0;
    for (std::size_t t = 0; t < _num_tuples; ++t) {
      for (std::size_t e = 0; e < _sizes[t]; ++e) {
        map[out++] = ConcatSlot{t, e};
      }
    }
  }
  return map;
}

template <class... RawTuples>
struct ConcatPlan {
  static constexpr std::size_t kNumTuples = sizeof...(RawTuples);
  static constexpr std::array<std::size_t, (kNumTuples > 0 ? kNumTuples : 1)>
      kSizes = []() consteval {
        if constexpr (kNumTuples == 0) {
          return std::array<std::size_t, 1>{0};
        } else {
          return std::array<std::size_t, kNumTuples>{
              rfl::tuple_size_v<RawTuples>...};
        }
      }();
  static constexpr std::size_t kTotal =
      (std::size_t{0} + ... + rfl::tuple_size_v<RawTuples>);
  static constexpr auto kMap = make_concat_map<kTotal, kNumTuples>(kSizes);
};

template <std::size_t _i, class TupleRef>
struct TupleRefLeaf {
  TupleRef ref_;
};

template <class Seq, class... TupleRefs>
struct TupleRefPack;

template <std::size_t... _is, class... TupleRefs>
struct TupleRefPack<std::index_sequence<_is...>, TupleRefs...>
    : TupleRefLeaf<_is, TupleRefs>... {
  constexpr explicit TupleRefPack(TupleRefs... _refs) noexcept
      : TupleRefLeaf<_is, TupleRefs>{static_cast<TupleRefs>(_refs)}... {}
};

template <std::size_t _i, class TupleRef>
constexpr TupleRef get_tuple_ref(TupleRefLeaf<_i, TupleRef>& _leaf) noexcept {
  return static_cast<TupleRef>(_leaf.ref_);
}

template <class TupleRef>
inline constexpr bool kCanMoveTuple =
    !std::is_lvalue_reference_v<TupleRef> &&
    !std::is_const_v<std::remove_reference_t<TupleRef>>;

template <class T>
struct is_rfl_tuple : std::false_type {};

template <class... Ts>
struct is_rfl_tuple<rfl::Tuple<Ts...>> : std::true_type {};

template <class T>
inline constexpr bool is_rfl_tuple_v =
    is_rfl_tuple<std::remove_cvref_t<T>>::value;

template <bool _materialize_lvalue, class TupleRef, std::size_t _elem_idx>
constexpr decltype(auto) extract_concat_element(TupleRef&& _tup) {
  using RawTuple = std::remove_cvref_t<TupleRef>;
  using ElemType = rfl::tuple_element_t<static_cast<int>(_elem_idx), RawTuple>;
  if constexpr (kCanMoveTuple<TupleRef>) {
    return std::forward<ElemType>(rfl::get<static_cast<int>(_elem_idx)>(_tup));
  } else if constexpr (_materialize_lvalue) {
    return ElemType(rfl::get<static_cast<int>(_elem_idx)>(_tup));
  } else {
    return rfl::get<static_cast<int>(_elem_idx)>(_tup);
  }
}

template <class... TupleRefs, std::size_t... _is>
auto concat_impl(
    TupleRefPack<std::index_sequence_for<TupleRefs...>, TupleRefs...>&& _refs,
    std::index_sequence<_is...>) {
  using Plan = ConcatPlan<std::remove_cvref_t<TupleRefs>...>;
  using ResultTuple = rfl::Tuple<rfl::tuple_element_t<
      static_cast<int>(Plan::kMap[_is].elem_idx),
      std::remove_cvref_t<rfl::internal::nth_element_t<
          static_cast<int>(Plan::kMap[_is].tuple_idx), TupleRefs...>>>...>;
  constexpr bool kAnyElemFromRvalue =
      ((kCanMoveTuple<TupleRefs> &&
        rfl::tuple_size_v<std::remove_cvref_t<TupleRefs>> > 0) ||
       ...);
  return ResultTuple(
      extract_concat_element<
          kAnyElemFromRvalue,
          rfl::internal::nth_element_t<
              static_cast<int>(Plan::kMap[_is].tuple_idx), TupleRefs...>,
          Plan::kMap[_is].elem_idx>(
          get_tuple_ref<Plan::kMap[_is].tuple_idx>(_refs))...);
}

inline auto concat() { return rfl::Tuple<>(); }

template <class Head, class... Tail>
auto concat(const Head& _head, const Tail&... _tail) {
  if constexpr (sizeof...(Tail) == 0 && is_rfl_tuple_v<Head>) {
    return std::remove_cvref_t<Head>(_head);
  } else {
    using Plan =
        ConcatPlan<std::remove_cvref_t<Head>, std::remove_cvref_t<Tail>...>;
    if constexpr (Plan::kTotal == 0) {
      return rfl::Tuple<>();
    } else {
      return concat_impl<const Head&, const Tail&...>(
          TupleRefPack<std::index_sequence_for<Head, Tail...>, const Head&,
                       const Tail&...>(_head, _tail...),
          std::make_index_sequence<Plan::kTotal>{});
    }
  }
}

template <class Head, class... Tail>
auto concat(Head&& _head, Tail&&... _tail) {
  if constexpr (sizeof...(Tail) == 0 && is_rfl_tuple_v<Head>) {
    return std::remove_cvref_t<Head>(std::forward<Head>(_head));
  } else {
    using Plan =
        ConcatPlan<std::remove_cvref_t<Head>, std::remove_cvref_t<Tail>...>;
    if constexpr (Plan::kTotal == 0) {
      return rfl::Tuple<>();
    } else {
      return concat_impl<Head&&, Tail&&...>(
          TupleRefPack<std::index_sequence_for<Head, Tail...>, Head&&,
                       Tail&&...>(std::forward<Head>(_head),
                                  std::forward<Tail>(_tail)...),
          std::make_index_sequence<Plan::kTotal>{});
    }
  }
}

}  // namespace rfl::internal::tuple

#endif
