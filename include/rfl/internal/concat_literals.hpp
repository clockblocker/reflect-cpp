#ifndef RFL_INTERNAL_CONCATLITERALS_HPP_
#define RFL_INTERNAL_CONCATLITERALS_HPP_

#include <array>
#include <cstddef>
#include <utility>

#include "../Literal.hpp"
#include "StringLiteral.hpp"

namespace rfl::internal {

struct ConcatLiteralIndex {
  std::size_t outer;
  std::size_t inner;
};

template <std::size_t... _sizes>
consteval auto calc_concat_literal_indices() {
  constexpr std::size_t total = (std::size_t{0} + ... + _sizes);
  std::array<ConcatLiteralIndex, total> indices{};
  constexpr std::array<std::size_t, sizeof...(_sizes)> sizes{_sizes...};
  std::size_t pos = 0;
  for (std::size_t outer = 0; outer < sizeof...(_sizes); ++outer) {
    for (std::size_t inner = 0; inner < sizes[outer]; ++inner) {
      indices[pos++] = ConcatLiteralIndex{outer, inner};
    }
  }
  return indices;
}

template <std::size_t _i, class T>
struct IndexedLiteralType {};

template <std::size_t _i, class T>
T get_indexed_literal_type(IndexedLiteralType<_i, T>);

template <class Seq, class... Ts>
struct LiteralTypeTable;

template <std::size_t... _is, class... Ts>
struct LiteralTypeTable<std::index_sequence<_is...>, Ts...>
    : IndexedLiteralType<_is, Ts>... {};

template <class LiteralType>
struct LiteralToTable;

template <StringLiteral... _names>
struct LiteralToTable<rfl::Literal<_names...>> {
  using Table =
      LiteralTypeTable<std::make_index_sequence<sizeof...(_names)>,
                       rfl::LiteralHelper<_names>...>;
};

template <class OuterTable, std::size_t... _sizes, std::size_t... _ks>
consteval auto concat_literals_impl(std::index_sequence<_sizes...>,
                                    std::index_sequence<_ks...>) {
  constexpr auto indices = calc_concat_literal_indices<_sizes...>();
  return rfl::Literal<decltype(rfl::internal::get_indexed_literal_type<
                               indices[_ks].inner>(
      rfl::internal::get_indexed_literal_type<indices[_ks].outer>(
          std::declval<OuterTable>())))::name_...>();
}

// Special case - no literals.
consteval inline auto concat_literals() { return rfl::Literal<>(); }

// Special case - single literal.
template <StringLiteral... _names>
consteval auto concat_literals(const rfl::Literal<_names...>&) {
  return rfl::Literal<_names...>();
}

// Special case - every literal contains exactly one value.
template <StringLiteral _head, StringLiteral _second, StringLiteral... _tail>
consteval auto concat_literals(const rfl::Literal<_head>&,
                               const rfl::Literal<_second>&,
                               const rfl::Literal<_tail>&...) {
  return rfl::Literal<_head, _second, _tail...>();
}

// General case - arbitrary mix of empty, single, and multi-value literals.
template <class Head, class Second, class... Tail>
consteval auto concat_literals(const Head&, const Second&, const Tail&...) {
  constexpr std::size_t total =
      Head::size() + Second::size() + (std::size_t{0} + ... + Tail::size());
  if constexpr (total == 0) {
    return rfl::Literal<>();
  } else {
    using OuterTable = LiteralTypeTable<
        std::make_index_sequence<2 + sizeof...(Tail)>,
        typename LiteralToTable<Head>::Table,
        typename LiteralToTable<Second>::Table,
        typename LiteralToTable<Tail>::Table...>;
    return concat_literals_impl<OuterTable>(
        std::index_sequence<Head::size(), Second::size(), Tail::size()...>{},
        std::make_index_sequence<total>{});
  }
}

}  // namespace rfl::internal

#endif
