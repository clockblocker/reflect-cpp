#ifndef RFL_PARSING_PARSER_OMITTABLE_HPP_
#define RFL_PARSING_PARSER_OMITTABLE_HPP_

#include <map>
#include <string>
#include <type_traits>
#include <utility>

#include "../Omittable.hpp"
#include "../Ref.hpp"
#include "../Result.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "schema/Type_fwd.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "schemaful/OptionalReader.hpp"

namespace rfl::parsing {

template <class T>
struct is_omittable : std::false_type {};

template <class T>
struct is_omittable<Omittable<T>> : std::true_type {};

template <class T>
constexpr bool is_omittable_v = is_omittable<std::remove_cvref_t<T>>::value;

template <class R, class W, class T, class ProcessorsType>
struct ParserOmittable {
  using InputVarType = typename R::InputVarType;
  using ParentType = Parent<W>;

  static Result<Omittable<T>> read(const R& _r,
                                   const InputVarType& _var) noexcept {
    if constexpr (schemaful::IsSchemafulReader<R>) {
      using O = schemaful::OptionalReader<R, W, std::remove_cvref_t<T>,
                                          ProcessorsType>;
      const auto to_opt = [&](const auto& _u) -> Result<std::optional<T>> {
        return _r.template read_union<std::optional<T>, O>(_u);
      };
      return _r.to_union(_var).and_then(to_opt).transform(
          [](std::optional<T>&& _opt) {
            if (_opt.has_value()) {
              return Omittable<T>(std::move(*_opt));
            }
            return Omittable<T>();
          });
    } else {
      // Key is present on the wire: parse strictly as T (do NOT swallow null).
      return Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::read(_r,
                                                                        _var)
          .transform([](auto&& _v) {
            return Omittable<T>(std::forward<decltype(_v)>(_v));
          });
    }
  }

  template <class P>
  static void write(const W& _w, const Omittable<T>& _o, const P& _parent) {
    if constexpr (schemaful::IsSchemafulWriter<W>) {
      auto u = ParentType::add_union(_w, _parent);
      using UnionType = typename ParentType::template Union<decltype(u)>;
      auto p =
          UnionType{.index_ = static_cast<size_t>(_o.has_value() ? 0 : 1),
                    .union_ = &u};
      if (_o.has_value()) {
        Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::write(_w, *_o, p);
      } else {
        ParentType::add_null(_w, p);
      }
    } else {
      if (_o.has_value()) {
        Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::write(_w, *_o,
                                                                    _parent);
      } else {
        ParentType::add_null(_w, _parent);
      }
    }
  }

  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) {
    using U = std::remove_cvref_t<T>;
    return SchemaType{typename SchemaType::Omittable{Ref<SchemaType>::make(
        Parser<R, W, U, ProcessorsType>::to_schema(_definitions))}};
  }
};

}  // namespace rfl::parsing

#endif  // RFL_PARSING_PARSER_OMITTABLE_HPP_
