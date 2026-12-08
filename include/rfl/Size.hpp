#ifndef RFL_SIZE_HPP_
#define RFL_SIZE_HPP_

#include <concepts>
#include <cstddef>
#include <optional>
#include <utility>

#include "Ref.hpp"
#include "Result.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

/// Validates the size of a container or string using a validator V.
/// The validator V is applied to the size() method of the container.
template <class V>
struct Size {
  /// Checks the container size without copying the container.
  template <class T>
  static std::optional<Error> rfl_check(const T& _t) {
    if constexpr (requires {
                    { V::rfl_check(_t.size()) } -> std::same_as<std::optional<Error>>;
                  }) {
      if (auto err = V::rfl_check(_t.size())) {
        return Error("Size validation failed: " + err->what());
      }
      return std::nullopt;
    } else {
      auto res = V::validate(_t.size());
      if (!res) {
        return Error("Size validation failed: " + res.error().what());
      }
      return std::nullopt;
    }
  }

  /// Validates that the size of the container satisfies the validator V.
  /// @tparam T The type of the container to validate
  /// @param _t The container whose size will be validated
  /// @return The container if validation passes, otherwise an error
  template <class T>
  static rfl::Result<T> validate(T _t) {
    if (auto err = rfl_check(_t)) {
      return error(std::move(*err));
    }
    return std::move(_t);
  }

  /// Converts the size validator to a JSON schema type.
  /// @tparam T The type of the container being validated
  /// @return A ValidationType representing size constraints
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    return ValidationType{ValidationType::Size{
        .size_limit_ =
            rfl::Ref<ValidationType>::make(V::template to_schema<size_t>())}};
  }
};

}  // namespace rfl

#endif
