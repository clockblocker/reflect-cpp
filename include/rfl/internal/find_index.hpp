#ifndef RFL_FIND_INDEX_HPP_
#define RFL_FIND_INDEX_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <tuple>
#include <type_traits>

#include "../Tuple.hpp"
#include "StringLiteral.hpp"

namespace rfl {
namespace internal {

template <class Fields>
struct FindIndexImpl;

template <class... FieldTypes>
struct FindIndexImpl<rfl::Tuple<FieldTypes...>> {
  static consteval int find(const std::string_view _target) noexcept {
    if constexpr (sizeof...(FieldTypes) == 0) {
      return -1;
    } else {
      constexpr std::array<std::string_view, sizeof...(FieldTypes)> names{
          std::remove_cvref_t<FieldTypes>::name_.string_view()...};
      for (std::size_t i = 0; i < names.size(); ++i) {
        if (names[i] == _target) {
          return static_cast<int>(i);
        }
      }
      return -1;
    }
  }
};

template <class... FieldTypes>
struct FindIndexImpl<std::tuple<FieldTypes...>>
    : FindIndexImpl<rfl::Tuple<FieldTypes...>> {};

/// Finds the index of the field signified by _field_name or -1.
template <StringLiteral _field_name, class Fields>
constexpr int find_index_or_minus_one() {
  constexpr int ix = FindIndexImpl<std::remove_cvref_t<Fields>>::find(
      _field_name.string_view());
  return ix;
}

/// Finds the index of the field signified by _field_name
template <StringLiteral _field_name, class Fields>
constexpr int find_index() {
  constexpr int ix = find_index_or_minus_one<_field_name, Fields>();
  static_assert(ix != -1, "No matching field found.");
  return ix;
}

}  // namespace internal
}  // namespace rfl

#endif
