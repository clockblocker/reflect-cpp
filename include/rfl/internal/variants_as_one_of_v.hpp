#ifndef RFL_INTERNAL_VARIANTSASONEOF_HPP_
#define RFL_INTERNAL_VARIANTSASONEOF_HPP_

#include <type_traits>

#include "../Processors.hpp"
#include "../VariantsAsOneOf.hpp"

namespace rfl::internal {

template <class T>
struct variants_as_one_of : std::false_type {};

template <>
struct variants_as_one_of<VariantsAsOneOf> : std::true_type {};

template <class... Ps>
struct variants_as_one_of<Processors<Ps...>>
    : std::bool_constant<
          (variants_as_one_of<std::remove_cvref_t<Ps>>::value || ...)> {};

template <class T>
inline constexpr bool variants_as_one_of_v =
    variants_as_one_of<std::remove_cvref_t<T>>::value;

template <class P1, class P2>
struct concat_processors;

template <class... P1s, class... P2s>
struct concat_processors<Processors<P1s...>, Processors<P2s...>> {
  using type = Processors<P1s..., P2s...>;
};

template <class T>
struct remove_variants_as_one_of {
  using type = Processors<T>;
};

template <>
struct remove_variants_as_one_of<VariantsAsOneOf> {
  using type = Processors<>;
};

template <>
struct remove_variants_as_one_of<Processors<>> {
  using type = Processors<>;
};

template <class Head, class... Tail>
struct remove_variants_as_one_of<Processors<Head, Tail...>> {
  using type = typename concat_processors<
      typename remove_variants_as_one_of<std::remove_cvref_t<Head>>::type,
      typename remove_variants_as_one_of<Processors<Tail...>>::type>::type;
};

template <class ProcessorsType>
using remove_variants_as_one_of_t =
    typename remove_variants_as_one_of<std::remove_cvref_t<ProcessorsType>>::type;

}  // namespace rfl::internal

#endif
