#ifndef RFL_ONEOF_HPP_
#define RFL_ONEOF_HPP_

#include <exception>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

/// Requires that exactly one of the constraints C and Cs be true.
template <class C, class... Cs>
struct OneOf {
  /// Validates that exactly one constraint is satisfied.
  /// @tparam T The type of the value to validate
  /// @param _value The value to validate
  /// @return The value if exactly one constraint passes, otherwise an error
  template <class T>
  static rfl::Result<T> validate(const T& _value) noexcept {
    constexpr bool all_noexcept = std::is_nothrow_copy_constructible_v<T> &&
                                  noexcept(C::validate(_value)) &&
                                  (noexcept(Cs::validate(_value)) && ...);
    if constexpr (all_noexcept) {
      return validate_body(_value);
    } else {
      try {
        return validate_body(_value);
      } catch (const std::exception& e) {
        return error(e.what());
      } catch (...) {
        return error("Unknown exception during validation.");
      }
    }
  }

 private:
  template <class T>
  static rfl::Result<T> validate_body(const T& _value) {
    std::vector<Error> errors;
    if constexpr (sizeof...(Cs) > 0) {
      errors.reserve(sizeof...(Cs));
    }
    const auto check = [&](rfl::Result<T> _res) {
      if (!_res) {
        errors.emplace_back(std::move(_res).error());
      }
    };
    check(C::validate(_value));
    (check(Cs::validate(_value)), ...);
    if (errors.size() == sizeof...(Cs)) {
      return _value;
    }
    return error(make_error_message(errors));
  }

 public:
  /// Converts the validator to a JSON schema type.
  /// @tparam T The type being validated
  /// @return A ValidationType representing one-of schema
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    const auto types = std::vector<ValidationType>(
        {C::template to_schema<T>(), Cs::template to_schema<T>()...});
    return ValidationType{ValidationType::OneOf{.types_ = types}};
  }

 private:
  /// Creates an error message from a list of errors.
  /// @param _errors The list of errors from failed validations
  /// @return A formatted error message indicating the validation failure
  static std::string make_error_message(const std::vector<Error>& _errors) {
    std::stringstream stream;
    stream << "Expected exactly 1 out of " << sizeof...(Cs) + 1
           << " validations to pass, but " << sizeof...(Cs) + 1 - _errors.size()
           << " of them did. The following errors were generated: ";
    for (size_t i = 0; i < _errors.size(); ++i) {
      stream << "\n" << i + 1 << ") " << _errors.at(i).what();
    }
    return stream.str();
  }
};

}  // namespace rfl

#endif
