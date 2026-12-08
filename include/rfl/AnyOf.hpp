#ifndef RFL_ANYOF_HPP_
#define RFL_ANYOF_HPP_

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

/// Requires that at least one of the constraints C and Cs be true.
template <class C, class... Cs>
struct AnyOf {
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
    const auto step = [&]<class V>() noexcept -> bool {
      try {
        auto err = V::rfl_check(_value);
        if (!err) {
          return true;
        }
        if (errors.empty()) {
          errors.reserve(1 + sizeof...(Cs));
        }
        errors.emplace_back(std::move(*err));
        return false;
      } catch (const std::exception& e) {
        if (errors.empty()) {
          errors.reserve(1 + sizeof...(Cs));
        }
        errors.emplace_back(e.what());
        return false;
      } catch (...) {
        if (errors.empty()) {
          errors.reserve(1 + sizeof...(Cs));
        }
        errors.emplace_back("Unknown exception during validation.");
        return false;
      }
    };
    const bool matched =
        (step.template operator()<C>() ||
         (step.template operator()<Cs>() || ...));
    if (matched) {
      return std::nullopt;
    }
    return Error(make_error_message(errors));
  }

  /// Validates that at least one constraint is satisfied.
  /// @param _value The value to validate
  /// @return The value if at least one constraint passes, otherwise an error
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
      std::optional<T> matched_value;
      bool matched_by_check = false;
      const auto push_err = [&](Error _err) {
        if (errors.empty()) {
          errors.reserve(1 + sizeof...(Cs));
        }
        errors.emplace_back(std::move(_err));
      };
      const auto step = [&]<class V>() noexcept -> bool {
        try {
          if constexpr (requires {
                          { V::rfl_check(std::as_const(_value)) }
                              -> std::same_as<std::optional<Error>>;
                        }) {
            auto err = V::rfl_check(std::as_const(_value));
            if (!err) {
              matched_by_check = true;
              return true;
            }
            push_err(std::move(*err));
            return false;
          } else {
            auto res = V::validate(std::as_const(_value));
            if (res) {
              matched_value.emplace(std::move(*res));
              return true;
            }
            push_err(std::move(res).error());
            return false;
          }
        } catch (const std::exception& e) {
          push_err(Error(e.what()));
          return false;
        } catch (...) {
          push_err(Error("Unknown exception during validation."));
          return false;
        }
      };
      if (step.template operator()<C>() ||
          (step.template operator()<Cs>() || ...)) {
        if (matched_by_check) {
          return std::move(_value);
        }
        return std::move(*matched_value);
      }
      return error(make_error_message(errors));
    }
  }

  /// Converts the validator to a JSON schema type.
  /// @return A ValidationType representing any-of schema
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    std::vector<ValidationType> types;
    types.reserve(1 + sizeof...(Cs));
    types.emplace_back(C::template to_schema<T>());
    (types.emplace_back(Cs::template to_schema<T>()), ...);
    return ValidationType{ValidationType::AnyOf{.types_ = std::move(types)}};
  }

 private:
  /// Creates an error message from a list of errors.
  /// @param _errors The list of errors from failed validations
  /// @return A formatted error message
  static std::string make_error_message(const std::vector<Error>& _errors) {
    std::string msg =
        "Expected at least one of the following validations to pass, but "
        "none of them did:";
    for (std::size_t i = 0; i < _errors.size(); ++i) {
      msg += "\n" + std::to_string(i + 1) + ") " + _errors.at(i).what();
    }
    return msg;
  }
};

}  // namespace rfl

#endif
