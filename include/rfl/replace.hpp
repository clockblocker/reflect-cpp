#ifndef RFL_REPLACE_HPP_
#define RFL_REPLACE_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "Tuple.hpp"
#include "internal/dto_utils.hpp"
#include "internal/nth_element_t.hpp"

namespace rfl {

namespace internal::replace_detail {

template <class TargetNT, class... RepViewNTs>
consteval bool all_replacements_exist() noexcept {
  constexpr std::size_t kTargetN = DtoViewNames<TargetNT>::kSize;
  bool all_ok = true;
  auto check_rep = [&]<class RepView>() consteval {
    constexpr std::size_t kRepN = DtoViewNames<RepView>::kSize;
    if constexpr (kRepN > 0) {
      for (std::size_t r = 0; r < kRepN; ++r) {
        const std::string_view rname = DtoViewNames<RepView>::kNames[r];
        bool found = false;
        if constexpr (kTargetN > 0) {
          for (std::size_t t = 0; t < kTargetN; ++t) {
            if (DtoViewNames<TargetNT>::kNames[t] == rname) {
              found = true;
              break;
            }
          }
        }
        if (!found) {
          all_ok = false;
        }
      }
    }
  };
  (check_rep.template operator()<RepViewNTs>(), ...);
  return all_ok;
}

struct ReplaceLoc {
  bool from_replacement = false;
  std::size_t rep_idx = 0;
  std::size_t field_idx = 0;
};

template <std::size_t _N>
struct ReplacePlan {
  std::array<ReplaceLoc, (_N > 0 ? _N : 1)> locs{};
  std::array<bool, (_N > 0 ? _N : 1)> unique_source{};
};

template <class... RepViewNTs>
consteval ReplaceLoc find_winning_source(
    const std::size_t _target_idx,
    const std::string_view _target_name) noexcept {
  ReplaceLoc loc{};
  std::size_t rep_i = 0;
  auto scan_rep = [&]<class RepView>() consteval {
    constexpr std::size_t kN = DtoViewNames<RepView>::kSize;
    if constexpr (kN > 0) {
      for (std::size_t f = 0; f < kN; ++f) {
        if (DtoViewNames<RepView>::kNames[f] == _target_name) {
          loc.from_replacement = true;
          loc.rep_idx = rep_i;
          loc.field_idx = f;
        }
      }
    }
    ++rep_i;
  };
  (scan_rep.template operator()<RepViewNTs>(), ...);

  if (!loc.from_replacement) {
    loc.field_idx = _target_idx;
  }
  return loc;
}

template <class TargetNT, class... RepViewNTs>
consteval ReplacePlan<DtoViewNames<TargetNT>::kSize>
make_replace_plan() noexcept {
  constexpr std::size_t kTargetN = DtoViewNames<TargetNT>::kSize;
  ReplacePlan<kTargetN> plan{};
  if constexpr (kTargetN > 0) {
    for (std::size_t i = 0; i < kTargetN; ++i) {
      plan.locs[i] = find_winning_source<RepViewNTs...>(
          i, DtoViewNames<TargetNT>::kNames[i]);
    }
    for (std::size_t i = 0; i < kTargetN; ++i) {
      bool unique = true;
      for (std::size_t j = 0; j < kTargetN; ++j) {
        if (j != i &&
            plan.locs[j].from_replacement == plan.locs[i].from_replacement &&
            plan.locs[j].rep_idx == plan.locs[i].rep_idx &&
            plan.locs[j].field_idx == plan.locs[i].field_idx) {
          unique = false;
          break;
        }
      }
      plan.unique_source[i] = unique;
    }
  }
  return plan;
}

template <class T, class... Reps>
auto replace_impl(T&& _t, Reps&&... _reps) {
  using CleanT = std::remove_cvref_t<T>;
  using RequiredNT = std::remove_cvref_t<dto_named_tuple_t<CleanT>>;
  using TargetFields = typename RequiredNT::Fields;
  constexpr std::size_t kTargetSize = rfl::tuple_size_v<TargetFields>;

  static_assert(
      all_replacements_exist<
          RequiredNT,
          std::remove_cvref_t<decltype(dto_to_view(_reps))>...>(),
      "rfl::replace: replacement field name not found in target type.");

  if constexpr (kTargetSize == 0) {
    (void)_t;
    ((void)_reps, ...);
    return dto_finalize_target<CleanT>(RequiredNT{});
  } else {
    using BaseView = std::remove_cvref_t<decltype(dto_to_view(_t))>;
    using RepViewsTuple =
        rfl::Tuple<std::remove_cvref_t<decltype(dto_to_view(_reps))>...>;
    BaseView base_view = dto_to_view(_t);
    RepViewsTuple rep_views(dto_to_view(_reps)...);

    constexpr auto kPlan = make_replace_plan<
        RequiredNT, std::remove_cvref_t<decltype(dto_to_view(_reps))>...>();

    auto build_nt = [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      auto extract_one = [&]<std::size_t _i>() {
        using TargetField =
            rfl::tuple_element_t<static_cast<int>(_i), TargetFields>;
        constexpr ReplaceLoc kLoc = kPlan.locs[_i];
        constexpr bool kUnique = kPlan.unique_source[_i];
        if constexpr (kLoc.from_replacement) {
          using RepSrcType =
              nth_element_t<static_cast<int>(kLoc.rep_idx), Reps&&...>;
          using RepView =
              rfl::tuple_element_t<static_cast<int>(kLoc.rep_idx),
                                   RepViewsTuple>;
          constexpr bool kCanMove =
              kUnique &&
              dto_field_can_move_v<RepSrcType, RepView, kLoc.field_idx>;
          return dto_extract_field_at<TargetField, kCanMove, kLoc.field_idx>(
              rfl::get<static_cast<int>(kLoc.rep_idx)>(rep_views));
        } else {
          constexpr bool kCanMove =
              kUnique && dto_field_can_move_v<T&&, BaseView, kLoc.field_idx>;
          return dto_extract_field_at<TargetField, kCanMove, kLoc.field_idx>(
              base_view);
        }
      };
      return RequiredNT(extract_one.template operator()<_is>()...);
    };

    return dto_finalize_target<CleanT>(
        build_nt(std::make_index_sequence<kTargetSize>{}));
  }
}

}  // namespace internal::replace_detail

/// Replaces one or several fields, returning a new version with the
/// non-replaced fields left unchanged. Projects selectively via `to_view`
/// without copying or moving replaced or shadowed fields.
template <class T, class RField, class... OtherRFields>
auto replace(T&& _t, RField&& _field, OtherRFields&&... _other_fields) {
  return internal::replace_detail::replace_impl(
      std::forward<T>(_t), std::forward<RField>(_field),
      std::forward<OtherRFields>(_other_fields)...);
}

/// Replaces one or several fields (const lvalue overload).
template <class T, class RField, class... OtherRFields>
auto replace(const T& _t, RField&& _field, OtherRFields&&... _other_fields) {
  return internal::replace_detail::replace_impl(
      _t, std::forward<RField>(_field),
      std::forward<OtherRFields>(_other_fields)...);
}

}  // namespace rfl

#endif
