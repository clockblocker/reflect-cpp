#ifndef RFL_INTERNAL_INT64ASSTRING_HPP_
#define RFL_INTERNAL_INT64ASSTRING_HPP_

#include <type_traits>

#include "../Int64AsString.hpp"
#include "../Processors.hpp"

namespace rfl::internal {

template <class T>
struct int64_as_string : std::false_type {};

template <>
struct int64_as_string<Int64AsString> : std::true_type {};

template <class... Ps>
struct int64_as_string<Processors<Ps...>>
    : std::bool_constant<(int64_as_string<Ps>::value || ...)> {};

template <class T>
inline constexpr bool int64_as_string_v =
    int64_as_string<std::remove_cvref_t<T>>::value;

}  // namespace rfl::internal

#endif
