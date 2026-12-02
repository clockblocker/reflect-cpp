#ifndef RFL_INTERNAL_FIELD_ALIASES_HPP_
#define RFL_INTERNAL_FIELD_ALIASES_HPP_

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "StringLiteral.hpp"

namespace rfl {

enum class Copyability;

template <internal::StringLiteral _name, class T>
struct Alias;

template <internal::StringLiteral _name, class T>
struct Rename;

template <internal::StringLiteral _description, class T>
struct Description;

template <internal::StringLiteral _deprecation_message,
          internal::StringLiteral _description, class T>
struct Deprecated;

template <class T>
struct DefaultVal;

template <internal::StringLiteral _name, class T>
struct Short;

template <class T>
struct Positional;

template <class T>
struct Attribute;

template <class T>
struct Commented;

template <class T, Copyability C>
class Box;

template <class T>
class Ref;

template <class T>
class Nullable;

template <class T>
class TriState;

namespace internal {

template <class T, bool _skip_serialization, bool _skip_deserialization>
class Skip;

/// Compile-time list of read-only alias names declared on a field.
template <StringLiteral... _names>
struct AliasList {
  static constexpr size_t size = sizeof...(_names);

  static constexpr std::array<std::string_view, sizeof...(_names)>
  to_array() noexcept {
    return {_names.string_view()...};
  }

  static constexpr bool contains(std::string_view _name) noexcept {
    return ((_name == _names.string_view()) || ...);
  }
};

template <StringLiteral _head, class List>
struct prepend_alias;

template <StringLiteral _head, StringLiteral... _tail>
struct prepend_alias<_head, AliasList<_tail...>> {
  using type = AliasList<_head, _tail...>;
};

/// Collects all rfl::Alias names declared on a field type, unwrapping through
/// transparent field wrappers (Alias, Rename, Description, Deprecated,
/// DefaultVal, Short, Positional, std::optional, Nullable, TriState, Skip,
/// Attribute, Commented, Validator, Box, Ref, std::unique_ptr, std::shared_ptr,
/// and raw pointers).
template <class T>
struct field_aliases_impl {
  using type = AliasList<>;
};

template <class T>
using field_aliases_t = typename field_aliases_impl<
    std::remove_cvref_t<std::remove_pointer_t<T>>>::type;

template <class T>
struct field_aliases_impl<T*> {
  using type = field_aliases_t<T>;
};

template <StringLiteral _name, class T>
struct field_aliases_impl<Alias<_name, T>> {
  using type = typename prepend_alias<_name, field_aliases_t<T>>::type;
};

template <StringLiteral _name, class T>
struct field_aliases_impl<Rename<_name, T>> {
  using type = field_aliases_t<T>;
};

template <StringLiteral _desc, class T>
struct field_aliases_impl<Description<_desc, T>> {
  using type = field_aliases_t<T>;
};

template <StringLiteral _msg, StringLiteral _desc, class T>
struct field_aliases_impl<Deprecated<_msg, _desc, T>> {
  using type = field_aliases_t<T>;
};

template <class T>
struct field_aliases_impl<DefaultVal<T>> {
  using type = field_aliases_t<T>;
};

template <StringLiteral _name, class T>
struct field_aliases_impl<Short<_name, T>> {
  using type = field_aliases_t<T>;
};

template <class T>
struct field_aliases_impl<Positional<T>> {
  using type = field_aliases_t<T>;
};

template <class T>
struct field_aliases_impl<std::optional<T>> {
  using type = field_aliases_t<T>;
};

template <class T>
struct field_aliases_impl<Nullable<T>> {
  using type = field_aliases_t<T>;
};

template <class T>
struct field_aliases_impl<TriState<T>> {
  using type = field_aliases_t<T>;
};

template <class T, bool _skip_serialization, bool _skip_deserialization>
struct field_aliases_impl<Skip<T, _skip_serialization, _skip_deserialization>> {
  using type = field_aliases_t<T>;
};

template <class T>
struct field_aliases_impl<Attribute<T>> {
  using type = field_aliases_t<T>;
};

template <class T>
struct field_aliases_impl<Commented<T>> {
  using type = field_aliases_t<T>;
};

template <class T>
  requires requires {
    typename T::ReflectionType;
    typename T::ValidationType;
  }
struct field_aliases_impl<T> {
  using type = field_aliases_t<typename T::ReflectionType>;
};

template <class T, Copyability C>
struct field_aliases_impl<Box<T, C>> {
  using type = field_aliases_t<T>;
};

template <class T>
struct field_aliases_impl<Ref<T>> {
  using type = field_aliases_t<T>;
};

template <class T, class D>
struct field_aliases_impl<std::unique_ptr<T, D>> {
  using type = field_aliases_t<T>;
};

template <class T>
struct field_aliases_impl<std::shared_ptr<T>> {
  using type = field_aliases_t<T>;
};

/// Returns the total number of rfl::Alias names declared across all fields.
template <class Fields>
consteval size_t total_field_aliases() {
  constexpr size_t N = rfl::tuple_size_v<Fields>;
  return []<size_t... Is>(std::index_sequence<Is...>) {
    return (size_t{0} + ... +
            field_aliases_t<typename std::remove_cvref_t<
                rfl::tuple_element_t<Is, Fields>>::Type>::size);
  }(std::make_index_sequence<N>());
}

/// Returns true if any field in Fields declares at least one rfl::Alias.
template <class Fields>
consteval bool has_any_aliases() {
  return total_field_aliases<Fields>() > 0;
}

}  // namespace internal
}  // namespace rfl

#endif  // RFL_INTERNAL_FIELD_ALIASES_HPP_
