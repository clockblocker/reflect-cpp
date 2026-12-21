#ifndef RFL_INTERNAL_REMOVE_NAMESPACES_HPP_
#define RFL_INTERNAL_REMOVE_NAMESPACES_HPP_

#include <cstddef>
#include <string_view>

#include "StringLiteral.hpp"

namespace rfl {
namespace internal {

template <StringLiteral _name>
consteval auto remove_namespaces() {
  constexpr auto name = _name.string_view();
  constexpr std::size_t pos = name.find_last_of(":");
  if constexpr (pos == std::string_view::npos) {
    return _name;
  } else {
    constexpr auto substr = name.substr(pos + 1);
    return StringLiteral<substr.size() + 1>(substr);
  }
}

}  // namespace internal
}  // namespace rfl

#endif
