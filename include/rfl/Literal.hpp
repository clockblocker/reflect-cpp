#ifndef RFL_LITERAL_HPP_
#define RFL_LITERAL_HPP_

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "internal/StringLiteral.hpp"
#include "internal/cold.hpp"

namespace rfl {

/// Helper struct for Literal - stores a compile-time string name.
template <internal::StringLiteral _name>
struct LiteralHelper {
  constexpr static internal::StringLiteral name_ = _name;
};

template <StringLiteral... fields_>
class Literal;

namespace internal {

template <class T>
struct is_literal_type : std::false_type {};

template <StringLiteral... _s>
struct is_literal_type<Literal<_s...>> : std::true_type {};

template <class T>
inline constexpr bool is_literal_type_v = is_literal_type<T>::value;

struct LiteralNameEntry {
  std::string_view name;
  int idx;
};

/// Strict total order on string_view (length first, then unsigned-byte
/// lexicographical). Comparing length and first byte before full byte compare
/// avoids memcmp calls on most binary-search steps while staying 100%
/// constexpr-consistent between table construction and runtime lookup.
constexpr bool literal_name_less(const std::string_view _a,
                                 const std::string_view _b) noexcept {
  if (_a.size() != _b.size()) {
    return _a.size() < _b.size();
  }
  if (_a.empty()) {
    return false;
  }
  if (_a[0] != _b[0]) {
    return static_cast<unsigned char>(_a[0]) <
           static_cast<unsigned char>(_b[0]);
  }
  return _a < _b;
}

constexpr bool literal_entry_less(const LiteralNameEntry& _a,
                                  const LiteralNameEntry& _b) noexcept {
  if (_a.name.size() != _b.name.size()) {
    return _a.name.size() < _b.name.size();
  }
  const int cmp = _a.name.compare(_b.name);
  return cmp < 0 || (cmp == 0 && _a.idx < _b.idx);
}

/// O(N log N) constexpr heapsort for Literal name tables (avoids relying on
/// C++20 constexpr std::sort support in older libc++ releases). Tie-breaks
/// duplicate strings by ascending original index so lower_bound preserves
/// first-match semantics.
template <std::size_t _n>
constexpr std::array<LiteralNameEntry, _n> make_sorted_literal_table(
    const std::array<std::string_view, _n>& _names) noexcept {
  std::array<LiteralNameEntry, _n> table{};
  for (std::size_t i = 0; i < _n; ++i) {
    table[i] = LiteralNameEntry{_names[i], static_cast<int>(i)};
  }
  auto sift_down = [&](std::size_t _root, const std::size_t _end) {
    while (true) {
      std::size_t child = _root * 2 + 1;
      if (child >= _end) {
        break;
      }
      if (child + 1 < _end &&
          literal_entry_less(table[child], table[child + 1])) {
        ++child;
      }
      if (literal_entry_less(table[_root], table[child])) {
        const auto tmp = table[_root];
        table[_root] = table[child];
        table[child] = tmp;
        _root = child;
      } else {
        break;
      }
    }
  };
  for (std::size_t start = _n / 2; start > 0; --start) {
    sift_down(start - 1, _n);
  }
  for (std::size_t end = _n; end > 1; --end) {
    const auto tmp = table[0];
    table[0] = table[end - 1];
    table[end - 1] = tmp;
    sift_down(0, end - 1);
  }
  return table;
}

template <class T>
struct LiteralView {
  const T* data_ = nullptr;
  std::size_t size_ = 0;

  constexpr LiteralView() noexcept = default;
  constexpr LiteralView(const T* _data, const std::size_t _size) noexcept
      : data_(_data), size_(_size) {}
  template <std::size_t N>
  constexpr LiteralView(const std::array<T, N>& _arr) noexcept
      : data_(_arr.data()), size_(N) {}

  constexpr const T* data() const noexcept { return data_; }
  constexpr std::size_t size() const noexcept { return size_; }
  constexpr bool empty() const noexcept { return size_ == 0; }
  constexpr const T& operator[](const std::size_t _i) const noexcept {
    return data_[_i];
  }
  constexpr const T* begin() const noexcept { return data_; }
  constexpr const T* end() const noexcept { return data_ + size_; }
};

constexpr int find_literal_index_linear(
    const LiteralView<std::string_view> _names,
    const std::string_view _target) noexcept {
  for (std::size_t i = 0; i < _names.size(); ++i) {
    if (_names[i] == _target) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

constexpr int find_literal_index_binary(
    const LiteralView<LiteralNameEntry> _table,
    const std::string_view _target) noexcept {
  if (_table.empty()) {
    return -1;
  }
  std::size_t base = 0;
  std::size_t len = _table.size();
  while (len > 1) {
    const std::size_t half = len >> 1;
    base +=
        literal_name_less(_table[base + half - 1].name, _target) ? half : 0;
    len -= half;
  }
  if (_table[base].name == _target) {
    return _table[base].idx;
  }
  return -1;
}

consteval bool literal_contains_any_linear(
    const LiteralView<std::string_view> _a,
    const LiteralView<std::string_view> _b) noexcept {
  for (const auto name : _a) {
    if (find_literal_index_linear(_b, name) >= 0) {
      return true;
    }
  }
  return false;
}

consteval bool literal_contains_any_lookup(
    const LiteralView<std::string_view> _a,
    const LiteralView<LiteralNameEntry> _b_sorted) noexcept {
  for (const auto name : _a) {
    if (find_literal_index_binary(_b_sorted, name) >= 0) {
      return true;
    }
  }
  return false;
}

consteval bool literal_contains_any_sorted(
    const LiteralView<LiteralNameEntry> _a_sorted,
    const LiteralView<LiteralNameEntry> _b_sorted) noexcept {
  std::size_t i = 0;
  std::size_t j = 0;
  while (i < _a_sorted.size() && j < _b_sorted.size()) {
    if (_a_sorted[i].name == _b_sorted[j].name) {
      return true;
    }
    if (literal_name_less(_a_sorted[i].name, _b_sorted[j].name)) {
      ++i;
    } else {
      ++j;
    }
  }
  return false;
}

consteval bool literal_contains_all_linear(
    const LiteralView<std::string_view> _a,
    const LiteralView<std::string_view> _b) noexcept {
  for (const auto name : _a) {
    if (find_literal_index_linear(_b, name) < 0) {
      return false;
    }
  }
  return true;
}

consteval bool literal_contains_all_lookup(
    const LiteralView<std::string_view> _a,
    const LiteralView<LiteralNameEntry> _b_sorted) noexcept {
  for (const auto name : _a) {
    if (find_literal_index_binary(_b_sorted, name) < 0) {
      return false;
    }
  }
  return true;
}

consteval bool literal_contains_all_sorted(
    const LiteralView<LiteralNameEntry> _a_sorted,
    const LiteralView<LiteralNameEntry> _b_sorted) noexcept {
  std::size_t i = 0;
  std::size_t j = 0;
  while (i < _a_sorted.size()) {
    while (j < _b_sorted.size() &&
           literal_name_less(_b_sorted[j].name, _a_sorted[i].name)) {
      ++j;
    }
    if (j == _b_sorted.size() || _b_sorted[j].name != _a_sorted[i].name) {
      return false;
    }
    ++i;
  }
  return true;
}

consteval bool literal_has_duplicates_linear(
    const LiteralView<std::string_view> _names) noexcept {
  for (std::size_t i = 0; i < _names.size(); ++i) {
    for (std::size_t j = i + 1; j < _names.size(); ++j) {
      if (_names[i] == _names[j]) {
        return true;
      }
    }
  }
  return false;
}

consteval bool literal_has_duplicates_sorted(
    const LiteralView<LiteralNameEntry> _table) noexcept {
  for (std::size_t i = 1; i < _table.size(); ++i) {
    if (_table[i].name == _table[i - 1].name) {
      return true;
    }
  }
  return false;
}

constexpr std::strong_ordering compare_literal_sv(
    const std::string_view _a, const std::string_view _b) noexcept {
#if __cpp_lib_three_way_comparison >= 201907L
  return _a <=> _b;
#else
  const int cmp = _a.compare(_b);
  if (cmp < 0) {
    return std::strong_ordering::less;
  }
  if (cmp > 0) {
    return std::strong_ordering::greater;
  }
  return std::strong_ordering::equal;
#endif
}

inline std::vector<std::string> literal_allowed_strings_vec(
    const LiteralView<std::string_view> _names) {
  std::vector<std::string> values;
  values.reserve(_names.size());
  for (const auto name : _names) {
    values.emplace_back(name);
  }
  return values;
}

RFL_COLD inline Unexpected<Error> make_unsupported_literal_error(
    const std::string_view _str, const LiteralView<std::string_view> _names) {
  std::string msg;
  msg.reserve(80 + _str.size() + _names.size() * 8);
  msg += "Literal does not support string '";
  msg += _str;
  msg += "'. The following strings are supported: ";
  for (std::size_t i = 0; i < _names.size(); ++i) {
    if (i != 0) {
      msg += ", ";
    }
    msg += '\'';
    msg += _names[i];
    msg += '\'';
  }
  msg += '.';
  return rfl::error(std::move(msg));
}

}  // namespace internal

/// A type-safe representation of a fixed set of string values known at compile
/// time. Similar to an enum but with string values. Useful for representing
/// discriminators, status values, or any fixed set of string constants with
/// compile-time validation.
/// @tparam fields_ The compile-time string literals that this Literal can
/// represent
template <StringLiteral... fields_>
class Literal {
  template <StringLiteral...>
  friend class Literal;

 public:
  using ValueType = std::conditional_t<sizeof...(fields_) <= 255, std::uint8_t,
                                       std::uint16_t>;

  /// The number of different fields or different options that the literal
  /// can assume.
  static constexpr ValueType num_fields_ = sizeof...(fields_);

  using ReflectionType = std::string;

  /// Copy constructor - constructs a Literal from another literal with the same
  /// fields.
  /// @param _other The literal to copy from
  constexpr Literal(const Literal<fields_...>& _other) = default;

  /// Move constructor - constructs a Literal from another literal with the same
  /// fields.
  /// @param _other The literal to move from
  constexpr Literal(Literal<fields_...>&& _other) noexcept = default;

  /// Constructs a Literal from a string value.
  /// @param _str The string representing one of the literal's allowed values
  /// @throws std::bad_optional_access if the string is not one of the allowed
  /// values
  Literal(const std::string& _str) : value_(find_value(_str).value()) {}

  /// Default constructor - initializes to the first value (index 0).
  constexpr Literal() : value_(0) {}

  /// Destructor.
  ~Literal() = default;

  /// Constructs a new Literal from a compile-time string name.
  /// @tparam _name The compile-time string literal to create a Literal for
  /// @return A Literal representing the specified name
  template <internal::StringLiteral _name>
  static constexpr Literal<fields_...> make() {
    return Literal(Literal<fields_...>::template value_of<_name>());
  }

  /// Constructs a new Literal from a compile-time string name.
  /// Equivalent to make(), provided for consistency with from_value().
  /// @tparam _name The compile-time string literal to create a Literal for
  /// @return A Literal representing the specified name
  template <internal::StringLiteral _name>
  static constexpr Literal<fields_...> from_name() {
    return Literal<fields_...>::template make<_name>();
  }

  /// Constructs a new Literal from a compile-time value index.
  /// @tparam _value The index of the value (must be less than num_fields_)
  /// @return A Literal representing the value at the specified index
  template <ValueType _value>
  static constexpr Literal<fields_...> from_value() {
    static_assert(_value < num_fields_,
                  "Value cannot exceed number of fields.");
    return Literal<fields_...>(_value);
  }

  /// Constructs a new Literal from a runtime value index.
  /// @param _value The index of the value
  /// @return Result containing the Literal or an error if the value is out of
  /// range
  static Result<Literal<fields_...>> from_value(const ValueType _value) {
    if constexpr (num_fields_ > 0) {
      if (_value < num_fields_) {
        return Literal<fields_...>(_value);
      }
    }
    return error("Value cannot exceed number of fields.");
  }

  /// Determines whether the literal contains the string (runtime check).
  /// @param _str The string to check for
  /// @return true if the string is one of the allowed values, false otherwise
  static constexpr bool contains(const std::string_view _str) noexcept {
    return find_index_runtime(_str) >= 0;
  }

  /// Determines whether the literal contains the string at compile time.
  /// @tparam _name The compile-time string literal to check for
  /// @return true if the string is one of the allowed values, false otherwise
  template <internal::StringLiteral _name>
  static constexpr bool contains() {
    return find_value_of<_name>() != -1;
  }

  /// Determines whether the literal contains any of the strings in the other
  /// literal at compile time.
  /// @tparam OtherLiteralType Another Literal type to check against
  /// @return true if there is any overlap between the two literal types
  template <class OtherLiteralType>
  static constexpr bool contains_any() {
    if constexpr (num_fields_ == 0 || OtherLiteralType::num_fields_ == 0) {
      return false;
    } else if constexpr (num_fields_ > 8 &&
                         OtherLiteralType::num_fields_ > 8) {
      constexpr bool result = internal::literal_contains_any_sorted(
          SortedTable::value, OtherLiteralType::SortedTable::value);
      return result;
    } else if constexpr (OtherLiteralType::num_fields_ > 8) {
      constexpr bool result = internal::literal_contains_any_lookup(
          kNames, OtherLiteralType::SortedTable::value);
      return result;
    } else {
      constexpr bool result = internal::literal_contains_any_linear(
          kNames, OtherLiteralType::kNames);
      return result;
    }
  }

  /// Determines whether the literal contains all of the strings in the other
  /// literal at compile time.
  /// @tparam OtherLiteralType Another Literal type to check against
  /// @return true if all values of this literal exist in the other literal
  template <class OtherLiteralType>
  static constexpr bool contains_all() {
    if constexpr (num_fields_ == 0) {
      return true;
    } else if constexpr (OtherLiteralType::num_fields_ == 0) {
      return false;
    } else if constexpr (num_fields_ > 8 &&
                         OtherLiteralType::num_fields_ > 8) {
      constexpr bool result = internal::literal_contains_all_sorted(
          SortedTable::value, OtherLiteralType::SortedTable::value);
      return result;
    } else if constexpr (OtherLiteralType::num_fields_ > 8) {
      constexpr bool result = internal::literal_contains_all_lookup(
          kNames, OtherLiteralType::SortedTable::value);
      return result;
    } else {
      constexpr bool result = internal::literal_contains_all_linear(
          kNames, OtherLiteralType::kNames);
      return result;
    }
  }

  /// Determines whether the literal has duplicate strings at compile time.
  /// This is useful for checking collections of strings in other contexts.
  /// @return true if there are duplicate values in the literal
  static constexpr bool has_duplicates() {
    if constexpr (num_fields_ <= 1) {
      return false;
    } else if constexpr (num_fields_ <= 8) {
      constexpr bool result = internal::literal_has_duplicates_linear(kNames);
      return result;
    } else {
      constexpr bool result =
          internal::literal_has_duplicates_sorted(SortedTable::value);
      return result;
    }
  }

  /// Constructs a Literal from a string. Returns an error if the string
  /// cannot be found.
  /// @param _str The string to convert to a Literal
  /// @return Result containing the Literal or an error if the string is not
  /// recognized
  static Result<Literal> from_string(const std::string_view _str) {
    if constexpr (num_fields_ == 0) {
      return internal::make_unsupported_literal_error(
          _str, internal::LiteralView<std::string_view>{});
    } else {
      const int idx = find_index_runtime(_str);
      if (idx < 0) [[unlikely]] {
        return internal::make_unsupported_literal_error(_str, kNames);
      }
      return Literal<fields_...>(static_cast<ValueType>(idx));
    }
  }

  /// The name defined by the Literal (returns the string representation).
  /// @return The string value of the current literal
  std::string name() const { return std::string(name_sv()); }

  /// Returns the compile-time string view for a single-value Literal.
  /// @return The string_view of the single allowed literal value
  static constexpr std::string_view name_view() noexcept
    requires(sizeof...(fields_) == 1)
  {
    return kNames[0];
  }

  /// Returns all possible values of the literal as a std::vector<std::string>.
  /// @return A vector containing all allowed string values
  static std::vector<std::string> names() {
    if constexpr (num_fields_ == 0) {
      return {};
    } else {
      return internal::literal_allowed_strings_vec(kNames);
    }
  }

  /// Helper function to retrieve a name at compile time.
  /// @tparam _value The index of the value to retrieve
  /// @return A Literal containing just the name at the specified index
  template <int _value>
  constexpr static auto name_of() {
    constexpr auto name = find_name_within_own_fields<_value>();
    return Literal<name>();
  }

  /// Copy assignment operator - assigns from another literal.
  /// @param _other The literal to copy from
  /// @return Reference to this literal
  constexpr Literal<fields_...>& operator=(
      const Literal<fields_...>& _other) = default;

  /// Move assignment operator - assigns from another literal.
  /// @param _other The literal to move from
  /// @return Reference to this literal
  constexpr Literal<fields_...>& operator=(
      Literal<fields_...>&& _other) noexcept = default;

  /// Assigns the literal from a string.
  /// @param _str The string to assign (must be one of the allowed values)
  /// @return Reference to this literal
  /// @throws std::bad_optional_access if the string is not one of the allowed
  /// values
  Literal<fields_...>& operator=(const std::string& _str) {
    value_ = find_value(_str).value();
    return *this;
  }

  /// Three-way comparison operator for other Literals with the same fields.
  /// Compares by internal value index.
  /// @param _other The other literal to compare with
  /// @return The ordering relationship between the two literals
  constexpr auto operator<=>(const Literal<fields_...>& _other) const noexcept {
    return value() <=> _other.value();
  }

  /// Three-way comparison operator for other Literals with different fields.
  /// Compares by string name lexicographically.
  /// @tparam _fields The fields of the other Literal type
  /// @param _l2 The other literal to compare with
  /// @return The ordering relationship between the string values
  template <internal::StringLiteral... _fields>
  constexpr auto operator<=>(const Literal<_fields...>& _l2) const noexcept {
    return internal::compare_literal_sv(name_sv(), _l2.name_sv());
  }

  /// Three-way comparison operator for string_view.
  /// @param _str The string_view to compare with
  /// @return The ordering relationship between the literal's value and the
  /// string_view
  constexpr auto operator<=>(const std::string_view _str) const noexcept {
    return internal::compare_literal_sv(name_sv(), _str);
  }

  /// Three-way comparison operator for strings.
  /// @param _str The string to compare with
  /// @return The ordering relationship between the literal's value and the
  /// string
  auto operator<=>(const std::string& _str) const noexcept {
    return internal::compare_literal_sv(name_sv(), _str);
  }

  /// Three-way comparison operator for const char*.
  /// @param _str The C-string to compare with
  /// @return The ordering relationship between the literal's value and the
  /// string
  constexpr auto operator<=>(const char* _str) const noexcept {
    return internal::compare_literal_sv(name_sv(), std::string_view(_str));
  }

  /// Equality operator - works with Literals, strings, and other comparable
  /// types.
  /// @tparam Other The type to compare with
  /// @param _other The value to compare with
  /// @return true if the values are equal
  template <class Other>
  constexpr bool operator==(const Other& _other) const {
    if constexpr (std::is_same_v<Other, Literal<fields_...>>) {
      return value_ == _other.value_;
    } else if constexpr (internal::is_literal_type_v<Other>) {
      return name_sv() == _other.name_sv();
    } else if constexpr (std::is_same_v<Other, std::string> ||
                         std::is_same_v<Other, std::string_view>) {
      return name_sv() == _other;
    } else if constexpr (std::is_same_v<std::decay_t<Other>, const char*> ||
                         std::is_same_v<std::decay_t<Other>, char*>) {
      return name_sv() == std::string_view(_other);
    } else {
      return (*this <=> _other) == 0;
    }
  }

  /// Alias for .name() - returns the string representation for reflection.
  /// @return The string value of the current literal
  std::string reflection() const { return name(); }

  /// Returns the number of fields in the Literal.
  /// @return The total number of possible values this literal can hold
  static constexpr std::size_t size() { return num_fields_; }

  /// Alias for .name() - returns the string representation.
  /// @return The string value of the current literal
  std::string str() const { return name(); }

  /// Alias for .names() - returns all possible string values.
  /// @return A vector containing all allowed string values
  static std::vector<std::string> strings() { return names(); }

  /// Returns the value actually contained in the Literal (the internal index).
  /// @return The index representing the current value
  constexpr ValueType value() const noexcept { return value_; }

  /// Returns the value index of the string literal in the template at compile
  /// time.
  /// @tparam _name The compile-time string literal to get the index for
  /// @return The index of the specified name
  template <internal::StringLiteral _name>
  static constexpr ValueType value_of() {
    constexpr int value = find_value_of<_name>();
    static_assert(value >= 0, "String not supported.");
    return static_cast<ValueType>(value);
  }

 private:
  static constexpr std::array<std::string_view, num_fields_> kNames = {
      fields_.string_view()...};

  struct SortedTable {
    static constexpr std::array<internal::LiteralNameEntry, num_fields_> value =
        internal::make_sorted_literal_table(kNames);
  };

  /// Only the static methods are allowed to access this constructor.
  /// @param _value The internal value index
  constexpr Literal(const ValueType _value) noexcept : value_(_value) {}

  /// Returns the string_view of the current value in O(1) without allocation.
  constexpr std::string_view name_sv() const noexcept {
    if constexpr (num_fields_ == 0) {
      return std::string_view{};
    } else {
      return value_ < num_fields_ ? kNames[value_] : std::string_view{};
    }
  }

  /// Finds the name at index _i at compile time within the Literal's own
  /// fields.
  template <int _i>
  constexpr static auto find_name_within_own_fields() {
    static_assert(_i >= 0 && _i < static_cast<int>(num_fields_),
                  "Index out of bounds.");
    constexpr std::string_view sv = kNames[static_cast<std::size_t>(_i)];
    return internal::StringLiteral<sv.size() + 1>(sv);
  }

  /// Finds the index associated with the string, or -1 if not found.
  static constexpr int find_index_runtime(
      const std::string_view _str) noexcept {
    if constexpr (num_fields_ == 0) {
      return -1;
    } else if constexpr (num_fields_ <= 8) {
      return internal::find_literal_index_linear(kNames, _str);
    } else {
      return internal::find_literal_index_binary(SortedTable::value, _str);
    }
  }

  /// Finds the correct value associated with
  /// the string at run time.
  static Result<ValueType> find_value(const std::string_view _str) {
    if constexpr (num_fields_ == 0) {
      return internal::make_unsupported_literal_error(
          _str, internal::LiteralView<std::string_view>{});
    } else {
      const int idx = find_index_runtime(_str);
      if (idx < 0) [[unlikely]] {
        return internal::make_unsupported_literal_error(_str, kNames);
      }
      return static_cast<ValueType>(idx);
    }
  }

  /// Finds the value of a string literal at compile time.
  template <internal::StringLiteral _name>
  static constexpr int find_value_of() {
    if constexpr (num_fields_ == 0) {
      return -1;
    } else if constexpr (num_fields_ <= 8) {
      constexpr int idx =
          internal::find_literal_index_linear(kNames, _name.string_view());
      return idx;
    } else {
      constexpr int idx = internal::find_literal_index_binary(
          SortedTable::value, _name.string_view());
      return idx;
    }
  }

  static_assert(sizeof...(fields_) <= std::numeric_limits<ValueType>::max(),
                "Too many fields.");

 private:
  /// The underlying value.
  ValueType value_;
};

/// Helper function to retrieve a name at compile time.
template <class LiteralType, int _value>
inline constexpr auto name_of() {
  return LiteralType::template name_of<_value>();
}

/// Helper function to retrieve a value at compile time.
template <class LiteralType, internal::StringLiteral _name>
inline constexpr auto value_of() {
  return LiteralType::template value_of<_name>();
}

}  // namespace rfl

namespace std {
template <rfl::internal::StringLiteral... fields>
struct hash<rfl::Literal<fields...>> {
  std::size_t operator()(const rfl::Literal<fields...>& _l) const noexcept {
    return hash<int>()(static_cast<int>(_l.value()));
  }
};

}  // namespace std

#endif  // RFL_LITERAL_HPP_
