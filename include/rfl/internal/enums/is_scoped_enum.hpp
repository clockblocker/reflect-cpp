#ifndef RFL_INTERNAL_ENUMS_IS_SCOPED_ENUM_HPP_
#define RFL_INTERNAL_ENUMS_IS_SCOPED_ENUM_HPP_

#include <concepts>
#include <cstddef>
#include <type_traits>

namespace rfl::internal::enums {

// Excludes std::byte, which is specified as an enum class with no enumerators.
template <class EnumType>
concept is_non_byte_enum =
    std::is_enum_v<EnumType> &&
    !std::is_same_v<std::remove_cv_t<EnumType>, std::byte>;

// Checks if an enum is a scoped enum (excluding std::byte).
template <class EnumType>
concept is_scoped_enum =
    is_non_byte_enum<EnumType> &&
    (!std::is_convertible_v<EnumType, std::underlying_type_t<EnumType>>);

}  // namespace rfl::internal::enums

#endif
