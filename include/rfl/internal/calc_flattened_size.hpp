#ifndef RFL_INTERNAL_CALC_FLATTENED_SIZE_HPP_
#define RFL_INTERNAL_CALC_FLATTENED_SIZE_HPP_

#include <cstddef>
#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "is_flatten_field.hpp"
#include "ptr_tuple_t.hpp"

namespace rfl::internal {

/// Calculates the flattened field count of a type (recursively for
/// rfl::Flatten).
template <class T>
consteval std::size_t calc_flattened_size() {
  using U = std::remove_cvref_t<std::remove_pointer_t<T>>;
  if constexpr (is_flatten_field_v<U>) {
    using Tuple = ptr_tuple_t<
        std::remove_cvref_t<std::remove_pointer_t<typename U::Type>>>;
    return []<std::size_t... _is>(std::index_sequence<_is...>) {
      return (std::size_t{0} + ... +
              calc_flattened_size<
                  tuple_element_t<static_cast<int>(_is), Tuple>>());
    }(std::make_index_sequence<rfl::tuple_size_v<Tuple>>{});
  } else {
    return 1;
  }
}

}  // namespace rfl::internal

#endif
