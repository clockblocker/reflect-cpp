#ifndef RFL_PARSING_PARSER_TRISTATE_HPP_
#define RFL_PARSING_PARSER_TRISTATE_HPP_

#include "../TriState.hpp"
#include "ParserNullableLike.hpp"

namespace rfl::parsing {

template <class T>
constexpr bool is_tri_state_v = internal::is_tri_state_v<T>;

template <class T>
struct NullableLikeTraits<TriState<T>> {
  static constexpr TriState<T> make_null() noexcept {
    return TriState<T>::null();
  }
};

template <class R, class W, class T, class ProcessorsType>
struct ParserTriState
    : ParserNullableLike<R, W, TriState<T>, T, ProcessorsType> {};

}  // namespace rfl::parsing

#endif  // RFL_PARSING_PARSER_TRISTATE_HPP_
