#ifndef RFL_INTERNAL_NO_DUPLICATE_FIELD_NAMES_HPP_
#define RFL_INTERNAL_NO_DUPLICATE_FIELD_NAMES_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

namespace rfl::internal {

template <std::size_t _n>
constexpr bool has_no_duplicate_names(
    const std::array<std::string_view, _n>& _arr) noexcept {
  if constexpr (_n <= 1) {
    return true;
  } else if constexpr (_n <= 16) {
    for (std::size_t i = 0; i < _n; ++i) {
      for (std::size_t j = i + 1; j < _n; ++j) {
        if (_arr[i] == _arr[j]) return false;
      }
    }
    return true;
  } else {
    // O(K log K) integer heapsort on packed (fnv1a_32(name) << 32) | index,
    // comparing full strings only when adjacent 32-bit hashes collide. Keeps
    // 1,024-field records well within default constexpr step limits.
    std::array<std::uint64_t, _n> keyed{};
    for (std::size_t i = 0; i < _n; ++i) {
      std::uint32_t h = 2166136261U;
      for (const char c : _arr[i]) {
        h ^= static_cast<std::uint8_t>(c);
        h *= 16777619U;
      }
      keyed[i] = (static_cast<std::uint64_t>(h) << 32) |
                 static_cast<std::uint64_t>(i);
    }

    const auto sift_down = [&](std::size_t _root, std::size_t _end) noexcept {
      const std::uint64_t val = keyed[_root];
      while (true) {
        const std::size_t left = 2 * _root + 1;
        if (left >= _end) break;
        std::size_t largest = left;
        const std::size_t right = left + 1;
        if (right < _end && keyed[largest] < keyed[right]) {
          largest = right;
        }
        if (!(val < keyed[largest])) break;
        keyed[_root] = keyed[largest];
        _root = largest;
      }
      keyed[_root] = val;
    };

    for (std::size_t i = _n / 2; i > 0; --i) {
      sift_down(i - 1, _n);
    }

    for (std::size_t end = _n - 1; end > 0; --end) {
      const std::uint64_t tmp = keyed[0];
      keyed[0] = keyed[end];
      keyed[end] = tmp;
      sift_down(0, end);
    }

    for (std::size_t i = 0; i < _n; ++i) {
      const std::uint32_t hi = static_cast<std::uint32_t>(keyed[i] >> 32);
      const std::size_t idx_i = static_cast<std::size_t>(keyed[i] & 0xFFFFFFFFULL);
      for (std::size_t j = i + 1;
           j < _n && static_cast<std::uint32_t>(keyed[j] >> 32) == hi; ++j) {
        const std::size_t idx_j =
            static_cast<std::size_t>(keyed[j] & 0xFFFFFFFFULL);
        if (_arr[idx_i] == _arr[idx_j]) return false;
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
