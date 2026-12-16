#ifndef RFL_JSON_INTERNAL_JSONDOM_HPP_
#define RFL_JSON_INTERNAL_JSONDOM_HPP_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <iosfwd>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "../../common.hpp"
#include "../Flags.hpp"

namespace rfl::json::internal {

struct JsonDomNode;

using JsonDomArray = std::vector<JsonDomNode*>;
using JsonDomObject = std::vector<std::pair<std::string, JsonDomNode*>>;

/// Lightweight lossless native JSON DOM node used solely by the cold
/// `rfl::json::Reader`, `rfl::json::Writer`, `to_schema`, and exotic fallback
/// paths (zero external JSON library dependency).
struct JsonDomNode {
  enum class Kind : std::uint8_t {
    Null = 0,
    Bool = 1,
    Int = 2,
    Uint = 3,
    Double = 4,
    String = 5,
    Array = 6,
    Object = 7,
  };

  using Storage = std::variant<std::monostate, bool, std::int64_t,
                               std::uint64_t, double, std::string, JsonDomArray,
                               JsonDomObject>;

  Storage storage;

  JsonDomNode() noexcept : storage(std::in_place_index<0>) {}

  template <std::size_t _idx, class... Args>
  explicit JsonDomNode(std::in_place_index_t<_idx>, Args&&... _args)
      : storage(std::in_place_index<_idx>, std::forward<Args>(_args)...) {}

  Kind kind() const noexcept { return static_cast<Kind>(storage.index()); }
  bool is_null() const noexcept { return storage.index() == 0U; }
  bool is_bool() const noexcept { return storage.index() == 1U; }
  bool is_sint() const noexcept { return storage.index() == 2U; }
  bool is_uint() const noexcept { return storage.index() == 3U; }
  bool is_real() const noexcept { return storage.index() == 4U; }
  bool is_num() const noexcept {
    const std::size_t idx = storage.index();
    return idx >= 2U && idx <= 4U;
  }
  bool is_str() const noexcept { return storage.index() == 5U; }
  bool is_arr() const noexcept { return storage.index() == 6U; }
  bool is_obj() const noexcept { return storage.index() == 7U; }

  bool as_bool() const noexcept { return std::get<1>(storage); }
  std::int64_t as_sint() const noexcept { return std::get<2>(storage); }
  std::uint64_t as_uint() const noexcept { return std::get<3>(storage); }
  double as_num() const noexcept {
    switch (storage.index()) {
      case 2:
        return static_cast<double>(std::get<2>(storage));
      case 3:
        return static_cast<double>(std::get<3>(storage));
      case 4:
        return std::get<4>(storage);
      default:
        return 0.0;
    }
  }
  const std::string& as_str() const noexcept { return std::get<5>(storage); }
  const JsonDomArray& as_arr() const noexcept { return std::get<6>(storage); }
  JsonDomArray& as_arr() noexcept { return std::get<6>(storage); }
  const JsonDomObject& as_obj() const noexcept { return std::get<7>(storage); }
  JsonDomObject& as_obj() noexcept { return std::get<7>(storage); }
};

/// Pointer-stable arena owning all nodes of a parsed or constructed JSON DOM.
struct JsonDomDoc {
  std::deque<JsonDomNode> nodes;
  JsonDomNode* root = nullptr;

  JsonDomDoc() = default;
  JsonDomDoc(const JsonDomDoc&) = delete;
  JsonDomDoc& operator=(const JsonDomDoc&) = delete;
  JsonDomDoc(JsonDomDoc&&) noexcept = default;
  JsonDomDoc& operator=(JsonDomDoc&&) noexcept = default;

  JsonDomNode* alloc_null() { return &nodes.emplace_back(); }

  JsonDomNode* alloc_bool(const bool _v) {
    return &nodes.emplace_back(std::in_place_index<1>, _v);
  }

  JsonDomNode* alloc_int(const std::int64_t _v) {
    return &nodes.emplace_back(std::in_place_index<2>, _v);
  }

  JsonDomNode* alloc_uint(const std::uint64_t _v) {
    return &nodes.emplace_back(std::in_place_index<3>, _v);
  }

  JsonDomNode* alloc_double(const double _v) {
    return &nodes.emplace_back(std::in_place_index<4>, _v);
  }

  JsonDomNode* alloc_string(const std::string_view _sv) {
    return &nodes.emplace_back(std::in_place_index<5>,
                               _sv.empty() ? "" : _sv.data(), _sv.size());
  }

  JsonDomNode* alloc_string_owned(std::string&& _s) {
    return &nodes.emplace_back(std::in_place_index<5>, std::move(_s));
  }

  JsonDomNode* alloc_array() {
    return &nodes.emplace_back(std::in_place_index<6>);
  }

  JsonDomNode* alloc_object() {
    return &nodes.emplace_back(std::in_place_index<7>);
  }
};

/// Parses a JSON document into `_doc` using native zero-dependency scanning.
/// On failure returns `false` and populates `_err` with a human-readable
/// diagnostic.
RFL_API bool parse_json_dom(std::string_view _json_str, ReadFlag _flag,
                            JsonDomDoc& _doc, std::string& _err);

}  // namespace rfl::json::internal

#endif
