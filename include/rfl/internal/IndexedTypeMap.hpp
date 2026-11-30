#ifndef RFL_INTERNAL_INDEXEDTYPEMAP_HPP_
#define RFL_INTERNAL_INDEXEDTYPEMAP_HPP_

#include <cstddef>
#include <utility>

namespace rfl {
namespace internal {

template <std::size_t I, class T>
struct IndexedTypeMapEntry {
  using type = T;
};

template <class Seq, class... Ts>
struct IndexedTypeMapImpl;

template <std::size_t... Is, class... Ts>
struct IndexedTypeMapImpl<std::index_sequence<Is...>, Ts...>
    : IndexedTypeMapEntry<Is, Ts>... {};

template <std::size_t I, class T>
IndexedTypeMapEntry<I, T> select_indexed_type_map_entry(
    const IndexedTypeMapEntry<I, T>*);

template <class... Ts>
using IndexedTypeMap =
    IndexedTypeMapImpl<std::index_sequence_for<Ts...>, Ts...>;

template <std::size_t I, class Map>
using indexed_type_at_t =
    typename decltype(rfl::internal::select_indexed_type_map_entry<I>(
        static_cast<const Map*>(nullptr)))::type;

}  // namespace internal
}  // namespace rfl

#endif  // RFL_INTERNAL_INDEXEDTYPEMAP_HPP_
