#ifndef RFL_INTERNAL_ENUMS_IS_FLAG_ENUM_HPP_
#define RFL_INTERNAL_ENUMS_IS_FLAG_ENUM_HPP_

#include <concepts>

#include "is_non_byte_enum.hpp"

namespace rfl::internal::enums {

// Checks if an enum is a flag enum (excluding std::byte).
template <class EnumType>
inline constexpr bool is_flag_enum =
    is_non_byte_enum<EnumType> && requires(EnumType e) {
      { e | e } -> std::same_as<EnumType>;
    };

}  // namespace rfl::internal::enums

#endif
