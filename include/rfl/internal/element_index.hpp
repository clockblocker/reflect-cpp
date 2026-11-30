#ifndef RFL_INTERNAL_ELEMENT_INDEX_HPP_
#define RFL_INTERNAL_ELEMENT_INDEX_HPP_

#include <array>
#include <cstddef>
#include <type_traits>

namespace rfl::internal {

/**
 * Finds the index of the first type T in the list of AlternativeTypes.
 * If T is not found, returns -1.
 */
template <class T, class... AlternativeTypes>
consteval int element_index() {
  if constexpr (sizeof...(AlternativeTypes) == 0) {
    return -1;
  } else {
    using Target = std::remove_cvref_t<T>;
    constexpr std::array<bool, sizeof...(AlternativeTypes)> matches{
        std::is_same_v<Target, std::remove_cvref_t<AlternativeTypes>>...};
    for (std::size_t i = 0; i < matches.size(); ++i) {
      if (matches[i]) {
        return static_cast<int>(i);
      }
    }
    return -1;
  }
}

}  // namespace rfl::internal

#endif
