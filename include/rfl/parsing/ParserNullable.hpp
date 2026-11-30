#ifndef RFL_PARSING_PARSER_NULLABLE_HPP_
#define RFL_PARSING_PARSER_NULLABLE_HPP_

#include <optional>

#include "../Nullable.hpp"
#include "ParserNullableLike.hpp"

namespace rfl::parsing {

template <class T>
constexpr bool is_nullable_wrapper_v = internal::is_nullable_wrapper_v<T>;

template <class T>
struct NullableLikeTraits<Nullable<T>> {
  static constexpr Nullable<T> make_null() noexcept {
    return Nullable<T>(std::nullopt);
  }
};

template <class R, class W, class T, class ProcessorsType>
struct ParserNullable
    : ParserNullableLike<R, W, Nullable<T>, T, ProcessorsType> {};

}  // namespace rfl::parsing

#endif  // RFL_PARSING_PARSER_NULLABLE_HPP_
