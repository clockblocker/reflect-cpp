#ifndef RFL_INTERNAL_VARIANT_IS_ALTERNATIVE_TYPE_HPP_
#define RFL_INTERNAL_VARIANT_IS_ALTERNATIVE_TYPE_HPP_

#include "../element_index.hpp"

namespace rfl::internal::variant {

template <class T, class... AlternativeTypes>
static constexpr bool is_alternative_type() noexcept {
  return internal::is_type_in_pack_v<T, AlternativeTypes...>;
}

template <class T, class... AlternativeTypes>
constexpr bool is_alternative_type_v =
    internal::is_type_in_pack_v<T, AlternativeTypes...>;

}  // namespace rfl::internal::variant

#endif
