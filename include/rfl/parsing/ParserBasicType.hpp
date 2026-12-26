#ifndef RFL_PARSING_PARSER_BASIC_TYPE_HPP_
#define RFL_PARSING_PARSER_BASIC_TYPE_HPP_

#include <map>
#include <string>
#include <type_traits>

#include "../Result.hpp"
#include "../internal/always_inline.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"

namespace rfl::parsing {

namespace schema {
struct Type;
}  // namespace schema

/// Default case - anything that cannot be explicitly matched.
template <class R, class W, class T, class ProcessorsType>
struct ParserBasicType {
 public:
  struct DefaultToSchemaTag {};
  using DefaultSchemaTarget = T;
  static DefaultToSchemaTag to_schema(DefaultToSchemaTag);
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  /**
   * @brief Reads a basic type from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed value or an error.
   */
  static RFL_ALWAYS_INLINE Result<T> read(const R& _r,
                                          const InputVarType& _var) noexcept {
    return _r.template to_basic_type<std::remove_cvref_t<T>>(_var);
  }

  /**
   * @brief Writes a basic type to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _var The value to write.
   * @param _parent The parent object.
   */
  template <class P>
  static RFL_ALWAYS_INLINE void write(const W& _w, const T& _var,
                                      const P& _parent) {
    ParentType::add_value(_w, _var, _parent);
  }

  /// Defined out-of-line in `rfl/parsing/schema/make.hpp` (SIMP-80 / CP43-3).
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions);
};

}  // namespace rfl::parsing

#endif
