#ifndef RFL_INTERNAL_TUPLE_MAKE_FROM_TUPLE_HPP_
#define RFL_INTERNAL_TUPLE_MAKE_FROM_TUPLE_HPP_

#include <cstddef>
#include <utility>

#include "../../Tuple.hpp"

namespace rfl::internal::tuple {

template <class T, class... Types, int... _is>
T make_from_tuple(const rfl::Tuple<Types...>& _t1,
                  std::integer_sequence<int, _is...>) {
  if constexpr (sizeof...(Types) == 0) {
    static_cast<void>(_t1);
    return T{};
  } else {
    const auto* const data = StorageAccess<rfl::Tuple<Types...>>::data(_t1);
    constexpr auto& pos = StorageAccess<rfl::Tuple<Types...>>::positions;
    return T{element_at<Types>(data, pos[static_cast<std::size_t>(_is)])...};
  }
}

template <class T, class... Types, int... _is>
T make_from_tuple(rfl::Tuple<Types...>&& _t1,
                  std::integer_sequence<int, _is...>) {
  if constexpr (sizeof...(Types) == 0) {
    static_cast<void>(_t1);
    return T{};
  } else {
    auto* const data = StorageAccess<rfl::Tuple<Types...>>::data(_t1);
    constexpr auto& pos = StorageAccess<rfl::Tuple<Types...>>::positions;
    return T{std::move(
        element_at<Types>(data, pos[static_cast<std::size_t>(_is)]))...};
  }
}

}  // namespace rfl::internal::tuple

#endif
