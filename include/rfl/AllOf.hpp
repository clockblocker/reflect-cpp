#ifndef RFL_ALLOF_HPP_
#define RFL_ALLOF_HPP_

#include <exception>
#include <tuple>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "internal/FastBuiltinValidator.hpp"
#include "internal/exceptions.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

/// Requires that all of the constraints C and Cs be true.
template <class C, class... Cs>
struct AllOf {
  using Constraints = std::tuple<C, Cs...>;
  /// Validates that all constraints are satisfied.
  /// @param _value The value to validate
  /// @return The value if all constraints pass, otherwise an error
  template <class T>
  static rfl::Result<T> validate(T _value) noexcept {
    return validate_impl<T, C, Cs...>(std::move(_value));
  }

  /// Converts the validator to a JSON schema type.
  /// @return A ValidationType representing all-of schema
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    const auto types = std::vector<ValidationType>(
        {C::template to_schema<T>(), Cs::template to_schema<T>()...});
    return ValidationType{ValidationType::AllOf{.types_ = types}};
  }

 private:
  template <class T, class Head, class... Tail>
  static rfl::Result<T> validate_impl(T _value) noexcept {
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      auto res = Head::validate(std::move(_value));
      if (!res) {
        return res;
      }
      if constexpr (sizeof...(Tail) == 0) {
        return res;
      } else {
        return validate_impl<T, Tail...>(std::move(*res));
      }
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception during validation.");
    }
#endif
  }
};

namespace internal {

template <class C, class... Cs>
struct FastBuiltinValidator<AllOf<C, Cs...>> {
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
    return FastBuiltinValidator<C>::check(_value) &&
           (FastBuiltinValidator<Cs>::check(_value) && ...);
  }
};

}  // namespace internal

}  // namespace rfl

#endif
