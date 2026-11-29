#ifndef RFL_INTERNAL_CAN_WRITE_GENERIC_HPP_
#define RFL_INTERNAL_CAN_WRITE_GENERIC_HPP_

#include <array>
#include <atomic>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

#if __has_include(<expected>)
#include <expected>
#endif

#include "../common.hpp"
#include "../num_fields.hpp"
#include "HasValidation.hpp"
#include "StringLiteral.hpp"
#include "bind_to_tuple.hpp"
#include "has_reflection_method_v.hpp"
#include "has_reflection_type_v.hpp"
#include "has_reflector.hpp"
#include "is_basic_type.hpp"

namespace rfl {

enum class Copyability;

template <class C, class... Cs>
struct AllOf;

template <class T>
struct Attribute;

template <class T, Copyability C>
class Box;

template <class T>
struct Commented;

template <class T>
struct DefaultVal;

template <internal::StringLiteral _deprecation_message,
          internal::StringLiteral _description, class T>
struct Deprecated;

template <internal::StringLiteral _description, class T>
struct Description;

template <class T>
class ExtraFields;

template <internal::StringLiteral _name, class T>
struct Field;

template <class T>
struct Flatten;

class RFL_API Generic;

template <internal::StringLiteral... fields_>
class Literal;

template <class... FieldTypes>
class NamedTuple;

template <class T>
class Object;

template <class T>
struct Positional;

template <class T>
class Ref;

template <internal::StringLiteral _name, class T>
struct Rename;

template <internal::StringLiteral _name, class T>
struct Short;

template <internal::StringLiteral _discriminator, class... Ts>
struct TaggedUnion;

template <class... Types>
class Tuple;

template <class T, class V, class... Vs>
  requires internal::HasValidation<AllOf<V, Vs...>, T>
struct Validator;

template <class... AlternativeTypes>
class Variant;

namespace internal {

template <class T>
  requires std::is_array_v<T>
struct Array;

template <class T, bool _skip_serialization, bool _skip_deserialization>
class Skip;

/// Satisfied by a type that carries a nested `ReflectionType` and can be
/// unwrapped by decomposing it, like `rfl::Validator`.
template <class T>
concept IsReflectionTypeWrapper =
    // We use `std::is_aggregate_v` and `num_fields` rather than `requires`
    // because `requires`, well, requires an expression, but checking this via
    // syntax would require a statement `const auto& [_] = _t`, which is not
    // allowed in a `requires` clause.
    has_reflection_type_v<T> && !has_reflection_method_v<T> &&
    std::is_aggregate_v<T> && num_fields<T> == 1;

/// Visited type list used to break cycles in recursive types when evaluating
/// `can_write_generic`.
template <class... Ts>
struct CanWriteVisited {};

template <class T, class Visited>
struct is_in_visited : std::false_type {};

template <class T, class... Ts>
struct is_in_visited<T, CanWriteVisited<Ts...>>
    : std::bool_constant<(std::is_same_v<T, Ts> || ...)> {};

template <class T, class Visited>
struct add_visited;

template <class T, class... Ts>
struct add_visited<T, CanWriteVisited<Ts...>> {
  using type = CanWriteVisited<T, Ts...>;
};

template <class T>
concept HasValueTypeRange = std::is_class_v<T> && requires(const T& _t) {
  typename T::value_type;
  _t.begin();
  _t.end();
};

template <class T>
concept HasMappedType =
    std::is_class_v<T> && requires { typename T::mapped_type; };

template <class T, class Visited = CanWriteVisited<>>
struct can_write_generic_impl;

template <class T, class Visited = CanWriteVisited<>>
struct can_write_generic_checked {
  using U = std::remove_cvref_t<T>;
  static constexpr bool value =
      std::conditional_t<is_in_visited<U, Visited>::value, std::true_type,
                         can_write_generic_impl<U, Visited>>::value;
};

template <class T, class Visited = CanWriteVisited<>>
inline constexpr bool can_write_generic_v =
    can_write_generic_checked<T, Visited>::value;

template <class Visited>
struct CanWriteGenericFieldsVisitor {
  template <class... FieldTypes>
  constexpr auto operator()(FieldTypes&...) const noexcept
      -> std::bool_constant<
          (can_write_generic_v<std::remove_cvref_t<FieldTypes>, Visited> &&
           ...)> {
    return {};
  }
};

/// Trait for whether the generic writer can serialize `T`, i.e. whether a
/// schema `default` can be produced for it. Wrappers, containers, tuples,
/// variants, and reflected aggregate structs are inspected recursively with
/// cycle protection. Types that can only be constructed from `ReflectionType`
/// (or only have a read `Reflector`) cannot be written back to `Generic`.
template <class T, class Visited>
struct can_write_generic_impl {
  using U = std::remove_cvref_t<T>;
  using NextVisited = typename add_visited<U, Visited>::type;

  static consteval bool eval() {
    if constexpr (std::is_void_v<U>) {
      return false;
    } else if constexpr (is_basic_type_v<U> || std::is_enum_v<U> ||
                         std::is_same_v<U, std::string_view> ||
                         std::is_same_v<U, std::wstring> ||
                         std::is_same_v<U, std::wstring_view>) {
      return true;
    } else if constexpr (has_read_reflector<U> && !has_write_reflector<U>) {
      return false;
    } else if constexpr (has_write_reflector<U>) {
      return can_write_generic_v<typename Reflector<U>::ReflType, NextVisited>;
    } else if constexpr (has_reflection_type_v<U>) {
      if constexpr (has_reflection_method_v<U> || IsReflectionTypeWrapper<U>) {
        return can_write_generic_v<typename U::ReflectionType, NextVisited>;
      } else {
        return false;
      }
    } else if constexpr (HasValueTypeRange<U>) {
      if constexpr (HasMappedType<U>) {
        return can_write_generic_v<typename U::value_type, NextVisited> &&
               can_write_generic_v<typename U::mapped_type, NextVisited>;
      } else {
        return can_write_generic_v<typename U::value_type, NextVisited>;
      }
    } else if constexpr (std::is_class_v<U> && std::is_aggregate_v<U>) {
      return decltype(apply_to_fields(
          std::declval<U&>(),
          CanWriteGenericFieldsVisitor<NextVisited>{}))::value;
    } else {
      return true;
    }
  }

  static constexpr bool value = eval();
};

template <class T, class Visited>
struct can_write_generic_impl<DefaultVal<T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<DefaultVal<T>, Visited>::type>> {};

template <StringLiteral _name, class T, class Visited>
struct can_write_generic_impl<Rename<_name, T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<Rename<_name, T>, Visited>::type>> {};

template <StringLiteral _desc, class T, class Visited>
struct can_write_generic_impl<Description<_desc, T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<Description<_desc, T>, Visited>::type>> {};

template <StringLiteral _msg, StringLiteral _desc, class T, class Visited>
struct can_write_generic_impl<Deprecated<_msg, _desc, T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T,
          typename add_visited<Deprecated<_msg, _desc, T>, Visited>::type>> {};

template <StringLiteral _name, class T, class Visited>
struct can_write_generic_impl<Short<_name, T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<Short<_name, T>, Visited>::type>> {};

template <class T, class Visited>
struct can_write_generic_impl<Positional<T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<Positional<T>, Visited>::type>> {};

template <class T, class Visited>
struct can_write_generic_impl<Commented<T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<Commented<T>, Visited>::type>> {};

template <class T, class Visited>
struct can_write_generic_impl<Attribute<T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<Attribute<T>, Visited>::type>> {};

template <class T, Copyability C, class Visited>
struct can_write_generic_impl<Box<T, C>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<Box<T, C>, Visited>::type>> {};

template <class T, class Visited>
struct can_write_generic_impl<Ref<T>, Visited>
    : std::bool_constant<
          can_write_generic_v<T, typename add_visited<Ref<T>, Visited>::type>> {
};

template <class T, class V, class... Vs, class Visited>
struct can_write_generic_impl<Validator<T, V, Vs...>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<Validator<T, V, Vs...>, Visited>::type>> {};

template <StringLiteral... _s, class Visited>
struct can_write_generic_impl<Literal<_s...>, Visited> : std::true_type {};

template <class T, bool _skip_serialization, bool _skip_deserialization,
          class Visited>
struct can_write_generic_impl<
    Skip<T, _skip_serialization, _skip_deserialization>, Visited>
    : std::bool_constant<
          _skip_serialization ||
          can_write_generic_v<
              T, typename add_visited<
                     Skip<T, _skip_serialization, _skip_deserialization>,
                     Visited>::type>> {};

template <class T, class Visited>
struct can_write_generic_impl<Flatten<T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<Flatten<T>, Visited>::type>> {};

template <StringLiteral _name, class T, class Visited>
struct can_write_generic_impl<Field<_name, T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<Field<_name, T>, Visited>::type>> {};

template <class... FieldTypes, class Visited>
struct can_write_generic_impl<NamedTuple<FieldTypes...>, Visited>
    : std::bool_constant<
          (can_write_generic_v<
               typename FieldTypes::Type,
               typename add_visited<NamedTuple<FieldTypes...>, Visited>::type> &&
           ...)> {};

template <class T, class Visited>
struct can_write_generic_impl<Result<T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<Result<T>, Visited>::type>> {};

template <class T, class Visited>
struct can_write_generic_impl<Object<T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<Object<T>, Visited>::type>> {};

template <class T, class Visited>
struct can_write_generic_impl<ExtraFields<T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<ExtraFields<T>, Visited>::type>> {};

template <class Visited>
struct can_write_generic_impl<Generic, Visited> : std::true_type {};

template <class T, class Visited>
struct can_write_generic_impl<std::optional<T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<std::optional<T>, Visited>::type>> {};

template <class T, class Visited>
struct can_write_generic_impl<std::shared_ptr<T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<std::shared_ptr<T>, Visited>::type>> {};

template <class T, class D, class Visited>
struct can_write_generic_impl<std::unique_ptr<T, D>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<std::unique_ptr<T, D>, Visited>::type>> {};

template <class T, size_t Extent, class Visited>
struct can_write_generic_impl<std::span<T, Extent>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<std::span<T, Extent>, Visited>::type>> {};

template <class T, class Visited>
struct can_write_generic_impl<std::atomic<T>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<std::atomic<T>, Visited>::type>> {};

template <class Visited>
struct can_write_generic_impl<std::atomic_flag, Visited> : std::true_type {};

template <class T, size_t N, class Visited>
struct can_write_generic_impl<std::array<T, N>, Visited>
    : std::bool_constant<can_write_generic_v<
          T, typename add_visited<std::array<T, N>, Visited>::type>> {};

template <class T, class Visited>
struct can_write_generic_impl<Array<T>, Visited>
    : std::bool_constant<can_write_generic_v<
          std::remove_all_extents_t<T>,
          typename add_visited<Array<T>, Visited>::type>> {};

template <class T, class Visited>
struct can_write_generic_impl<T*, Visited>
    : std::bool_constant<
          can_write_generic_v<T, typename add_visited<T*, Visited>::type>> {};

template <class T, size_t N, class Visited>
struct can_write_generic_impl<T[N], Visited>
    : std::bool_constant<
          can_write_generic_v<T, typename add_visited<T[N], Visited>::type>> {};

template <class T1, class T2, class Visited>
struct can_write_generic_impl<std::pair<T1, T2>, Visited>
    : std::bool_constant<
          can_write_generic_v<
              T1, typename add_visited<std::pair<T1, T2>, Visited>::type> &&
          can_write_generic_v<
              T2, typename add_visited<std::pair<T1, T2>, Visited>::type>> {};

template <class... Ts, class Visited>
struct can_write_generic_impl<std::tuple<Ts...>, Visited>
    : std::bool_constant<
          (can_write_generic_v<
               Ts, typename add_visited<std::tuple<Ts...>, Visited>::type> &&
           ...)> {};

template <class... Ts, class Visited>
struct can_write_generic_impl<Tuple<Ts...>, Visited>
    : std::bool_constant<
          (can_write_generic_v<
               Ts, typename add_visited<Tuple<Ts...>, Visited>::type> &&
           ...)> {};

template <class... Ts, class Visited>
struct can_write_generic_impl<std::variant<Ts...>, Visited>
    : std::bool_constant<
          (can_write_generic_v<
               Ts, typename add_visited<std::variant<Ts...>, Visited>::type> &&
           ...)> {};

template <class... Ts, class Visited>
struct can_write_generic_impl<Variant<Ts...>, Visited>
    : std::bool_constant<
          (can_write_generic_v<
               Ts, typename add_visited<Variant<Ts...>, Visited>::type> &&
           ...)> {};

template <StringLiteral _discriminator, class... Ts, class Visited>
struct can_write_generic_impl<TaggedUnion<_discriminator, Ts...>, Visited>
    : std::bool_constant<
          (can_write_generic_v<
               Ts, typename add_visited<TaggedUnion<_discriminator, Ts...>,
                                        Visited>::type> &&
           ...)> {};

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L
template <class T, class E, class Visited>
struct can_write_generic_impl<std::expected<T, E>, Visited>
    : std::bool_constant<
          can_write_generic_v<
              T, typename add_visited<std::expected<T, E>, Visited>::type> &&
          can_write_generic_v<
              E, typename add_visited<std::expected<T, E>, Visited>::type>> {};
#endif

template <class T>
struct can_write_generic : std::bool_constant<can_write_generic_v<T>> {};

/// Satisfied when the generic writer can serialize `T`, i.e. whether a schema
/// `default` can be produced for it. Every type is writable, except those that
/// can be constructed from `ReflectionType`, but not converted back to it.
template <class T>
concept CanWriteGeneric = can_write_generic<std::remove_cvref_t<T>>::value;

template <class T>
struct is_transparent_default_wrapper : std::false_type {};

template <class T>
struct is_transparent_default_wrapper<DefaultVal<T>> : std::true_type {};

template <StringLiteral _name, class T>
struct is_transparent_default_wrapper<Rename<_name, T>> : std::true_type {};

template <StringLiteral _name, class T>
struct is_transparent_default_wrapper<Short<_name, T>> : std::true_type {};

template <class T>
struct is_transparent_default_wrapper<Positional<T>> : std::true_type {};

template <StringLiteral _desc, class T>
struct is_transparent_default_wrapper<Description<_desc, T>> : std::true_type {
};

template <StringLiteral _msg, StringLiteral _desc, class T>
struct is_transparent_default_wrapper<Deprecated<_msg, _desc, T>>
    : std::true_type {};

template <class T>
struct is_transparent_default_wrapper<Commented<T>> : std::true_type {};

template <class T>
struct is_transparent_default_wrapper<Attribute<T>> : std::true_type {};

/// Unwraps metadata/CLI wrappers before serializing a field's default value to
/// `rfl::Generic` so `to_generic` is only instantiated on the underlying value
/// type (never per-field `Description<StringLiteral<N>, T>`).
template <class T>
constexpr const auto& unwrap_default_value(const T& _val) noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (is_transparent_default_wrapper<U>::value) {
    return unwrap_default_value(_val.value());
  } else {
    return _val;
  }
}

}  // namespace internal
}  // namespace rfl

#endif  // RFL_INTERNAL_CAN_WRITE_GENERIC_HPP_
