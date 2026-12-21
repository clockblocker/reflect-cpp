#ifndef RFL_INTERNAL_ENUMS_IS_SCOPED_ENUM_HPP_
#define RFL_INTERNAL_ENUMS_IS_SCOPED_ENUM_HPP_

#include <type_traits>

#include "is_non_byte_enum.hpp"

namespace rfl::internal::enums {

// Checks if an enum is a scoped enum (excluding std::byte).
template <class EnumType>
concept is_scoped_enum =
    is_non_byte_enum<EnumType> &&
    (!std::is_convertible_v<EnumType, std::underlying_type_t<EnumType>>);

}  // namespace rfl::internal::enums

#endif
