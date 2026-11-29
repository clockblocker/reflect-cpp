#include "rfl/internal/Error.hpp"

namespace rfl::internal {

std::string_view builtin_error_code_str(
    const BuiltinErrorCode _code) noexcept {
  switch (_code) {
    case BuiltinErrorCode::none:
      return {};
    case BuiltinErrorCode::equal_to:
      return "equal_to";
    case BuiltinErrorCode::not_equal_to:
      return "not_equal_to";
    case BuiltinErrorCode::minimum:
      return "minimum";
    case BuiltinErrorCode::exclusive_minimum:
      return "exclusive_minimum";
    case BuiltinErrorCode::maximum:
      return "maximum";
    case BuiltinErrorCode::exclusive_maximum:
      return "exclusive_maximum";
    case BuiltinErrorCode::pattern:
      return "pattern";
    case BuiltinErrorCode::any_of:
      return "any_of";
    case BuiltinErrorCode::one_of:
      return "one_of";
    case BuiltinErrorCode::size:
      return "size";
    case BuiltinErrorCode::size_equal_to:
      return "size.equal_to";
    case BuiltinErrorCode::size_not_equal_to:
      return "size.not_equal_to";
    case BuiltinErrorCode::size_minimum:
      return "size.minimum";
    case BuiltinErrorCode::size_exclusive_minimum:
      return "size.exclusive_minimum";
    case BuiltinErrorCode::size_maximum:
      return "size.maximum";
    case BuiltinErrorCode::size_exclusive_maximum:
      return "size.exclusive_maximum";
    case BuiltinErrorCode::size_any_of:
      return "size.any_of";
    case BuiltinErrorCode::size_one_of:
      return "size.one_of";
    case BuiltinErrorCode::code_points:
      return "code_points";
    case BuiltinErrorCode::code_points_equal_to:
      return "code_points.equal_to";
    case BuiltinErrorCode::code_points_not_equal_to:
      return "code_points.not_equal_to";
    case BuiltinErrorCode::code_points_minimum:
      return "code_points.minimum";
    case BuiltinErrorCode::code_points_exclusive_minimum:
      return "code_points.exclusive_minimum";
    case BuiltinErrorCode::code_points_maximum:
      return "code_points.maximum";
    case BuiltinErrorCode::code_points_exclusive_maximum:
      return "code_points.exclusive_maximum";
    case BuiltinErrorCode::code_points_any_of:
      return "code_points.any_of";
    case BuiltinErrorCode::code_points_one_of:
      return "code_points.one_of";
  }
  return {};
}

BuiltinErrorCode parse_builtin_error_code(
    const std::string_view _code) noexcept {
  if (_code.empty()) {
    return BuiltinErrorCode::none;
  }
  if (_code == "equal_to") return BuiltinErrorCode::equal_to;
  if (_code == "not_equal_to") return BuiltinErrorCode::not_equal_to;
  if (_code == "minimum") return BuiltinErrorCode::minimum;
  if (_code == "exclusive_minimum") return BuiltinErrorCode::exclusive_minimum;
  if (_code == "maximum") return BuiltinErrorCode::maximum;
  if (_code == "exclusive_maximum") return BuiltinErrorCode::exclusive_maximum;
  if (_code == "pattern") return BuiltinErrorCode::pattern;
  if (_code == "any_of") return BuiltinErrorCode::any_of;
  if (_code == "one_of") return BuiltinErrorCode::one_of;
  if (_code == "size") return BuiltinErrorCode::size;
  if (_code == "size.equal_to") return BuiltinErrorCode::size_equal_to;
  if (_code == "size.not_equal_to") return BuiltinErrorCode::size_not_equal_to;
  if (_code == "size.minimum") return BuiltinErrorCode::size_minimum;
  if (_code == "size.exclusive_minimum")
    return BuiltinErrorCode::size_exclusive_minimum;
  if (_code == "size.maximum") return BuiltinErrorCode::size_maximum;
  if (_code == "size.exclusive_maximum")
    return BuiltinErrorCode::size_exclusive_maximum;
  if (_code == "size.any_of") return BuiltinErrorCode::size_any_of;
  if (_code == "size.one_of") return BuiltinErrorCode::size_one_of;
  if (_code == "code_points") return BuiltinErrorCode::code_points;
  if (_code == "code_points.equal_to")
    return BuiltinErrorCode::code_points_equal_to;
  if (_code == "code_points.not_equal_to")
    return BuiltinErrorCode::code_points_not_equal_to;
  if (_code == "code_points.minimum")
    return BuiltinErrorCode::code_points_minimum;
  if (_code == "code_points.exclusive_minimum")
    return BuiltinErrorCode::code_points_exclusive_minimum;
  if (_code == "code_points.maximum")
    return BuiltinErrorCode::code_points_maximum;
  if (_code == "code_points.exclusive_maximum")
    return BuiltinErrorCode::code_points_exclusive_maximum;
  if (_code == "code_points.any_of")
    return BuiltinErrorCode::code_points_any_of;
  if (_code == "code_points.one_of")
    return BuiltinErrorCode::code_points_one_of;
  return BuiltinErrorCode::none;
}

BuiltinErrorCode compose_size_code(const BuiltinErrorCode _inner) noexcept {
  switch (_inner) {
    case BuiltinErrorCode::none:
      return BuiltinErrorCode::size;
    case BuiltinErrorCode::equal_to:
      return BuiltinErrorCode::size_equal_to;
    case BuiltinErrorCode::not_equal_to:
      return BuiltinErrorCode::size_not_equal_to;
    case BuiltinErrorCode::minimum:
      return BuiltinErrorCode::size_minimum;
    case BuiltinErrorCode::exclusive_minimum:
      return BuiltinErrorCode::size_exclusive_minimum;
    case BuiltinErrorCode::maximum:
      return BuiltinErrorCode::size_maximum;
    case BuiltinErrorCode::exclusive_maximum:
      return BuiltinErrorCode::size_exclusive_maximum;
    case BuiltinErrorCode::any_of:
      return BuiltinErrorCode::size_any_of;
    case BuiltinErrorCode::one_of:
      return BuiltinErrorCode::size_one_of;
    default:
      return BuiltinErrorCode::none;
  }
}

BuiltinErrorCode compose_code_points_code(
    const BuiltinErrorCode _inner) noexcept {
  switch (_inner) {
    case BuiltinErrorCode::none:
      return BuiltinErrorCode::code_points;
    case BuiltinErrorCode::equal_to:
      return BuiltinErrorCode::code_points_equal_to;
    case BuiltinErrorCode::not_equal_to:
      return BuiltinErrorCode::code_points_not_equal_to;
    case BuiltinErrorCode::minimum:
      return BuiltinErrorCode::code_points_minimum;
    case BuiltinErrorCode::exclusive_minimum:
      return BuiltinErrorCode::code_points_exclusive_minimum;
    case BuiltinErrorCode::maximum:
      return BuiltinErrorCode::code_points_maximum;
    case BuiltinErrorCode::exclusive_maximum:
      return BuiltinErrorCode::code_points_exclusive_maximum;
    case BuiltinErrorCode::any_of:
      return BuiltinErrorCode::code_points_any_of;
    case BuiltinErrorCode::one_of:
      return BuiltinErrorCode::code_points_one_of;
    default:
      return BuiltinErrorCode::none;
  }
}

}  // namespace rfl::internal
