#ifndef RFL_INTERNAL_ELEMENT_INDEX_HPP_
#define RFL_INTERNAL_ELEMENT_INDEX_HPP_

#include <type_traits>

namespace rfl::internal {

/**
 * Finds the index of the first type T in the list of AlternativeTypes.
 * If T is not found, returns -1.
 */
template <class T, class... AlternativeTypes>
consteval int element_index() noexcept {
  if constexpr (sizeof...(AlternativeTypes) == 0) {
    return -1;
  } else {
    using CleanT = std::remove_cvref_t<T>;
    constexpr bool matches[] = {
        std::is_same_v<CleanT, std::remove_cvref_t<AlternativeTypes>>...};
    for (int i = 0; i < static_cast<int>(sizeof...(AlternativeTypes)); ++i) {
      if (matches[i]) {
        return i;
      }
    }
    return -1;
  }
}

}  // namespace rfl::internal

#endif
