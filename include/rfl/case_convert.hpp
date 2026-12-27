#ifndef RFL_CASE_CONVERT_HPP_
#define RFL_CASE_CONVERT_HPP_

#include <cstddef>
#include <string>
#include <string_view>

namespace rfl::case_convert {

namespace detail {

constexpr bool is_ascii_upper(const char _c) noexcept {
  return _c >= 'A' && _c <= 'Z';
}

constexpr bool is_ascii_lower(const char _c) noexcept {
  return _c >= 'a' && _c <= 'z';
}

constexpr char to_ascii_lower(const char _c) noexcept {
  return is_ascii_upper(_c) ? static_cast<char>(_c + ('a' - 'A')) : _c;
}

constexpr char to_ascii_upper(const char _c) noexcept {
  return is_ascii_lower(_c) ? static_cast<char>(_c - ('a' - 'A')) : _c;
}

inline std::string camel_to_delimited(const std::string_view _name,
                                      const char _delim) {
  std::string out;
  out.reserve(_name.size() + 4U);
  for (std::size_t i = 0; i < _name.size(); ++i) {
    const char c = _name[i];
    if (c == '_' || c == '-') {
      out.push_back(_delim);
      continue;
    }
    const bool word_start =
        i > 0 && is_ascii_upper(c) &&
        (is_ascii_lower(_name[i - 1]) ||
         (i + 1 < _name.size() && is_ascii_lower(_name[i + 1])));
    if (word_start && !out.empty() && out.back() != _delim) {
      out.push_back(_delim);
    }
    out.push_back(to_ascii_lower(c));
  }
  return out;
}

}  // namespace detail

/// Acronym-aware camelCase/PascalCase -> snake_case conversion
/// (e.g. `eraseQEC` -> `erase_qec`, `XMLHttpRequest` -> `xml_http_request`).
inline std::string camel_to_snake(const std::string_view _name) {
  return detail::camel_to_delimited(_name, '_');
}

/// Acronym-aware camelCase/PascalCase -> kebab-case conversion
/// (e.g. `eraseQEC` -> `erase-qec`, `XMLHttpRequest` -> `xml-http-request`).
inline std::string camel_to_kebab(const std::string_view _name) {
  return detail::camel_to_delimited(_name, '-');
}

/// Converts snake_case -> kebab-case (`foo_bar` -> `foo-bar`).
inline std::string snake_to_kebab(const std::string_view _name) {
  std::string out(_name.size(), '\0');
  for (std::size_t i = 0; i < _name.size(); ++i) {
    out[i] = _name[i] == '_' ? '-' : _name[i];
  }
  return out;
}

/// Converts snake_case -> camelCase (`foo_bar` -> `fooBar`).
inline std::string snake_to_camel(const std::string_view _name) {
  std::string out;
  out.reserve(_name.size());
  bool cap_next = false;
  for (std::size_t i = 0; i < _name.size(); ++i) {
    if (_name[i] == '_') {
      if (!out.empty()) cap_next = true;
      continue;
    }
    if (out.empty()) {
      out.push_back(detail::to_ascii_lower(_name[i]));
    } else if (cap_next) {
      out.push_back(detail::to_ascii_upper(_name[i]));
      cap_next = false;
    } else {
      out.push_back(_name[i]);
    }
  }
  return out;
}

/// Converts snake_case -> PascalCase (`foo_bar` -> `FooBar`).
inline std::string snake_to_pascal(const std::string_view _name) {
  std::string out;
  out.reserve(_name.size());
  bool cap_next = true;
  for (const char c : _name) {
    if (c == '_') {
      cap_next = true;
      continue;
    }
    out.push_back(cap_next ? detail::to_ascii_upper(c) : c);
    cap_next = false;
  }
  return out;
}

/// Converts ASCII uppercase characters to lowercase.
inline std::string to_lower(const std::string_view _name) {
  std::string out(_name.size(), '\0');
  for (std::size_t i = 0; i < _name.size(); ++i) {
    out[i] = detail::to_ascii_lower(_name[i]);
  }
  return out;
}

/// Converts ASCII lowercase characters to uppercase.
inline std::string to_upper(const std::string_view _name) {
  std::string out(_name.size(), '\0');
  for (std::size_t i = 0; i < _name.size(); ++i) {
    out[i] = detail::to_ascii_upper(_name[i]);
  }
  return out;
}

}  // namespace rfl::case_convert

#endif
