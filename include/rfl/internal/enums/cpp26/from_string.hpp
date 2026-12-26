#ifndef RFL_INTERNAL_ENUMS_CPP26_FROM_STRING_HPP_
#define RFL_INTERNAL_ENUMS_CPP26_FROM_STRING_HPP_

#ifdef REFLECTCPP_USE_CPP26_REFLECTION

#include <optional>
#include <string_view>

#include "../EnumIndex.hpp"

namespace rfl::internal::enums::cpp26 {

template <class EnumType>
std::optional<EnumType> from_string(const std::string_view _str) {
  return lookup_enum_by_name<EnumType>(_str);
}

}  // namespace rfl::internal::enums::cpp26

#endif
#endif
