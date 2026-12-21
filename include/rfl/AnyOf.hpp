#ifndef RFL_ANYOF_HPP_
#define RFL_ANYOF_HPP_

#include <cstddef>
#include <new>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

/// Requires that at least one of the constraints C and Cs be true.
template <class C, class... Cs>
struct AnyOf {
  /// Validates that at least one constraint is satisfied.
  /// @param _value The value to validate
  /// @return The value if at least one constraint passes, otherwise an error
  template <class T>
  static rfl::Result<T> validate(const T& _value) noexcept {
    auto res = C::validate(_value);
    if (res) {
      return res;
    }
    std::vector<Error> errors;
    if constexpr (sizeof...(Cs) == 0) {
      errors.emplace_back(std::move(res).error());
      return error(make_error_message(errors));
    } else {
      errors.reserve(sizeof...(Cs) + 1);
      errors.emplace_back(std::move(res).error());
      if constexpr (std::is_move_assignable_v<rfl::Result<T>>) {
        const auto try_branch = [&](rfl::Result<T> _next) -> bool {
          if (_next) {
            res = std::move(_next);
            return true;
          }
          errors.emplace_back(std::move(_next).error());
          return false;
        };
        if ((try_branch(Cs::validate(_value)) || ...)) {
          return res;
        }
      } else {
        struct Slot {
          using Res = rfl::Result<T>;
          alignas(Res) unsigned char storage[sizeof(Res)];
          bool active = false;
          ~Slot() {
            if (active) {
              std::launder(reinterpret_cast<Res*>(storage))->~Res();
            }
          }
          void emplace(Res&& _r) {
            ::new (static_cast<void*>(storage)) Res(std::move(_r));
            active = true;
          }
          Res& get() noexcept {
            return *std::launder(reinterpret_cast<Res*>(storage));
          }
        };
        Slot matched;
        const auto try_branch = [&](rfl::Result<T> _next) -> bool {
          if (_next) {
            matched.emplace(std::move(_next));
            return true;
          }
          errors.emplace_back(std::move(_next).error());
          return false;
        };
        if ((try_branch(Cs::validate(_value)) || ...)) {
          return std::move(matched.get());
        }
      }
      return error(make_error_message(errors));
    }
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
