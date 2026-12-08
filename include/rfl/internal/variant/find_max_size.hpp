#ifndef RFL_INTERNAL_VARIANT_FIND_MAX_SIZE_HPP_
#define RFL_INTERNAL_VARIANT_FIND_MAX_SIZE_HPP_

#include <array>
#include <cstddef>

namespace rfl::internal::variant {

template <class... Types>
consteval std::size_t find_max_size() {
  if constexpr (sizeof...(Types) == 0) {
    return 0;
  } else {
    constexpr std::array<std::size_t, sizeof...(Types)> sizes{sizeof(Types)...};
    std::size_t max_size = 0;
    for (const std::size_t s : sizes) {
      if (s > max_size) {
        max_size = s;
      }
    }
    return max_size;
  }
}

}  // namespace rfl::internal::variant

#endif
