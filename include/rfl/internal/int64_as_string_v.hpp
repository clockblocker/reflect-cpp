#ifndef RFL_INTERNAL_INT64_AS_STRING_V_HPP_
#define RFL_INTERNAL_INT64_AS_STRING_V_HPP_

#include <limits>
#include <type_traits>

#include "../Int64AsString.hpp"
#include "../Processors.hpp"

namespace rfl::json {
struct Reader;
}
namespace rfl::generic {
struct Reader;
}

namespace rfl::internal {

template <class P>
struct int64_as_string : std::is_same<P, Int64AsString> {};

template <class... Ps>
struct int64_as_string<Processors<Ps...>>
    : std::bool_constant<(int64_as_string<std::remove_cvref_t<Ps>>::value ||
                          ...)> {};

template <class P>
inline constexpr bool int64_as_string_v =
    int64_as_string<std::remove_cvref_t<std::remove_pointer_t<P>>>::value;

template <class T, class P>
inline constexpr bool decimal_int64_v = [] {
  using U = std::remove_cvref_t<T>;
  if constexpr (!std::is_integral_v<U> || !int64_as_string_v<P> ||
                std::is_same_v<U, wchar_t> || std::is_same_v<U, char> ||
                std::is_same_v<U, char8_t> || std::is_same_v<U, char16_t> ||
                std::is_same_v<U, char32_t>) {
    return false;
  } else {
    return std::numeric_limits<U>::digits == (std::is_signed_v<U> ? 63 : 64);
  }
}();

// Dynamic Generic values carry no declared width. Keep their numeric tokens
// unchanged even when they occur in a typed object on a fallback path.
template <class P>
struct without_decimal {
  using type = P;
};

template <>
struct without_decimal<Int64AsString> {
  using type = Processors<>;
};

template <class... Ps>
struct without_decimal<Processors<Ps...>> {
  using type =
      Processors<typename without_decimal<std::remove_cvref_t<Ps>>::type...>;
};

// Generic is the intermediate representation of schema defaults. Convert
// before its signed-only integer storage can narrow a uint64_t.
template <class R, class T, class P>
using basic_wire_processors_t =
    std::conditional_t<(std::is_same_v<R, rfl::json::Reader> ||
                        std::is_same_v<R, rfl::generic::Reader> ||
                        requires {
                          typename R::rfl_generic_ptr_reader_tag_;
                        }) &&
                           decimal_int64_v<T, P>,
                       Processors<Int64AsString>, Processors<>>;

}  // namespace rfl::internal

#endif
