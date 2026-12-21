#ifndef RFL_OMITTABLE_HPP_
#define RFL_OMITTABLE_HPP_

#include <compare>
#include <concepts>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

#include "internal/exceptions.hpp"

namespace rfl {

/// Tag type representing an omitted (absent) wire field in `rfl::Omittable<T>`.
/// Distinct from `std::nullopt_t` so `rfl::Omittable<std::optional<T>>`
/// unambiguously represents three states:
/// - `{}` / `rfl::omitted` -> key omitted on the wire (leave unchanged)
/// - `std::nullopt`        -> key present with explicit `null` (clear value)
/// - `value`               -> key present with concrete `T` value
struct omitted_t {
  explicit constexpr omitted_t() = default;
};

inline constexpr omitted_t omitted{};

/// Presence-optional field wrapper that separates wire omission from
/// nullability.
///
/// Unlike `std::optional<T>` (which accepts both a missing key and an explicit
/// `null`, and emits `anyOf: [T, null]` in JSON Schema):
/// - When the key is omitted on input, `Omittable<T>` stays empty
///   (`!has_value()`) and is omitted on write.
/// - When the key is present on input, the value is parsed strictly as `T`
///   (`null` is rejected unless `T` itself is nullable, such as
///   `std::optional<U>`).
/// - In JSON Schema, the property is omitted from `required` without adding
///   `{"type": "null"}` to the property's schema.
template <class T>
class Omittable {
 public:
  using Type = std::remove_cvref_t<T>;
  using value_type = Type;

  constexpr Omittable() noexcept = default;

  constexpr Omittable(omitted_t) noexcept : value_() {}

  constexpr Omittable(const Type& _val) : value_(_val) {}

  constexpr Omittable(Type&& _val) noexcept(
      std::is_nothrow_move_constructible_v<Type>)
      : value_(std::move(_val)) {}

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Omittable> &&
             !std::same_as<std::remove_cvref_t<U>, omitted_t> &&
             !std::same_as<std::remove_cvref_t<U>, std::in_place_t> &&
             std::is_constructible_v<Type, U&&>)
  constexpr explicit(!std::is_convertible_v<U&&, Type>)
      Omittable(U&& _val) : value_(std::in_place, std::forward<U>(_val)) {}

  template <class... Args>
    requires std::is_constructible_v<Type, Args...>
  constexpr explicit Omittable(std::in_place_t, Args&&... _args)
      : value_(std::in_place, std::forward<Args>(_args)...) {}

  constexpr Omittable(const Omittable&) = default;
  constexpr Omittable(Omittable&&) noexcept(
      std::is_nothrow_move_constructible_v<std::optional<Type>>) = default;

  constexpr ~Omittable() = default;

  constexpr Omittable& operator=(const Omittable&) = default;
  constexpr Omittable& operator=(Omittable&&) noexcept(
      std::is_nothrow_move_assignable_v<std::optional<Type>>) = default;

  constexpr Omittable& operator=(omitted_t) noexcept {
    value_.reset();
    return *this;
  }

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Omittable> &&
             !std::same_as<std::remove_cvref_t<U>, omitted_t> &&
             std::is_constructible_v<Type, U&&>)
  constexpr Omittable& operator=(U&& _val) {
    value_.emplace(std::forward<U>(_val));
    return *this;
  }

  constexpr bool has_value() const noexcept { return value_.has_value(); }

  constexpr explicit operator bool() const noexcept {
    return value_.has_value();
  }

  constexpr Type& operator*() & noexcept { return *value_; }
  constexpr const Type& operator*() const& noexcept { return *value_; }
  constexpr Type&& operator*() && noexcept { return std::move(*value_); }
  constexpr const Type&& operator*() const&& noexcept {
    return std::move(*value_);
  }

  constexpr Type* operator->() noexcept { return std::addressof(*value_); }
  constexpr const Type* operator->() const noexcept {
    return std::addressof(*value_);
  }

  constexpr Type& value() & {
    if (!value_.has_value()) {
      RFL_THROW_OR_ABORT(std::bad_optional_access{});
    }
    return *value_;
  }

  constexpr const Type& value() const& {
    if (!value_.has_value()) {
      RFL_THROW_OR_ABORT(std::bad_optional_access{});
    }
    return *value_;
  }

  constexpr Type&& value() && {
    if (!value_.has_value()) {
      RFL_THROW_OR_ABORT(std::bad_optional_access{});
    }
    return std::move(*value_);
  }

  constexpr const Type&& value() const&& {
    if (!value_.has_value()) {
      RFL_THROW_OR_ABORT(std::bad_optional_access{});
    }
    return std::move(*value_);
  }

  template <class U>
  constexpr Type value_or(U&& _default) const& {
    return value_.has_value() ? *value_
                              : static_cast<Type>(std::forward<U>(_default));
  }

  template <class U>
  constexpr Type value_or(U&& _default) && {
    return value_.has_value() ? std::move(*value_)
                              : static_cast<Type>(std::forward<U>(_default));
  }

  constexpr std::optional<Type>& optional() noexcept { return value_; }
  constexpr const std::optional<Type>& optional() const noexcept {
    return value_;
  }

  template <class... Args>
  Type& emplace(Args&&... _args) {
    return value_.emplace(std::forward<Args>(_args)...);
  }

  void reset() noexcept { value_.reset(); }

  constexpr bool operator==(const Omittable& _other) const
    requires requires(const Type& _a, const Type& _b) {
      { _a == _b } -> std::convertible_to<bool>;
      { !(_a == _b) } -> std::convertible_to<bool>;
    }
  {
    return value_ == _other.value_;
  }

  constexpr auto operator<=>(const Omittable& _other) const
    requires requires(const Type& _a, const Type& _b) {
      _a <=> _b;
      requires !std::is_void_v<
          std::common_comparison_category_t<decltype(_a <=> _b)>>;
    }
  {
    return value_ <=> _other.value_;
  }

  constexpr bool operator==(omitted_t) const noexcept {
    return !value_.has_value();
  }

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Omittable> &&
             !std::same_as<std::remove_cvref_t<U>, omitted_t> &&
             requires(const Type& _a, const U& _b) { _a == _b; })
  constexpr bool operator==(const U& _rhs) const {
    return value_.has_value() && (*value_ == _rhs);
  }

 private:
  std::optional<Type> value_;
};

}  // namespace rfl

#endif  // RFL_OMITTABLE_HPP_
