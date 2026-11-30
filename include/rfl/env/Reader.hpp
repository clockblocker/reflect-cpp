#ifndef RFL_ENV_READER_HPP_
#define RFL_ENV_READER_HPP_

#include <locale.h>

#include <algorithm>
#include <charconv>
#include <clocale>
#include <concepts>
#include <cstddef>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "../Result.hpp"

#if defined(__APPLE__)
#include <crt_externs.h>
inline char** get_environ() noexcept { return *_NSGetEnviron(); }
#elif defined(_WIN32)
#include <stdlib.h>
inline char** get_environ() noexcept { return _environ; }
#else
extern char** environ;
inline char** get_environ() noexcept { return environ; }
#endif

namespace rfl::env {

/// Represents a ENV variable that can be a direct value or a path in the
/// argument map. The `path` represents the hierarchical key (e.g.,
/// "DATABASE_HOST").
struct InputEnvVarType {
  std::string path;
};

/// Represents a ENV object with a prefix path for accessing nested fields.
/// All child fields will be prefixed with this path.
struct InputEnvObjectType {
  std::string prefix;
};

/// Represents a ENV array containing multiple string values.
struct InputEnvArrayType {
  std::string prefix;
};

namespace internal {

template <class T>
  requires std::same_as<T, std::string>
rfl::Result<T> parse_value_cstr(const char* _data, const std::size_t _size,
                                const std::string&) noexcept {
  return std::string(_data, _size);
}

template <class T>
  requires std::same_as<T, bool>
rfl::Result<T> parse_value_cstr(const char* _data, const std::size_t _size,
                                const std::string& _path) noexcept {
  const std::string_view sv(_data, _size);
  if (sv.empty() || sv == "true" || sv == "1") {
    return true;
  }
  if (sv == "false" || sv == "0") {
    return false;
  }
  return error("Could not cast '" + std::string(sv) + "' to boolean for key '" +
               _path + "'.");
}

// std::from_chars for float/double is unavailable in Apple libc++.
// std::strtod depends on the C locale (LC_NUMERIC), so "3.14" can fail
// under locales that use comma as decimal separator.
// Use strtod_l with an explicit "C" locale on all platforms for consistency.
// Precondition: _data is null-terminated at _data[_size] == '\0'.
template <class T>
  requires(std::is_floating_point_v<T>)
rfl::Result<T> parse_value_cstr(const char* _data, const std::size_t _size,
                                const std::string& _path) noexcept {
  char* end = nullptr;
#ifdef _WIN32
  const auto c_locale = _create_locale(LC_NUMERIC, "C");
  const double value = _strtod_l(_data, &end, c_locale);
  _free_locale(c_locale);
#else
  const auto c_locale = newlocale(LC_NUMERIC_MASK, "C", nullptr);
  const double value = strtod_l(_data, &end, c_locale);
  freelocale(c_locale);
#endif
  if (end != _data + _size) {
    return error("Could not cast '" + std::string(_data, _size) +
                 "' to floating point for key '" + _path + "'.");
  }
  return static_cast<T>(value);
}

template <class T>
  requires(std::is_integral_v<T> && !std::same_as<T, bool>)
rfl::Result<T> parse_value_cstr(const char* _data, const std::size_t _size,
                                const std::string& _path) noexcept {
  T value;
  const auto [ptr, ec] = std::from_chars(_data, _data + _size, value);
  if (ec != std::errc() || ptr != _data + _size) {
    return error("Could not cast '" + std::string(_data, _size) +
                 "' to integer for key '" + _path + "'.");
  }
  return value;
}

}  // namespace internal

// --- Constrained overloads for string-to-type parsing ---

/// Parses a string value to std::string (identity function).
/// @tparam T Must be std::string
/// @param _str The string to parse
/// @param _path The ENV argument path (unused for strings)
/// @return The string unchanged
template <class T>
  requires std::same_as<T, std::string>
rfl::Result<T> parse_value(const std::string& _str,
                           const std::string&) noexcept {
  return _str;
}

/// Parses a string value to boolean.
/// Accepts: empty/"true"/"1" → true, "false"/"0" → false.
/// @tparam T Must be bool
/// @param _str The string to parse
/// @param _path The ENV argument path (for error messages)
/// @return A Result containing the boolean value or an error
template <class T>
  requires std::same_as<T, bool>
rfl::Result<T> parse_value(const std::string& _str,
                           const std::string& _path) noexcept {
  return internal::parse_value_cstr<T>(_str.c_str(), _str.size(), _path);
}

/// Parses a string value to a floating-point number.
/// Uses locale-independent parsing (C locale) to ensure "3.14" works
/// consistently.
/// @tparam T Must be a floating-point type (float, double, long double)
/// @param _str The string to parse
/// @param _path The ENV argument path (for error messages)
/// @return A Result containing the parsed number or an error
template <class T>
  requires(std::is_floating_point_v<T>)
rfl::Result<T> parse_value(const std::string& _str,
                           const std::string& _path) noexcept {
  return internal::parse_value_cstr<T>(_str.c_str(), _str.size(), _path);
}

/// Parses a string value to an integral type (excluding bool).
/// Uses std::from_chars for efficient and locale-independent parsing.
/// @tparam T Must be an integral type other than bool
/// @param _str The string to parse
/// @param _path The ENV argument path (for error messages)
/// @return A Result containing the parsed integer or an error
template <class T>
  requires(std::is_integral_v<T> && !std::same_as<T, bool>)
rfl::Result<T> parse_value(const std::string& _str,
                           const std::string& _path) noexcept {
  return internal::parse_value_cstr<T>(_str.c_str(), _str.size(), _path);
}

/// Parser for environment variables. Provides methods to read fields from ENV
/// arrays and objects, check for empty variables, and convert string values to
/// basic C++ types.
struct Reader {
  using InputArrayType = InputEnvArrayType;
  using InputObjectType = InputEnvObjectType;
  using InputVarType = InputEnvVarType;

  template <class T>
  static constexpr bool has_custom_constructor = false;

  /// Snapshots the current process environment once into a sorted table so
  /// all subsequent lookups and prefix scans run in O(log E) time.
  Reader() { snapshot_environ(); }

  /// Gets a specific element from a ENV array by index.
  /// @param _idx The index of the element to retrieve
  /// @param _arr The ENV array
  /// @return A Result containing the element as a CliVarType or an error if out
  /// of bounds
  rfl::Result<InputVarType> get_field_from_array(
      const size_t _idx, const InputArrayType& _arr) const noexcept {
    return InputVarType{.path = _arr.prefix + std::to_string(_idx)};
  }

  /// Gets a specific field from a ENV object by name.
  /// Constructs a child path by appending the field name to the object's
  /// prefix.
  /// @param _name The field name
  /// @param _obj The ENV object
  /// @return A Result containing a CliVarType for accessing the field
  rfl::Result<InputVarType> get_field_from_object(
      const std::string& _name, const InputObjectType& _obj) const noexcept {
    const auto child_path = _obj.prefix.empty() ? _name : _obj.prefix + _name;
    return InputVarType{.path = child_path};
  }

  /// Checks if a ENV variable is empty (has no value).
  /// A variable is empty if there's no direct value and no matching key in the
  /// argument map.
  /// @param _var The ENV variable to check
  /// @return true if the variable is empty, false otherwise
  bool is_empty(const InputVarType& _var) const noexcept {
    if (_var.path.empty()) {
      return true;
    }
    const auto it = lower_bound_key(_var.path);
    if (it == entries_.end()) {
      return true;
    }
    if (compare_keys(key_view(*it), _var.path) == 0) {
      return false;
    }
    if (compare_key_with_underscore_prefix(key_view(*it), _var.path) < 0) {
      const auto prefix_it = std::lower_bound(
          it + 1, entries_.end(), std::string_view(_var.path),
          [this](const Entry& _entry, const std::string_view _base) noexcept {
            return compare_key_with_underscore_prefix(key_view(_entry), _base) <
                   0;
          });
      return prefix_it == entries_.end() ||
             !starts_with_underscore_prefix(key_view(*prefix_it), _var.path);
    }
    return !starts_with_underscore_prefix(key_view(*it), _var.path);
  }

  /// Reads all elements from a ENV array using the provided array reader.
  /// @tparam ArrayReader The type of reader that processes individual array
  /// elements
  /// @param _array_reader The reader object that processes each element
  /// @param _arr The ENV array to read from
  /// @return std::nullopt on success, or an Error if reading fails
  template <class ArrayReader>
  std::optional<Error> read_array(const ArrayReader& _array_reader,
                                  const InputArrayType& _arr) const noexcept {
    size_t idx = 0;
    while (true) {
      const auto var = InputVarType{.path = _arr.prefix + std::to_string(idx)};
      if (is_empty(var)) {
        break;
      }
      auto err = _array_reader.read(var);
      if (err) {
        return err;
      }
      ++idx;
    }
    return std::nullopt;
  }

  /// Reads all fields from a ENV object using the provided object reader.
  /// Iterates through all arguments with the object's prefix and extracts child
  /// field names.
  /// @tparam ObjectReader The type of reader that processes individual object
  /// fields
  /// @param _object_reader The reader object that processes each field
  /// @param _obj The ENV object to read from
  /// @return std::nullopt on success, or an Error if reading fails
  template <class ObjectReader>
  std::optional<Error> read_object(const ObjectReader& _object_reader,
                                   const InputObjectType& _obj) const noexcept {
    constexpr bool has_view_type =
        requires { typename std::remove_cvref_t<ObjectReader>::ViewType; };

    if constexpr (has_view_type) {
      using ViewType = typename std::remove_cvref_t<ObjectReader>::ViewType;
      using NamesType = typename ViewType::Names;
      const auto names = NamesType::names();
      for (const auto& name : names) {
        const auto var = InputVarType{
            .path = _obj.prefix.empty() ? name : _obj.prefix + name};
        if (!is_empty(var)) {
          _object_reader.read(std::string_view(name), var);
        }
      }

    } else {
      for (auto it = lower_bound_key(_obj.prefix);
           it != entries_.end() && starts_with_key(key_view(*it), _obj.prefix);
           ++it) {
        const auto key = key_view(*it);
        const auto name = key.substr(_obj.prefix.size());
        const auto var = InputVarType{.path = std::string(key)};
        _object_reader.read(name, var);
      }
    }

    return std::nullopt;
  }

  /// Converts a ENV variable to a basic C++ type by parsing the string value.
  /// @tparam T The target type to convert to
  /// @param _var The ENV variable containing the string value
  /// @return A Result containing the converted value or an error
  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType& _var) const noexcept {
    const auto* entry = find_entry(_var.path);
    if (entry == nullptr) {
      return error("No value for key '" + _var.path + "'.");
    }
    return internal::parse_value_cstr<T>(value_cstr(*entry), entry->val_len,
                                         _var.path);
  }

  /// Converts a ENV variable to an array by splitting the value on commas.
  /// @param _var The ENV variable containing a comma-delimited string
  /// @return A Result containing a CliArrayType with the split values
  rfl::Result<InputArrayType> to_array(
      const InputVarType& _var) const noexcept {
    const auto prefix = _var.path.empty() ? std::string("") : _var.path + "_";
    return InputArrayType{.prefix = prefix};
  }

  /// Converts a ENV variable to an object for reading nested fields.
  /// Creates a EnvObjectType with an appropriate prefix for child field access.
  /// @param _var The ENV variable representing the object
  /// @return A Result containing a CliObjectType or an error
  rfl::Result<InputObjectType> to_object(
      const InputVarType& _var) const noexcept {
    const auto prefix = _var.path.empty() ? std::string("") : _var.path + "_";
    return InputObjectType{.prefix = prefix};
  }

  /// Custom constructors are not supported for ENV parsing.
  /// @tparam T The type to construct (unused)
  /// @param _var The ENV variable (unused)
  /// @return Always returns an error
  template <class T>
  rfl::Result<T> use_custom_constructor(const InputVarType&) const noexcept {
    return error("Custom constructors are not supported for ENV parsing.");
  }

 private:
  struct Entry {
    std::size_t key_off;
    std::size_t key_len;
    std::size_t val_off;
    std::size_t val_len;
  };

  static unsigned char normalize_key_char(const char _c) noexcept {
    const auto uc = static_cast<unsigned char>(_c);
#ifdef _WIN32
    if (uc >= static_cast<unsigned char>('a') &&
        uc <= static_cast<unsigned char>('z')) {
      return static_cast<unsigned char>(uc - ('a' - 'A'));
    }
#endif
    return uc;
  }

  static int compare_keys(const std::string_view _a,
                          const std::string_view _b) noexcept {
#ifdef _WIN32
    const auto min_len = _a.size() < _b.size() ? _a.size() : _b.size();
    for (std::size_t i = 0; i < min_len; ++i) {
      const auto ca = normalize_key_char(_a[i]);
      const auto cb = normalize_key_char(_b[i]);
      if (ca != cb) {
        return ca < cb ? -1 : 1;
      }
    }
    if (_a.size() < _b.size()) {
      return -1;
    }
    if (_a.size() > _b.size()) {
      return 1;
    }
    return 0;
#else
    return _a.compare(_b);
#endif
  }

  static bool starts_with_key(const std::string_view _key,
                              const std::string_view _prefix) noexcept {
    if (_key.size() < _prefix.size()) {
      return false;
    }
    return compare_keys(_key.substr(0, _prefix.size()), _prefix) == 0;
  }

  static int compare_key_with_underscore_prefix(
      const std::string_view _key, const std::string_view _base) noexcept {
    const auto n = _base.size();
    const auto prefix_cmp =
        compare_keys(_key.substr(0, _key.size() < n ? _key.size() : n), _base);
    if (prefix_cmp != 0) {
      return prefix_cmp;
    }
    if (_key.size() == n) {
      return -1;
    }
    const auto c = normalize_key_char(_key[n]);
    constexpr auto underscore = static_cast<unsigned char>('_');
    if (c < underscore) {
      return -1;
    }
    if (c > underscore) {
      return 1;
    }
    return _key.size() == n + 1 ? 0 : 1;
  }

  static bool starts_with_underscore_prefix(
      const std::string_view _key, const std::string_view _base) noexcept {
    return _key.size() > _base.size() && _key[_base.size()] == '_' &&
           compare_keys(_key.substr(0, _base.size()), _base) == 0;
  }

  std::string_view key_view(const Entry& _entry) const noexcept {
    return std::string_view(buffer_.data() + _entry.key_off, _entry.key_len);
  }

  const char* value_cstr(const Entry& _entry) const noexcept {
    return buffer_.data() + _entry.val_off;
  }

  std::vector<Entry>::const_iterator lower_bound_key(
      const std::string_view _key) const noexcept {
    return std::lower_bound(
        entries_.begin(), entries_.end(), _key,
        [this](const Entry& _entry, const std::string_view _target) noexcept {
          return compare_keys(key_view(_entry), _target) < 0;
        });
  }

  const Entry* find_entry(const std::string_view _key) const noexcept {
    if (_key.empty()) {
      return nullptr;
    }
    const auto it = lower_bound_key(_key);
    if (it != entries_.end() && compare_keys(key_view(*it), _key) == 0) {
      return &(*it);
    }
    return nullptr;
  }

  void snapshot_environ() {
    char** env = get_environ();
#ifdef _WIN32
    // In wide-character entry points (wmain / wWinMain), the UCRT initializes
    // _environ lazily on the first narrow environment access.
    if (env == nullptr) {
      std::size_t req = 0;
      static_cast<void>(::getenv_s(&req, nullptr, 0, ""));
      env = get_environ();
    }
#endif
    if (env == nullptr) {
      return;
    }

    std::size_t count = 0;
    for (char** cur = env; *cur != nullptr; ++cur) {
      ++count;
    }
    if (count == 0) {
      return;
    }

    entries_.reserve(count);
    buffer_.reserve(count * std::size_t{32});

    for (char** cur = env; *cur != nullptr; ++cur) {
      const std::string_view raw(*cur);
      const auto pos_eq = raw.find('=');
      if (pos_eq == std::string_view::npos || pos_eq == 0) {
        continue;
      }
      const auto base = buffer_.size();
      buffer_.append(raw);
      buffer_.push_back('\0');
      entries_.push_back(Entry{
          .key_off = base,
          .key_len = pos_eq,
          .val_off = base + pos_eq + 1,
          .val_len = raw.size() - pos_eq - 1,
      });
    }

    std::sort(entries_.begin(), entries_.end(),
              [this](const Entry& _a, const Entry& _b) noexcept {
                const auto cmp = compare_keys(key_view(_a), key_view(_b));
                if (cmp != 0) {
                  return cmp < 0;
                }
                return _a.key_off < _b.key_off;
              });

    // Preserve first-occurrence semantics matching getenv() if environ
    // contains duplicate keys.
    entries_.erase(
        std::unique(entries_.begin(), entries_.end(),
                    [this](const Entry& _a, const Entry& _b) noexcept {
                      return compare_keys(key_view(_a), key_view(_b)) == 0;
                    }),
        entries_.end());
  }

  std::string buffer_;
  std::vector<Entry> entries_;
};

}  // namespace rfl::env

#endif
