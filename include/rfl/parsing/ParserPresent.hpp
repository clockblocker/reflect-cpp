#ifndef RFL_PARSING_PARSER_PRESENT_HPP_
#define RFL_PARSING_PARSER_PRESENT_HPP_

#include <map>
#include <string>
#include <type_traits>
#include <utility>

#include "../Present.hpp"
#include "../Ref.hpp"
#include "../Result.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "schema/Type_fwd.hpp"

namespace rfl::parsing {

template <class T>
struct is_present : std::false_type {};

template <class T>
struct is_present<Present<T>> : std::true_type {};

template <class T>
constexpr bool is_present_v = is_present<std::remove_cvref_t<T>>::value;

template <class R, class W, class T, class ProcessorsType>
struct ParserPresent {
  using InputVarType = typename R::InputVarType;
  using ParentType = Parent<W>;

  static Result<Present<T>> read(const R& _r,
                                 const InputVarType& _var) noexcept {
    return Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::read(_r, _var)
        .transform([](auto&& _v) {
          return Present<T>(std::forward<decltype(_v)>(_v));
        });
  }

  template <class P>
  static void write(const W& _w, const Present<T>& _p, const P& _parent) {
    Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::write(_w, _p.value(),
                                                                _parent);
  }

  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) {
    using U = std::remove_cvref_t<T>;
    return SchemaType{typename SchemaType::Present{Ref<SchemaType>::make(
        Parser<R, W, U, ProcessorsType>::to_schema(_definitions))}};
  }
};

}  // namespace rfl::parsing

#endif  // RFL_PARSING_PARSER_PRESENT_HPP_
