#ifndef RFL_ONEOF_HPP_
#define RFL_ONEOF_HPP_

#include <concepts>
#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

/// Requires that exactly one of the constraints C and Cs be true.
template <class C, class... Cs>
struct OneOf {
  /// Non-copying check when every sub-validator opts into the reflect-cpp
  /// `rfl_check(const T&) -> std::optional<Error>` protocol.
  template <class T>
    requires(requires(const T& _v) {
      { C::rfl_check(_v) } -> std::same_as<std::optional<Error>>;
    } && (requires(const T& _v) {
      { Cs::rfl_check(_v) } -> std::same_as<std::optional<Error>>;
    } && ...))
  static std::optional<Error> rfl_check(const T& _value) noexcept {
    std::vector<Error> errors;
    errors.reserve(1 + sizeof...(Cs));
    const auto step = [&]<class V>() noexcept {
      try {
        if (auto err = V::rfl_check(_value)) {
          errors.emplace_back(std::move(*err));
        }
      } catch (const std::exception& e) {
        errors.emplace_back(e.what());
      } catch (...) {
        errors.emplace_back("Unknown exception during validation.");
      }
    };
    step.template operator()<C>();
    (step.template operator()<Cs>(), ...);
    if (errors.size() == sizeof...(Cs)) {
      return std::nullopt;
    }
    return Error(make_error_message(errors));
  }

  /// Validates that exactly one constraint is satisfied.
  /// @tparam T The type of the value to validate
  /// @param _value The value to validate
  /// @return The value if exactly one constraint passes, otherwise an error
  template <class T>
  static rfl::Result<T> validate(T _value) noexcept {
    if constexpr (requires {
                    { rfl_check(_value) } -> std::same_as<std::optional<Error>>;
                  }) {
      if (auto err = rfl_check(_value)) {
        return error(std::move(*err));
      }
      return std::move(_value);
    } else {
      std::vector<Error> errors;
      errors.reserve(1 + sizeof...(Cs));
      std::size_t passed_count = 0;
      std::optional<T> passed_value;
      bool passed_by_check = false;
      const auto step = [&]<class V>() noexcept {
        try {
          if constexpr (requires {
                          { V::rfl_check(std::as_const(_value)) }
                              -> std::same_as<std::optional<Error>>;
                        }) {
            if (auto err = V::rfl_check(std::as_const(_value))) {
              errors.emplace_back(std::move(*err));
            } else {
              ++passed_count;
              if (passed_count == 1) {
                passed_by_check = true;
              }
            }
          } else {
            auto res = V::validate(std::as_const(_value));
            if (!res) {
              errors.emplace_back(std::move(res).error());
            } else {
              if (passed_count == 0) {
                passed_value.emplace(std::move(*res));
              }
              ++passed_count;
            }
          }
        } catch (const std::exception& e) {
          errors.emplace_back(e.what());
        } catch (...) {
          errors.emplace_back("Unknown exception during validation.");
        }
      };
      step.template operator()<C>();
      (step.template operator()<Cs>(), ...);
      if (passed_count == 1) {
        if (passed_by_check) {
          return std::move(_value);
        }
        return std::move(*passed_value);
      }
      return error(make_error_message(errors));
    }
  }

  /// Converts the validator to a JSON schema type.
  /// @tparam T The type being validated
  /// @return A ValidationType representing one-of schema
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    std::vector<ValidationType> types;
    types.reserve(1 + sizeof...(Cs));
    types.emplace_back(C::template to_schema<T>());
    (types.emplace_back(Cs::template to_schema<T>()), ...);
    return ValidationType{ValidationType::OneOf{.types_ = std::move(types)}};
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
    for (std::size_t i = 0; i < _errors.size(); ++i) {
      msg += "\n" + std::to_string(i + 1) + ") " + _errors.at(i).what();
    }
    return msg;
  }
};

}  // namespace rfl

#endif
