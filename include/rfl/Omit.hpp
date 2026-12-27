#ifndef RFL_OMIT_HPP_
#define RFL_OMIT_HPP_

#include <cstddef>
#include <type_traits>
#include <utility>

#include "Tuple.hpp"
#include "internal/StringLiteral.hpp"
#include "internal/dto_utils.hpp"

namespace rfl {

/// Removes one or more fields from a reflected struct, `rfl::NamedTuple`, or
/// `rfl::Readonly<T>`, producing a new `rfl::NamedTuple` preserving the source
/// field order.
///
/// Compile-time checks:
/// - Fails with a clear `static_assert` if any name in `_names...` does not
///   exist on `T`.
/// - Fails with a clear `static_assert` if `_names...` contains duplicates.
/// - Honors `rfl::Rename` and `rfl::Metadata<T>` wire renames.
template <class T, internal::StringLiteral... _names>
using Omit =
    typename internal::dto_omit_impl<internal::dto_named_tuple_t<T>,
                                     _names...>::type;

/// Projects `_t` into `rfl::Omit<T, _names...>`, copying from lvalues and
/// moving from rvalues without touching omitted fields.
template <internal::StringLiteral... _names, class T>
auto omit(T&& _t) -> Omit<std::remove_cvref_t<T>, _names...> {
  using OmitImpl = internal::dto_omit_impl<
      internal::dto_named_tuple_t<std::remove_cvref_t<T>>, _names...>;
  using Result = typename OmitImpl::type;
  if constexpr (Result::size() == 0) {
    (void)_t;
    return Result{};
  } else {
    auto view = internal::dto_to_view(_t);
    using ViewT = decltype(view);
    return [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      auto extract_one = [&]<std::size_t _i>() {
        using TargetField =
            rfl::tuple_element_t<static_cast<int>(_i), typename Result::Fields>;
        constexpr std::size_t kSrcIdx = OmitImpl::kPlan.kept_indices[_i];
        constexpr bool kCanMove =
            internal::dto_field_can_move_v<T&&, ViewT, kSrcIdx>;
        return internal::dto_extract_field_at<TargetField, kCanMove, kSrcIdx>(
            view);
      };
      return Result(extract_one.template operator()<_is>()...);
    }(std::make_index_sequence<Result::size()>{});
  }
}

/// Returns a zero-copy pointer view of `_t` excluding `_names...`
/// (preserving `const` qualification when `_t` is `const` or `rfl::Readonly`).
template <internal::StringLiteral... _names, class T>
  requires(!std::is_pointer_v<std::remove_cvref_t<T>>)
auto omit_view(T& _t) {
  auto view = internal::dto_to_view(_t);
  return internal::dto_omit_view_from_view<decltype(view), _names...>(view);
}

template <internal::StringLiteral... _names, class T>
auto omit_view(T* _t) {
  auto view = internal::dto_to_view(_t);
  return internal::dto_omit_view_from_view<decltype(view), _names...>(view);
}

template <internal::StringLiteral... _names, class T>
  requires(!std::is_pointer_v<std::remove_cvref_t<T>>)
void omit_view(const T&&) = delete;

}  // namespace rfl

#endif  // RFL_OMIT_HPP_
