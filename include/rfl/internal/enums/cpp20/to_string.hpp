#ifndef RFL_INTERNAL_ENUMS_CPP20_TO_STRING_HPP_
#define RFL_INTERNAL_ENUMS_CPP20_TO_STRING_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

#include <string>

#include "../lookup.hpp"
#include "entries.hpp"

namespace rfl::internal::enums::cpp20 {

template <class EnumType>
std::string to_string(const EnumType e) {
  return lookup_to_string<EnumType, EnchantumEntries<EnumType>>(e);
}

}  // namespace rfl::internal::enums::cpp20

#endif
#endif
