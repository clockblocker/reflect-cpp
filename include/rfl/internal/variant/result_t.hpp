#ifndef RFL_INTERNAL_VARIANT_RESULT_T_HPP_
#define RFL_INTERNAL_VARIANT_RESULT_T_HPP_

#include <type_traits>
#include <utility>

#include "../nth_element_t.hpp"

namespace rfl::internal::variant {

template <class F, class FirstAltRef>
using visit_result_t =
    std::remove_cv_t<decltype(std::declval<F>()(std::declval<FirstAltRef>()))>;

template <class F, class... AltRefs>
concept visit_void_invocable = requires(F&& _f) {
  ((void)std::forward<F>(_f)(std::declval<AltRefs>()), ...);
};

template <class ResultType, class F, class... AltRefs>
concept visit_nonvoid_invocable =
    requires(F&& _f, void (*_sink)(ResultType)) {
      (_sink(std::forward<F>(_f)(std::declval<AltRefs>())), ...);
    };

template <class ResultType, class F, class... AltRefs>
concept visit_branches_invocable =
    (std::is_void_v<ResultType> && visit_void_invocable<F, AltRefs...>) ||
    (!std::is_void_v<ResultType> &&
     visit_nonvoid_invocable<ResultType, F, AltRefs...>);

template <class F, class FirstAltRef, class... AltRefs>
concept visit_refs_invocable =
    requires { typename visit_result_t<F, FirstAltRef>; } &&
    visit_branches_invocable<visit_result_t<F, FirstAltRef>, F, AltRefs...>;

template <class F, class... AlternativeTypes>
concept visit_invocable =
    visit_refs_invocable<F, internal::nth_element_t<0, AlternativeTypes...>&,
                         AlternativeTypes&...>;

template <class F, class... AlternativeTypes>
concept visit_const_invocable =
    visit_invocable<F, AlternativeTypes...> ||
    visit_refs_invocable<
        F, const internal::nth_element_t<0, AlternativeTypes...>&,
        const AlternativeTypes&...>;

template <class F, class... AlternativeTypes>
using result_t = std::remove_cv_t<decltype(
    std::declval<std::remove_cvref_t<F>>()(
        std::declval<internal::nth_element_t<0, AlternativeTypes...>&>()))>;

}  // namespace rfl::internal::variant

#endif
