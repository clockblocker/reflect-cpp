#ifndef RFL_ENV_READER_HPP_
#define RFL_ENV_READER_HPP_

#include <locale.h>

#include <algorithm>
#include <charconv>
#include <clocale>
#include <concepts>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "../Result.hpp"

#if defined(__APPLE__)
#include <crt_externs.h>
#include <xlocale.h>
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
///
/// Note: A per-instance environment snapshot is lazily populated when repeated
/// prefix scans, large arrays, or dynamic object scans occur; construct a fresh
/// Reader per read (as rfl::env::read<T>() does) rather than sharing one across
/// threads.
struct Reader {
  using InputArrayType = InputEnvArrayType;
  using InputObjectType = InputEnvObjectType;
  using InputVarType = InputEnvVarType;

  template <class T>
  static constexpr bool has_custom_constructor = false;

  Reader() noexcept = default;
  ~Reader() noexcept = default;
  Reader(const Reader&) noexcept : snapshot_(nullptr), prefix_scans_(0) {}
  Reader& operator=(const Reader& _other) noexcept {
    if (this != &_other) {
      snapshot_.reset();
      prefix_scans_ = 0;
#ifndef _MSC_VER
      last_key_.clear();
      last_val_ = nullptr;
#endif
    }
    return *this;
  }
  Reader(Reader&& _other) noexcept
      : snapshot_(std::move(_other.snapshot_)),
        prefix_scans_(_other.prefix_scans_) {
    _other.prefix_scans_ = 0;
#ifndef _MSC_VER
    _other.last_val_ = nullptr;
#endif
  }
  Reader& operator=(Reader&& _other) noexcept {
    if (this != &_other) {
      snapshot_ = std::move(_other.snapshot_);
      prefix_scans_ = _other.prefix_scans_;
      _other.prefix_scans_ = 0;
#ifndef _MSC_VER
      last_key_.clear();
      last_val_ = nullptr;
      _other.last_val_ = nullptr;
#endif
    }
    return *this;
  }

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
    if (snapshot_ != nullptr) {
      return !snapshot_->has_key_or_underscore_prefix(_var.path);
    }
#ifdef _MSC_VER
    if (has_env_var(_var.path.c_str())) {
      return false;
    }
#else
    if (const char* val = std::getenv(_var.path.c_str()); val != nullptr) {
      try {
        last_key_ = _var.path;
        last_val_ = val;
      } catch (const std::bad_alloc&) {
        last_val_ = nullptr;
      }
      return false;
    }
#endif
    if (prefix_scans_ == 0) {
      ++prefix_scans_;
      return !has_prefix_direct(_var.path);
    }
    ensure_snapshot();
    if (snapshot_ != nullptr) {
      return !snapshot_->has_key_or_underscore_prefix(_var.path);
    }
    return !has_prefix_direct(_var.path);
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
      if (idx == 160 && snapshot_ == nullptr) {
        ensure_snapshot();
      }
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
      ensure_snapshot();
      if (snapshot_ != nullptr) {
        std::vector<const Snapshot::Entry*> matched;
        for (auto it = snapshot_->lower_bound_key(_obj.prefix);
             it != snapshot_->entries.end() &&
             starts_with_key(it->key, _obj.prefix);
             ++it) {
          matched.push_back(&(*it));
        }
        std::sort(matched.begin(), matched.end(),
                  [](const Snapshot::Entry* _a,
                     const Snapshot::Entry* _b) noexcept {
                    return _a->env_index < _b->env_index;
                  });
        for (const auto* entry : matched) {
          const auto name = entry->key.substr(_obj.prefix.size());
          _object_reader.read(name,
                              InputVarType{.path = std::string(entry->key)});
        }
      } else {
        char** env = get_initialized_environ();
        if (env != nullptr) {
          for (; *env != nullptr; ++env) {
            const std::string_view raw(*env);
            const auto pos_eq = raw.find('=');
            if (pos_eq == std::string_view::npos || pos_eq == 0) {
              continue;
            }
            const auto key = raw.substr(0, pos_eq);
            if (starts_with_key(key, _obj.prefix)) {
              _object_reader.read(key.substr(_obj.prefix.size()),
                                  InputVarType{.path = std::string(key)});
            }
          }
        }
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
    if (_var.path.empty()) {
      return error("No value for key '" + _var.path + "'.");
    }
    if (snapshot_ != nullptr) {
      const auto* entry = snapshot_->find_entry(_var.path);
      if (entry == nullptr) {
        return error("No value for key '" + _var.path + "'.");
      }
      return internal::parse_value_cstr<T>(entry->val_data, entry->val_len,
                                           _var.path);
    }
#ifdef _MSC_VER
    char* env_value = nullptr;
    if (::_dupenv_s(&env_value, nullptr, _var.path.c_str()) == 0 &&
        env_value != nullptr) {
      const auto res = internal::parse_value_cstr<T>(
          env_value, std::strlen(env_value), _var.path);
      std::free(env_value);
      return res;
    }
    return error("No value for key '" + _var.path + "'.");
#else
    const char* env_value = nullptr;
    if (last_val_ != nullptr && last_key_ == _var.path) {
      env_value = last_val_;
      last_val_ = nullptr;
    } else {
      env_value = std::getenv(_var.path.c_str());
    }
    if (env_value == nullptr) {
      return error("No value for key '" + _var.path + "'.");
    }
    return internal::parse_value_cstr<T>(env_value, std::strlen(env_value),
                                         _var.path);
#endif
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
    return _a.size() < _b.size() ? -1 : (_a.size() > _b.size() ? 1 : 0);
#else
    return _a.compare(_b);
#endif
  }

  static bool keys_equal(const std::string_view _a,
                         const std::string_view _b) noexcept {
#ifdef _WIN32
    return _a.size() == _b.size() && compare_keys(_a, _b) == 0;
#else
    return _a == _b;
#endif
  }

  static bool starts_with_key(const std::string_view _key,
                              const std::string_view _prefix) noexcept {
    return _key.size() >= _prefix.size() &&
           keys_equal(_key.substr(0, _prefix.size()), _prefix);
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
    if (c != underscore) {
      return c < underscore ? -1 : 1;
    }
    return _key.size() == n + 1 ? 0 : 1;
  }

  static bool starts_with_underscore_prefix(
      const std::string_view _key, const std::string_view _base) noexcept {
    return _key.size() > _base.size() && _key[_base.size()] == '_' &&
           keys_equal(_key.substr(0, _base.size()), _base);
  }

  static char** get_initialized_environ() noexcept {
    char** env = get_environ();
#if defined(_MSC_VER)
    // In wide-character entry points (wmain / wWinMain), the UCRT initializes
    // _environ lazily on the first narrow environment access.
    if (env == nullptr) {
      std::size_t req = 0;
      static_cast<void>(::getenv_s(&req, nullptr, 0, ""));
      env = get_environ();
    }
#elif defined(_WIN32)
    if (env == nullptr) {
      static_cast<void>(std::getenv(""));
      env = get_environ();
    }
#endif
    return env;
  }

#ifdef _MSC_VER
  static bool has_env_var(const char* _name) noexcept {
    if (_name == nullptr || *_name == '\0') {
      return false;
    }
    std::size_t required_size = 0;
    return ::getenv_s(&required_size, nullptr, 0, _name) == 0 &&
           required_size > 0;
  }
#endif

  static bool has_prefix_direct(const std::string_view _base) noexcept {
    char** env = get_initialized_environ();
    if (env == nullptr) {
      return false;
    }
    for (char** cur = env; *cur != nullptr; ++cur) {
      const std::string_view raw(*cur);
      if (raw.size() <= _base.size() || raw[_base.size()] != '_') {
        continue;
      }
      const auto pos_eq = raw.find('=');
      if (pos_eq != std::string_view::npos && pos_eq > _base.size() &&
          keys_equal(raw.substr(0, _base.size()), _base)) {
        return true;
      }
    }
    return false;
  }

  struct Snapshot {
    struct Entry {
      std::string_view key;
      const char* val_data;
      std::size_t val_len;
      std::size_t env_index;
    };

    std::string buffer;
    std::vector<Entry> entries;

    Snapshot() {
      char** env = get_initialized_environ();
      if (env == nullptr) {
        return;
      }
      std::size_t count = 0;
      std::size_t total_bytes = 0;
      for (char** cur = env; *cur != nullptr; ++cur) {
        ++count;
        total_bytes += std::strlen(*cur) + 1;
      }
      if (count == 0) {
        return;
      }
      entries.reserve(count);
      buffer.reserve(total_bytes);

      std::size_t env_idx = 0;
      for (char** cur = env; *cur != nullptr; ++cur, ++env_idx) {
        const std::string_view raw(*cur);
        const auto pos_eq = raw.find('=');
        if (pos_eq == std::string_view::npos || pos_eq == 0) {
          continue;
        }
        const auto base = buffer.size();
        buffer.append(raw);
        buffer.push_back('\0');
        const char* p = buffer.data() + base;
        entries.push_back(Entry{
            .key = std::string_view(p, pos_eq),
            .val_data = p + pos_eq + 1,
            .val_len = raw.size() - pos_eq - 1,
            .env_index = env_idx,
        });
      }

      std::sort(entries.begin(), entries.end(),
                [](const Entry& _a, const Entry& _b) noexcept {
                  const int cmp = compare_keys(_a.key, _b.key);
                  return cmp != 0 ? cmp < 0 : _a.env_index < _b.env_index;
                });
      entries.erase(
          std::unique(entries.begin(), entries.end(),
                      [](const Entry& _a, const Entry& _b) noexcept {
                        return compare_keys(_a.key, _b.key) == 0;
                      }),
          entries.end());
    }

    Snapshot(const Snapshot&) = delete;
    Snapshot& operator=(const Snapshot&) = delete;
    Snapshot(Snapshot&&) = delete;
    Snapshot& operator=(Snapshot&&) = delete;

    std::vector<Entry>::const_iterator lower_bound_key(
        const std::string_view _key) const noexcept {
      return std::lower_bound(
          entries.begin(), entries.end(), _key,
          [](const Entry& _entry, const std::string_view _target) noexcept {
            return compare_keys(_entry.key, _target) < 0;
          });
    }

    const Entry* find_entry(const std::string_view _key) const noexcept {
      if (_key.empty()) {
        return nullptr;
      }
      const auto it = lower_bound_key(_key);
      return (it != entries.end() && compare_keys(it->key, _key) == 0)
                 ? &(*it)
                 : nullptr;
    }

    bool has_key_or_underscore_prefix(
        const std::string_view _base) const noexcept {
      const auto it = lower_bound_key(_base);
      if (it == entries.end()) {
        return false;
      }
      if (compare_keys(it->key, _base) == 0) {
        return true;
      }
      if (compare_key_with_underscore_prefix(it->key, _base) < 0) {
        const auto prefix_it = std::lower_bound(
            it + 1, entries.end(), _base,
            [](const Entry& _entry, const std::string_view _target) noexcept {
              return compare_key_with_underscore_prefix(_entry.key, _target) <
                     0;
            });
        return prefix_it != entries.end() &&
               starts_with_underscore_prefix(prefix_it->key, _base);
      }
      return starts_with_underscore_prefix(it->key, _base);
    }
  };

  void ensure_snapshot() const noexcept {
    if (snapshot_ != nullptr) {
      return;
    }
#ifndef _MSC_VER
    last_val_ = nullptr;
#endif
    try {
      snapshot_ = std::make_unique<Snapshot>();
    } catch (const std::bad_alloc&) {
      snapshot_.reset();
    }
  }

  mutable std::unique_ptr<Snapshot> snapshot_{};
  mutable std::size_t prefix_scans_ = 0;
#ifndef _MSC_VER
  mutable std::string last_key_{};
  mutable const char* last_val_ = nullptr;
#endif
};

}  // namespace rfl::env

#endif
