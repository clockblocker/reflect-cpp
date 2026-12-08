#ifndef RFL_INTERNAL_FLATTEN_TUPLE_HPP_
#define RFL_INTERNAL_FLATTEN_TUPLE_HPP_

#include <array>
#include <cstddef>
#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "is_flatten_field.hpp"
#include "nth_element_t.hpp"
#include "tuple/concat.hpp"

namespace rfl::internal {

template <bool... _flags>
consteval std::size_t count_flatten_flags() noexcept {
  return (std::size_t{0} + ... + (_flags ? std::size_t{1} : std::size_t{0}));
}

template <bool... _flags>
consteval auto calc_flatten_indices() noexcept {
  constexpr std::array<bool, sizeof...(_flags)> flags{_flags...};
  std::array<std::size_t, rfl::internal::count_flatten_flags<_flags...>()>
      indices{};
  std::size_t pos = 0;
  for (std::size_t i = 0; i < sizeof...(_flags); ++i) {
    if (flags[i]) {
      indices[pos++] = i;
    }
  }
  return indices;
}

template <bool... _flags>
consteval auto calc_flatten_sub_slots() noexcept {
  constexpr std::array<bool, sizeof...(_flags)> flags{_flags...};
  std::array<std::size_t, sizeof...(_flags)> slots{};
  std::size_t sub_idx = 0;
  for (std::size_t i = 0; i < sizeof...(_flags); ++i) {
    if (flags[i]) {
      slots[i] = sub_idx++;
    }
  }
  return slots;
}

template <class T, class SubTuplesPack, std::size_t _sub_idx>
struct FlattenedSlotTuple {
  using Type = rfl::Tuple<T>;
};

template <class T, class SubTuplesPack, std::size_t _sub_idx>
  requires(is_flatten_field_v<T>)
struct FlattenedSlotTuple<T, SubTuplesPack, _sub_idx> {
  using Type = rfl::tuple_element_t<static_cast<int>(_sub_idx), SubTuplesPack>;
};

struct SplicePlanEntry {
  std::size_t src;
  std::size_t offset;
};

template <class... OuterTs, class... SubTuples, std::size_t _total>
consteval auto calc_splice_plan(
    rfl::Tuple<OuterTs...>*, rfl::Tuple<SubTuples...>*,
    std::integral_constant<std::size_t, _total>) noexcept {
  constexpr std::array<bool, sizeof...(OuterTs)> kIsFlat{
      is_flatten_field_v<OuterTs>...};
  constexpr auto& kOuterPos =
      rfl::internal::tuple::StorageAccess<rfl::Tuple<OuterTs...>>::positions;
  constexpr std::array<std::size_t, sizeof...(SubTuples)> kSubSizes{
      rfl::tuple_size_v<SubTuples>...};
  constexpr std::array<const std::size_t*, sizeof...(SubTuples)> kSubPos{
      rfl::internal::tuple::StorageAccess<SubTuples>::positions.data()...};
  std::array<SplicePlanEntry, _total> plan{};
  std::size_t out = 0;
  std::size_t sub_idx = 0;
  for (std::size_t i = 0; i < sizeof...(OuterTs); ++i) {
    if (!kIsFlat[i]) {
      plan[out++] = SplicePlanEntry{0, kOuterPos[i]};
    } else {
      const std::size_t n = kSubSizes[sub_idx];
      const std::size_t* sp = kSubPos[sub_idx];
      for (std::size_t j = 0; j < n; ++j) {
        plan[out++] = SplicePlanEntry{1 + sub_idx, sp[j]};
      }
      ++sub_idx;
    }
  }
  return plan;
}

template <bool _move, class... ResultTypes, class OuterTuple,
          std::size_t... _ks, class... SubTuples>
auto splice_flattened_build(rfl::Tuple<ResultTypes...>*, OuterTuple& _outer,
                            std::index_sequence<_ks...>, SubTuples&&... _subs) {
  using CleanOuter = std::remove_cvref_t<OuterTuple>;
  using SubPack = rfl::Tuple<std::remove_cvref_t<SubTuples>...>;
  constexpr auto kPlan = rfl::internal::calc_splice_plan(
      static_cast<CleanOuter*>(nullptr), static_cast<SubPack*>(nullptr),
      std::integral_constant<std::size_t, sizeof...(ResultTypes)>{});
  constexpr bool kCanMove =
      _move && !std::is_const_v<OuterTuple> &&
      (!std::is_const_v<std::remove_reference_t<SubTuples>> && ...);
  if constexpr (kCanMove) {
    const std::array<unsigned char*, 1 + sizeof...(SubTuples)> ptrs{
        rfl::internal::tuple::StorageAccess<CleanOuter>::data(_outer),
        rfl::internal::tuple::StorageAccess<
            std::remove_cvref_t<SubTuples>>::data(_subs)...};
    return rfl::Tuple<ResultTypes...>(
        std::move(rfl::internal::tuple::element_at<ResultTypes>(
            ptrs[kPlan[_ks].src], kPlan[_ks].offset))...);
  } else {
    const std::array<const unsigned char*, 1 + sizeof...(SubTuples)> ptrs{
        rfl::internal::tuple::StorageAccess<CleanOuter>::data(_outer),
        rfl::internal::tuple::StorageAccess<
            std::remove_cvref_t<SubTuples>>::data(_subs)...};
    return rfl::Tuple<ResultTypes...>(
        rfl::internal::tuple::element_at<ResultTypes>(ptrs[kPlan[_ks].src],
                                                      kPlan[_ks].offset)...);
  }
}

template <bool _move, class OuterTuple, class... OuterTs, std::size_t... _os,
          class... SubTuples>
auto splice_flattened_with_subs(OuterTuple& _outer, rfl::Tuple<OuterTs...>*,
                                std::index_sequence<_os...>,
                                SubTuples&&... _subs) {
  using SubPack = rfl::Tuple<std::remove_cvref_t<SubTuples>...>;
  constexpr auto kSubSlots =
      rfl::internal::calc_flatten_sub_slots<is_flatten_field_v<OuterTs>...>();
  using ResultTuple = rfl::internal::tuple::concat_tuple_types_t<
      typename FlattenedSlotTuple<OuterTs, SubPack, kSubSlots[_os]>::Type...>;
  constexpr std::size_t kTotal = rfl::tuple_size_v<ResultTuple>;
  if constexpr (kTotal == 0) {
    return rfl::Tuple<>();
  } else {
    return rfl::internal::splice_flattened_build<_move>(
        static_cast<ResultTuple*>(nullptr), _outer,
        std::make_index_sequence<kTotal>{}, std::forward<SubTuples>(_subs)...);
  }
}

template <bool _move, class OuterTuple, class... OuterTs, class Recurse,
          std::size_t... _fs>
auto splice_flattened_eval(OuterTuple& _outer, rfl::Tuple<OuterTs...>*,
                           Recurse& _recurse, std::index_sequence<_fs...>) {
  using CleanOuter = std::remove_cvref_t<OuterTuple>;
  constexpr auto kFlatIdx =
      rfl::internal::calc_flatten_indices<is_flatten_field_v<OuterTs>...>();
  auto* const data =
      rfl::internal::tuple::StorageAccess<CleanOuter>::data(_outer);
  constexpr auto& pos =
      rfl::internal::tuple::StorageAccess<CleanOuter>::positions;
  static_cast<void>(data);
  static_cast<void>(pos);
  return rfl::internal::splice_flattened_with_subs<_move>(
      _outer, static_cast<CleanOuter*>(nullptr),
      std::make_index_sequence<sizeof...(OuterTs)>{},
      _recurse(rfl::internal::tuple::element_at<
               nth_element_t<static_cast<int>(kFlatIdx[_fs]), OuterTs...>>(
          data, pos[kFlatIdx[_fs]]))...);
}

template <bool _move, class OuterTuple, class... OuterTs, class Recurse>
auto splice_flattened_dispatch(OuterTuple& _outer, rfl::Tuple<OuterTs...>*,
                               Recurse& _recurse) {
  constexpr std::size_t kNumFlat =
      rfl::internal::count_flatten_flags<is_flatten_field_v<OuterTs>...>();
  return rfl::internal::splice_flattened_eval<_move>(
      _outer, static_cast<std::remove_cvref_t<OuterTuple>*>(nullptr), _recurse,
      std::make_index_sequence<kNumFlat>{});
}

/// Directly splices flattened sub-tuples into an outer rfl::Tuple in a single
/// pass without wrapping non-flattened fields in single-element tuples.
template <bool _move, class OuterTuple, class Recurse>
auto splice_flattened_tuple(OuterTuple& _outer, Recurse&& _recurse) {
  using CleanOuter = std::remove_cvref_t<OuterTuple>;
  return rfl::internal::splice_flattened_dispatch<_move>(
      _outer, static_cast<CleanOuter*>(nullptr), _recurse);
}

}  // namespace rfl::internal

#endif
