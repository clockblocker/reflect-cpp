#ifndef RFL_INTERNAL_BOOL_CONV_GUARD_HPP_
#define RFL_INTERNAL_BOOL_CONV_GUARD_HPP_

#include <cstddef>
#include <optional>
#include <type_traits>
#include <utility>

#include "unwrap_field.hpp"

namespace rfl {

struct omitted_t;

template <class T>
class Omittable;

template <class T>
struct Present;

namespace internal {

namespace bool_guard_detail {

template <class A, class B>
struct ConvPair {};

template <class T>
struct is_std_optional : std::false_type {};

template <class T>
struct is_std_optional<std::optional<T>> : std::true_type {
  using Inner = T;
};

template <class T>
struct is_presence_wrapper : std::false_type {};

template <class T>
struct is_presence_wrapper<Omittable<T>> : std::true_type {
  using Inner = T;
};

template <class T>
struct is_presence_wrapper<Present<T>> : std::true_type {
  using Inner = T;
};

template <class SrcRef, class Inner>
struct like_ref {
  using NoRef = std::remove_reference_t<SrcRef>;
  using Qual = std::conditional_t<std::is_const_v<NoRef>, const Inner, Inner>;
  using type = std::conditional_t<std::is_lvalue_reference_v<SrcRef>, Qual&,
                                  Qual&&>;
};

template <class SrcRef, class Inner>
using like_ref_t = typename like_ref<SrcRef, Inner>::type;

template <class T, class... Seen>
consteval bool has_bool_leaf_impl() noexcept {
  using Raw = std::remove_cvref_t<T>;
  using U = std::remove_cvref_t<typename UnwrapField<Raw>::ValueType>;
  if constexpr ((std::is_same_v<U, Seen> || ...)) {
    return false;
  } else if constexpr (std::is_same_v<U, bool>) {
    return true;
  } else if constexpr (is_std_optional<U>::value) {
    return has_bool_leaf_impl<typename is_std_optional<U>::Inner, U, Seen...>();
  } else if constexpr (is_presence_wrapper<U>::value) {
    return has_bool_leaf_impl<typename is_presence_wrapper<U>::Inner, U,
                              Seen...>();
  } else if constexpr (is_validator_extension<U>::value) {
    return has_bool_leaf_impl<typename U::ReflectionType, U, Seen...>();
  } else {
    return false;
  }
}

template <class TargetVal, class SrcRef, class... Seen>
consteval bool is_forbidden_bool_conv_impl() noexcept {
  if constexpr (!has_bool_leaf_impl<TargetVal>()) {
    return false;
  } else {
    using CleanTarget = std::remove_cvref_t<TargetVal>;
    using CleanSrc = std::remove_cvref_t<SrcRef>;
    using DecayedSrc = std::decay_t<SrcRef>;
    using State = ConvPair<CleanTarget, CleanSrc>;
    if constexpr ((std::is_same_v<State, Seen> || ...)) {
      return false;
    } else if constexpr (std::is_pointer_v<DecayedSrc> ||
                         std::is_member_pointer_v<DecayedSrc> ||
                         std::is_null_pointer_v<DecayedSrc>) {
      return true;
    } else if constexpr (std::is_same_v<CleanSrc, CleanTarget> ||
                         std::is_same_v<CleanSrc, bool> ||
                         std::is_same_v<CleanSrc, omitted_t> ||
                         std::is_same_v<CleanSrc, std::nullopt_t>) {
      return false;
    } else if constexpr (is_passthrough_or_commented_wrapper<CleanSrc>() &&
                         requires { typename CleanSrc::Type; }) {
      using SrcInner = typename CleanSrc::Type;
      using ForwardedInner = like_ref_t<SrcRef, SrcInner>;
      if constexpr (is_forbidden_bool_conv_impl<CleanTarget, ForwardedInner,
                                                State, Seen...>()) {
        return true;
      } else if constexpr (!std::is_lvalue_reference_v<SrcRef> &&
                           !std::is_same_v<ForwardedInner, const SrcInner&>) {
        return is_forbidden_bool_conv_impl<CleanTarget, const SrcInner&, State,
                                           Seen...>();
      } else {
        return false;
      }
    } else if constexpr (is_std_optional<CleanTarget>::value &&
                         is_std_optional<CleanSrc>::value) {
      return is_forbidden_bool_conv_impl<
          typename is_std_optional<CleanTarget>::Inner,
          like_ref_t<SrcRef, typename is_std_optional<CleanSrc>::Inner>, State,
          Seen...>();
    } else if constexpr (is_presence_wrapper<CleanTarget>::value) {
      return is_forbidden_bool_conv_impl<
          typename is_presence_wrapper<CleanTarget>::Inner, SrcRef, State,
          Seen...>();
    } else if constexpr (is_validator_extension<CleanTarget>::value) {
      return is_forbidden_bool_conv_impl<typename CleanTarget::ReflectionType,
                                         SrcRef, State, Seen...>();
    } else if constexpr (is_passthrough_or_commented_wrapper<CleanTarget>() &&
                         requires { typename CleanTarget::Type; }) {
      return is_forbidden_bool_conv_impl<typename CleanTarget::Type, SrcRef,
                                         State, Seen...>();
    } else if constexpr (!std::is_convertible_v<SrcRef, bool> &&
                         std::is_constructible_v<bool, SrcRef>) {
      return !std::is_convertible_v<SrcRef, CleanTarget>;
    } else {
      return false;
    }
  }
}

template <class TargetVal>
consteval bool is_forbidden_bool_emplace_impl() noexcept {
  return false;
}

template <class TargetVal, class Only>
consteval bool is_forbidden_bool_emplace_impl() noexcept {
  return is_forbidden_bool_conv_impl<TargetVal, Only>();
}

template <class TargetVal, class First, class Second, class... Rest>
consteval bool is_forbidden_bool_emplace_impl() noexcept {
  if constexpr (!has_bool_leaf_impl<TargetVal>()) {
    return false;
  } else {
    using CleanTarget = std::remove_cvref_t<TargetVal>;
    using CleanFirst = std::remove_cvref_t<First>;
    if constexpr (std::is_same_v<CleanFirst, std::in_place_t>) {
      if constexpr (is_std_optional<CleanTarget>::value) {
        return is_forbidden_bool_emplace_impl<
            typename is_std_optional<CleanTarget>::Inner, Second, Rest...>();
      } else if constexpr (is_presence_wrapper<CleanTarget>::value) {
        return is_forbidden_bool_emplace_impl<
            typename is_presence_wrapper<CleanTarget>::Inner, Second,
            Rest...>();
      } else if constexpr (is_passthrough_or_commented_wrapper<CleanTarget>() &&
                           requires { typename CleanTarget::Type; }) {
        return is_forbidden_bool_emplace_impl<typename CleanTarget::Type,
                                              Second, Rest...>();
      } else {
        return false;
      }
    } else if constexpr (is_commented_wrapper_v<CleanTarget> &&
                         requires { typename CleanTarget::Type; }) {
      return is_forbidden_bool_conv_impl<typename CleanTarget::Type, First>();
    } else {
      return false;
    }
  }
}

}  // namespace bool_guard_detail

template <class T>
inline constexpr bool is_std_optional_v =
    bool_guard_detail::is_std_optional<std::remove_cvref_t<T>>::value;

template <class T>
inline constexpr bool has_bool_leaf_v =
    bool_guard_detail::has_bool_leaf_impl<T>();

template <class TargetVal, class SrcRef>
inline constexpr bool is_forbidden_bool_conv_v =
    bool_guard_detail::is_forbidden_bool_conv_impl<TargetVal, SrcRef>();

template <class TargetVal, class... Args>
inline constexpr bool is_forbidden_bool_emplace_v =
    bool_guard_detail::is_forbidden_bool_emplace_impl<TargetVal, Args...>();

}  // namespace internal
}  // namespace rfl

#endif  // RFL_INTERNAL_BOOL_CONV_GUARD_HPP_
