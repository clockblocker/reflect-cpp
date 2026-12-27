#ifndef RFL_COMPARISONS_HPP_
#define RFL_COMPARISONS_HPP_

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <string>
#include <type_traits>
#include <utility>

#include "Result.hpp"
#include "internal/cold.hpp"
#include "internal/exceptions.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

namespace internal {

template <class T>
std::string format_comparison_value(const T& _val) {
  if constexpr (std::is_floating_point_v<T>) {
    char buf[64];
    const int n = [&]() {
      if constexpr (std::is_same_v<T, long double>) {
        return std::snprintf(buf, sizeof(buf), "%Lg", _val);
      } else {
        return std::snprintf(buf, sizeof(buf), "%g", static_cast<double>(_val));
      }
    }();
    if (n <= 0) {
      return {};
    }
    const auto len = static_cast<std::size_t>(n) < sizeof(buf)
                         ? static_cast<std::size_t>(n)
                         : sizeof(buf) - 1;
    return std::string(buf, len);
  } else if constexpr (std::is_same_v<T, char>) {
    return std::string(1, _val);
  } else if constexpr (std::is_enum_v<T>) {
    return std::to_string(static_cast<std::underlying_type_t<T>>(_val));
  } else {
    // signed char / unsigned char (int8_t / uint8_t) intentionally format as
    // decimal integers via std::to_string rather than raw characters.
    return std::to_string(_val);
  }
}

template <class T>
RFL_COLD std::string comparison_error_message(const char* _prefix,
                                              const T& _threshold,
                                              const T& _value) {
  return std::string(_prefix) + format_comparison_value(_threshold) +
         ", but got " + format_comparison_value(_value) + ".";
}

enum class CmpKind : std::uint8_t { eq, ge, gt, le, lt, ne };

template <CmpKind K, class T>
consteval bool cmp_primary_valid() noexcept {
  if constexpr (K == CmpKind::eq) {
    return requires(const T& a, const T& b) { static_cast<bool>(a == b); };
  } else if constexpr (K == CmpKind::ge) {
    return requires(const T& a, const T& b) { static_cast<bool>(a >= b); };
  } else if constexpr (K == CmpKind::gt) {
    return requires(const T& a, const T& b) { static_cast<bool>(a > b); };
  } else if constexpr (K == CmpKind::le) {
    return requires(const T& a, const T& b) { static_cast<bool>(a <= b); };
  } else if constexpr (K == CmpKind::lt) {
    return requires(const T& a, const T& b) { static_cast<bool>(a < b); };
  } else {
    return requires(const T& a, const T& b) { static_cast<bool>(a != b); };
  }
}

template <CmpKind K, class T>
consteval bool cmp_fallback_valid() noexcept {
  if constexpr (K == CmpKind::eq) {
    return requires(const T& a, const T& b) { static_cast<bool>(a != b); };
  } else if constexpr (K == CmpKind::ge) {
    return requires(const T& a, const T& b) { static_cast<bool>(a < b); };
  } else if constexpr (K == CmpKind::gt) {
    return requires(const T& a, const T& b) { static_cast<bool>(a <= b); };
  } else if constexpr (K == CmpKind::le) {
    return requires(const T& a, const T& b) { static_cast<bool>(a > b); };
  } else if constexpr (K == CmpKind::lt) {
    return requires(const T& a, const T& b) { static_cast<bool>(a >= b); };
  } else {
    return requires(const T& a, const T& b) { static_cast<bool>(a == b); };
  }
}

template <CmpKind K, class T>
consteval bool cmp_is_nothrow() noexcept {
  if constexpr (K == CmpKind::eq) {
    if constexpr (cmp_primary_valid<K, T>()) {
      return noexcept(static_cast<bool>(std::declval<const T&>() ==
                                        std::declval<const T&>()));
    } else {
      return noexcept(static_cast<bool>(std::declval<const T&>() !=
                                        std::declval<const T&>()));
    }
  } else if constexpr (K == CmpKind::ge) {
    if constexpr (cmp_primary_valid<K, T>()) {
      return noexcept(static_cast<bool>(std::declval<const T&>() >=
                                        std::declval<const T&>()));
    } else {
      return noexcept(static_cast<bool>(std::declval<const T&>() <
                                        std::declval<const T&>()));
    }
  } else if constexpr (K == CmpKind::gt) {
    if constexpr (cmp_primary_valid<K, T>()) {
      return noexcept(static_cast<bool>(std::declval<const T&>() >
                                        std::declval<const T&>()));
    } else {
      return noexcept(static_cast<bool>(std::declval<const T&>() <=
                                        std::declval<const T&>()));
    }
  } else if constexpr (K == CmpKind::le) {
    if constexpr (cmp_primary_valid<K, T>()) {
      return noexcept(static_cast<bool>(std::declval<const T&>() <=
                                        std::declval<const T&>()));
    } else {
      return noexcept(static_cast<bool>(std::declval<const T&>() >
                                        std::declval<const T&>()));
    }
  } else if constexpr (K == CmpKind::lt) {
    if constexpr (cmp_primary_valid<K, T>()) {
      return noexcept(static_cast<bool>(std::declval<const T&>() <
                                        std::declval<const T&>()));
    } else {
      return noexcept(static_cast<bool>(std::declval<const T&>() >=
                                        std::declval<const T&>()));
    }
  } else {
    if constexpr (cmp_primary_valid<K, T>()) {
      return noexcept(static_cast<bool>(std::declval<const T&>() !=
                                        std::declval<const T&>()));
    } else {
      return noexcept(static_cast<bool>(std::declval<const T&>() ==
                                        std::declval<const T&>()));
    }
  }
}

template <CmpKind K, class T>
constexpr bool cmp_eval(const T& _value,
                        const T& _threshold) noexcept(cmp_is_nothrow<K, T>()) {
  if constexpr (K == CmpKind::eq) {
    if constexpr (cmp_primary_valid<K, T>()) {
      return static_cast<bool>(_value == _threshold);
    } else {
      return !static_cast<bool>(_value != _threshold);
    }
  } else if constexpr (K == CmpKind::ge) {
    if constexpr (cmp_primary_valid<K, T>()) {
      return static_cast<bool>(_value >= _threshold);
    } else {
      return !static_cast<bool>(_value < _threshold);
    }
  } else if constexpr (K == CmpKind::gt) {
    if constexpr (cmp_primary_valid<K, T>()) {
      return static_cast<bool>(_value > _threshold);
    } else {
      return !static_cast<bool>(_value <= _threshold);
    }
  } else if constexpr (K == CmpKind::le) {
    if constexpr (cmp_primary_valid<K, T>()) {
      return static_cast<bool>(_value <= _threshold);
    } else {
      return !static_cast<bool>(_value > _threshold);
    }
  } else if constexpr (K == CmpKind::lt) {
    if constexpr (cmp_primary_valid<K, T>()) {
      return static_cast<bool>(_value < _threshold);
    } else {
      return !static_cast<bool>(_value >= _threshold);
    }
  } else {
    if constexpr (cmp_primary_valid<K, T>()) {
      return static_cast<bool>(_value != _threshold);
    } else {
      return !static_cast<bool>(_value == _threshold);
    }
  }
}

template <CmpKind K, auto _threshold, class T>
Result<T> cmp_validate(T& _value, const char* _prefix) noexcept {
  using ThresholdT = std::remove_cvref_t<decltype(_threshold)>;
  auto check = [&]() -> Result<T> {
    const ThresholdT& raw_threshold = _threshold;
    const auto threshold = static_cast<T>(raw_threshold);
    if (!cmp_eval<K>(_value, threshold)) [[unlikely]] {
      return error(comparison_error_message(_prefix, threshold, _value));
    }
    return std::move(_value);
  };
  if constexpr (noexcept(static_cast<T>(std::declval<const ThresholdT&>())) &&
                cmp_is_nothrow<K, T>() &&
                std::is_nothrow_constructible_v<Result<T>, T&&>) {
    return check();
  } else {
#if RFL_HAS_EXCEPTIONS
    try {
      return check();
    } catch (const std::exception& _e) {
      return error(_e.what());
    } catch (...) {
      return error("Unknown exception during validation.");
    }
#else
    return check();
#endif
  }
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
    requires(requires(const ValueType& _t) { static_cast<T>(_t); } &&
             (internal::cmp_primary_valid<internal::CmpKind::eq, T>() ||
              internal::cmp_fallback_valid<internal::CmpKind::eq, T>()))
  static constexpr bool is_valid(const T& _value) noexcept(
      noexcept(static_cast<T>(std::declval<const ValueType&>())) &&
      internal::cmp_is_nothrow<internal::CmpKind::eq, T>()) {
    const ValueType& raw_threshold = _threshold;
    return internal::cmp_eval<internal::CmpKind::eq>(
        _value, static_cast<T>(raw_threshold));
  }

  template <class T>
  static Result<T> validate(T _value) noexcept {
    return internal::cmp_validate<internal::CmpKind::eq, _threshold>(
        _value, "Value expected to be equal to ");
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
    requires(requires(const ValueType& _t) { static_cast<T>(_t); } &&
             (internal::cmp_primary_valid<internal::CmpKind::ge, T>() ||
              internal::cmp_fallback_valid<internal::CmpKind::ge, T>()))
  static constexpr bool is_valid(const T& _value) noexcept(
      noexcept(static_cast<T>(std::declval<const ValueType&>())) &&
      internal::cmp_is_nothrow<internal::CmpKind::ge, T>()) {
    const ValueType& raw_threshold = _threshold;
    return internal::cmp_eval<internal::CmpKind::ge>(
        _value, static_cast<T>(raw_threshold));
  }

  template <class T>
  static Result<T> validate(T _value) noexcept {
    return internal::cmp_validate<internal::CmpKind::ge, _threshold>(
        _value, "Value expected to be greater than or equal to ");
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
    requires(requires(const ValueType& _t) { static_cast<T>(_t); } &&
             (internal::cmp_primary_valid<internal::CmpKind::gt, T>() ||
              internal::cmp_fallback_valid<internal::CmpKind::gt, T>()))
  static constexpr bool is_valid(const T& _value) noexcept(
      noexcept(static_cast<T>(std::declval<const ValueType&>())) &&
      internal::cmp_is_nothrow<internal::CmpKind::gt, T>()) {
    const ValueType& raw_threshold = _threshold;
    return internal::cmp_eval<internal::CmpKind::gt>(
        _value, static_cast<T>(raw_threshold));
  }

  template <class T>
  static Result<T> validate(T _value) noexcept {
    return internal::cmp_validate<internal::CmpKind::gt, _threshold>(
        _value, "Value expected to be greater than ");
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
    requires(requires(const ValueType& _t) { static_cast<T>(_t); } &&
             (internal::cmp_primary_valid<internal::CmpKind::le, T>() ||
              internal::cmp_fallback_valid<internal::CmpKind::le, T>()))
  static constexpr bool is_valid(const T& _value) noexcept(
      noexcept(static_cast<T>(std::declval<const ValueType&>())) &&
      internal::cmp_is_nothrow<internal::CmpKind::le, T>()) {
    const ValueType& raw_threshold = _threshold;
    return internal::cmp_eval<internal::CmpKind::le>(
        _value, static_cast<T>(raw_threshold));
  }

  template <class T>
  static Result<T> validate(T _value) noexcept {
    return internal::cmp_validate<internal::CmpKind::le, _threshold>(
        _value, "Value expected to be less than or equal to ");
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
    requires(requires(const ValueType& _t) { static_cast<T>(_t); } &&
             (internal::cmp_primary_valid<internal::CmpKind::lt, T>() ||
              internal::cmp_fallback_valid<internal::CmpKind::lt, T>()))
  static constexpr bool is_valid(const T& _value) noexcept(
      noexcept(static_cast<T>(std::declval<const ValueType&>())) &&
      internal::cmp_is_nothrow<internal::CmpKind::lt, T>()) {
    const ValueType& raw_threshold = _threshold;
    return internal::cmp_eval<internal::CmpKind::lt>(
        _value, static_cast<T>(raw_threshold));
  }

  template <class T>
  static Result<T> validate(T _value) noexcept {
    return internal::cmp_validate<internal::CmpKind::lt, _threshold>(
        _value, "Value expected to be less than ");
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
    requires(requires(const ValueType& _t) { static_cast<T>(_t); } &&
             (internal::cmp_primary_valid<internal::CmpKind::ne, T>() ||
              internal::cmp_fallback_valid<internal::CmpKind::ne, T>()))
  static constexpr bool is_valid(const T& _value) noexcept(
      noexcept(static_cast<T>(std::declval<const ValueType&>())) &&
      internal::cmp_is_nothrow<internal::CmpKind::ne, T>()) {
    const ValueType& raw_threshold = _threshold;
    return internal::cmp_eval<internal::CmpKind::ne>(
        _value, static_cast<T>(raw_threshold));
  }

  template <class T>
  static Result<T> validate(T _value) noexcept {
    return internal::cmp_validate<internal::CmpKind::ne, _threshold>(
        _value, "Value expected not to be equal to ");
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

}  // namespace rfl

#endif
