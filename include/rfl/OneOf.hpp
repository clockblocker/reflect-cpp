#ifndef RFL_ONEOF_HPP_
#define RFL_ONEOF_HPP_

#include <concepts>
#include <cstddef>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "internal/validator_fast_path.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

/// Requires that exactly one of the constraints C and Cs be true.
template <class C, class... Cs>
struct OneOf {
  using Constraints = std::tuple<C, Cs...>;

  /// Zero-Result fast predicate when every constraint in the pack provides
  /// `is_valid`.
  template <class T>
    requires(requires(const T& _v) {
               { C::is_valid(_v) } -> std::convertible_to<bool>;
             } &&
             (requires(const T& _v) {
               { Cs::is_valid(_v) } -> std::convertible_to<bool>;
             } && ...))
  static constexpr bool is_valid(const T& _value) noexcept(
      noexcept(static_cast<bool>(C::is_valid(_value))) &&
      (noexcept(static_cast<bool>(Cs::is_valid(_value))) && ...)) {
    const std::size_t passed =
        static_cast<std::size_t>(static_cast<bool>(C::is_valid(_value))) +
        (static_cast<std::size_t>(static_cast<bool>(Cs::is_valid(_value))) +
         ... + std::size_t{0});
    return passed == std::size_t{1};
  }

  /// Validates that exactly one constraint is satisfied.
  /// @tparam T The type of the value to validate
  /// @param _value The value to validate
  /// @return The value if exactly one constraint passes, otherwise an error
  template <class T>
  static rfl::Result<T> validate(const T& _value) noexcept {
    return internal::run_validated_fast_path<OneOf>(
        _value, [](const T& _val) -> rfl::Result<T> {
          std::vector<Error> errors;
          if constexpr (sizeof...(Cs) > 0) {
            errors.reserve(sizeof...(Cs));
          }
          const auto check = [&](rfl::Result<T> _res) {
            if (!_res) {
              errors.emplace_back(std::move(_res).error());
            }
          };
          check(C::validate(_val));
          (check(Cs::validate(_val)), ...);
          if (errors.size() == sizeof...(Cs)) {
            return _val;
          }
          return error(make_error_message(errors));
        });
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
};

}  // namespace rfl

#endif
