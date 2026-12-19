#ifndef RFL_COMPARISONS_HPP_
#define RFL_COMPARISONS_HPP_

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <type_traits>

#include "Result.hpp"
#include "internal/FastBuiltinValidator.hpp"
#include "internal/cold.hpp"
#include "internal/noinline.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

namespace internal {

template <class T>
void append_comparison_value(std::string& _out, const T& _val) {
  if constexpr (std::is_floating_point_v<T>) {
    char buf[64];
    const int n = [&]() {
      if constexpr (std::is_same_v<T, long double>) {
        return std::snprintf(buf, sizeof(buf), "%Lg", _val);
      } else {
        return std::snprintf(buf, sizeof(buf), "%g", static_cast<double>(_val));
      }
    }();
    if (n > 0) {
      const auto len = static_cast<std::size_t>(n) < sizeof(buf)
                           ? static_cast<std::size_t>(n)
                           : sizeof(buf) - 1;
      _out.append(buf, len);
    }
  } else if constexpr (std::is_same_v<T, char>) {
    _out.push_back(_val);
  } else if constexpr (std::is_enum_v<T>) {
    _out.append(std::to_string(static_cast<std::underlying_type_t<T>>(_val)));
  } else {
    // signed char / unsigned char (int8_t / uint8_t) intentionally format as
    // decimal integers via std::to_string rather than raw characters.
    _out.append(std::to_string(_val));
  }
}

template <class T>
std::string format_comparison_value(const T& _val) {
  std::string out;
  append_comparison_value(out, _val);
  return out;
}

template <class T>
RFL_COLD RFL_NOINLINE std::string comparison_error_message(const char* _prefix,
                                                           const T& _threshold,
                                                           const T& _value) {
  std::string out;
  out.reserve(80U);
  out.append(_prefix);
  append_comparison_value(out, _threshold);
  out.append(", but got ", 10U);
  append_comparison_value(out, _value);
  out.push_back('.');
  return out;
}

template <class T>
RFL_COLD RFL_NOINLINE Result<T> comparison_error_result(
    const char* _prefix, const T& _threshold, const T& _value) noexcept {
  return error(comparison_error_message(_prefix, _threshold, _value));
}

template <class T, auto _threshold>
parsing::schema::ValidationType::BoundValue to_schema_bound_value() noexcept {
  using BoundValue = parsing::schema::ValidationType::BoundValue;
  using ThresholdT = std::remove_cvref_t<decltype(_threshold)>;
  if constexpr (std::is_floating_point_v<T> ||
                std::is_floating_point_v<ThresholdT>) {
    return BoundValue(static_cast<double>(_threshold));
  } else if constexpr (std::is_unsigned_v<ThresholdT>) {
    return BoundValue(static_cast<std::uint64_t>(_threshold));
  } else {
    return BoundValue(static_cast<std::int64_t>(_threshold));
  }
}

}  // namespace internal

template <auto _threshold>
struct EqualTo {
  using ValueType = std::remove_cvref_t<decltype(_threshold)>;
  static constexpr ValueType value = _threshold;
  /// @brief Validates that the given value is equal to the threshold.
  /// @tparam T The type of the value to validate.
  /// @param _value The value to validate.
  /// @return Result<T> containing the value if valid, or an error if not.
  /// @details This function checks if the input value is exactly equal to the
  /// compile-time threshold. If not, it returns an error with a descriptive
  /// message.
  template <class T>
  static Result<T> validate(T _value) noexcept {
    constexpr auto threshold = static_cast<T>(_threshold);
    if (_value != threshold) [[unlikely]] {
      return internal::comparison_error_result(
          "Value expected to be equal to ", threshold, _value);
    }
    return _value;
  }

  /// @brief Converts the validation rule to a schema representation.
  /// @tparam T The type for which the schema is generated.
  /// @return parsing::schema::ValidationType representing the EqualTo
  /// constraint.
  /// @details This function creates a schema object that encodes the equality
  /// constraint for serialization or documentation purposes.
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    return ValidationType{ValidationType::EqualTo{
        .value_ = internal::to_schema_bound_value<T, _threshold>()}};
  }
};

template <auto _threshold>
struct Minimum {
  using ValueType = std::remove_cvref_t<decltype(_threshold)>;
  static constexpr ValueType value = _threshold;
  /// @brief Validates that the given value is greater than or equal to the
  /// threshold.
  /// @tparam T The type of the value to validate.
  /// @param _value The value to validate.
  /// @return Result<T> containing the value if valid, or an error if not.
  /// @details This function checks if the input value is at least the
  /// compile-time threshold. If not, it returns an error with a descriptive
  /// message.
  template <class T>
  static Result<T> validate(T _value) noexcept {
    constexpr auto threshold = static_cast<T>(_threshold);
    if (_value < threshold) [[unlikely]] {
      return internal::comparison_error_result(
          "Value expected to be greater than or equal to ", threshold, _value);
    }
    return _value;
  }

  /// @brief Converts the validation rule to a schema representation.
  /// @tparam T The type for which the schema is generated.
  /// @return parsing::schema::ValidationType representing the Minimum
  /// constraint.
  /// @details This function creates a schema object that encodes the minimum
  /// value constraint for serialization or documentation purposes.
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    return ValidationType{ValidationType::Minimum{
        .value_ = internal::to_schema_bound_value<T, _threshold>()}};
  }
};

template <auto _threshold>
struct ExclusiveMinimum {
  using ValueType = std::remove_cvref_t<decltype(_threshold)>;
  static constexpr ValueType value = _threshold;
  /// @brief Validates that the given value is strictly greater than the
  /// threshold.
  /// @tparam T The type of the value to validate.
  /// @param _value The value to validate.
  /// @return Result<T> containing the value if valid, or an error if not.
  /// @details This function checks if the input value is strictly greater than
  /// the compile-time threshold. If not, it returns an error with a descriptive
  /// message.
  template <class T>
  static Result<T> validate(T _value) noexcept {
    constexpr auto threshold = static_cast<T>(_threshold);
    if (_value <= threshold) [[unlikely]] {
      return internal::comparison_error_result(
          "Value expected to be greater than ", threshold, _value);
    }
    return _value;
  }

  /// @brief Converts the validation rule to a schema representation.
  /// @tparam T The type for which the schema is generated.
  /// @return parsing::schema::ValidationType representing the ExclusiveMinimum
  /// constraint.
  /// @details This function creates a schema object that encodes the exclusive
  /// minimum value constraint for serialization or documentation purposes.
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    return ValidationType{ValidationType::ExclusiveMinimum{
        .value_ = internal::to_schema_bound_value<T, _threshold>()}};
  }
};

template <auto _threshold>
struct Maximum {
  using ValueType = std::remove_cvref_t<decltype(_threshold)>;
  static constexpr ValueType value = _threshold;
  /// @brief Validates that the given value is less than or equal to the
  /// threshold.
  /// @tparam T The type of the value to validate.
  /// @param _value The value to validate.
  /// @return Result<T> containing the value if valid, or an error if not.
  /// @details This function checks if the input value is at most the
  /// compile-time threshold. If not, it returns an error with a descriptive
  /// message.
  template <class T>
  static Result<T> validate(T _value) noexcept {
    constexpr auto threshold = static_cast<T>(_threshold);
    if (_value > threshold) [[unlikely]] {
      return internal::comparison_error_result(
          "Value expected to be less than or equal to ", threshold, _value);
    }
    return _value;
  }

  /// @brief Converts the validation rule to a schema representation.
  /// @tparam T The type for which the schema is generated.
  /// @return parsing::schema::ValidationType representing the Maximum
  /// constraint.
  /// @details This function creates a schema object that encodes the maximum
  /// value constraint for serialization or documentation purposes.
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    return ValidationType{ValidationType::Maximum{
        .value_ = internal::to_schema_bound_value<T, _threshold>()}};
  }
};

template <auto _threshold>
struct ExclusiveMaximum {
  using ValueType = std::remove_cvref_t<decltype(_threshold)>;
  static constexpr ValueType value = _threshold;
  /// @brief Validates that the given value is strictly less than the threshold.
  /// @tparam T The type of the value to validate.
  /// @param _value The value to validate.
  /// @return Result<T> containing the value if valid, or an error if not.
  /// @details This function checks if the input value is strictly less than the
  /// compile-time threshold. If not, it returns an error with a descriptive
  /// message.
  template <class T>
  static Result<T> validate(T _value) noexcept {
    constexpr auto threshold = static_cast<T>(_threshold);
    if (_value >= threshold) [[unlikely]] {
      return internal::comparison_error_result(
          "Value expected to be less than ", threshold, _value);
    }
    return _value;
  }

  /// @brief Converts the validation rule to a schema representation.
  /// @tparam T The type for which the schema is generated.
  /// @return parsing::schema::ValidationType representing the ExclusiveMaximum
  /// constraint.
  /// @details This function creates a schema object that encodes the exclusive
  /// maximum value constraint for serialization or documentation purposes.
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    return ValidationType{ValidationType::ExclusiveMaximum{
        .value_ = internal::to_schema_bound_value<T, _threshold>()}};
  }
};

template <auto _threshold>
struct NotEqualTo {
  using ValueType = std::remove_cvref_t<decltype(_threshold)>;
  static constexpr ValueType value = _threshold;
  /// @brief Validates that the given value is not equal to the threshold.
  /// @tparam T The type of the value to validate.
  /// @param _value The value to validate.
  /// @return Result<T> containing the value if valid, or an error if not.
  /// @details This function checks if the input value is not equal to the
  /// compile-time threshold. If it is, it returns an error with a descriptive
  /// message.
  template <class T>
  static Result<T> validate(T _value) noexcept {
    constexpr auto threshold = static_cast<T>(_threshold);
    if (_value == threshold) [[unlikely]] {
      return internal::comparison_error_result(
          "Value expected not to be equal to ", threshold, _value);
    }
    return _value;
  }

  /// @brief Converts the validation rule to a schema representation.
  /// @tparam T The type for which the schema is generated.
  /// @return parsing::schema::ValidationType representing the NotEqualTo
  /// constraint.
  /// @details This function creates a schema object that encodes the
  /// not-equal-to constraint for serialization or documentation purposes.
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    return ValidationType{ValidationType::NotEqualTo{
        .value_ = internal::to_schema_bound_value<T, _threshold>()}};
  }
};

namespace internal {

template <auto _threshold>
struct FastBuiltinValidator<EqualTo<_threshold>> {
  static constexpr bool kSupported =
      std::is_arithmetic_v<std::remove_cvref_t<decltype(_threshold)>>;
  template <class T>
  static constexpr bool check(const T& _value) noexcept
    requires(kSupported && std::is_arithmetic_v<std::remove_cvref_t<T>>)
  {
    constexpr auto threshold = static_cast<T>(_threshold);
    return !(_value != threshold);
  }
};

template <auto _threshold>
struct FastBuiltinValidator<Minimum<_threshold>> {
  static constexpr bool kSupported =
      std::is_arithmetic_v<std::remove_cvref_t<decltype(_threshold)>>;
  template <class T>
  static constexpr bool check(const T& _value) noexcept
    requires(kSupported && std::is_arithmetic_v<std::remove_cvref_t<T>>)
  {
    constexpr auto threshold = static_cast<T>(_threshold);
    return !(_value < threshold);
  }
};

template <auto _threshold>
struct FastBuiltinConstraintKind<Minimum<_threshold>> {
  static constexpr BuiltinConstraintKind value = []() consteval {
    using TV = std::remove_cvref_t<decltype(_threshold)>;
    if constexpr (std::is_integral_v<TV> && !std::is_same_v<TV, bool>) {
      if constexpr (_threshold == 0) {
        return std::is_same_v<TV, int> ? BuiltinConstraintKind::MinZeroInt
                                       : BuiltinConstraintKind::MinZeroOther;
      } else if constexpr (_threshold == 1) {
        return std::is_same_v<TV, int> ? BuiltinConstraintKind::MinOneInt
                                       : BuiltinConstraintKind::MinOneOther;
      }
    }
    return BuiltinConstraintKind::None;
  }();
};

template <auto _threshold>
struct FastBuiltinValidator<ExclusiveMinimum<_threshold>> {
  static constexpr bool kSupported =
      std::is_arithmetic_v<std::remove_cvref_t<decltype(_threshold)>>;
  template <class T>
  static constexpr bool check(const T& _value) noexcept
    requires(kSupported && std::is_arithmetic_v<std::remove_cvref_t<T>>)
  {
    constexpr auto threshold = static_cast<T>(_threshold);
    return !(_value <= threshold);
  }
};

template <auto _threshold>
struct FastBuiltinValidator<Maximum<_threshold>> {
  static constexpr bool kSupported =
      std::is_arithmetic_v<std::remove_cvref_t<decltype(_threshold)>>;
  template <class T>
  static constexpr bool check(const T& _value) noexcept
    requires(kSupported && std::is_arithmetic_v<std::remove_cvref_t<T>>)
  {
    constexpr auto threshold = static_cast<T>(_threshold);
    return !(_value > threshold);
  }
};

template <auto _threshold>
struct FastBuiltinValidator<ExclusiveMaximum<_threshold>> {
  static constexpr bool kSupported =
      std::is_arithmetic_v<std::remove_cvref_t<decltype(_threshold)>>;
  template <class T>
  static constexpr bool check(const T& _value) noexcept
    requires(kSupported && std::is_arithmetic_v<std::remove_cvref_t<T>>)
  {
    constexpr auto threshold = static_cast<T>(_threshold);
    return !(_value >= threshold);
  }
};

template <auto _threshold>
struct FastBuiltinValidator<NotEqualTo<_threshold>> {
  static constexpr bool kSupported =
      std::is_arithmetic_v<std::remove_cvref_t<decltype(_threshold)>>;
  template <class T>
  static constexpr bool check(const T& _value) noexcept
    requires(kSupported && std::is_arithmetic_v<std::remove_cvref_t<T>>)
  {
    constexpr auto threshold = static_cast<T>(_threshold);
    return !(_value == threshold);
  }
};

}  // namespace internal

}  // namespace rfl

#endif
