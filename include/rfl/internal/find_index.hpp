#ifndef RFL_FIND_INDEX_HPP_
#define RFL_FIND_INDEX_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "StringLiteral.hpp"

namespace rfl {
namespace internal {

template <class Fields>
struct FieldNamesArray;

template <class... FieldTypes>
struct FieldNamesArray<rfl::Tuple<FieldTypes...>> {
  static constexpr std::array<std::string_view, sizeof...(FieldTypes)> kNames =
      {FieldTypes::name_.string_view()...};
};

template <class Fields>
consteval auto make_field_names_array() noexcept {
  using CleanFields = std::remove_cv_t<Fields>;
  if constexpr (requires { FieldNamesArray<CleanFields>::kNames; }) {
    return FieldNamesArray<CleanFields>::kNames;
  } else {
    return []<std::size_t... _is>(std::index_sequence<_is...>) {
      return std::array<std::string_view, sizeof...(_is)>{
          rfl::tuple_element_t<static_cast<int>(_is), CleanFields>::name_
              .string_view()...};
    }(std::make_index_sequence<rfl::tuple_size_v<CleanFields>>());
  }
}

template <class Fields>
consteval int find_index_impl(const std::string_view _field_name) noexcept {
  constexpr std::size_t kSize = rfl::tuple_size_v<std::remove_cv_t<Fields>>;
  if constexpr (kSize == 0) {
    (void)_field_name;
    return -1;
  } else {
    constexpr auto kNames = make_field_names_array<Fields>();
    for (std::size_t i = 0; i < kSize; ++i) {
      if (kNames[i] == _field_name) {
        return static_cast<int>(i);
      }
    }
    return -1;
  }
}

/// Finds the index of the field signified by _field_name
template <StringLiteral _field_name, class Fields>
constexpr int find_index() {
  constexpr int ix = find_index_impl<Fields>(_field_name.string_view());
  static_assert(ix != -1, "No matching field found.");
  return ix;
}

/// Finds the index of the field signified by _field_name or -1.
template <StringLiteral _field_name, class Fields>
constexpr int find_index_or_minus_one() {
  constexpr int ix = find_index_impl<Fields>(_field_name.string_view());
  return ix;
}

}  // namespace internal
}  // namespace rfl

#endif
