#ifndef RFL_PARSING_SCHEMA_UNWRAP_HPP_
#define RFL_PARSING_SCHEMA_UNWRAP_HPP_

#include <type_traits>

#include "Type.hpp"

namespace rfl::parsing::schema {

/// Strips transparent schema wrapper nodes (Description, Deprecated,
/// DefaultVal, Validated) iteratively and returns the underlying Type.
inline const Type& unwrap_type(const Type& _type) noexcept {
  const Type* cur = &_type;
  while (true) {
    const Type* next = nullptr;
    cur->variant_.visit([&](const auto& _v) {
      using T = std::remove_cvref_t<decltype(_v)>;
      if constexpr (std::is_same_v<T, Type::Description> ||
                    std::is_same_v<T, Type::Deprecated> ||
                    std::is_same_v<T, Type::DefaultVal> ||
                    std::is_same_v<T, Type::Validated>) {
        next = _v.type_.get();
      }
    });
    if (!next) {
      return *cur;
    }
    cur = next;
  }
}

}  // namespace rfl::parsing::schema

#endif
