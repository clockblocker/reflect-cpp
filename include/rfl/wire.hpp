#ifndef RFL_WIRE_HPP_
#define RFL_WIRE_HPP_

#include <cstddef>
#include <string_view>
#include <type_traits>

#include "internal/default_if_missing_v.hpp"
#include "internal/has_reflector.hpp"
#include "internal/is_default_val_v.hpp"
#include "internal/is_extra_fields.hpp"
#include "internal/is_skip.hpp"
#include "internal/no_field_names_v.hpp"
#include "internal/no_optionals_v.hpp"
#include "internal/processed_t.hpp"
#include "parsing/is_required.hpp"

namespace rfl::wire {

/// Specialize for a processed name when an aggregate member must always
/// retain its initializer, even if a key is supplied.
template <class T, internal::StringLiteral Name>
inline constexpr bool skip_input = false;

enum class Direction { input, output };

/// One edge, deliberately lazy so recursive declarations terminate. A converter
/// with an explicitly declared signature need not be defined for discovery.
template <class T, Direction D>
consteval auto representation() {
  using U = std::remove_cvref_t<T>;
  if constexpr ((D == Direction::input && internal::has_read_reflector<U>) ||
                (D == Direction::output && internal::has_write_reflector<U>)) {
    return std::type_identity<typename Reflector<U>::ReflType>{};
  } else if constexpr (internal::is_rename_v<U> || internal::is_skip_v<U> ||
                       internal::is_default_val_v<U>) {
    return std::type_identity<typename U::Type>{};
  } else if constexpr (internal::has_reflection_type_v<U>) {
    return std::type_identity<typename U::ReflectionType>{};
  } else {
    return std::type_identity<U>{};
  }
}

template <class T, Direction D>
using representation_t = typename decltype(representation<T, D>())::type;

/// Facts about a processed field. Required presence and explicit null are
/// independent. A default is a declaration, never an evaluated initializer.
template <class T, class P, bool All = internal::no_optionals_v<P>,
          bool IgnoreEmpty = false>
struct Rules {
  using U = std::remove_cvref_t<T>;
  static constexpr bool extra = internal::is_extra_fields_v<U>;
  static constexpr bool defaulted =
      internal::is_default_val_v<U> || internal::default_if_missing_v<P>;
  static constexpr bool skip_read = [] {
    if constexpr (internal::is_skip_v<U>)
      return U::skip_deserialization_;
    else
      return false;
  }();
  static constexpr bool skip_write = [] {
    if constexpr (internal::is_skip_v<U>)
      return U::skip_serialization_;
    else
      return false;
  }();
  static constexpr bool nullable =
      !parsing::is_required<representation_t<U, Direction::input>, false>();
  static constexpr bool required =
      !extra && !defaulted && !skip_read &&
      (All || parsing::is_required<U, IgnoreEmpty>());
  static constexpr bool omit_empty =
      !All && !parsing::is_required<U, IgnoreEmpty>();
};

template <class T, class... Ps>
struct Record {
  using Pack = Processors<Ps...>;
  using Fields = typename internal::processed_t<T, Pack>::Fields;
  static constexpr size_t size = rfl::tuple_size_v<Fields>;
  static constexpr bool positional = internal::no_field_names_v<Pack>;
  template <size_t I>
  struct Field : Rules<typename tuple_element_t<I, Fields>::Type, Pack> {
    using Type = typename tuple_element_t<I, Fields>::Type;
    static constexpr std::string_view name = tuple_element_t<I, Fields>::name();
    static constexpr size_t index = I;
    using Base = Rules<Type, Pack>;
    static constexpr bool skip_read =
        Base::skip_read || skip_input<T, tuple_element_t<I, Fields>::name_>;
    static constexpr bool required = Base::required && !skip_read;
    template <Direction D>
    using Representation = representation_t<Type, D>;
  };
};

}  // namespace rfl::wire
#endif
