#ifndef RFL_OMITTABLE_HPP_
#define RFL_OMITTABLE_HPP_

#include <compare>
#include <concepts>
#include <optional>
#include <type_traits>
#include <utility>

#include "internal/bool_conv_guard.hpp"
#include "internal/exceptions.hpp"
#include "internal/unwrap_field.hpp"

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

template <class T>
class Omittable;

namespace internal {

template <class T>
struct is_omittable : std::false_type {};

template <class T>
struct is_omittable<Omittable<T>> : std::true_type {};

template <class T>
inline constexpr bool is_omittable_v =
    is_omittable<std::remove_cvref_t<T>>::value;

}  // namespace internal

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
  template <class U>
  static constexpr bool is_forbidden_cmp_v =
      !std::same_as<std::remove_cvref_t<U>, Omittable> &&
      !std::same_as<std::remove_cvref_t<U>, std::remove_cvref_t<T>> &&
      !std::same_as<std::remove_cvref_t<U>, omitted_t> &&
      internal::is_forbidden_bool_conv_v<std::remove_cvref_t<T>, const U&>;

 public:
  using Type = std::remove_cvref_t<T>;
  using value_type = Type;

  constexpr Omittable() noexcept = default;

  constexpr Omittable(omitted_t) noexcept : value_() {}

  constexpr Omittable(const Type& _val)
    requires std::is_copy_constructible_v<Type>
      : value_(_val) {}

  constexpr Omittable(Type&& _val) noexcept(
      std::is_nothrow_move_constructible_v<Type>)
    requires std::is_move_constructible_v<Type>
      : value_(std::move(_val)) {}

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Omittable> &&
             !std::same_as<std::remove_cvref_t<U>, omitted_t> &&
             !std::same_as<std::remove_cvref_t<U>, std::in_place_t> &&
             internal::is_forbidden_bool_conv_v<Type, U&&>)
  Omittable(U&&) = delete;

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Omittable> &&
             (!internal::is_omittable_v<U> ||
              std::same_as<std::remove_cvref_t<U>, Type>) &&
             !std::same_as<std::remove_cvref_t<U>, omitted_t> &&
             !std::same_as<std::remove_cvref_t<U>, std::in_place_t> &&
             !internal::is_forbidden_bool_conv_v<Type, U&&> &&
             std::is_constructible_v<Type, U&&>)
  constexpr explicit(!std::is_convertible_v<U&&, Type>)
      Omittable(U&& _val) : value_(std::in_place, std::forward<U>(_val)) {}

  template <class... Args>
    requires(std::is_constructible_v<Type, Args&&...> &&
             !internal::is_forbidden_bool_emplace_v<Type, Args&&...>)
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
             internal::is_forbidden_bool_conv_v<Type, U&&>)
  Omittable& operator=(U&&) = delete;

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Omittable> &&
             (!internal::is_omittable_v<U> ||
              std::same_as<std::remove_cvref_t<U>, Type>) &&
             !std::same_as<std::remove_cvref_t<U>, omitted_t> &&
             !internal::is_forbidden_bool_conv_v<Type, U&&> &&
             std::is_constructible_v<Type, U&&> &&
             (std::is_convertible_v<U&&, Type> ||
              std::is_assignable_v<Type&, U&&>) &&
             (std::is_assignable_v<Type&, U&&> ||
              std::is_move_constructible_v<Type> ||
              std::is_copy_constructible_v<Type>))
  constexpr Omittable& operator=(U&& _val) {
    if (value_.has_value()) {
      if constexpr (std::is_assignable_v<Type&, U&&>) {
        *value_ = std::forward<U>(_val);
      } else if constexpr (std::is_move_constructible_v<Type>) {
        Type tmp(std::forward<U>(_val));
        value_.emplace(std::move(tmp));
      } else {
        Type tmp(std::forward<U>(_val));
        value_.emplace(std::as_const(tmp));
      }
    } else {
      value_.emplace(std::forward<U>(_val));
    }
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

  constexpr Type* operator->() noexcept { return value_.operator->(); }
  constexpr const Type* operator->() const noexcept {
    return value_.operator->();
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
    requires(std::is_copy_constructible_v<Type> &&
             std::is_constructible_v<Type, U&&> &&
             !internal::is_forbidden_bool_conv_v<Type, U&&>)
  constexpr Type value_or(U&& _default) const& {
    return value_.has_value() ? *value_
                              : static_cast<Type>(std::forward<U>(_default));
  }

  template <class U>
    requires(std::is_move_constructible_v<Type> &&
             std::is_constructible_v<Type, U&&> &&
             !internal::is_forbidden_bool_conv_v<Type, U&&>)
  constexpr Type value_or(U&& _default) && {
    return value_.has_value() ? std::move(*value_)
                              : static_cast<Type>(std::forward<U>(_default));
  }

  constexpr std::optional<Type>& optional() noexcept { return value_; }
  constexpr const std::optional<Type>& optional() const noexcept {
    return value_;
  }

  template <class... Args>
    requires(std::is_constructible_v<Type, Args&&...> &&
             !internal::is_forbidden_bool_emplace_v<Type, Args&&...>)
  constexpr Type& emplace(Args&&... _args) {
    return value_.emplace(std::forward<Args>(_args)...);
  }

  constexpr void reset() noexcept { value_.reset(); }

  bool operator==(const Omittable& _other) const = default;
  auto operator<=>(const Omittable& _other) const = default;

  constexpr bool operator==(omitted_t) const noexcept {
    return !value_.has_value();
  }

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator==(const Omittable&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator==(const U&, const Omittable&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator!=(const Omittable&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator!=(const U&, const Omittable&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend std::strong_ordering operator<=>(const Omittable&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend std::strong_ordering operator<=>(const U&, const Omittable&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator<(const Omittable&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator<(const U&, const Omittable&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator<=(const Omittable&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator<=(const U&, const Omittable&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator>(const Omittable&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator>(const U&, const Omittable&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator>=(const Omittable&, const U&) = delete;

  template <class U>
    requires is_forbidden_cmp_v<U>
  friend bool operator>=(const U&, const Omittable&) = delete;

  friend constexpr bool operator==(const Omittable& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a == _a; })
  {
    return _lhs.value_.has_value() && (*_lhs.value_ == _rhs);
  }

  friend constexpr bool operator==(const Type& _lhs, const Omittable& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a == _a; })
  {
    return _rhs.value_.has_value() && (_lhs == *_rhs.value_);
  }

  friend constexpr bool operator!=(const Omittable& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a == _a; })
  {
    return !(_lhs == _rhs);
  }

  friend constexpr bool operator!=(const Type& _lhs, const Omittable& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a == _a; })
  {
    return !(_lhs == _rhs);
  }

  friend constexpr auto operator<=>(const Omittable& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && std::three_way_comparable<Type>)
  {
    using Cmp = std::compare_three_way_result_t<Type>;
    return _lhs.value_.has_value()
               ? (*_lhs.value_ <=> _rhs)
               : static_cast<Cmp>(std::strong_ordering::less);
  }

  friend constexpr auto operator<=>(const Type& _lhs, const Omittable& _rhs)
    requires(std::is_class_v<Type> && std::three_way_comparable<Type>)
  {
    using Cmp = std::compare_three_way_result_t<Type>;
    return _rhs.value_.has_value()
               ? (_lhs <=> *_rhs.value_)
               : static_cast<Cmp>(std::strong_ordering::greater);
  }

  friend constexpr bool operator<(const Omittable& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a < _a; })
  {
    return !_lhs.value_.has_value() || (*_lhs.value_ < _rhs);
  }

  friend constexpr bool operator<(const Type& _lhs, const Omittable& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a < _a; })
  {
    return _rhs.value_.has_value() && (_lhs < *_rhs.value_);
  }

  friend constexpr bool operator<=(const Omittable& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a <= _a; })
  {
    return !_lhs.value_.has_value() || (*_lhs.value_ <= _rhs);
  }

  friend constexpr bool operator<=(const Type& _lhs, const Omittable& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a <= _a; })
  {
    return _rhs.value_.has_value() && (_lhs <= *_rhs.value_);
  }

  friend constexpr bool operator>(const Omittable& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a > _a; })
  {
    return _lhs.value_.has_value() && (*_lhs.value_ > _rhs);
  }

  friend constexpr bool operator>(const Type& _lhs, const Omittable& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a > _a; })
  {
    return !_rhs.value_.has_value() || (_lhs > *_rhs.value_);
  }

  friend constexpr bool operator>=(const Omittable& _lhs, const Type& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a >= _a; })
  {
    return _lhs.value_.has_value() && (*_lhs.value_ >= _rhs);
  }

  friend constexpr bool operator>=(const Type& _lhs, const Omittable& _rhs)
    requires(std::is_class_v<Type> && requires(const Type& _a) { _a >= _a; })
  {
    return !_rhs.value_.has_value() || (_lhs >= *_rhs.value_);
  }

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Omittable> &&
             !(std::is_class_v<Type> &&
               std::same_as<std::remove_cvref_t<U>, Type>) &&
             (!internal::is_omittable_v<U> ||
              std::same_as<std::remove_cvref_t<U>, Type>) &&
             (!internal::is_std_optional_v<U> ||
              std::same_as<std::remove_cvref_t<U>, Type>) &&
             !std::same_as<std::remove_cvref_t<U>, omitted_t> &&
             !internal::is_forbidden_bool_conv_v<Type, const U&> &&
             requires(const Type& _a, const U& _b) { _a == _b; })
  constexpr bool operator==(const U& _rhs) const {
    return value_.has_value() && (*value_ == _rhs);
  }

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, Omittable> &&
             !(std::is_class_v<Type> &&
               std::same_as<std::remove_cvref_t<U>, Type>) &&
             (!internal::is_omittable_v<U> ||
              std::same_as<std::remove_cvref_t<U>, Type>) &&
             (!internal::is_std_optional_v<U> ||
              std::same_as<std::remove_cvref_t<U>, Type>) &&
             !std::same_as<std::remove_cvref_t<U>, omitted_t> &&
             !internal::is_forbidden_bool_conv_v<Type, const U&> &&
             requires(const Type& _a, const U& _b) { _a <=> _b; } &&
             std::convertible_to<std::strong_ordering,
                                 decltype(std::declval<const Type&>() <=>
                                          std::declval<const U&>())>)
  constexpr auto operator<=>(const U& _rhs) const {
    using Cmp = decltype(*value_ <=> _rhs);
    return value_.has_value() ? (*value_ <=> _rhs)
                              : static_cast<Cmp>(std::strong_ordering::less);
  }

 private:
  std::optional<Type> value_;
};

namespace internal {

template <class T>
struct UnwrapFieldImpl<Omittable<T>> {
  using InnerInfo = UnwrapField<T>;
  static constexpr bool is_wrapper = false;
  static constexpr bool is_commented = false;
  static constexpr bool defaulted = false;
  static constexpr bool skip_read = InnerInfo::skip_read;
  static constexpr bool skip_write = InnerInfo::skip_write;
  static constexpr bool is_attribute = InnerInfo::is_attribute;
  static constexpr PresenceMode presence = PresenceMode::omittable;
  using Inner = Omittable<T>;
  using ValueType = typename InnerInfo::ValueType;
  using DefaultValType = void;
  using RenameName = typename InnerInfo::RenameName;
};

}  // namespace internal

}  // namespace rfl

#endif  // RFL_OMITTABLE_HPP_
