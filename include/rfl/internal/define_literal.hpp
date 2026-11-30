#ifndef RFL_INTERNAL_DEFINELITERAL_HPP_
#define RFL_INTERNAL_DEFINELITERAL_HPP_

#include <cstddef>

#include "../Literal.hpp"
#include "IndexedTypeMap.hpp"
#include "StringLiteral.hpp"

namespace rfl {
namespace internal {

template <class T>
struct to_literal_unit;

template <StringLiteral... _names>
struct to_literal_unit<Literal<_names...>> {
  using type = Literal<_names...>;
};

template <class... Lits>
struct concat_literal_types;

template <StringLiteral... _c1, StringLiteral... _c2>
struct concat_literal_types<Literal<_c1...>, Literal<_c2...>> {
  using type = Literal<_c1..., _c2...>;
};

template <StringLiteral... _c1, StringLiteral... _c2, StringLiteral... _c3>
struct concat_literal_types<Literal<_c1...>, Literal<_c2...>, Literal<_c3...>> {
  using type = Literal<_c1..., _c2..., _c3...>;
};

template <StringLiteral... _c1, StringLiteral... _c2, StringLiteral... _c3,
          StringLiteral... _c4>
struct concat_literal_types<Literal<_c1...>, Literal<_c2...>, Literal<_c3...>,
                            Literal<_c4...>> {
  using type = Literal<_c1..., _c2..., _c3..., _c4...>;
};

template <class Map, std::size_t Begin, std::size_t Count>
struct merge_literal_units {
  static constexpr std::size_t q1 = Count / 4;
  static constexpr std::size_t q2 = Count / 2;
  static constexpr std::size_t q3 = (3 * Count) / 4;
  using type = typename concat_literal_types<
      typename merge_literal_units<Map, Begin, q1>::type,
      typename merge_literal_units<Map, Begin + q1, q2 - q1>::type,
      typename merge_literal_units<Map, Begin + q2, q3 - q2>::type,
      typename merge_literal_units<Map, Begin + q3, Count - q3>::type>::type;
};

template <class Map, std::size_t Begin>
struct merge_literal_units<Map, Begin, 0> {
  using type = Literal<>;
};

template <class Map, std::size_t Begin>
struct merge_literal_units<Map, Begin, 1> {
  using type = typename to_literal_unit<indexed_type_at_t<Begin, Map>>::type;
};

template <class Map, std::size_t Begin>
struct merge_literal_units<Map, Begin, 2> {
  using type = typename concat_literal_types<
      typename to_literal_unit<indexed_type_at_t<Begin, Map>>::type,
      typename to_literal_unit<indexed_type_at_t<Begin + 1, Map>>::type>::type;
};

template <class Map, std::size_t Begin>
struct merge_literal_units<Map, Begin, 3> {
  using type = typename concat_literal_types<
      typename to_literal_unit<indexed_type_at_t<Begin, Map>>::type,
      typename to_literal_unit<indexed_type_at_t<Begin + 1, Map>>::type,
      typename to_literal_unit<indexed_type_at_t<Begin + 2, Map>>::type>::type;
};

/// Allows you to combine several literals.
template <class... LiteralTypes>
struct define_literal {
  using type = typename merge_literal_units<IndexedTypeMap<LiteralTypes...>, 0,
                                            sizeof...(LiteralTypes)>::type;
};

/// Fast path when every input is a single-name Literal (including 0 inputs).
template <StringLiteral... _names>
struct define_literal<Literal<_names>...> {
  using type = Literal<_names...>;
};

}  // namespace internal
}  // namespace rfl

#endif
