#ifndef RFL_INTERNAL_ENUMS_IS_FLAG_ENUM_HPP_
#define RFL_INTERNAL_ENUMS_IS_FLAG_ENUM_HPP_

#include <concepts>
#include <cstddef>
#include <type_traits>

namespace rfl::internal::enums {

// Checks if an enum is a flag enum (excluding std::byte).
template <class EnumType>
inline constexpr bool is_flag_enum =
    std::is_enum_v<EnumType> &&
    !std::is_same_v<std::remove_cv_t<EnumType>, std::byte> &&
    requires(EnumType e) {
      { e | e } -> std::same_as<EnumType>;
    };

}  // namespace rfl::internal::enums

#endif
