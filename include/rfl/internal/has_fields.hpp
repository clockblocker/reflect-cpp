#ifndef RFL_INTERNAL_HASFIELDS_HPP_
#define RFL_INTERNAL_HASFIELDS_HPP_

#include <array>
#include <type_traits>
#include <utility>

#include "bind_to_tuple.hpp"
#include "is_field.hpp"
#include "is_flatten_field.hpp"
#include "is_named_tuple.hpp"

namespace rfl {
namespace internal {

struct FieldAnnotationFlags {
  bool some;
  bool all;
};

template <bool _some, bool _all>
struct FieldAnnotationResult {
  static constexpr bool some = _some;
  static constexpr bool all = _all;
};

template <class T>
struct HasFieldsDeref {
  using Type = std::remove_cvref_t<T>;
};

template <class T>
struct HasFieldsDeref<T*> : HasFieldsDeref<std::remove_cvref_t<T>> {};

template <class U>
struct HasFieldsForStruct;

template <class Member>
consteval FieldAnnotationFlags has_fields_member_flags() noexcept {
  using U = std::remove_cvref_t<Member>;
  if constexpr (is_flatten_field<U>::value) {
    using Inner =
        typename HasFieldsDeref<std::remove_cvref_t<typename U::Type>>::Type;
    return HasFieldsForStruct<Inner>::flags;
  } else {
    constexpr bool is_f = is_field<U>::value;
    return FieldAnnotationFlags{is_f, is_f};
  }
}

template <class... Fields>
consteval FieldAnnotationFlags has_fields_combine_flags() noexcept {
  if constexpr (sizeof...(Fields) == 0) {
    return FieldAnnotationFlags{false, true};
  } else if constexpr (!(false || ... ||
                         is_flatten_field<
                             std::remove_cvref_t<Fields>>::value)) {
    return FieldAnnotationFlags{
        (false || ... || is_field<std::remove_cvref_t<Fields>>::value),
        (true && ... && is_field<std::remove_cvref_t<Fields>>::value)};
  } else {
    constexpr std::array<FieldAnnotationFlags, sizeof...(Fields)> flags{
        has_fields_member_flags<Fields>()...};
    bool some = false;
    bool all = true;
    for (const auto& f : flags) {
      some = some || f.some;
      all = all && f.all;
    }
    return FieldAnnotationFlags{some, all};
  }
}

struct HasFieldsVisitor {
  template <class... Fields>
  constexpr auto operator()(Fields&...) const noexcept {
    constexpr auto flags = has_fields_combine_flags<Fields...>();
    return FieldAnnotationResult<flags.some, flags.all>{};
  }
};

template <class U>
struct HasFieldsForStruct {
  static constexpr FieldAnnotationFlags flags{false, false};
};

template <class... Fields>
struct HasFieldsForStruct<NamedTuple<Fields...>> {
  static constexpr FieldAnnotationFlags flags{sizeof...(Fields) > 0, true};
};

template <class U>
  requires(!is_named_tuple<U>::value && std::is_class_v<U>
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
           && std::is_aggregate_v<U>
#endif
           )
struct HasFieldsForStruct<U> {
  using Result = decltype(rfl::internal::apply_to_fields(std::declval<U&>(),
                                                         HasFieldsVisitor{}));
  static constexpr FieldAnnotationFlags flags{Result::some, Result::all};
};

template <class T>
constexpr bool has_fields() {
  if constexpr (is_named_tuple_v<T>) {
    return true;
  } else {
    using U = typename HasFieldsDeref<std::remove_cvref_t<T>>::Type;
    constexpr auto flags = HasFieldsForStruct<U>::flags;
    if constexpr (flags.some) {
      static_assert(
          flags.all,
          "If some of your fields are annotated using rfl::Field<...>, "
          "then you must annotate all of your fields. "
          "Also, you cannot combine annotated and "
          "unannotated fields using rfl::Flatten<...>.");
      return true;
    } else {
      return false;
    }
  }
}

}  // namespace internal
}  // namespace rfl

#endif
