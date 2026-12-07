#ifndef RFL_INTERNAL_TUPLE_APPLY_HPP_
#define RFL_INTERNAL_TUPLE_APPLY_HPP_

#include <cstddef>
#include <utility>

#include "../../Tuple.hpp"

namespace rfl::internal::tuple {

template <class F, class... Types, int... _is>
auto apply(F&& _f, const rfl::Tuple<Types...>& _tup,
           std::integer_sequence<int, _is...>) {
  if constexpr (sizeof...(Types) == 0) {
    static_cast<void>(_tup);
    return _f();
  } else {
    const auto* const data = StorageAccess<rfl::Tuple<Types...>>::data(_tup);
    constexpr auto& pos = StorageAccess<rfl::Tuple<Types...>>::positions;
    return _f(element_at<Types>(data, pos[static_cast<std::size_t>(_is)])...);
  }
}

template <class F, class... Types, int... _is>
auto apply(F&& _f, rfl::Tuple<Types...>& _tup,
           std::integer_sequence<int, _is...>) {
  if constexpr (sizeof...(Types) == 0) {
    static_cast<void>(_tup);
    return _f();
  } else {
    auto* const data = StorageAccess<rfl::Tuple<Types...>>::data(_tup);
    constexpr auto& pos = StorageAccess<rfl::Tuple<Types...>>::positions;
    return _f(element_at<Types>(data, pos[static_cast<std::size_t>(_is)])...);
  }
}

template <class F, class... Types, int... _is>
auto apply(F&& _f, rfl::Tuple<Types...>&& _tup,
           std::integer_sequence<int, _is...>) {
  if constexpr (sizeof...(Types) == 0) {
    static_cast<void>(_tup);
    return _f();
  } else {
    auto* const data = StorageAccess<rfl::Tuple<Types...>>::data(_tup);
    constexpr auto& pos = StorageAccess<rfl::Tuple<Types...>>::positions;
    return _f(std::move(
        element_at<Types>(data, pos[static_cast<std::size_t>(_is)]))...);
  }
}

}  // namespace rfl::internal::tuple

#endif
