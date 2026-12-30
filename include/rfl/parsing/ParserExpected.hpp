#ifndef RFL_PARSING_PARSER_EXPECTED_HPP_
#define RFL_PARSING_PARSER_EXPECTED_HPP_

#include <type_traits>
#include <version>

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)
#include <expected>

#include "ParserResult.hpp"
#endif

namespace rfl::parsing {

template <class T>
struct is_expected : std::false_type {};

/// @brief Primary declaration; defined below if std::expected is available.
template <class R, class W, class ExpectedType, class ProcessorsType>
struct ParserExpected;

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)

template <class T, class E>
struct is_expected<std::expected<T, E>> : std::true_type {};

// Keep the same representation regardless of REFLECTCPP_USE_STD_EXPECTED.
template <class R, class W, class ExpectedType, class ProcessorsType>
struct ParserExpected
    : ParserResult<R, W, ExpectedType, ProcessorsType,
                   std::unexpected<typename ExpectedType::error_type>> {};

#endif  // __cpp_lib_expected

template <class T>
constexpr bool is_expected_v = is_expected<std::remove_cvref_t<T>>::value;

}  // namespace rfl::parsing

#endif
