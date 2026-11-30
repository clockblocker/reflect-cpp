#ifndef RFL_INTERNAL_ENUMS_CPP26_TO_STRING_HPP_
#define RFL_INTERNAL_ENUMS_CPP26_TO_STRING_HPP_

#ifdef REFLECTCPP_USE_CPP26_REFLECTION

#include <string>
#include <type_traits>

#include "../lookup.hpp"
#include "entries.hpp"

namespace rfl::internal::enums::cpp26 {

template <class EnumType>
  requires std::is_enum_v<EnumType>
std::string to_string(const EnumType _val) {
  return lookup_to_string<EnumType, Cpp26Entries<EnumType>>(_val);
}

}  // namespace rfl::internal::enums::cpp26

#endif
#endif
