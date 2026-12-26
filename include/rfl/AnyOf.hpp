#ifndef RFL_ANYOF_HPP_
#define RFL_ANYOF_HPP_

#include <concepts>
#include <cstddef>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "internal/validator_fast_path.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

/// Requires that at least one of the constraints C and Cs be true.
template <class C, class... Cs>
struct AnyOf {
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
    return static_cast<bool>(C::is_valid(_value)) ||
           (static_cast<bool>(Cs::is_valid(_value)) || ...);
  }

  /// Validates that at least one constraint is satisfied.
  /// @param _value The value to validate
  /// @return The value if at least one constraint passes, otherwise an error
  template <class T>
  static rfl::Result<T> validate(const T& _value) noexcept {
    return internal::run_validated_fast_path<AnyOf>(
        _value, [](const T& _val) -> rfl::Result<T> {
          auto res = C::validate(_val);
          if (res) {
            return res;
          }
          std::vector<Error> errors;
          errors.reserve(sizeof...(Cs) + 1);
          errors.emplace_back(std::move(res).error());
          if constexpr (sizeof...(Cs) > 0) {
            std::optional<T> matched;
            const auto try_branch = [&](rfl::Result<T> _next) -> bool {
              if (_next) {
                matched.emplace(std::move(*_next));
                return true;
              }
              errors.emplace_back(std::move(_next).error());
              return false;
            };
            if ((try_branch(Cs::validate(_val)) || ...)) {
              return std::move(*matched);
            }
          }
          return error(make_error_message(errors));
        });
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
};

}  // namespace rfl

#endif
