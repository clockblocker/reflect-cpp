#include "rfl/TransformEnumNames.hpp"

#include <string>
#include <string_view>

#include "rfl/case_convert.hpp"

namespace rfl {

std::string apply_enum_name_transform(const std::string_view _name,
                                      const EnumNameTransform _transform) {
  switch (_transform) {
    case EnumNameTransform::none:
      return std::string(_name);
    case EnumNameTransform::snake_to_kebab:
      return case_convert::snake_to_kebab(_name);
    case EnumNameTransform::snake_to_camel:
      return case_convert::snake_to_camel(_name);
    case EnumNameTransform::snake_to_pascal:
      return case_convert::snake_to_pascal(_name);
    case EnumNameTransform::camel_to_snake:
      return case_convert::camel_to_snake(_name);
    case EnumNameTransform::camel_to_kebab:
      return case_convert::camel_to_kebab(_name);
    case EnumNameTransform::to_lower:
      return case_convert::to_lower(_name);
    case EnumNameTransform::to_upper:
      return case_convert::to_upper(_name);
  }
  return std::string(_name);
}

}  // namespace rfl
