#ifndef RFL_CAPNPROTO_IS_NAMED_TYPE_HPP_
#define RFL_CAPNPROTO_IS_NAMED_TYPE_HPP_

#include <type_traits>

#include "../parsing/schema/Type.hpp"

namespace rfl::capnproto {

inline bool is_named_type(const parsing::schema::Type& _type) {
  using Type = parsing::schema::Type;
  const Type* cur = &_type;
  while (true) {
    const Type* next = nullptr;
    bool result = false;
    cur->variant_.visit([&](const auto& _v) {
      using T = std::remove_cvref_t<decltype(_v)>;
      if constexpr (std::is_same_v<T, Type::Description> ||
                    std::is_same_v<T, Type::Deprecated>) {
        next = _v.type_.get();
      } else {
        result = std::is_same_v<T, Type::Object> ||
                 std::is_same_v<T, Type::AnyOf> ||
                 std::is_same_v<T, Type::StringMap> ||
                 std::is_same_v<T, Type::Literal>;
      }
    });
    if (!next) {
      return result;
    }
    cur = next;
  }
}

}  // namespace rfl::capnproto

#endif
