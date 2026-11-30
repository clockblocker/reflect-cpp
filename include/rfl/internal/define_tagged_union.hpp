#ifndef RFL_INTERNAL_DEFINETAGGEDUNION_HPP_
#define RFL_INTERNAL_DEFINETAGGEDUNION_HPP_

#include <cstddef>
#include <type_traits>

#include "../NamedTuple.hpp"
#include "../TaggedUnion.hpp"
#include "IndexedTypeMap.hpp"
#include "StringLiteral.hpp"
#include "is_named_tuple.hpp"

namespace rfl {
namespace internal {

template <StringLiteral _discriminator, class T>
struct to_tagged_union_unit;

template <StringLiteral _discriminator, class... Ts>
struct to_tagged_union_unit<_discriminator,
                            TaggedUnion<_discriminator, Ts...>> {
  using type = TaggedUnion<_discriminator, Ts...>;
};

template <StringLiteral _discriminator, class... FieldTypes>
struct to_tagged_union_unit<_discriminator, NamedTuple<FieldTypes...>> {
  using type = TaggedUnion<_discriminator, NamedTuple<FieldTypes...>>;
};

template <StringLiteral _discriminator, class... TUs>
struct concat_tagged_union_types;

template <StringLiteral _discriminator, class... Ts1, class... Ts2>
struct concat_tagged_union_types<_discriminator,
                                 TaggedUnion<_discriminator, Ts1...>,
                                 TaggedUnion<_discriminator, Ts2...>> {
  using type = TaggedUnion<_discriminator, Ts1..., Ts2...>;
};

template <StringLiteral _discriminator, class... Ts1, class... Ts2,
          class... Ts3>
struct concat_tagged_union_types<_discriminator,
                                 TaggedUnion<_discriminator, Ts1...>,
                                 TaggedUnion<_discriminator, Ts2...>,
                                 TaggedUnion<_discriminator, Ts3...>> {
  using type = TaggedUnion<_discriminator, Ts1..., Ts2..., Ts3...>;
};

template <StringLiteral _discriminator, class... Ts1, class... Ts2,
          class... Ts3, class... Ts4>
struct concat_tagged_union_types<_discriminator,
                                 TaggedUnion<_discriminator, Ts1...>,
                                 TaggedUnion<_discriminator, Ts2...>,
                                 TaggedUnion<_discriminator, Ts3...>,
                                 TaggedUnion<_discriminator, Ts4...>> {
  using type = TaggedUnion<_discriminator, Ts1..., Ts2..., Ts3..., Ts4...>;
};

template <StringLiteral _discriminator, class Map, std::size_t Begin,
          std::size_t Count>
struct merge_tagged_union_units {
  static constexpr std::size_t q1 = Count / 4;
  static constexpr std::size_t q2 = Count / 2;
  static constexpr std::size_t q3 = (3 * Count) / 4;
  using type = typename concat_tagged_union_types<
      _discriminator,
      typename merge_tagged_union_units<_discriminator, Map, Begin, q1>::type,
      typename merge_tagged_union_units<_discriminator, Map, Begin + q1,
                                        q2 - q1>::type,
      typename merge_tagged_union_units<_discriminator, Map, Begin + q2,
                                        q3 - q2>::type,
      typename merge_tagged_union_units<_discriminator, Map, Begin + q3,
                                        Count - q3>::type>::type;
};

template <StringLiteral _discriminator, class Map, std::size_t Begin>
struct merge_tagged_union_units<_discriminator, Map, Begin, 1> {
  using type = typename to_tagged_union_unit<
      _discriminator, indexed_type_at_t<Begin, Map>>::type;
};

template <StringLiteral _discriminator, class Map, std::size_t Begin>
struct merge_tagged_union_units<_discriminator, Map, Begin, 2> {
  using type = typename concat_tagged_union_types<
      _discriminator,
      typename to_tagged_union_unit<_discriminator,
                                    indexed_type_at_t<Begin, Map>>::type,
      typename to_tagged_union_unit<_discriminator,
                                    indexed_type_at_t<Begin + 1, Map>>::type>::
      type;
};

template <StringLiteral _discriminator, class Map, std::size_t Begin>
struct merge_tagged_union_units<_discriminator, Map, Begin, 3> {
  using type = typename concat_tagged_union_types<
      _discriminator,
      typename to_tagged_union_unit<_discriminator,
                                    indexed_type_at_t<Begin, Map>>::type,
      typename to_tagged_union_unit<_discriminator,
                                    indexed_type_at_t<Begin + 1, Map>>::type,
      typename to_tagged_union_unit<_discriminator,
                                    indexed_type_at_t<Begin + 2, Map>>::type>::
      type;
};

template <StringLiteral _discriminator, bool AllNamedTuples, class... Ts>
struct define_tagged_union_dispatch {
  using type = typename merge_tagged_union_units<_discriminator,
                                                 IndexedTypeMap<Ts...>, 0,
                                                 sizeof...(Ts)>::type;
};

template <StringLiteral _discriminator, class... Ts>
struct define_tagged_union_dispatch<_discriminator, true, Ts...> {
  using type = TaggedUnion<_discriminator, Ts...>;
};

template <StringLiteral _discriminator, class T0>
struct define_tagged_union_dispatch<_discriminator, false, T0> {
  using type = typename to_tagged_union_unit<_discriminator, T0>::type;
};

template <StringLiteral _discriminator, class T0, class T1>
struct define_tagged_union_dispatch<_discriminator, false, T0, T1> {
  using type = typename concat_tagged_union_types<
      _discriminator, typename to_tagged_union_unit<_discriminator, T0>::type,
      typename to_tagged_union_unit<_discriminator, T1>::type>::type;
};

/// Allows you to combine several tagged unions.
template <StringLiteral _discriminator, class... TaggedUnionTypes>
struct define_tagged_union;

template <StringLiteral _discriminator, class Head, class... Tail>
struct define_tagged_union<_discriminator, Head, Tail...> {
  using type = typename define_tagged_union_dispatch<
      _discriminator,
      (is_named_tuple<Head>::value && ... && is_named_tuple<Tail>::value), Head,
      Tail...>::type;
};

}  // namespace internal
}  // namespace rfl

#endif
