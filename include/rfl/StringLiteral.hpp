#ifndef RFL_STRINGLITERAL_HPP_
#define RFL_STRINGLITERAL_HPP_

#include <array>
#include <concepts>
#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>

namespace rfl {

/// Normal strings cannot be used as template parameters, but this can.
/// Used for compile-time field names, literals, descriptions, and patterns.
template <std::size_t N>
struct StringLiteral {
  static_assert(
      N >= 1,
      "rfl::StringLiteral<N> requires N >= 1 (including the null terminator).");

  /// Constrained via template type parameters rather than a requires-fold
  /// over decltype of the function parameter pack: the latter crashes
  /// clang 21/22 in C++26 mode (llvm/llvm-project#198052, #205000).
  template <std::same_as<char>... Chars>
    requires(sizeof...(Chars) == 0 || sizeof...(Chars) == N - 1)
  constexpr StringLiteral(const Chars... _chars) noexcept
      : arr_{_chars..., '\0'} {}

  constexpr StringLiteral(const std::array<char, N> _arr) noexcept
      : arr_(_arr) {
    arr_[N - 1] = '\0';
  }

  constexpr StringLiteral(const char (&_str)[N]) noexcept {
    for (std::size_t i = 0; i < N - 1; ++i) {
      arr_[i] = _str[i];
    }
    arr_[N - 1] = '\0';
  }

  constexpr StringLiteral(const std::string_view _str) noexcept {
    const std::size_t n = _str.size() < N - 1 ? _str.size() : N - 1;
    for (std::size_t i = 0; i < n; ++i) {
      arr_[i] = _str[i];
    }
  }

  template <class T>
    requires(std::is_same_v<T, const char*> || std::is_same_v<T, char*>)
  explicit constexpr StringLiteral(T _data) noexcept {
    if (_data == nullptr) {
      return;
    }
    for (std::size_t i = 0; i < N - 1 && _data[i] != '\0'; ++i) {
      arr_[i] = _data[i];
    }
  }

  /// Returns the value as a string of fixed length `N - 1`.
  std::string str() const { return std::string(string_view()); }

  /// Returns a fixed-length `std::string_view` of `N - 1` characters
  /// (excluding the guaranteed trailing NUL terminator at `arr_[N - 1]`).
  constexpr std::string_view string_view() const noexcept {
    return std::string_view(std::data(arr_), N - 1);
  }

  static constexpr std::size_t length = N - 1;

  std::array<char, N> arr_{};
};

template <std::size_t N1, std::size_t N2>
constexpr inline bool operator==(const StringLiteral<N1>& _first,
                                 const StringLiteral<N2>& _second) noexcept {
  if constexpr (N1 != N2) {
    return false;
  } else {
    return _first.string_view() == _second.string_view();
  }
}

template <std::size_t N1, std::size_t N2>
constexpr inline bool operator!=(const StringLiteral<N1>& _first,
                                 const StringLiteral<N2>& _second) noexcept {
  return !(_first == _second);
}

/// Concatenates two StringLiterals at compile time (or runtime) into a
/// null-terminated StringLiteral of combined length.
template <std::size_t N1, std::size_t N2>
  requires(N1 >= 1 && N2 >= 1)
constexpr inline StringLiteral<N1 + N2 - 1> operator+(
    const StringLiteral<N1>& _first,
    const StringLiteral<N2>& _second) noexcept {
  std::array<char, N1 + N2 - 1> arr{};
  for (std::size_t i = 0; i < N1 - 1; ++i) {
    arr[i] = _first.arr_[i];
  }
  for (std::size_t i = 0; i < N2 - 1; ++i) {
    arr[N1 - 1 + i] = _second.arr_[i];
  }
  return StringLiteral<N1 + N2 - 1>(arr);
}

}  // namespace rfl

#endif
