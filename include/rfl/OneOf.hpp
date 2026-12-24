#ifndef RFL_ONEOF_HPP_
#define RFL_ONEOF_HPP_

#include <cstddef>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "internal/FastBuiltinValidator.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

/// Requires that exactly one of the constraints C and Cs be true.
template <class C, class... Cs>
struct OneOf {
  using Constraints = std::tuple<C, Cs...>;
  /// Validates that exactly one constraint is satisfied.
  /// @tparam T The type of the value to validate
  /// @param _value The value to validate
  /// @return The value if exactly one constraint passes, otherwise an error
  template <class T>
  static rfl::Result<T> validate(const T& _value) noexcept {
    return validate_impl<T, C, Cs...>(_value, {});
  }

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
    std::string msg = "Expected exactly 1 out of " +
                      std::to_string(sizeof...(Cs) + 1) +
                      " validations to pass, but " +
                      std::to_string(sizeof...(Cs) + 1 - _errors.size()) +
                      " of them did. The following errors were generated: ";
    for (size_t i = 0; i < _errors.size(); ++i) {
      msg += "\n" + std::to_string(i + 1) + ") " + _errors.at(i).what();
    }
    return msg;
  }

  template <class T, class Head, class... Tail>
  static rfl::Result<T> validate_impl(const T& _value,
                                      std::vector<Error> _errors) {
    auto res = Head::validate(_value);
    if (!res) {
      _errors.emplace_back(std::move(res).error());
    }
    if constexpr (sizeof...(Tail) == 0) {
      if (_errors.size() == sizeof...(Cs)) {
        return _value;
      }
      return error(make_error_message(_errors));
    } else {
      return validate_impl<T, Tail...>(_value, std::move(_errors));
    }
  }
};

namespace internal {

template <class C, class... Cs>
struct FastBuiltinValidator<OneOf<C, Cs...>> {
  static constexpr bool kSupported =
      FastBuiltinValidator<C>::kSupported &&
      (FastBuiltinValidator<Cs>::kSupported && ...);

  template <class T>
  static constexpr bool check(const T& _value) noexcept
    requires(kSupported &&
             (requires(const T& _v) { FastBuiltinValidator<C>::check(_v); }) &&
             (requires(const T& _v) {
               FastBuiltinValidator<Cs>::check(_v);
             } && ...))
  {
    return ((FastBuiltinValidator<C>::check(_value) ? 1U : 0U) +
            (0U + ... +
             (FastBuiltinValidator<Cs>::check(_value) ? 1U : 0U))) == 1U;
  }
};

}  // namespace internal

}  // namespace rfl

#endif
