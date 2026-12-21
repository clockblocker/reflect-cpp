#ifndef RFL_ANYOF_HPP_
#define RFL_ANYOF_HPP_

#include <cstddef>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "internal/FastBuiltinValidator.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

/// Requires that at least one of the constraints C and Cs be true.
template <class C, class... Cs>
struct AnyOf {
  using Constraints = std::tuple<C, Cs...>;
  /// Validates that at least one constraint is satisfied.
  /// @param _value The value to validate
  /// @return The value if at least one constraint passes, otherwise an error
  template <class T>
  static rfl::Result<T> validate(const T& _value) noexcept {
    return validate_impl<T, C, Cs...>(_value, {});
  }

  /// Converts the validator to a JSON schema type.
  /// @return A ValidationType representing any-of schema
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    const auto types = std::vector<ValidationType>(
        {C::template to_schema<T>(), Cs::template to_schema<T>()...});
    return ValidationType{ValidationType::AnyOf{.types_ = types}};
  }

 private:
  /// Creates an error message from a list of errors.
  /// @param _errors The list of errors from failed validations
  /// @return A formatted error message
  static std::string make_error_message(const std::vector<Error>& _errors) {
    std::string msg =
        "Expected at least one of the following validations to pass, but "
        "none of them did:";
    for (size_t i = 0; i < _errors.size(); ++i) {
      msg += "\n" + std::to_string(i + 1) + ") " + _errors.at(i).what();
    }
    return msg;
  }

  template <class T, class Head, class... Tail>
  static rfl::Result<T> validate_impl(const T& _value,
                                      std::vector<Error> _errors) {
    const auto handle_err = [&](Error&& _err) -> rfl::Result<T> {
      _errors.push_back(std::forward<Error>(_err));
      if constexpr (sizeof...(Tail) == 0) {
        return error(make_error_message(_errors));
      } else {
        return validate_impl<T, Tail...>(
            _value, std::forward<std::vector<Error>>(_errors));
      }
    };
    return Head::validate(_value).or_else(handle_err);
  }
};

namespace internal {

template <class C, class... Cs>
struct FastBuiltinValidator<AnyOf<C, Cs...>> {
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
    return FastBuiltinValidator<C>::check(_value) ||
           (FastBuiltinValidator<Cs>::check(_value) || ...);
  }
};

}  // namespace internal

}  // namespace rfl

#endif
