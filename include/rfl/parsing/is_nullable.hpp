#ifndef RFL_PARSING_IS_NULLABLE_HPP_
#define RFL_PARSING_IS_NULLABLE_HPP_

#include <memory>
#include <optional>
#include <type_traits>
#include <variant>

#if __has_include(<expected>)
#include <expected>
#endif

#include "../common.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/has_reflector.hpp"

namespace rfl {

template <internal::StringLiteral _name, class T>
struct Alias;

enum class Copyability;

template <class T, Copyability C>
class Box;

template <class T>
struct Commented;

template <class T>
struct DefaultVal;

class RFL_API Generic;

template <class T>
class Nullable;

template <class T>
struct Positional;

template <class T>
class Ref;

template <internal::StringLiteral _name, class T>
struct Rename;

template <internal::StringLiteral _name, class T>
struct Short;

template <class T>
class TriState;

template <class... AlternativeTypes>
class Variant;

namespace internal {

template <class T, bool _skip_serialization, bool _skip_deserialization>
class Skip;

namespace cpp20 {

template <class T>
class Result;

}  // namespace cpp20
}  // namespace internal
}  // namespace rfl

namespace rfl::parsing {

template <class T, class... Seen>
consteval bool is_nullable();

}  // namespace rfl::parsing

namespace rfl::internal {

template <class T>
struct is_nullable_optional : std::false_type {};

template <class T>
struct is_nullable_optional<std::optional<T>> : std::true_type {};

template <class T>
struct is_nullable_optional<Nullable<T>> : std::true_type {};

template <class T>
struct is_nullable_optional<TriState<T>> : std::true_type {};

template <class T>
struct is_nullable_unique_ptr : std::false_type {};

template <class T, class D>
struct is_nullable_unique_ptr<std::unique_ptr<T, D>> : std::true_type {};

template <class T>
struct is_nullable_shared_ptr : std::false_type {};

template <class T>
struct is_nullable_shared_ptr<std::shared_ptr<T>> : std::true_type {};

template <class T>
struct is_nullable_box : std::false_type {};

template <class T, Copyability C>
struct is_nullable_box<Box<T, C>> : std::true_type {
  using element_type = T;
};

template <class T>
struct is_nullable_ref : std::false_type {};

template <class T>
struct is_nullable_ref<Ref<T>> : std::true_type {
  using element_type = T;
};

template <class T>
struct is_nullable_commented : std::false_type {};

template <class T>
struct is_nullable_commented<Commented<T>> : std::true_type {
  using element_type = T;
};

template <class T>
struct is_nullable_default_val : std::false_type {};

template <class T>
struct is_nullable_default_val<DefaultVal<T>> : std::true_type {
  using element_type = T;
};

template <class T>
struct is_nullable_alias : std::false_type {};

template <internal::StringLiteral _name, class T>
struct is_nullable_alias<Alias<_name, T>> : std::true_type {
  using element_type = T;
};

template <class T>
struct is_nullable_rename : std::false_type {};

template <StringLiteral _name, class T>
struct is_nullable_rename<Rename<_name, T>> : std::true_type {
  using element_type = T;
};

template <class T>
struct is_nullable_short : std::false_type {};

template <StringLiteral _name, class T>
struct is_nullable_short<Short<_name, T>> : std::true_type {
  using element_type = T;
};

template <class T>
struct is_nullable_positional : std::false_type {};

template <class T>
struct is_nullable_positional<Positional<T>> : std::true_type {
  using element_type = T;
};

template <class T>
struct is_nullable_skip : std::false_type {};

template <class T, bool _skip_ser, bool _skip_deser>
struct is_nullable_skip<Skip<T, _skip_ser, _skip_deser>> : std::true_type {
  using element_type = T;
  static constexpr bool skip_deserialization = _skip_deser;
};

template <class T>
struct is_nullable_variant : std::false_type {};

template <class... Ts>
struct is_nullable_variant<std::variant<Ts...>> : std::true_type {};

template <class T>
struct is_nullable_rfl_variant : std::false_type {};

template <class... Ts>
struct is_nullable_rfl_variant<Variant<Ts...>> : std::true_type {};

template <class T, class... Seen>
struct has_nullable_alternative : std::false_type {};

template <class... Ts, class... Seen>
struct has_nullable_alternative<std::variant<Ts...>, Seen...>
    : std::bool_constant<(parsing::is_nullable<Ts, Seen...>() || ...)> {};

template <class... Ts, class... Seen>
struct has_nullable_alternative<Variant<Ts...>, Seen...>
    : std::bool_constant<(parsing::is_nullable<Ts, Seen...>() || ...)> {};

template <class T>
struct is_nullable_cpp20_result : std::false_type {};

template <class T>
struct is_nullable_cpp20_result<cpp20::Result<T>> : std::true_type {
  using value_type = T;
};

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L
template <class T>
struct is_nullable_expected : std::false_type {};

template <class T, class E>
struct is_nullable_expected<std::expected<T, E>> : std::true_type {
  using value_type = T;
};
#endif

}  // namespace rfl::internal

namespace rfl::parsing {

/// Checks whether a type natively represents null as a valid value
/// (such as std::optional, std::unique_ptr, std::shared_ptr, raw pointers,
/// rfl::Generic, variants/Result/expected containing a nullable value, or
/// transparent wrappers around them).
template <class T, class... Seen>
consteval bool is_nullable() {
  using U = std::remove_cvref_t<T>;
  if constexpr ((std::is_same_v<U, Seen> || ...)) {
    return false;
  } else if constexpr (internal::is_nullable_optional<U>::value ||
                       internal::is_nullable_unique_ptr<U>::value ||
                       internal::is_nullable_shared_ptr<U>::value ||
                       std::is_pointer_v<U> || std::is_same_v<U, Generic>) {
    return true;
  } else if constexpr (internal::is_nullable_variant<U>::value ||
                       internal::is_nullable_rfl_variant<U>::value) {
    return internal::has_nullable_alternative<U, U, Seen...>::value;
  } else if constexpr (internal::is_nullable_alias<U>::value) {
    return is_nullable<typename internal::is_nullable_alias<U>::element_type, U,
                       Seen...>();
  } else if constexpr (internal::is_nullable_rename<U>::value) {
    return is_nullable<typename internal::is_nullable_rename<U>::element_type,
                       U, Seen...>();
  } else if constexpr (internal::is_nullable_short<U>::value) {
    return is_nullable<typename internal::is_nullable_short<U>::element_type, U,
                       Seen...>();
  } else if constexpr (internal::is_nullable_positional<U>::value) {
    return is_nullable<
        typename internal::is_nullable_positional<U>::element_type, U,
        Seen...>();
  } else if constexpr (internal::is_nullable_default_val<U>::value) {
    return is_nullable<
        typename internal::is_nullable_default_val<U>::element_type, U,
        Seen...>();
  } else if constexpr (internal::is_nullable_commented<U>::value) {
    return is_nullable<
        typename internal::is_nullable_commented<U>::element_type, U,
        Seen...>();
  } else if constexpr (internal::is_nullable_box<U>::value) {
    return is_nullable<typename internal::is_nullable_box<U>::element_type, U,
                       Seen...>();
  } else if constexpr (internal::is_nullable_ref<U>::value) {
    return is_nullable<typename internal::is_nullable_ref<U>::element_type, U,
                       Seen...>();
  } else if constexpr (internal::is_nullable_skip<U>::value) {
    if constexpr (internal::is_nullable_skip<U>::skip_deserialization) {
      return false;
    } else {
      return is_nullable<typename internal::is_nullable_skip<U>::element_type,
                         U, Seen...>();
    }
  } else if constexpr (internal::is_nullable_cpp20_result<U>::value) {
    return is_nullable<
        typename internal::is_nullable_cpp20_result<U>::value_type, U,
        Seen...>();
#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L
  } else if constexpr (internal::is_nullable_expected<U>::value) {
    return is_nullable<typename internal::is_nullable_expected<U>::value_type,
                       U, Seen...>();
#endif
  } else if constexpr (internal::has_reflection_type_v<U>) {
    return is_nullable<typename U::ReflectionType, U, Seen...>();
  } else if constexpr (internal::has_read_reflector<U>) {
    return is_nullable<typename Reflector<U>::ReflType, U, Seen...>();
  } else {
    return false;
  }
}

template <class T>
constexpr bool is_nullable_v = is_nullable<T>();

}  // namespace rfl::parsing

#endif
