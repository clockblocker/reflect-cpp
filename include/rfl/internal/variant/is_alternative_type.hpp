#ifndef RFL_INTERNAL_VARIANT_IS_ALTERNATIVE_TYPE_HPP_
#define RFL_INTERNAL_VARIANT_IS_ALTERNATIVE_TYPE_HPP_

#include <type_traits>

namespace rfl::internal::variant {

template <class T, class... AlternativeTypes>
inline constexpr bool is_alternative_type_v =
    (std::is_same_v<std::remove_cvref_t<T>,
                    std::remove_cvref_t<AlternativeTypes>> ||
     ...);

template <class T, class... AlternativeTypes>
static constexpr bool is_alternative_type() noexcept {
  return is_alternative_type_v<T, AlternativeTypes...>;
}

}  // namespace rfl::internal::variant

#endif
