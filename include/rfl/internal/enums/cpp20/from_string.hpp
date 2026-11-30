#ifndef RFL_INTERNAL_ENUMS_CPP20_FROM_STRING_HPP_
#define RFL_INTERNAL_ENUMS_CPP20_FROM_STRING_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

#include <optional>
#include <string_view>
#include <type_traits>

#include "../lookup.hpp"
#include "entries.hpp"

namespace rfl::internal::enums::cpp20 {

template <class EnumType>
constexpr std::optional<std::remove_cv_t<EnumType>> from_string(
    const std::string_view _str) noexcept {
  return lookup_from_string<EnumType, EnchantumEntries<EnumType>>(_str);
}

}  // namespace rfl::internal::enums::cpp20

#endif
#endif
