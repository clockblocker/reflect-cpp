#ifndef RFL_INTERNAL_ENUMS_CPP20_FROM_STRING_HPP_
#define RFL_INTERNAL_ENUMS_CPP20_FROM_STRING_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

#include <string_view>

#include "../EnumIndex.hpp"

namespace rfl::internal::enums::cpp20 {

template <class EnumType>
auto from_string(const std::string_view _str) {
  return lookup_enum_by_name<EnumType>(_str);
}

}  // namespace rfl::internal::enums::cpp20

#endif
#endif
