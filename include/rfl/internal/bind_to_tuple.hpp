#ifndef RFL_INTERNAL_BIND_TO_TUPLE_HPP_
#define RFL_INTERNAL_BIND_TO_TUPLE_HPP_

#include <type_traits>
#include <utility>

#ifndef REFLECTCPP_USE_CPP26_REFLECTION
#include "cpp20/bind_to_tuple.hpp"
#else
#include "cpp26/bind_to_tuple.hpp"
#endif

namespace rfl::internal {

template <class T, class F>
constexpr decltype(auto) apply_to_fields(T& _t, F&& _f) {
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  return cpp20::apply_to_fields(_t, std::forward<F>(_f));
#else
  return cpp26::apply_to_fields(_t, std::forward<F>(_f));
#endif
}

template <class... Fields>
struct MemberTypeList {};

struct MemberTypeListVisitor {
  template <class... Fields>
  constexpr auto operator()(Fields&...) const noexcept
      -> MemberTypeList<Fields...> {
    return {};
  }
};

/// Single shared field-type-list extraction per aggregate type `T` (preserving
/// cv-qualifiers on `T` and its members), avoiding redundant `apply_to_fields`
/// instantiations across `HasDefaultVal`, `DirectFieldNames`, and
/// `JsonVmStructParser`.
template <class T>
using member_type_list_t = decltype(rfl::internal::apply_to_fields(
    std::declval<std::remove_reference_t<T>&>(), MemberTypeListVisitor{}));

template <class T>
auto bind_to_tuple(T& _t) {
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  return cpp20::bind_to_tuple(_t);
#else
  return cpp26::bind_to_tuple(_t);
#endif
}

template <class T, typename F>
auto bind_to_tuple(T& _t, const F& _f) {
  auto view = bind_to_tuple(_t);
  using ViewTuple = std::remove_cvref_t<decltype(view)>;
  return [&]<std::size_t... _is>(std::index_sequence<_is...>) {
    if constexpr (sizeof...(_is) == 0) {
      static_cast<void>(_f);
      return rfl::Tuple<>();
    } else if constexpr (tuple::is_rfl_tuple_v<ViewTuple>) {
      auto* const data = tuple::StorageAccess<ViewTuple>::data(view);
      constexpr auto& pos = tuple::StorageAccess<ViewTuple>::positions;
      return rfl::make_tuple(
          _f(tuple::element_at<rfl::tuple_element_t<_is, ViewTuple>>(
              data, pos[_is]))...);
    } else {
      return rfl::make_tuple(_f(rfl::get<_is>(view))...);
    }
  }(std::make_index_sequence<rfl::tuple_size_v<ViewTuple>>());
}

}  // namespace rfl::internal

#endif
