#ifndef RFL_AS_HPP_
#define RFL_AS_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "Tuple.hpp"
#include "internal/dto_utils.hpp"
#include "internal/nth_element_t.hpp"

namespace rfl {

namespace internal::as_detail {

struct SourceLoc {
  std::size_t src_idx = 0;
  std::size_t field_idx = 0;
  bool found = false;
};

template <class... ViewNTs>
consteval SourceLoc find_in_views(const std::string_view _target_name) noexcept {
  SourceLoc loc{};
  std::size_t src_i = 0;
  auto scan = [&]<class ViewNT>() consteval {
    if (!loc.found) {
      constexpr std::size_t kN = DtoViewNames<ViewNT>::kSize;
      if constexpr (kN > 0) {
        for (std::size_t f = 0; f < kN; ++f) {
          if (DtoViewNames<ViewNT>::kNames[f] == _target_name) {
            loc.src_idx = src_i;
            loc.field_idx = f;
            loc.found = true;
            break;
          }
        }
      }
    }
    ++src_i;
  };
  (scan.template operator()<ViewNTs>(), ...);
  return loc;
}

template <std::size_t _N>
struct AsPlan {
  std::array<SourceLoc, (_N > 0 ? _N : 1)> locs{};
  std::array<bool, (_N > 0 ? _N : 1)> unique_source{};
};

template <class TargetNT, class... ViewNTs>
consteval AsPlan<DtoViewNames<TargetNT>::kSize> make_as_plan() noexcept {
  constexpr std::size_t kTargetN = DtoViewNames<TargetNT>::kSize;
  AsPlan<kTargetN> plan{};
  if constexpr (kTargetN > 0) {
    for (std::size_t i = 0; i < kTargetN; ++i) {
      plan.locs[i] =
          find_in_views<ViewNTs...>(DtoViewNames<TargetNT>::kNames[i]);
    }
    for (std::size_t i = 0; i < kTargetN; ++i) {
      bool unique = true;
      if (plan.locs[i].found) {
        for (std::size_t j = 0; j < kTargetN; ++j) {
          if (j != i && plan.locs[j].found &&
              plan.locs[j].src_idx == plan.locs[i].src_idx &&
              plan.locs[j].field_idx == plan.locs[i].field_idx) {
            unique = false;
            break;
          }
        }
      }
      plan.unique_source[i] = unique;
    }
  }
  return plan;
}

template <class T, class... Sources>
T as_impl(Sources&&... _sources) {
  using CleanT = std::remove_cvref_t<T>;
  using RequiredNT = std::remove_cvref_t<dto_named_tuple_t<CleanT>>;
  using TargetFields = typename RequiredNT::Fields;
  constexpr std::size_t kTargetSize = rfl::tuple_size_v<TargetFields>;

  if constexpr (kTargetSize == 0) {
    ((void)_sources, ...);
    return dto_finalize_target<CleanT>(RequiredNT{});
  } else {
    using ViewsTuple =
        rfl::Tuple<std::remove_cvref_t<decltype(dto_to_view(_sources))>...>;
    ViewsTuple views(dto_to_view(_sources)...);
    constexpr auto kPlan = make_as_plan<
        RequiredNT, std::remove_cvref_t<decltype(dto_to_view(_sources))>...>();

    auto build_nt = [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      auto extract_one = [&]<std::size_t _i>() {
        using TargetField =
            rfl::tuple_element_t<static_cast<int>(_i), TargetFields>;
        constexpr SourceLoc kLoc = kPlan.locs[_i];
        constexpr bool kUnique = kPlan.unique_source[_i];
        static_assert(
            kLoc.found,
            "rfl::as: required target field not found in input sources.");
        if constexpr (kLoc.found) {
          using SrcType =
              nth_element_t<static_cast<int>(kLoc.src_idx), Sources&&...>;
          using SrcView =
              rfl::tuple_element_t<static_cast<int>(kLoc.src_idx), ViewsTuple>;
          constexpr bool kCanMove =
              kUnique &&
              dto_field_can_move_v<SrcType, SrcView, kLoc.field_idx>;
          return dto_extract_field_at<TargetField, kCanMove, kLoc.field_idx>(
              rfl::get<static_cast<int>(kLoc.src_idx)>(views));
        } else {
          return std::declval<TargetField>();
        }
      };
      return RequiredNT(extract_one.template operator()<_is>()...);
    };

    return dto_finalize_target<CleanT>(
        build_nt(std::make_index_sequence<kTargetSize>{}));
  }
}

}  // namespace internal::as_detail

/// Generates a type T from the input values, selectively projecting only the
/// fields needed by T via `to_view` without copying or moving dropped fields.
template <class T, class Head, class... Tail>
T as(Head&& _head, Tail&&... _tail) {
  return internal::as_detail::as_impl<T>(std::forward<Head>(_head),
                                         std::forward<Tail>(_tail)...);
}

/// Generates a type T from the input values (const lvalue overload).
template <class T, class Head, class... Tail>
T as(const Head& _head, const Tail&... _tail) {
  return internal::as_detail::as_impl<T>(_head, _tail...);
}

}  // namespace rfl

#endif
