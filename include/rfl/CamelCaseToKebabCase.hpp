#ifndef RFL_CAMELCASETOKEBABCASE_HPP_
#define RFL_CAMELCASETOKEBABCASE_HPP_

#include "Field.hpp"
#include "internal/is_rename.hpp"
#include "internal/transform_case.hpp"

namespace rfl {

struct CamelCaseToKebabCase {
 public:
  static constexpr bool preserves_bindings = true;
  /// Replaces all instances of camelCase (or PascalCase) field names with
  /// kebab-case (single-pass equivalent of chaining `CamelCaseToSnakeCase` and
  /// `SnakeCaseToKebabCase`).
  /// @tparam StructType The type of the struct being processed
  /// @param _named_tuple The named tuple containing the struct's fields
  /// @return A new named tuple with field names converted to kebab-case
  template <class StructType>
  static auto process(const auto& _named_tuple) {
    return _named_tuple.transform([]<class FieldType>(const FieldType& _f) {
      if constexpr (FieldType::name() != "xml_content" &&
                    !internal::is_rename_v<typename FieldType::Type>) {
        return handle_one_field(_f);
      } else {
        return _f;
      }
    });
  }

 private:
  template <class FieldType>
  static auto handle_one_field(const FieldType& _f) {
    using NewFieldType =
        Field<internal::transform_camel_to_kebab<FieldType::name_>(),
              typename FieldType::Type>;
    return NewFieldType(_f.value());
  }
};

}  // namespace rfl

#endif
