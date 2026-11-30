#ifndef RFL_SNAKECASETOCAMELCASE_HPP_
#define RFL_SNAKECASETOCAMELCASE_HPP_

#include <utility>

#include "internal/transform_case.hpp"

namespace rfl {

struct SnakeCaseToCamelCase {
 public:
  /// Replaces all instances of snake_case field names with camelCase.
  /// A named tuple is a tuple-like structure where each element has a name/key.
  /// @tparam StructType The type of the struct being processed
  /// @param _named_tuple The named tuple containing the struct's fields
  /// @return A new named tuple with field names converted to camelCase
  template <class StructType>
  static auto process(auto&& _named_tuple) {
    return internal::transform_named_tuple_case<
        internal::SnakeCaseToCamelCaseTransform>(
        std::forward<decltype(_named_tuple)>(_named_tuple));
  }
};

}  // namespace rfl

#endif
