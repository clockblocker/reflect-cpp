#ifndef RFL_INTERNAL_NTH_ELEMENT_T_HPP_
#define RFL_INTERNAL_NTH_ELEMENT_T_HPP_

#include <cstddef>

#if defined(__cpp_pack_indexing) && __cpp_pack_indexing >= 202311L && \
    (__cplusplus > 202302L || (defined(_MSVC_LANG) && _MSVC_LANG > 202302L))

namespace rfl::internal {

template <int N, class... Ts>
using nth_element_t = Ts...[static_cast<std::size_t>(N)];

}  // namespace rfl::internal

#elif defined(__clang__)

namespace rfl::internal {

template <int N, class... Ts>
using nth_element_t = __type_pack_element<N, Ts...>;

}  // namespace rfl::internal

#else

#if defined(__has_builtin)
#if __has_builtin(__type_pack_element)
#define RFL_INTERNAL_HAS_TYPE_PACK_ELEMENT 1
#endif
#endif

#if defined(RFL_INTERNAL_HAS_TYPE_PACK_ELEMENT)

namespace rfl::internal {

// Wrap __type_pack_element in a class template so GCC 14+ does not reject
// direct builtin trait usage inside dependent function signatures.
template <int N, class... Ts>
struct NthElementType {
  using type = __type_pack_element<static_cast<std::size_t>(N), Ts...>;
};

template <int N, class... Ts>
using nth_element_t = typename NthElementType<N, Ts...>::type;

}  // namespace rfl::internal

#undef RFL_INTERNAL_HAS_TYPE_PACK_ELEMENT

#else

#include <utility>

namespace rfl::internal {

template <std::size_t _i, class T>
struct IndexedType {
  using type = T;
};

template <class Seq, class... Ts>
struct IndexedPack;

template <std::size_t... _is, class... Ts>
struct IndexedPack<std::index_sequence<_is...>, Ts...>
    : IndexedType<_is, Ts>... {};

template <std::size_t _i, class T>
IndexedType<_i, T> select_indexed_type(const IndexedType<_i, T>*);

template <int N, class... Ts>
using nth_element_t = typename decltype(rfl::internal::select_indexed_type<
                                        static_cast<std::size_t>(N)>(
    static_cast<const IndexedPack<std::index_sequence_for<Ts...>, Ts...>*>(
        nullptr)))::type;

}  // namespace rfl::internal

#endif
#endif

#endif
