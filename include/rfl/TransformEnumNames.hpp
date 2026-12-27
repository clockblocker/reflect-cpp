#ifndef RFL_TRANSFORMENUMNAMES_HPP_
#define RFL_TRANSFORMENUMNAMES_HPP_

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "common.hpp"

namespace rfl {

/// Built-in wire-name transforms applicable to C++ enum enumerator names via
/// `rfl::TransformEnumNames<...>` processors.
enum class EnumNameTransform : std::uint8_t {
  none = 0,
  snake_to_kebab,
  snake_to_camel,
  snake_to_pascal,
  camel_to_snake,
  camel_to_kebab,
  to_lower,
  to_upper,
};

/// Applies a built-in ASCII `EnumNameTransform` to an enumerator identifier.
RFL_API std::string apply_enum_name_transform(std::string_view _name,
                                              EnumNameTransform _transform);

/// Processor that applies a whole-enum wire-name transform across read, write,
/// and schema generation. Resolved wire-name tables are cached once per
/// `(EnumType, EnumNameTransform)` pair.
template <EnumNameTransform _transform>
struct TransformEnumNames {
  static constexpr bool is_marker_processor = true;
  static constexpr EnumNameTransform value = _transform;

  template <class StructType>
  static auto process(auto&& _named_tuple) {
    return std::forward<decltype(_named_tuple)>(_named_tuple);
  }
};

using EnumSnakeCaseToKebabCase =
    TransformEnumNames<EnumNameTransform::snake_to_kebab>;
using EnumSnakeCaseToCamelCase =
    TransformEnumNames<EnumNameTransform::snake_to_camel>;
using EnumSnakeCaseToPascalCase =
    TransformEnumNames<EnumNameTransform::snake_to_pascal>;
using EnumCamelCaseToSnakeCase =
    TransformEnumNames<EnumNameTransform::camel_to_snake>;
using EnumCamelCaseToKebabCase =
    TransformEnumNames<EnumNameTransform::camel_to_kebab>;
using EnumToLowerCase = TransformEnumNames<EnumNameTransform::to_lower>;
using EnumToUpperCase = TransformEnumNames<EnumNameTransform::to_upper>;

}  // namespace rfl

#endif  // RFL_TRANSFORMENUMNAMES_HPP_
