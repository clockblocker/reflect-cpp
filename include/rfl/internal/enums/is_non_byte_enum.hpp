#ifndef RFL_INTERNAL_ENUMS_IS_NON_BYTE_ENUM_HPP_
#define RFL_INTERNAL_ENUMS_IS_NON_BYTE_ENUM_HPP_

#include <cstddef>
#include <type_traits>

namespace rfl::internal::enums {

// Excludes std::byte, which is specified as an enum class with no enumerators.
template <class EnumType>
concept is_non_byte_enum =
    std::is_enum_v<EnumType> &&
    !std::is_same_v<std::remove_cv_t<EnumType>, std::byte>;

}  // namespace rfl::internal::enums

#endif
