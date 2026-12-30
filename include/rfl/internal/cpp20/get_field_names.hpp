#ifndef RFL_INTERNAL_CPP20_GETFIELDNAMES_HPP_
#define RFL_INTERNAL_CPP20_GETFIELDNAMES_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

#include <cstddef>
#include <type_traits>
#include <utility>

#include "../../Literal.hpp"
#include "../StringLiteral.hpp"
#include "FieldNameCache.hpp"

#if __GNUC__
#ifndef __clang__
#pragma GCC system_header
#endif
#endif

namespace rfl::internal::cpp20 {

#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wundefined-var-template"
#pragma clang diagnostic ignored "-Wundefined-inline"
#pragma clang diagnostic ignored "-Wundefined-internal"
#endif

template <class T, std::size_t... _is>
#if defined(__GNUC__) && !defined(__clang__)
[[gnu::no_sanitize_undefined]]
#endif
consteval auto field_name_views_to_literal(std::index_sequence<_is...>) {
  constexpr auto& views = FieldNameCache<T>::views;
  return rfl::Literal<StringLiteral<views[_is].size() + 1>(views[_is])...>();
}

template <class T>
#if defined(__GNUC__) && !defined(__clang__)
[[gnu::no_sanitize_undefined]]
#endif
consteval auto get_field_names() {
  using Type = std::remove_cvref_t<T>;
  constexpr std::size_t kCount = FieldNameCache<Type>::views.size();
  if constexpr (kCount == 0) {
    return rfl::Literal<>();
  } else {
    return field_name_views_to_literal<Type>(
        std::make_index_sequence<kCount>());
  }
}

#ifdef __clang__
#pragma clang diagnostic pop
#endif

}  // namespace rfl::internal::cpp20

#endif
#endif
