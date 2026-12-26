#ifndef RFL_PARSING_PARSER_DEFAULTVAL_HPP_
#define RFL_PARSING_PARSER_DEFAULTVAL_HPP_

#include <type_traits>

#include "../DefaultVal.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "read_and_wrap.hpp"

namespace rfl::parsing {

template <class T>
struct is_default_val : std::false_type {};

template <class T>
struct is_default_val<DefaultVal<T>> : std::true_type {
  using element_type = T;
};

template <class T>
constexpr bool is_default_val_v = is_default_val<std::remove_cvref_t<T>>::value;

template <class R, class W, class DefVal, class ProcessorsType>
struct ParserDefaultVal {
  using InputVarType = typename R::InputVarType;
  using T = typename DefVal::Type;

  using ParentType = Parent<W>;

  /**
   * @brief Reads a DefaultVal from the input.
   * @param _r The reader to use.
   * @param _var The input variable to read.
   * @return A Result containing the parsed DefaultVal or an error.
   */
  static Result<DefaultVal<T>> read(const R& _r, const InputVarType& _var) {
    return read_and_wrap<DefaultVal<T>, std::remove_cvref_t<T>, R, W,
                         ProcessorsType>(
        _r, _var, "Unknown exception while moving DefaultVal.");
  }

  /**
   * @brief Writes a DefaultVal to the output.
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _d The DefaultVal to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const DefaultVal<T>& _d, const P& _parent) {
    Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::write(_w, _d.value(),
                                                                _parent);
  }

};

}  // namespace rfl::parsing

#endif
