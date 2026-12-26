#ifndef RFL_PARSING_IS_REQUIRED_HPP_
#define RFL_PARSING_IS_REQUIRED_HPP_

#include <memory>
#include <optional>
#include <type_traits>

#include "../Generic.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/unwrap_field.hpp"
#include "is_map_like.hpp"
#include "is_vector_like.hpp"

namespace rfl {
namespace parsing {

/**
 * @brief Trait to check if a type is never required.
 *
 * @tparam T The type to check.
 */
template <class T>
class is_never_required;

template <class T>
class is_never_required : public std::false_type {};

template <class T>
class is_never_required<std::optional<T>> : public std::true_type {};

template <class T>
class is_never_required<std::shared_ptr<T>> : public std::true_type {};

template <class T>
class is_never_required<std::unique_ptr<T>> : public std::true_type {};

template <class T>
constexpr bool is_never_required_v = is_never_required<T>::value;

/**
 * @brief Checks if a field of type T is required.
 *
 * @tparam T The type of the field.
 * @tparam _ignore_empty_containers Whether to ignore empty containers.
 * @return True if the field is required, false otherwise.
 */
template <class T, bool _ignore_empty_containers>
consteval bool is_required() {
  using Unwrap =
      internal::UnwrapField<std::remove_cvref_t<std::remove_pointer_t<T>>>;
  if constexpr (Unwrap::skip_read) {
    return false;
  } else if constexpr (Unwrap::presence == internal::PresenceMode::omittable) {
    return false;
  } else if constexpr (Unwrap::presence == internal::PresenceMode::present) {
    return true;
  } else {
    using Unwrapped = typename Unwrap::Inner;
    if constexpr (internal::has_reflection_type_v<Unwrapped> &&
                  !std::is_same_v<Unwrapped, rfl::Generic>) {
      return is_required<typename Unwrapped::ReflectionType,
                         _ignore_empty_containers>();
    } else {
      return !(is_never_required_v<Unwrapped> ||
               (_ignore_empty_containers &&
                (is_vector_like_v<Unwrapped> || is_map_like_v<Unwrapped>)));
    }
  }
}

}  // namespace parsing
}  // namespace rfl

#endif
