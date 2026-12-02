#ifndef RFL_SNAKECASETOKEBABCASE_HPP_
#define RFL_SNAKECASETOKEBABCASE_HPP_

#include <utility>

#include "internal/transform_case.hpp"

namespace rfl {

struct SnakeCaseToKebabCase {
 public:
  /// Replaces all instances of snake_case field names with kebab-case.
  /// A named tuple is a tuple-like structure where each element has a name/key.
  /// @tparam StructType The type of the struct being processed
  /// @param _named_tuple The named tuple containing the struct's fields
  /// @return A new named tuple with field names converted to kebab-case
  template <class StructType>
  static auto process(auto&& _named_tuple) {
    // "xml_content" is a reserved name used by the XML Reader/Writer;
    // all case-transform processors leave it unchanged via
    // transform_case_field.
    return internal::transform_named_tuple_case<
        internal::SnakeCaseToKebabCaseTransform>(
        std::forward<decltype(_named_tuple)>(_named_tuple));
  }
};

}  // namespace rfl

#endif
