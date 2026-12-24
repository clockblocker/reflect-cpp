#ifndef RFL_EFFECT_STRINGENUMS_HPP_
#define RFL_EFFECT_STRINGENUMS_HPP_

#include <map>
#include <string>
#include <vector>

namespace rfl::effect {

/// A completion key, its serialized string, and optional member documentation.
struct StringEnumMember {
  std::string key;
  std::string value;
  std::string description = {};
};

/// Restrict named string schemas to values collected at generation time.
using StringEnums = std::map<std::string, std::vector<StringEnumMember>>;

}  // namespace rfl::effect

#endif
