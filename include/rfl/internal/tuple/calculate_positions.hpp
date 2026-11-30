#ifndef RFL_INTERNAL_TUPLE_CALCULATE_POSITIONS_HPP_
#define RFL_INTERNAL_TUPLE_CALCULATE_POSITIONS_HPP_

#include <array>
#include <cstddef>

namespace rfl::internal::tuple {

template <class... Types>
consteval auto calculate_positions() {
  std::array<std::size_t, sizeof...(Types) + 1> positions{};
  if constexpr (sizeof...(Types) > 0) {
    constexpr std::size_t sizes[] = {sizeof(Types)...};
    constexpr std::size_t alignments[] = {alignof(Types)...};
    std::size_t current = 0;
    for (std::size_t i = 0; i < sizeof...(Types); ++i) {
      const std::size_t align = alignments[i];
      const std::size_t rem = current % align;
      if (rem != 0) {
        current += align - rem;
      }
      positions[i] = current;
      current += sizes[i];
    }
    positions[sizeof...(Types)] = current;
  }
  return positions;
}

}  // namespace rfl::internal::tuple

#endif
