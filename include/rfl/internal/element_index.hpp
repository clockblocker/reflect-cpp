#ifndef RFL_INTERNAL_ELEMENT_INDEX_HPP_
#define RFL_INTERNAL_ELEMENT_INDEX_HPP_

#include <array>
#include <cstddef>
#include <type_traits>
#include <utility>

namespace rfl::internal {

template <class T>
struct TypePresence {};

template <class T, int _i>
struct TypeIndexTag : TypePresence<T> {};

template <class Seq, class... Ts>
struct TypeIndexMapImpl;

template <>
struct TypeIndexMapImpl<std::integer_sequence<int>> {};

template <int... _is, class... Ts>
struct TypeIndexMapImpl<std::integer_sequence<int, _is...>, Ts...>
    : TypeIndexTag<std::remove_cvref_t<Ts>, _is>... {};

template <class... Ts>
struct TypeIndexMap
    : TypeIndexMapImpl<
          std::make_integer_sequence<int, static_cast<int>(sizeof...(Ts))>,
          Ts...> {};

template <class Target, int _i>
consteval int deduce_type_index(const TypeIndexTag<Target, _i>*) noexcept {
  return _i;
}

template <class T, class... AlternativeTypes>
inline constexpr bool is_type_in_pack_v =
    std::is_base_of_v<TypePresence<std::remove_cvref_t<T>>,
                      TypeIndexMap<AlternativeTypes...>>;

template <class Target, class... AlternativeTypes>
consteval int element_index_linear() noexcept {
  constexpr std::array<bool, sizeof...(AlternativeTypes)> matches{
      std::is_same_v<Target, std::remove_cvref_t<AlternativeTypes>>...};
  for (std::size_t i = 0; i < matches.size(); ++i) {
    if (matches[i]) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

/**
 * Finds the index of the first type T in the list of AlternativeTypes.
 * If T is not found, returns -1.
 */
template <class T, class... AlternativeTypes>
consteval int element_index() noexcept {
  if constexpr (sizeof...(AlternativeTypes) == 0) {
    return -1;
  } else {
    using Target = std::remove_cvref_t<T>;
    using Map = TypeIndexMap<AlternativeTypes...>;
    if constexpr (!std::is_base_of_v<TypePresence<Target>, Map>) {
      return -1;
    } else if constexpr (requires {
                           deduce_type_index<Target>(
                               static_cast<const Map*>(nullptr));
                         }) {
      return deduce_type_index<Target>(static_cast<const Map*>(nullptr));
    } else {
      return element_index_linear<Target, AlternativeTypes...>();
    }
  }
}

}  // namespace rfl::internal

#endif
