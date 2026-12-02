#ifndef RFL_PARSING_PARSER_NULLABLE_LIKE_HPP_
#define RFL_PARSING_PARSER_NULLABLE_LIKE_HPP_

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

#include "../Ref.hpp"
#include "../Result.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "schema/Type.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "schemaful/OptionalReader.hpp"

namespace rfl::parsing {

/// Customization point for nullable optional-like wrappers (`rfl::Nullable<T>`,
/// `rfl::TriState<T>`). Specializations provide `make_null()` returning the
/// wrapper's explicit-null representation.
template <class WrapperType>
struct NullableLikeTraits;

/// Shared parser implementation for optional-like nullable wrappers that
/// serialize `has_value()` as the inner value and empty/null as explicit null.
template <class R, class W, class WrapperType, class T, class ProcessorsType>
struct ParserNullableLike {
  using InputVarType = typename R::InputVarType;
  using ParentType = Parent<W>;

  static Result<WrapperType> read(const R& _r,
                                  const InputVarType& _var) noexcept {
    if constexpr (schemaful::IsSchemafulReader<R>) {
      using O = schemaful::OptionalReader<R, W, std::remove_cvref_t<T>,
                                          ProcessorsType>;
      const auto to_wrapper = [&](const auto& _u) -> Result<WrapperType> {
        return _r.template read_union<std::optional<T>, O>(_u).transform(
            [](std::optional<T>&& _opt) {
              if (_opt.has_value()) {
                return WrapperType(std::move(*_opt));
              }
              return NullableLikeTraits<WrapperType>::make_null();
            });
      };
      return _r.to_union(_var).and_then(to_wrapper);
    } else {
      if (_r.is_empty(_var)) {
        return NullableLikeTraits<WrapperType>::make_null();
      }
      const auto to_wrapper = [](auto&& _t) {
        return WrapperType(std::forward<decltype(_t)>(_t));
      };
      return Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::read(_r,
                                                                        _var)
          .transform(to_wrapper);
    }
  }

  template <class P>
  static void write(const W& _w, const WrapperType& _v, const P& _parent) {
    if constexpr (schemaful::IsSchemafulWriter<W>) {
      auto u = ParentType::add_union(_w, _parent);
      using UnionType = typename ParentType::template Union<decltype(u)>;
      auto p =
          UnionType{.index_ = static_cast<size_t>(_v.has_value() ? 0 : 1),
                    .union_ = &u};
      if (_v.has_value()) {
        Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::write(_w, *_v, p);
      } else {
        ParentType::add_null(_w, p);
      }
    } else {
      if (_v.has_value()) {
        Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::write(_w, *_v,
                                                                    _parent);
      } else {
        ParentType::add_null(_w, _parent);
      }
    }
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    using U = std::remove_cvref_t<T>;
    return schema::Type{schema::Type::Optional{Ref<schema::Type>::make(
        Parser<R, W, U, ProcessorsType>::to_schema(_definitions))}};
  }
};

}  // namespace rfl::parsing

#endif  // RFL_PARSING_PARSER_NULLABLE_LIKE_HPP_
