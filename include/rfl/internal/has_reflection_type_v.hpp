#ifndef RFL_HASREFLECTIONTYPEV_HPP_
#define RFL_HASREFLECTIONTYPEV_HPP_

#include <concepts>
#include <type_traits>

namespace rfl::internal {

template <class T>
struct ReflectionTypeWrapper {};

template <typename T>
constexpr bool has_reflection_type_v = requires() {
  // GCC can find the injected class name of a nested struct named
  // ReflectionType. A representation must advance to a different type.
  requires(!std::same_as<std::remove_cvref_t<T>,
                         std::remove_cvref_t<typename T::ReflectionType>>);
  {
    ReflectionTypeWrapper<typename T::ReflectionType>{}
  } -> std::same_as<ReflectionTypeWrapper<typename T::ReflectionType>>;
};

}  // namespace rfl::internal

#endif  // RFL_HASNAMEDTUPLETYPEV_HPP_
