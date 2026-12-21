#ifndef RFL_INTERNAL_RADIX_HPP_
#define RFL_INTERNAL_RADIX_HPP_

#include <cstddef>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>

namespace rfl::internal {

template <unsigned int Base, class T>
  requires(Base == 8 || Base == 16) && std::is_integral_v<T>
inline std::string format_radix(const T _value) {
  static constexpr char kDigits[] = "0123456789abcdef";
  using BaseT = std::remove_cv_t<T>;
  if constexpr (std::is_same_v<BaseT, bool>) {
    return _value ? "1" : "0";
  } else {
    using Unsigned = std::make_unsigned_t<BaseT>;
    Unsigned u = static_cast<Unsigned>(_value);
    if (u == 0) {
      return "0";
    }
    constexpr unsigned int kBitsPerDigit = Base == 16 ? 4U : 3U;
    constexpr std::size_t kBufSize =
        (static_cast<std::size_t>(std::numeric_limits<Unsigned>::digits) +
         kBitsPerDigit - 1) /
        kBitsPerDigit;
    char buf[kBufSize];
    std::size_t pos = kBufSize;
    while (u != 0) {
      buf[--pos] = kDigits[u & (Base - 1U)];
      u >>= kBitsPerDigit;
    }
    return std::string(buf + pos, kBufSize - pos);
  }
}

template <unsigned int Base, class T>
  requires(Base == 8 || Base == 16) && std::is_integral_v<T>
inline std::remove_cv_t<T> parse_radix(const std::string_view _str) noexcept {
  using BaseT = std::remove_cv_t<T>;
  std::size_t i = 0;
  const std::size_t n = _str.size();
  while (i < n && (_str[i] == ' ' || _str[i] == '\t' || _str[i] == '\n' ||
                   _str[i] == '\r' || _str[i] == '\f' || _str[i] == '\v')) {
    ++i;
  }
  bool negative = false;
  bool explicit_plus = false;
  if (i < n && (_str[i] == '-' || _str[i] == '+')) {
    negative = (_str[i] == '-');
    explicit_plus = (_str[i] == '+');
    ++i;
  }
  if constexpr (Base == 16) {
    if (i + 1 < n && _str[i] == '0' &&
        (_str[i + 1] == 'x' || _str[i + 1] == 'X')) {
      i += 2;
    }
  }
  if constexpr (std::is_same_v<BaseT, bool>) {
    if (i >= n) {
      return false;
    }
    unsigned long long acc = 0;
    bool has_digit = false;
    bool overflow = false;
    while (i < n) {
      const char c = _str[i];
      unsigned int d = Base;
      if (c >= '0' && c <= (Base == 16 ? '9' : '7')) {
        d = static_cast<unsigned int>(c - '0');
      } else if constexpr (Base == 16) {
        if (c >= 'a' && c <= 'f') {
          d = static_cast<unsigned int>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
          d = static_cast<unsigned int>(c - 'A' + 10);
        }
      }
      if (d >= Base) {
        break;
      }
      has_digit = true;
      if (acc > ((std::numeric_limits<unsigned long long>::max)() - d) / Base) {
        overflow = true;
      } else {
        acc = acc * Base + d;
      }
      ++i;
    }
    if (!has_digit) {
      return false;
    }
    if (overflow || acc > 1) {
      return true;
    }
    return acc != 0;
  } else {
    using Unsigned = std::make_unsigned_t<BaseT>;
    using Acc =
        std::conditional_t<(sizeof(Unsigned) < sizeof(unsigned long long)),
                           unsigned long long, Unsigned>;
    Acc acc = 0;
    bool has_digit = false;
    bool overflow = false;
    const Acc max_u = static_cast<Acc>((std::numeric_limits<Unsigned>::max)());
    while (i < n) {
      const char c = _str[i];
      unsigned int d = Base;
      if (c >= '0' && c <= (Base == 16 ? '9' : '7')) {
        d = static_cast<unsigned int>(c - '0');
      } else if constexpr (Base == 16) {
        if (c >= 'a' && c <= 'f') {
          d = static_cast<unsigned int>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
          d = static_cast<unsigned int>(c - 'A' + 10);
        }
      }
      if (d >= Base) {
        break;
      }
      has_digit = true;
      if (acc > (max_u - d) / Base) {
        overflow = true;
      } else {
        acc = acc * Base + d;
      }
      ++i;
    }
    if (!has_digit) {
      return static_cast<BaseT>(0);
    }
    if constexpr (std::is_signed_v<BaseT>) {
      const Acc max_pos = static_cast<Acc>((std::numeric_limits<BaseT>::max)());
      const Acc max_neg = max_pos + 1;
      if (negative) {
        if (overflow || acc >= max_neg) {
          return (std::numeric_limits<BaseT>::min)();
        }
        return static_cast<BaseT>(static_cast<Unsigned>(0) -
                                  static_cast<Unsigned>(acc));
      }
      if (overflow) {
        return (std::numeric_limits<BaseT>::max)();
      }
      if (explicit_plus && acc > max_pos) {
        return (std::numeric_limits<BaseT>::max)();
      }
      return static_cast<BaseT>(static_cast<Unsigned>(acc));
    } else {
      if (overflow) {
        return (std::numeric_limits<BaseT>::max)();
      }
      if (negative) {
        return static_cast<BaseT>(static_cast<Unsigned>(0) -
                                  static_cast<Unsigned>(acc));
      }
      return static_cast<BaseT>(acc);
    }
  }
}

}  // namespace rfl::internal

#endif  // RFL_INTERNAL_RADIX_HPP_
