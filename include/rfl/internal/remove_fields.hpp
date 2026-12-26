#ifndef RFL_INTERNAL_REMOVEFIELDS_HPP_
#define RFL_INTERNAL_REMOVEFIELDS_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../NamedTuple.hpp"
#include "../Tuple.hpp"
#include "StringLiteral.hpp"

namespace rfl {
namespace internal {

template <std::size_t _total>
struct remove_fields_plan {
  std::size_t kept_count = 0;
  std::array<std::size_t, (_total > 0 ? _total : 1)> kept_indices{};
};

template <std::size_t _total, std::size_t _remove_count>
consteval remove_fields_plan<_total> make_remove_fields_plan(
    [[maybe_unused]] const std::array<std::string_view,
                                      (_total > 0 ? _total : 1)>& _field_names,
    [[maybe_unused]] const std::array<std::string_view,
                                      (_remove_count > 0 ? _remove_count : 1)>&
        _remove_names) noexcept {
  remove_fields_plan<_total> plan{};
  if constexpr (_total > 0) {
    for (std::size_t i = 0; i < _total; ++i) {
      bool removed = false;
      if constexpr (_remove_count > 0) {
        for (std::size_t j = 0; j < _remove_count; ++j) {
          if (_field_names[i] == _remove_names[j]) {
            removed = true;
            break;
          }
        }
      }
      if (!removed) {
        plan.kept_indices[plan.kept_count++] = i;
      }
    }
  }
  return plan;
}

/// Removes all fields signified by _names from _NamedTupleType in O(1)
/// template recursion depth via consteval index selection.
template <class _NamedTupleType, StringLiteral... _names>
struct remove_fields;

template <class... FieldTypes, StringLiteral... _names>
struct remove_fields<NamedTuple<FieldTypes...>, _names...> {
 private:
  using Fields = rfl::Tuple<FieldTypes...>;
  static constexpr std::size_t kTotal = sizeof...(FieldTypes);
  static constexpr std::size_t kRemoveCount = sizeof...(_names);

  static constexpr auto kFieldNames = []() consteval {
    if constexpr (kTotal == 0) {
      return std::array<std::string_view, 1>{};
    } else {
      return std::array<std::string_view, kTotal>{
          std::remove_cvref_t<FieldTypes>::name_.string_view()...};
    }
  }();

  static constexpr auto kRemoveNames = []() consteval {
    if constexpr (kRemoveCount == 0) {
      return std::array<std::string_view, 1>{};
    } else {
      return std::array<std::string_view, kRemoveCount>{
          _names.string_view()...};
    }
  }();

 public:
  static constexpr auto kPlan =
      make_remove_fields_plan<kTotal, kRemoveCount>(kFieldNames, kRemoveNames);

 private:
  template <std::size_t... _is>
  static auto select_fields(std::index_sequence<_is...>)
      -> NamedTuple<tuple_element_t<static_cast<int>(kPlan.kept_indices[_is]),
                                    Fields>...>;

 public:
  using type =
      decltype(select_fields(std::make_index_sequence<kPlan.kept_count>{}));
};

template <class _NamedTupleType, StringLiteral... _names>
  requires(
      !std::is_same_v<_NamedTupleType, std::remove_cvref_t<_NamedTupleType>>)
struct remove_fields<_NamedTupleType, _names...>
    : remove_fields<std::remove_cvref_t<_NamedTupleType>, _names...> {};

}  // namespace internal
}  // namespace rfl

#endif  // RFL_REMOVEFIELDS_HPP_
