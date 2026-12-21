#ifndef RFL_PRESENT_HPP_
#define RFL_PRESENT_HPP_

#include <compare>
#include <concepts>
#include <type_traits>
#include <utility>

namespace rfl {

/// Marks a field as mandatory (key must be present on the wire) independently
/// of whether its underlying type `T` is nullable.
///
/// Most commonly produced by `rfl::Required<T>` for nullable fields such as
/// `std::optional<U>` or smart pointers:
/// - Missing key on input -> rejected as a missing required field.
/// - Explicit `null` on input -> accepted when `T` is nullable (`std::nullopt`).
/// - On write -> always emitted (writing `null` when `std::nullopt`).
/// - In JSON Schema -> listed in `required` while preserving `T`'s nullable
///   value schema (`anyOf: [U, null]`).
template <class T>
struct Present {
  using Type = std::remove_cvref_t<T>;
  using value_type = Type;

  constexpr Present() noexcept(std::is_nothrow_default_constructible_v<Type>)
    requires std::is_default_constructible_v<Type>
      : value_() {}

  constexpr Present(const Type& _val) : value_(_val) {}

  constexpr Present(Type&& _val) noexcept(
      std::is_nothrow_move_constructible_v<Type>)
      : value_(std::move(_val)) {}

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Present> &&
             std::is_constructible_v<Type, U&&>)
  constexpr explicit(!std::is_convertible_v<U&&, Type>)
      Present(U&& _val) : value_(std::forward<U>(_val)) {}

  constexpr Present(const Present&) = default;
  constexpr Present(Present&&) noexcept(
      std::is_nothrow_move_constructible_v<Type>) = default;

  constexpr ~Present() = default;

  constexpr Present& operator=(const Present&) = default;
  constexpr Present& operator=(Present&&) noexcept(
      std::is_nothrow_move_assignable_v<Type>) = default;

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Present> &&
             std::is_assignable_v<Type&, U&&>)
  constexpr Present& operator=(U&& _val) {
    value_ = std::forward<U>(_val);
    return *this;
  }

  constexpr Type& get() noexcept { return value_; }
  constexpr const Type& get() const noexcept { return value_; }

  constexpr Type& value() noexcept { return value_; }
  constexpr const Type& value() const noexcept { return value_; }

  constexpr Type& operator*() noexcept { return value_; }
  constexpr const Type& operator*() const noexcept { return value_; }

  constexpr Type& operator()() noexcept { return value_; }
  constexpr const Type& operator()() const noexcept { return value_; }

  constexpr Type* operator->() noexcept { return &value_; }
  constexpr const Type* operator->() const noexcept { return &value_; }

  constexpr bool operator==(const Present& _other) const
    requires requires(const Type& _a, const Type& _b) {
      { _a == _b } -> std::convertible_to<bool>;
      { !(_a == _b) } -> std::convertible_to<bool>;
    }
  {
    return value_ == _other.value_;
  }

  constexpr auto operator<=>(const Present& _other) const
    requires requires(const Type& _a, const Type& _b) {
      _a <=> _b;
      requires !std::is_void_v<
          std::common_comparison_category_t<decltype(_a <=> _b)>>;
    }
  {
    return value_ <=> _other.value_;
  }

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Present> &&
             requires(const Type& _a, const U& _b) { _a == _b; })
  constexpr bool operator==(const U& _rhs) const {
    return value_ == _rhs;
  }

  Type value_;
};

}  // namespace rfl

#endif  // RFL_PRESENT_HPP_
