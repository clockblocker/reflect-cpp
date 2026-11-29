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
    : std::bool_constant<(variants_as_one_of<Ps>::value || ...)> {};

template <class T>
inline constexpr bool variants_as_one_of_v =
    variants_as_one_of<std::remove_cvref_t<T>>::value;

}  // namespace rfl::internal

#endif
