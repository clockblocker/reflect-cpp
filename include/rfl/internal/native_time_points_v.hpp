#ifndef RFL_INTERNAL_NATIVETIMEPOINTS_V_HPP_
#define RFL_INTERNAL_NATIVETIMEPOINTS_V_HPP_

#include <type_traits>

#include "../NativeTimePoints.hpp"
#include "../Processors.hpp"

namespace rfl::internal {

template <class T>
struct native_time_points : std::false_type {};

template <>
struct native_time_points<NativeTimePoints> : std::true_type {};

template <class Head, class... Tail>
struct native_time_points<Processors<Head, Tail...>> {
  static constexpr bool value =
      (native_time_points<Head>::value || ... ||
       native_time_points<Tail>::value);
};

template <class T>
constexpr bool native_time_points_v =
    native_time_points<std::remove_cvref_t<std::remove_pointer_t<T>>>::value;

}  // namespace rfl::internal

#endif
