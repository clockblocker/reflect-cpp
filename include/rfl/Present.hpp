#ifndef RFL_PRESENT_HPP_
#define RFL_PRESENT_HPP_

#include <compare>
#include <concepts>
#include <type_traits>
#include <utility>

#include "internal/bool_conv_guard.hpp"
#include "internal/unwrap_field.hpp"

namespace rfl {

template <class T>
struct Present;

namespace internal {

template <class T>
struct is_present : std::false_type {};

template <class T>
struct is_present<Present<T>> : std::true_type {};

template <class T>
inline constexpr bool is_present_v =
    is_present<std::remove_cvref_t<T>>::value;

}  // namespace internal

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
 private:
  template <class U>
  static constexpr bool is_forbidden_cmp_v =
      !std::same_as<std::remove_cvref_t<U>, Present> &&
      !std::same_as<std::remove_cvref_t<U>, std::remove_cvref_t<T>> &&
      internal::is_forbidden_bool_conv_v<std::remove_cvref_t<T>, const U&>;

 public:
  using Type = std::remove_cvref_t<T>;
  using value_type = Type;

  constexpr Present() noexcept(std::is_nothrow_default_constructible_v<Type>)
    requires std::is_default_constructible_v<Type>
      : value_() {}

  constexpr Present(const Type& _val)
    requires std::is_copy_constructible_v<Type>
      : value_(_val) {}

  constexpr Present(Type&& _val) noexcept(
      std::is_nothrow_move_constructible_v<Type>)
    requires std::is_move_constructible_v<Type>
      : value_(std::move(_val)) {}

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Present> &&
             internal::is_forbidden_bool_conv_v<Type, U&&>)
  Present(U&&) = delete;

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Present> &&
             (!internal::is_present_v<U> ||
              std::same_as<std::remove_cvref_t<U>, Type>) &&
             !internal::is_forbidden_bool_conv_v<Type, U&&> &&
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
             internal::is_forbidden_bool_conv_v<Type, U&&>)
  Present& operator=(U&&) = delete;

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Present> &&
             (!internal::is_present_v<U> ||
              std::same_as<std::remove_cvref_t<U>, Type>) &&
             !internal::is_forbidden_bool_conv_v<Type, U&&> &&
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

  bool operator==(const Present& _other) const = default;
  auto operator<=>(const Present& _other) const = default;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator==(const Present&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator==(const U&, const Present&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator!=(const Present&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator!=(const U&, const Present&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend std::strong_ordering operator<=>(const Present&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend std::strong_ordering operator<=>(const U&, const Present&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator<(const Present&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator<(const U&, const Present&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator<=(const Present&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator<=(const U&, const Present&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator>(const Present&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator>(const U&, const Present&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator>=(const Present&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator>=(const U&, const Present&) = delete;

  friend constexpr bool operator==(const Present& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a == _a; })
  {
    return _lhs.value_ == _rhs;
  }

  friend constexpr bool operator==(const Type& _lhs, const Present& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a == _a; })
  {
    return _lhs == _rhs.value_;
  }

  friend constexpr bool operator!=(const Present& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a == _a; })
  {
    return !(_lhs == _rhs);
  }

  friend constexpr bool operator!=(const Type& _lhs, const Present& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a == _a; })
  {
    return !(_lhs == _rhs);
  }

  friend constexpr auto operator<=>(const Present& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && std::three_way_comparable<Type>)
  {
    return _lhs.value_ <=> _rhs;
  }

  friend constexpr auto operator<=>(const Type& _lhs, const Present& _rhs)
    requires(std::is_class_v<Type> && std::three_way_comparable<Type>)
  {
    return _lhs <=> _rhs.value_;
  }

  friend constexpr bool operator<(const Present& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a < _a; })
  {
    return _lhs.value_ < _rhs;
  }

  friend constexpr bool operator<(const Type& _lhs, const Present& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a < _a; })
  {
    return _lhs < _rhs.value_;
  }

  friend constexpr bool operator<=(const Present& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a <= _a; })
  {
    return _lhs.value_ <= _rhs;
  }

  friend constexpr bool operator<=(const Type& _lhs, const Present& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a <= _a; })
  {
    return _lhs <= _rhs.value_;
  }

  friend constexpr bool operator>(const Present& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a > _a; })
  {
    return _lhs.value_ > _rhs;
  }

  friend constexpr bool operator>(const Type& _lhs, const Present& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a > _a; })
  {
    return _lhs > _rhs.value_;
  }

  friend constexpr bool operator>=(const Present& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a >= _a; })
  {
    return _lhs.value_ >= _rhs;
  }

  friend constexpr bool operator>=(const Type& _lhs, const Present& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a >= _a; })
  {
    return _lhs >= _rhs.value_;
  }

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Present> &&
             !(std::is_class_v<Type> &&
               std::same_as<std::remove_cvref_t<U>, Type>) &&
             (!internal::is_present_v<U> ||
              std::same_as<std::remove_cvref_t<U>, Type>) &&
             (!internal::is_std_optional_v<U> ||
              std::same_as<std::remove_cvref_t<U>, Type>) &&
             !internal::is_forbidden_bool_conv_v<Type, const U&> &&
             requires(const Type& _a, const U& _b) { _a == _b; })
  constexpr bool operator==(const U& _rhs) const {
    return value_ == _rhs;
  }

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Present> &&
             !(std::is_class_v<Type> &&
               std::same_as<std::remove_cvref_t<U>, Type>) &&
             (!internal::is_present_v<U> ||
              std::same_as<std::remove_cvref_t<U>, Type>) &&
             (!internal::is_std_optional_v<U> ||
              std::same_as<std::remove_cvref_t<U>, Type>) &&
             !internal::is_forbidden_bool_conv_v<Type, const U&> &&
             requires(const Type& _a, const U& _b) { _a <=> _b; })
  constexpr auto operator<=>(const U& _rhs) const {
    return value_ <=> _rhs;
  }

  Type value_;
};

namespace internal {

template <class T>
struct UnwrapFieldImpl<Present<T>> {
  using InnerInfo = UnwrapField<T>;
  static constexpr bool is_wrapper = false;
  static constexpr bool is_commented = false;
  static constexpr bool defaulted = false;
  static constexpr bool skip_read = InnerInfo::skip_read;
  static constexpr bool skip_write = InnerInfo::skip_write;
  static constexpr bool is_attribute = InnerInfo::is_attribute;
  static constexpr PresenceMode presence = PresenceMode::present;
  using Inner = Present<T>;
  using ValueType = typename InnerInfo::ValueType;
  using DefaultValType = void;
  using RenameName = typename InnerInfo::RenameName;
};

}  // namespace internal

}  // namespace rfl

#endif  // RFL_PRESENT_HPP_
