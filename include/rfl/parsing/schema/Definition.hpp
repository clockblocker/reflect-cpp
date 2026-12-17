#ifndef RFL_PARSING_SCHEMA_DEFINITION_HPP_
#define RFL_PARSING_SCHEMA_DEFINITION_HPP_

#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "../../internal/exceptions.hpp"
#include "Type.hpp"

namespace rfl::parsing::schema {

inline bool is_valid_schema_name(const std::string_view _name) noexcept {
  if (_name.empty()) {
    return false;
  }
  const unsigned char first = static_cast<unsigned char>(_name.front());
  const bool first_ok =
      (first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z') ||
      (first >= '0' && first <= '9') || first == '_';
  if (!first_ok) {
    return false;
  }
  constexpr std::string_view kAllowed =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-";
  return _name.find_first_not_of(kAllowed) == std::string_view::npos;
}

// Publish the override keys created by definition_key after recursion has
// finished. The prefix sorts before all normal names, so the common case
// needs only a single check. Reuse map nodes without copying schema trees.
inline void finalize_definition_names(std::map<std::string, Type>& _defs) {
  while (!_defs.empty() && _defs.begin()->first.starts_with('\0')) {
    auto node = _defs.extract(_defs.begin());
    auto& key = node.key();
    const auto sep = key.find('\0', 1);
    if (sep == std::string::npos) {
      RFL_THROW_OR_ABORT(
          std::invalid_argument("Invalid internal schema definition key."));
    }
    key.erase(0, sep + 1);
    // Nested schema builders can be noexcept. Validate here, outside those
    // calls, before using an override as a JSON Pointer / URI fragment.
    if (!is_valid_schema_name(key)) {
      std::string msg = "Invalid schema name: ";
      for (const char ch : key) {
        if (ch == '\0') {
          msg.append("\\0");
        } else {
          msg.push_back(ch);
        }
      }
      RFL_THROW_OR_ABORT(std::invalid_argument(msg));
    }
    auto result = _defs.insert(std::move(node));
    if (!result.inserted) {
      RFL_THROW_OR_ABORT(std::invalid_argument("Duplicate schema name: " +
                                               result.position->first));
    }
  }
}

struct Definition {
  /// Contains the root element of the schema definition.
  Type root_;

  /// Contains the definitions to be referenced by Type::Reference.
  std::map<std::string, Type> definitions_;
};

}  // namespace rfl::parsing::schema

#endif
