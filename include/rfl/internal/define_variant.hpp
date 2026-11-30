#ifndef RFL_INTERNAL_DEFINEVARIANT_HPP_
#define RFL_INTERNAL_DEFINEVARIANT_HPP_

#include <cstddef>
#include <type_traits>
#include <variant>

#include "IndexedTypeMap.hpp"

namespace rfl {
namespace internal {

template <class T>
struct is_std_variant_exact : std::false_type {};

template <class... Vs>
struct is_std_variant_exact<std::variant<Vs...>> : std::true_type {};

template <class T>
inline constexpr bool is_std_variant_exact_v = is_std_variant_exact<T>::value;

template <class T>
struct to_variant_unit {
  using type = std::variant<T>;
};

template <class... Vs>
struct to_variant_unit<std::variant<Vs...>> {
  using type = std::variant<Vs...>;
};

template <class... Variants>
struct concat_variant_types;

template <class... Vs1, class... Vs2>
struct concat_variant_types<std::variant<Vs1...>, std::variant<Vs2...>> {
  using type = std::variant<Vs1..., Vs2...>;
};

template <class... Vs1, class... Vs2, class... Vs3>
struct concat_variant_types<std::variant<Vs1...>, std::variant<Vs2...>,
                            std::variant<Vs3...>> {
  using type = std::variant<Vs1..., Vs2..., Vs3...>;
};

template <class... Vs1, class... Vs2, class... Vs3, class... Vs4>
struct concat_variant_types<std::variant<Vs1...>, std::variant<Vs2...>,
                            std::variant<Vs3...>, std::variant<Vs4...>> {
  using type = std::variant<Vs1..., Vs2..., Vs3..., Vs4...>;
};

template <class Map, std::size_t Begin, std::size_t Count>
struct merge_variant_units {
  static constexpr std::size_t q1 = Count / 4;
  static constexpr std::size_t q2 = Count / 2;
  static constexpr std::size_t q3 = (3 * Count) / 4;
  using type = typename concat_variant_types<
      typename merge_variant_units<Map, Begin, q1>::type,
      typename merge_variant_units<Map, Begin + q1, q2 - q1>::type,
      typename merge_variant_units<Map, Begin + q2, q3 - q2>::type,
      typename merge_variant_units<Map, Begin + q3, Count - q3>::type>::type;
};

template <class Map, std::size_t Begin>
struct merge_variant_units<Map, Begin, 1> {
  using type = typename to_variant_unit<indexed_type_at_t<Begin, Map>>::type;
};

template <class Map, std::size_t Begin>
struct merge_variant_units<Map, Begin, 2> {
  using type = typename concat_variant_types<
      typename to_variant_unit<indexed_type_at_t<Begin, Map>>::type,
      typename to_variant_unit<indexed_type_at_t<Begin + 1, Map>>::type>::type;
};

template <class Map, std::size_t Begin>
struct merge_variant_units<Map, Begin, 3> {
  using type = typename concat_variant_types<
      typename to_variant_unit<indexed_type_at_t<Begin, Map>>::type,
      typename to_variant_unit<indexed_type_at_t<Begin + 1, Map>>::type,
      typename to_variant_unit<indexed_type_at_t<Begin + 2, Map>>::type>::type;
};

template <bool AllPlain, class... Vars>
struct define_variant_dispatch {
  using type = typename merge_variant_units<IndexedTypeMap<Vars...>, 0,
                                            sizeof...(Vars)>::type;
};

template <class... Vars>
struct define_variant_dispatch<true, Vars...> {
  using type = std::variant<Vars...>;
};

template <class V0>
struct define_variant_dispatch<false, V0> {
  using type = typename to_variant_unit<V0>::type;
};

template <class V0, class V1>
struct define_variant_dispatch<false, V0, V1> {
  using type = typename concat_variant_types<
      typename to_variant_unit<V0>::type,
      typename to_variant_unit<V1>::type>::type;
};

/// Allows you to combine several variants.
template <class... Vars>
struct define_variant;

template <class Head, class... Tail>
struct define_variant<Head, Tail...> {
  using type = typename define_variant_dispatch<
      (!is_std_variant_exact_v<Head> && ... && !is_std_variant_exact_v<Tail>),
      Head, Tail...>::type;
};

}  // namespace internal
}  // namespace rfl

#endif
