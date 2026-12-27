#ifndef RFL_PARSING_SCHEMA_VALIDATORSCHEMATYPE_HPP_
#define RFL_PARSING_SCHEMA_VALIDATORSCHEMATYPE_HPP_

#include <concepts>
#include <cstddef>
#include <map>
#include <string>

#include "../../AllOf.hpp"
#include "Type.hpp"

namespace rfl::parsing::schema::detail {

template <class V, class ReflectionType>
concept HasSchemaTypeHook2Def =
    requires(std::map<std::string, Type>* _defs) {
      {
        V::template to_schema_type<ReflectionType, Type>(_defs)
      } -> std::same_as<Type>;
    };

template <class V, class ReflectionType>
concept HasSchemaTypeHook1Def =
    requires(std::map<std::string, Type>* _defs) {
      { V::template to_schema_type<ReflectionType>(_defs) } -> std::same_as<Type>;
    };

template <class V, class ReflectionType>
concept HasSchemaTypeHook2 = requires {
  { V::template to_schema_type<ReflectionType, Type>() } -> std::same_as<Type>;
};

template <class V, class ReflectionType>
concept HasSchemaTypeHook1 = requires {
  { V::template to_schema_type<ReflectionType>() } -> std::same_as<Type>;
};

template <class V, class ReflectionType>
concept HasDirectSchemaTypeHook =
    HasSchemaTypeHook2Def<V, ReflectionType> ||
    HasSchemaTypeHook1Def<V, ReflectionType> ||
    HasSchemaTypeHook2<V, ReflectionType> ||
    HasSchemaTypeHook1<V, ReflectionType>;

template <class V, class ReflectionType>
Type invoke_direct_schema_type_hook(
    std::map<std::string, Type>* _definitions) {
  if constexpr (HasSchemaTypeHook2Def<V, ReflectionType>) {
    return V::template to_schema_type<ReflectionType, Type>(_definitions);
  } else if constexpr (HasSchemaTypeHook1Def<V, ReflectionType>) {
    return V::template to_schema_type<ReflectionType>(_definitions);
  } else if constexpr (HasSchemaTypeHook2<V, ReflectionType>) {
    return V::template to_schema_type<ReflectionType, Type>();
  } else {
    return V::template to_schema_type<ReflectionType>();
  }
}

template <class V, class ReflectionType>
struct ValidatorSchemaTypeTraits {
  static constexpr std::size_t count =
      HasDirectSchemaTypeHook<V, ReflectionType> ? 1 : 0;

  static Type invoke(std::map<std::string, Type>* _definitions) {
    return invoke_direct_schema_type_hook<V, ReflectionType>(_definitions);
  }
};

template <class ReflectionType, class Head, class... Tail>
Type invoke_first_schema_type_hook(std::map<std::string, Type>* _definitions) {
  if constexpr (ValidatorSchemaTypeTraits<Head, ReflectionType>::count > 0) {
    return ValidatorSchemaTypeTraits<Head, ReflectionType>::invoke(
        _definitions);
  } else {
    static_assert(sizeof...(Tail) > 0,
                  "Internal error: invoke_first_schema_type_hook called with "
                  "no matching to_schema_type() hook.");
    return invoke_first_schema_type_hook<ReflectionType, Tail...>(_definitions);
  }
}

template <class ReflectionType, class C, class... Cs>
struct ValidatorSchemaTypeTraits<rfl::AllOf<C, Cs...>, ReflectionType> {
  static constexpr std::size_t count =
      (ValidatorSchemaTypeTraits<C, ReflectionType>::count + ... +
       ValidatorSchemaTypeTraits<Cs, ReflectionType>::count);

  static Type invoke(std::map<std::string, Type>* _definitions) {
    return invoke_first_schema_type_hook<ReflectionType, C, Cs...>(
        _definitions);
  }
};

}  // namespace rfl::parsing::schema::detail

#endif  // RFL_PARSING_SCHEMA_VALIDATORSCHEMATYPE_HPP_
