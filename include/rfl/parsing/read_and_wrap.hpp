#ifndef RFL_PARSING_READ_AND_WRAP_HPP_
#define RFL_PARSING_READ_AND_WRAP_HPP_

#include <exception>
#include <utility>

#include "../Result.hpp"
#include "Parser_base.hpp"

namespace rfl::parsing {

/// Shared checked wrapper-construction helper used across wrapper parsers so
/// throwing move/converting constructors convert to `rfl::Error` instead of
/// hitting `std::terminate()` (SIMP-49 / SIMP-58).
template <class Target, class Inner, class R, class W, class ProcessorsType>
Result<Target> read_and_wrap(const R& _r,
                             const typename R::InputVarType& _var,
                             const char* _unknown_err) {
  auto res =
      guarded_parser_read<Parser<R, W, Inner, ProcessorsType>>(_r, _var);
  if (!res) {
    return error(std::move(res).error());
  }
  try {
    return Result<Target>(Target(std::move(*res)));
  } catch (const std::exception& e) {
    return error(e.what());
  } catch (...) {
    return error(_unknown_err);
  }
}

}  // namespace rfl::parsing

#endif
