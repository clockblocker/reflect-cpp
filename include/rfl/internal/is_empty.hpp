#ifndef RFL_INTERNAL_ISEMPTY_HPP_
#define RFL_INTERNAL_ISEMPTY_HPP_

#include <tuple>
#include <type_traits>

#include "../Tuple.hpp"
#include "../num_fields.hpp"
#include "is_named_tuple.hpp"

namespace rfl::internal {

template <class T>
struct IsEmptyDeref {
  using Type = std::remove_cvref_t<T>;
};

template <class T>
struct IsEmptyDeref<T*> : IsEmptyDeref<std::remove_cvref_t<T>> {};

template <class T>
struct IsEmptyTuple : std::false_type {};

template <class... Ts>
struct IsEmptyTuple<rfl::Tuple<Ts...>> : std::true_type {
  static constexpr bool empty = (sizeof...(Ts) == 0);
};

template <class... Ts>
struct IsEmptyTuple<std::tuple<Ts...>> : std::true_type {
  static constexpr bool empty = (sizeof...(Ts) == 0);
};

template <class T>
constexpr bool is_empty() {
  using U = typename IsEmptyDeref<std::remove_cvref_t<T>>::Type;
  if constexpr (is_named_tuple_v<U>) {
    return U::size() == 0;
  } else if constexpr (IsEmptyTuple<U>::value) {
    return IsEmptyTuple<U>::empty;
  } else {
    return rfl::num_fields<U> == 0;
  }
}

}  // namespace rfl::internal

#endif
