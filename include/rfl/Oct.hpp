#ifndef RFL_OCT_HPP_
#define RFL_OCT_HPP_

#include <cstddef>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>

namespace rfl {

/// Used to define a field in the NamedTuple.
template <class T>
  requires std::is_integral_v<T>
struct Oct {
  /// The underlying type.
  using Type = T;

  using ReflectionType = std::string;

  Oct() : value_(0) {}

  Oct(const Type& _value) : value_(_value) {}

  Oct(Oct<T>&& _other) noexcept = default;

  Oct(const Oct<T>& _other) = default;

  template <class U>
  Oct(const Oct<U>& _other) : value_(_other.get()) {}

  template <class U>
  Oct(Oct<U>&& _other) : value_(_other.get()) {}

  template <class U>
    requires std::is_convertible_v<U, Type>
  Oct(const U& _value) : value_(_value) {}

  template <class U>
    requires std::is_convertible_v<U, Type>
  Oct(U&& _value) noexcept(std::is_nothrow_constructible_v<Type, U&&>)
      : value_(std::forward<U>(_value)) {}

  template <class U>
    requires std::is_convertible_v<U, Type>
  Oct(const Oct<U>& _other) : value_(_other.value()) {}

  Oct(const std::string& _str) : value_(parse_oct(_str)) {}

  ~Oct() = default;

  /// Returns the underlying object.
  const Type& get() const noexcept { return value_; }

  /// Returns the underlying object.
  Type& get() noexcept { return value_; }

  /// Returns the underlying object.
  Type& operator*() noexcept { return value_; }

  /// Returns the underlying object.
  const Type& operator*() const noexcept { return value_; }

  /// Returns the underlying object.
  Type& operator()() noexcept { return value_; }

  /// Returns the underlying object.
  const Type& operator()() const noexcept { return value_; }

  /// Pointer to the underlying value.
  /// @return Pointer to the stored value
  Type* operator->() noexcept { return &value_; }

  /// Pointer to the underlying value (const).
  /// @return Const pointer to the stored value
  const Type* operator->() const noexcept { return &value_; }

  /// Assigns the underlying object.
  auto& operator=(const Type& _value) {
    value_ = _value;
    return *this;
  }

  /// Assigns the underlying object.
  template <class U>
    requires std::is_convertible_v<U, Type>
  auto& operator=(const U& _value) {
    value_ = _value;
    return *this;
  }

  /// Assigns the underlying object.
  Oct<T>& operator=(const Oct<T>& _other) = default;

  /// Assigns the underlying object.
  Oct<T>& operator=(Oct<T>&& _other) = default;

  /// Assigns the underlying object.
  template <class U>
  auto& operator=(const Oct<U>& _other) {
    value_ = _other.get();
    return *this;
  }

  /// Assigns the underlying object.
  template <class U>
  auto& operator=(const std::string& _str) {
    value_ = parse_oct(_str);
    return *this;
  }

  /// Assigns the underlying object.
  template <class U>
  auto& operator=(Oct<U>&& _other) {
    value_ = std::forward<T>(_other.value_);
    return *this;
  }

  /// Necessary for the automated parsing to work.
  std::string reflection() const {
    if constexpr (std::is_same_v<Type, bool>) {
      return value_ ? "1" : "0";
    } else {
      using Unsigned = std::make_unsigned_t<Type>;
      using Promoted = std::conditional_t<sizeof(Unsigned) < sizeof(unsigned int),
                                          unsigned int, Unsigned>;
      auto u = static_cast<Promoted>(static_cast<Unsigned>(value_));
      if (u == 0) {
        return "0";
      }
      char buf[sizeof(Unsigned) * 3];
      char* ptr = buf + sizeof(buf);
      while (u != 0) {
        *--ptr = static_cast<char>('0' + (u & 7U));
        u >>= 3U;
      }
      return std::string(ptr, static_cast<std::size_t>((buf + sizeof(buf)) - ptr));
    }
  }

  /// Assigns the underlying object.
  void set(const Type& _value) { value_ = _value; }

  /// Returns the underlying value as a string, alias for .reflection().
  std::string str() const { return reflection(); }

  /// Returns the underlying object.
  Type& value() noexcept { return value_; }

  /// Returns the underlying object.
  const Type& value() const noexcept { return value_; }

  /// The underlying value.
  Type value_;

 private:
  static Type parse_oct(const std::string& _str) noexcept {
    std::size_t pos = 0;
    const std::size_t len = _str.size();
    while (pos < len && (_str[pos] == ' ' || _str[pos] == '\t' ||
                         _str[pos] == '\n' || _str[pos] == '\r' ||
                         _str[pos] == '\f' || _str[pos] == '\v')) {
      ++pos;
    }
    bool negative = false;
    bool explicit_plus = false;
    if (pos < len && (_str[pos] == '+' || _str[pos] == '-')) {
      negative = (_str[pos] == '-');
      explicit_plus = (_str[pos] == '+');
      ++pos;
    }
    if constexpr (std::is_same_v<Type, bool>) {
      static_cast<void>(negative);
      static_cast<void>(explicit_plus);
      bool any = false;
      bool nonzero = false;
      while (pos < len) {
        const char c = _str[pos];
        if (c < '0' || c > '7') {
          break;
        }
        any = true;
        if (c != '0') {
          nonzero = true;
        }
        ++pos;
      }
      return any && nonzero;
    } else {
      using Unsigned = std::make_unsigned_t<Type>;
      using Promoted = std::conditional_t<sizeof(Unsigned) < sizeof(unsigned int),
                                          unsigned int, Unsigned>;
      constexpr Unsigned kShiftLimit = static_cast<Unsigned>(
          static_cast<Promoted>((std::numeric_limits<Unsigned>::max)()) >> 3U);
      Unsigned acc = 0;
      bool any = false;
      bool overflow = false;
      while (pos < len) {
        const char c = _str[pos];
        if (c < '0' || c > '7') {
          break;
        }
        any = true;
        if (acc > kShiftLimit) {
          overflow = true;
        } else {
          acc = static_cast<Unsigned>(
              (static_cast<Promoted>(acc) << 3U) |
              static_cast<Promoted>(c - '0'));
        }
        ++pos;
      }
      if (!any) {
        return static_cast<Type>(0);
      }
      if (overflow) {
        if constexpr (std::is_signed_v<Type>) {
          return negative ? (std::numeric_limits<Type>::min)()
                          : (std::numeric_limits<Type>::max)();
        } else {
          return (std::numeric_limits<Type>::max)();
        }
      }
      if (negative) {
        if constexpr (std::is_signed_v<Type>) {
          constexpr Unsigned kMinAbs = static_cast<Unsigned>(
              static_cast<Promoted>((std::numeric_limits<Type>::max)()) +
              Promoted{1});
          if (acc > kMinAbs) {
            return (std::numeric_limits<Type>::min)();
          }
        }
        acc = static_cast<Unsigned>(Promoted{0} - static_cast<Promoted>(acc));
      } else if constexpr (std::is_signed_v<Type>) {
        if (explicit_plus &&
            acc > static_cast<Unsigned>((std::numeric_limits<Type>::max)())) {
          return (std::numeric_limits<Type>::max)();
        }
      } else {
        static_cast<void>(explicit_plus);
      }
      return static_cast<Type>(acc);
    }
  }
};

}  // namespace rfl

#endif  // RFL_FIELD_HPP_
