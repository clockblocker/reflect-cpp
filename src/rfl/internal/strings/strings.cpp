#include "rfl/internal/strings/strings.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace rfl ::internal ::strings {

char to_lower(const char ch) {
  if (ch >= 'A' && ch <= 'Z') {
    return ch + ('a' - 'A');
  } else {
    return ch;
  }
}

char to_upper(const char ch) {
  if (ch >= 'a' && ch <= 'z') {
    return ch + ('A' - 'a');
  } else {
    return ch;
  }
}

std::string join(const std::string& _delimiter,
                 const std::vector<std::string>& _strings) {
  if (_strings.empty()) {
    return "";
  }
  std::size_t total_size = _delimiter.size() * (_strings.size() - 1);
  for (const auto& s : _strings) {
    total_size += s.size();
  }
  std::string res;
  res.reserve(total_size);
  res.append(_strings[0]);
  for (std::size_t i = 1; i < _strings.size(); ++i) {
    res.append(_delimiter);
    res.append(_strings[i]);
  }
  return res;
}

std::string replace_all(const std::string& _str, const std::string& _from,
                        const std::string& _to) {
  if (_from.empty() || _from == _to) {
    return _str;
  }
  std::size_t found = _str.find(_from);
  if (found == std::string::npos) {
    return _str;
  }
  std::string result;
  result.reserve(_str.size());
  std::size_t pos = 0;
  do {
    result.append(_str, pos, found - pos);
    result.append(_to);
    pos = found + _from.size();
    found = _str.find(_from, pos);
  } while (found != std::string::npos);
  result.append(_str, pos, _str.size() - pos);
  return result;
}

std::vector<std::string> split(const std::string& _str,
                               const std::string& _delimiter) {
  if (_delimiter.empty()) {
    return {_str};
  }
  std::vector<std::string> result;
  std::size_t pos = 0;
  while (true) {
    const std::size_t found = _str.find(_delimiter, pos);
    if (found == std::string::npos) {
      result.emplace_back(_str, pos, _str.size() - pos);
      break;
    }
    result.emplace_back(_str, pos, found - pos);
    pos = found + _delimiter.size();
  }
  return result;
}

std::string to_camel_case(const std::string& _str) {
  std::string result;
  result.reserve(_str.size());
  bool capitalize = false;
  for (const char ch : _str) {
    if (ch == '_') {
      capitalize = true;
    } else if (capitalize) {
      result.push_back(to_upper(ch));
      capitalize = false;
    } else {
      result.push_back(ch);
    }
  }
  if (result.size() > 0) {
    result[0] = to_lower(result[0]);
  }
  return result;
}

std::string to_pascal_case(const std::string& _str) {
  auto result = to_camel_case("_" + _str);
  if (result.size() > 0) {
    result[0] = to_upper(result[0]);
  }
  return result;
}

}  // namespace rfl::internal::strings
