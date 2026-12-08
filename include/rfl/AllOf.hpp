#ifndef RFL_ALLOF_HPP_
#define RFL_ALLOF_HPP_

#include <concepts>
#include <exception>
#include <optional>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

/// Requires that all of the constraints C and Cs be true.
template <class C, class... Cs>
struct AllOf {
  /// Non-copying check when every sub-validator opts into the reflect-cpp
  /// `rfl_check(const T&) -> std::optional<Error>` protocol.
  template <class T>
    requires(requires(const T& _v) {
      { C::rfl_check(_v) } -> std::same_as<std::optional<Error>>;
    } && (requires(const T& _v) {
      { Cs::rfl_check(_v) } -> std::same_as<std::optional<Error>>;
    } && ...))
  static std::optional<Error> rfl_check(const T& _value) noexcept {
    std::optional<Error> err;
    const auto step = [&]<class V>() noexcept -> bool {
      try {
        err = V::rfl_check(_value);
        return !err.has_value();
      } catch (const std::exception& e) {
        err = Error(e.what());
        return false;
      } catch (...) {
        err = Error("Unknown exception during validation.");
        return false;
      }
    };
    static_cast<void>((step.template operator()<C>() &&
                       (step.template operator()<Cs>() && ...)));
    return err;
  }

  /// Validates that all constraints are satisfied.
  /// @param _value The value to validate
  /// @return The value if all constraints pass, otherwise an error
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
      rfl::Result<T> res(std::move(_value));
      const auto step = [&]<class V>() noexcept -> bool {
        try {
          if constexpr (requires {
                          { V::rfl_check(std::as_const(*res)) }
                              -> std::same_as<std::optional<Error>>;
                        }) {
            if (auto err = V::rfl_check(std::as_const(*res))) {
              res = error(std::move(*err));
              return false;
            }
            return true;
          } else {
            res = V::validate(std::move(*res));
            return static_cast<bool>(res);
          }
        } catch (const std::exception& e) {
          res = error(e.what());
          return false;
        } catch (...) {
          res = error("Unknown exception during validation.");
          return false;
        }
      };
      static_cast<void>((step.template operator()<C>() &&
                         (step.template operator()<Cs>() && ...)));
      return res;
    }
  }

  /// Converts the validator to a JSON schema type.
  /// @return A ValidationType representing all-of schema
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    std::vector<ValidationType> types;
    types.reserve(1 + sizeof...(Cs));
    types.emplace_back(C::template to_schema<T>());
    (types.emplace_back(Cs::template to_schema<T>()), ...);
    return ValidationType{ValidationType::AllOf{.types_ = std::move(types)}};
  }
};

}  // namespace rfl

#endif
