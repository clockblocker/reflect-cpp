#ifndef RFL_INTERNAL_HASFROMREFLECTIONMETHOD_HPP_
#define RFL_INTERNAL_HASFROMREFLECTIONMETHOD_HPP_

#include <concepts>
#include <type_traits>
#include <utility>

#include "../Result.hpp"

namespace rfl::internal {

/// Satisfied by a type `T` providing `static T from_reflection(ReflectionType&&)`
/// or `static Result<T> from_reflection(ReflectionType&&)`.
template <class T>
concept HasFromReflectionMethod = requires(typename T::ReflectionType&& _r) {
  requires(std::same_as<std::remove_cvref_t<decltype(T::from_reflection(
                            std::move(_r)))>,
                        Result<T>> ||
           std::convertible_to<decltype(T::from_reflection(std::move(_r))), T>);
};

}  // namespace rfl::internal

#endif
