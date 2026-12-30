#ifndef RFL_PARSING_PARSER_RESULT_HPP_
#define RFL_PARSING_PARSER_RESULT_HPP_

#include <functional>
#include <map>
#include <string>
#include <type_traits>
#include <utility>

#include "../Literal.hpp"
#include "../Result.hpp"
#include "../TaggedUnion.hpp"
#include "Parser_base.hpp"
#include "schema/Type.hpp"

namespace rfl::parsing {

template <class T>
struct is_result : std::false_type {};

template <class T, class E>
struct is_result<Result<T, E>> : std::true_type {};

template <class T>
constexpr bool is_result_v = is_result<std::remove_cvref_t<T>>::value;

template <class T>
struct ResultSuccess {
  using Tag = Literal<"Success">;
  T success;
};

template <class E>
struct ResultFailure {
  using Tag = Literal<"Failure">;
  E failure;
};

template <class R, class W, class ResultType, class ProcessorsType,
          class UnexpectedType = Unexpected<typename ResultType::error_type>>
struct ParserResult {
  using T = typename ResultType::value_type;
  using E = typename ResultType::error_type;
  static_assert(!std::is_void_v<T>, "Use rfl::Nothing for an empty success.");

  // The library error has always traveled as its message. Domain errors
  // retain their own wire representation.
  using WireError =
      std::conditional_t<std::is_same_v<E, Error>, std::string, E>;
  using VariantType =
      TaggedUnion<"tag", ResultSuccess<T>, ResultFailure<WireError>>;
  using WireParser = Parser<R, W, VariantType, ProcessorsType>;

  // An invalid envelope fails the outer read. A valid Failure is data.
  static Result<ResultType> read(
      const R& _r, const typename R::InputVarType& _var) noexcept {
    return WireParser::read(_r, _var).transform([](auto&& _wire) {
      return _wire.visit([](auto& _branch) -> ResultType {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(_branch)>,
                                     ResultSuccess<T>>) {
          return ResultType(std::move(_branch.success));
        } else {
          return UnexpectedType(std::move(_branch.failure));
        }
      });
    });
  }

  template <class P>
  static void write(const W& _w, const ResultType& _result, const P& _parent) {
    // Borrow the active payload so writing also works for move-only types.
    using Success = ResultSuccess<std::reference_wrapper<const T>>;
    using Failure = ResultFailure<std::reference_wrapper<const WireError>>;
    using View = TaggedUnion<"tag", Success, Failure>;
    using ViewParser = Parser<R, W, View, ProcessorsType>;
    if (_result) {
      ViewParser::write(_w, Success{std::cref(*_result)}, _parent);
    } else if constexpr (std::is_same_v<E, Error>) {
      ViewParser::write(_w, Failure{std::cref(_result.error().what())},
                        _parent);
    } else {
      ViewParser::write(_w, Failure{std::cref(_result.error())}, _parent);
    }
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return WireParser::to_schema(_definitions);
  }
};

}  // namespace rfl::parsing

#endif
