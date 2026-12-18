#ifndef RFL_PARSING_SCHEMA_VALIDATIONTYPE_HPP_
#define RFL_PARSING_SCHEMA_VALIDATIONTYPE_HPP_

#include <cstdint>
#include <string>
#include <vector>

#include "../../Ref.hpp"
#include "../../Variant.hpp"

namespace rfl::parsing::schema {

struct ValidationType {
  using BoundValue = rfl::Variant<double, std::int64_t, std::uint64_t>;

  struct AllOf {
    std::vector<ValidationType> types_;
  };

  struct AnyOf {
    std::vector<ValidationType> types_;
  };

  struct EqualTo {
    BoundValue value_;
  };

  struct ExclusiveMaximum {
    BoundValue value_;
  };

  struct ExclusiveMinimum {
    BoundValue value_;
  };

  struct Maximum {
    BoundValue value_;
  };

  struct Minimum {
    BoundValue value_;
  };

  struct NotEqualTo {
    BoundValue value_;
  };

  struct OneOf {
    std::vector<ValidationType> types_;
  };

  struct Regex {
    std::string pattern_;
  };

  struct Size {
    Ref<ValidationType> size_limit_;
  };

  using VariantType =
      rfl::Variant<AllOf, AnyOf, EqualTo, ExclusiveMaximum, ExclusiveMinimum,
                   Maximum, Minimum, OneOf, NotEqualTo, Regex, Size>;

  /// A type can be determined to be any of the above.
  VariantType variant_;
};

}  // namespace rfl::parsing::schema

#endif
