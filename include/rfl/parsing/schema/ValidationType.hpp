#ifndef RFL_PARSING_SCHEMA_VALIDATIONTYPE_HPP_
#define RFL_PARSING_SCHEMA_VALIDATIONTYPE_HPP_

#include <concepts>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "../../Ref.hpp"
#include "../../Variant.hpp"

namespace rfl::parsing::schema {

struct ValidationType {
  struct BoundValue : rfl::Variant<double, std::int64_t, std::uint64_t> {
    using Base = rfl::Variant<double, std::int64_t, std::uint64_t>;
    using Base::Base;

    BoundValue() noexcept : Base(std::int64_t{0}) {}
    BoundValue(const Base& _v) : Base(_v) {}
    BoundValue(Base&& _v) noexcept : Base(std::move(_v)) {}

    template <std::signed_integral T>
      requires(!std::same_as<T, std::int64_t>)
    BoundValue(const T _v) noexcept : Base(static_cast<std::int64_t>(_v)) {}

    template <std::unsigned_integral T>
      requires(!std::same_as<T, bool> && !std::same_as<T, std::uint64_t>)
    BoundValue(const T _v) noexcept : Base(static_cast<std::uint64_t>(_v)) {}

    template <std::floating_point T>
      requires(!std::same_as<T, double>)
    BoundValue(const T _v) noexcept : Base(static_cast<double>(_v)) {}

    // Preserves source compatibility for custom validators constructing
    // `.value_ = rfl::Variant<double, int>(...)`.
    BoundValue(const rfl::Variant<double, int>& _legacy)
        : Base(_legacy.visit([](const auto _x) -> Base {
            using U = std::remove_cvref_t<decltype(_x)>;
            if constexpr (std::is_same_v<U, double>) {
              return Base(_x);
            } else {
              return Base(static_cast<std::int64_t>(_x));
            }
          })) {}
  };

  struct AllOf {
    std::vector<ValidationType> types_;
  };

  struct AnyOf {
    std::vector<ValidationType> types_;
  };

  struct EqualTo {
    BoundValue value_;
  };

  struct ExclusiveMaximum {
    BoundValue value_;
  };

  struct ExclusiveMinimum {
    BoundValue value_;
  };

  struct Maximum {
    BoundValue value_;
  };

  struct Minimum {
    BoundValue value_;
  };

  struct NotEqualTo {
    BoundValue value_;
  };

  struct OneOf {
    std::vector<ValidationType> types_;
  };

  struct Regex {
    std::string pattern_;
  };

  struct Size {
    Ref<ValidationType> size_limit_;
  };

  using VariantType =
      rfl::Variant<AllOf, AnyOf, EqualTo, ExclusiveMaximum, ExclusiveMinimum,
                   Maximum, Minimum, OneOf, NotEqualTo, Regex, Size>;

  /// A type can be determined to be any of the above.
  VariantType variant_;
};

}  // namespace rfl::parsing::schema

#endif
