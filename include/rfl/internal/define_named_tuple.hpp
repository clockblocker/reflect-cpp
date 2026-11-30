#ifndef RFL_INTERNAL_DEFINENAMEDTUPLE_HPP_
#define RFL_INTERNAL_DEFINENAMEDTUPLE_HPP_

#include <cstddef>

#include "../NamedTuple.hpp"
#include "IndexedTypeMap.hpp"
#include "is_named_tuple.hpp"

namespace rfl {
namespace internal {

template <class... NTs>
struct concat_defined_named_tuples;

template <class... Fs1, class... Fs2>
struct concat_defined_named_tuples<NamedTuple<Fs1...>, NamedTuple<Fs2...>> {
  using type = NamedTuple<Fs1..., Fs2...>;
};

template <class... Fs1, class... Fs2, class... Fs3>
struct concat_defined_named_tuples<NamedTuple<Fs1...>, NamedTuple<Fs2...>,
                                   NamedTuple<Fs3...>> {
  using type = NamedTuple<Fs1..., Fs2..., Fs3...>;
};

template <class... Fs1, class... Fs2, class... Fs3, class... Fs4>
struct concat_defined_named_tuples<NamedTuple<Fs1...>, NamedTuple<Fs2...>,
                                   NamedTuple<Fs3...>, NamedTuple<Fs4...>> {
  using type = NamedTuple<Fs1..., Fs2..., Fs3..., Fs4...>;
};

template <class T>
struct to_defined_named_tuple_unit {
  using type = NamedTuple<T>;
};

template <class... Fs>
struct to_defined_named_tuple_unit<NamedTuple<Fs...>> {
  using type = NamedTuple<Fs...>;
};

template <class Map, std::size_t Begin, std::size_t Count>
struct merge_defined_named_tuple_units {
  static constexpr std::size_t q1 = Count / 4;
  static constexpr std::size_t q2 = Count / 2;
  static constexpr std::size_t q3 = (3 * Count) / 4;
  using type = typename concat_defined_named_tuples<
      typename merge_defined_named_tuple_units<Map, Begin, q1>::type,
      typename merge_defined_named_tuple_units<Map, Begin + q1, q2 - q1>::type,
      typename merge_defined_named_tuple_units<Map, Begin + q2, q3 - q2>::type,
      typename merge_defined_named_tuple_units<Map, Begin + q3,
                                               Count - q3>::type>::type;
};

template <class Map, std::size_t Begin>
struct merge_defined_named_tuple_units<Map, Begin, 0> {
  using type = NamedTuple<>;
};

template <class Map, std::size_t Begin>
struct merge_defined_named_tuple_units<Map, Begin, 1> {
  using type =
      typename to_defined_named_tuple_unit<indexed_type_at_t<Begin, Map>>::type;
};

template <class Map, std::size_t Begin>
struct merge_defined_named_tuple_units<Map, Begin, 2> {
  using type = typename concat_defined_named_tuples<
      typename to_defined_named_tuple_unit<indexed_type_at_t<Begin, Map>>::type,
      typename to_defined_named_tuple_unit<
          indexed_type_at_t<Begin + 1, Map>>::type>::type;
};

template <class Map, std::size_t Begin>
struct merge_defined_named_tuple_units<Map, Begin, 3> {
  using type = typename concat_defined_named_tuples<
      typename to_defined_named_tuple_unit<indexed_type_at_t<Begin, Map>>::type,
      typename to_defined_named_tuple_unit<
          indexed_type_at_t<Begin + 1, Map>>::type,
      typename to_defined_named_tuple_unit<
          indexed_type_at_t<Begin + 2, Map>>::type>::type;
};

template <bool AllPlain, class... Ts>
struct define_named_tuple_dispatch {
  using type = typename merge_defined_named_tuple_units<IndexedTypeMap<Ts...>,
                                                        0, sizeof...(Ts)>::type;
};

template <class... Ts>
struct define_named_tuple_dispatch<true, Ts...> {
  using type = NamedTuple<Ts...>;
};

template <class T0>
struct define_named_tuple_dispatch<false, T0> {
  using type = typename to_defined_named_tuple_unit<T0>::type;
};

template <class T0, class T1>
struct define_named_tuple_dispatch<false, T0, T1> {
  using type = typename concat_defined_named_tuples<
      typename to_defined_named_tuple_unit<T0>::type,
      typename to_defined_named_tuple_unit<T1>::type>::type;
};

/// Allows you to combine several named tuples and/or additional fields.
template <class... FieldTypes>
struct define_named_tuple {
  using type = typename define_named_tuple_dispatch<
      (!is_named_tuple<FieldTypes>::value && ...), FieldTypes...>::type;
};

}  // namespace internal
}  // namespace rfl

#endif
