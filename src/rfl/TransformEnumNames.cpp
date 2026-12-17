#include "rfl/TransformEnumNames.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace rfl {
namespace {

constexpr char ascii_to_upper(const char _ch) noexcept {
  return (_ch >= 'a' && _ch <= 'z') ? static_cast<char>(_ch - ('a' - 'A'))
                                    : _ch;
}

constexpr char ascii_to_lower(const char _ch) noexcept {
  return (_ch >= 'A' && _ch <= 'Z') ? static_cast<char>(_ch + ('a' - 'A'))
                                    : _ch;
}

constexpr bool ascii_is_upper(const char _ch) noexcept {
  return _ch >= 'A' && _ch <= 'Z';
}

constexpr bool ascii_is_lower(const char _ch) noexcept {
  return _ch >= 'a' && _ch <= 'z';
}

}  // namespace

std::string apply_enum_name_transform(const std::string_view _name,
                                      const EnumNameTransform _transform) {
  switch (_transform) {
    case EnumNameTransform::none:
      return std::string(_name);
    case EnumNameTransform::snake_to_kebab: {
      std::string out(_name);
      for (char& ch : out) {
        if (ch == '_') {
          ch = '-';
        }
      }
      return out;
    }
    case EnumNameTransform::snake_to_camel: {
      std::string out;
      out.reserve(_name.size());
      bool cap_next = false;
      for (const char ch : _name) {
        if (ch == '_') {
          if (!out.empty()) {
            cap_next = true;
          }
        } else if (out.empty()) {
          out.push_back(ascii_to_lower(ch));
        } else if (cap_next) {
          out.push_back(ascii_to_upper(ch));
          cap_next = false;
        } else {
          out.push_back(ch);
        }
      }
      return out;
    }
    case EnumNameTransform::snake_to_pascal: {
      std::string out;
      out.reserve(_name.size());
      bool cap_next = true;
      for (const char ch : _name) {
        if (ch == '_') {
          cap_next = true;
        } else if (cap_next) {
          out.push_back(ascii_to_upper(ch));
          cap_next = false;
        } else {
          out.push_back(ch);
        }
      }
      return out;
    }
    case EnumNameTransform::camel_to_snake: {
      std::string out;
      out.reserve(_name.size() + 4);
      for (std::size_t i = 0; i < _name.size(); ++i) {
        const char ch = _name[i];
        if (ascii_is_upper(ch)) {
          if (i > 0 && _name[i - 1] != '_' &&
              (ascii_is_lower(_name[i - 1]) ||
               (i + 1 < _name.size() && ascii_is_lower(_name[i + 1])))) {
            out.push_back('_');
          }
          out.push_back(ascii_to_lower(ch));
        } else {
          out.push_back(ch);
        }
      }
      return out;
    }
    case EnumNameTransform::camel_to_kebab: {
      std::string out;
      out.reserve(_name.size() + 4);
      for (std::size_t i = 0; i < _name.size(); ++i) {
        const char ch = _name[i];
        if (ch == '_') {
          out.push_back('-');
        } else if (ascii_is_upper(ch)) {
          if (i > 0 && _name[i - 1] != '_' && _name[i - 1] != '-' &&
              (ascii_is_lower(_name[i - 1]) ||
               (i + 1 < _name.size() && ascii_is_lower(_name[i + 1])))) {
            out.push_back('-');
          }
          out.push_back(ascii_to_lower(ch));
        } else {
          out.push_back(ch);
        }
      }
      return out;
    }
    case EnumNameTransform::to_lower: {
      std::string out;
      out.reserve(_name.size());
      for (const char ch : _name) {
        out.push_back(ascii_to_lower(ch));
      }
      return out;
    }
    case EnumNameTransform::to_upper: {
      std::string out;
      out.reserve(_name.size());
      for (const char ch : _name) {
        out.push_back(ascii_to_upper(ch));
      }
      return out;
    }
  }
  return std::string(_name);
}

}  // namespace rfl
