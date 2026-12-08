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
    const auto sift_down = [&](std::size_t _root, std::size_t _end) noexcept {
      while (true) {
        const std::size_t left = 2 * _root + 1;
        if (left >= _end) {
          break;
        }
        std::size_t largest = left;
        const std::size_t right = left + 1;
        if (right < _end && _arr[largest] < _arr[right]) {
          largest = right;
        }
        if (!(_arr[_root] < _arr[largest])) {
          break;
        }
        const auto tmp = _arr[_root];
        _arr[_root] = _arr[largest];
        _arr[largest] = tmp;
        _root = largest;
      }
    };

    for (std::size_t i = _n / 2; i > 0; --i) {
      sift_down(i - 1, _n);
    }

    for (std::size_t end = _n - 1; end > 0; --end) {
      const auto tmp = _arr[0];
      _arr[0] = _arr[end];
      _arr[end] = tmp;
      sift_down(0, end);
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
