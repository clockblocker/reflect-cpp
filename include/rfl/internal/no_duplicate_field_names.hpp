#ifndef RFL_INTERNAL_NO_DUPLICATE_FIELD_NAMES_HPP_
#define RFL_INTERNAL_NO_DUPLICATE_FIELD_NAMES_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>

namespace rfl::internal {

template <std::size_t _n>
constexpr bool has_no_duplicate_names(
    std::array<std::string_view, _n> _arr) noexcept {
  if constexpr (_n <= 1) {
    return true;
  } else {
    for (std::size_t gap = _n / 2; gap > 0; gap /= 2) {
      for (std::size_t i = gap; i < _n; ++i) {
        const auto key = _arr[i];
        std::size_t j = i;
        while (j >= gap && key < _arr[j - gap]) {
          _arr[j] = _arr[j - gap];
          j -= gap;
        }
        _arr[j] = key;
      }
    }
    for (std::size_t i = 1; i < _n; ++i) {
      if (_arr[i] == _arr[i - 1]) {
        return false;
      }
    }
    return true;
  }
}

template <class Fields>
struct NoDuplicateFieldNames;

template <template <class...> class TupleLike>
struct NoDuplicateFieldNames<TupleLike<>> {
  static constexpr bool value = true;
};

template <template <class...> class TupleLike, class SingleField>
struct NoDuplicateFieldNames<TupleLike<SingleField>> {
  static constexpr bool value = true;
};

template <template <class...> class TupleLike, class... FieldTypes>
struct NoDuplicateFieldNames<TupleLike<FieldTypes...>> {
  static constexpr bool value =
      has_no_duplicate_names<sizeof...(FieldTypes)>(
          std::array<std::string_view, sizeof...(FieldTypes)>{
              {std::remove_cvref_t<FieldTypes>::name_.string_view()...}});
};

template <class Fields>
constexpr inline bool no_duplicate_field_names() {
  return NoDuplicateFieldNames<std::remove_cvref_t<Fields>>::value;
}

}  // namespace rfl::internal

#endif
