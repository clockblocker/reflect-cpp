#ifndef GENERIC_READER_HPP_
#define GENERIC_READER_HPP_

#include <cstdint>
#include <variant>

#include "../Generic.hpp"
#include "../parsing/PullReader.hpp"

namespace rfl::generic {
namespace detail {
struct Nodes {
  struct Value {
    const Generic* node = nullptr;
    bool is_null() const { return node->is_null(); }
    bool is_array() const {
      return std::holds_alternative<Generic::Array>(node->variant());
    }
    bool is_object() const {
      return std::holds_alternative<Generic::Object>(node->variant());
    }
    auto string() const { return node->to_string(); }
    bool try_clean_string_view(std::string_view& out) const noexcept {
      if (const auto* ptr = std::get_if<std::string>(&node->variant())) {
        out = std::string_view(*ptr);
        return true;
      }
      return false;
    }
    auto boolean() const { return node->to_bool(); }
    std::uint8_t token_kind_mask() const noexcept {
      if (node->is_null()) return 1U << 0;
      const auto& var = node->variant();
      if (std::holds_alternative<bool>(var)) return 1U << 1;
      if (std::holds_alternative<std::int64_t>(var)) return 1U << 2;
      if (std::holds_alternative<double>(var)) return 1U << 3;
      if (std::holds_alternative<std::string>(var)) return 1U << 4;
      if (std::holds_alternative<Generic::Array>(var)) return 1U << 5;
      if (std::holds_alternative<Generic::Object>(var)) return 1U << 6;
      return 0x7FU;
    }
    bool is_integer() const {
      return std::holds_alternative<std::int64_t>(node->variant());
    }
    auto real() const { return node->to_double(); }
    auto integer() const {
      return node->to_int64().transform(parsing::Integer::from_signed);
    }
  };
  struct Array {
    explicit Array(Value v)
        : values(std::get<Generic::Array>(v.node->variant())) {}
    size_t size() const { return values.size(); }
    bool next(Value& item) {
      if (index == size()) return false;
      item.node = &values[index++];
      return true;
    }
    const Generic::Array& values;
    size_t index = 0;
  };
  struct Object {
    explicit Object(Value v)
        : values(std::get<Generic::Object>(v.node->variant())),
          iter(values.begin()) {}
    size_t size() const noexcept { return values.size(); }
    bool next(std::string_view& key, Value& item) {
      if (iter == values.end()) return false;
      key = iter->first;
      item.node = &iter->second;
      ++iter;
      return true;
    }
    const Generic::Object& values;
    Generic::Object::const_iterator iter;
  };
};
}  // namespace detail
using Reader = parsing::PullReader<detail::Nodes>;
}  // namespace rfl::generic
#endif
