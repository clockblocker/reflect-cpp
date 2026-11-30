#ifndef RFL_CAMELCASETOSNAKECASE_HPP_
#define RFL_CAMELCASETOSNAKECASE_HPP_

#include <utility>

#include "internal/transform_case.hpp"

namespace rfl {

struct CamelCaseToSnakeCase {
 public:
  /// Replaces all instances of camelCase field names with snake_case.
  /// A named tuple is a tuple-like structure where each element has a name/key.
  /// @tparam StructType The type of the struct being processed
  /// @param _named_tuple The named tuple containing the struct's fields
  /// @return A new named tuple with field names converted to snake_case
  template <class StructType>
  static auto process(auto&& _named_tuple) {
    return internal::transform_named_tuple_case<
        internal::CamelCaseToSnakeCaseTransform>(
        std::forward<decltype(_named_tuple)>(_named_tuple));
  }
};

}  // namespace rfl

#endif
