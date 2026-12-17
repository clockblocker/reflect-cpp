#ifndef RFL_JSON_INTERNAL_JSONDOM_HPP_
#define RFL_JSON_INTERNAL_JSONDOM_HPP_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "../../common.hpp"
#include "../Flags.hpp"

namespace rfl::json::internal {

struct JsonDomNode;

struct JsonDomArrItem {
  JsonDomNode* val;
  JsonDomArrItem* next;
};

struct JsonDomObjItem {
  const char* key;
  std::size_t key_len;
  JsonDomNode* val;
  JsonDomObjItem* next;

  std::string_view key_sv() const noexcept { return {key, key_len}; }
};

/// Lightweight trivially-destructible lossless native JSON DOM node used solely
/// by the cold `rfl::json::Reader`, `rfl::json::Writer`, `to_schema`, and
/// exotic fallback paths (zero external JSON library dependency).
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
    Raw = 8,
  };

  struct StrVal {
    const char* ptr;
    std::size_t len;
  };
  struct ArrVal {
    JsonDomArrItem* head;
    JsonDomArrItem* tail;
    std::size_t count;
  };
  struct ObjVal {
    JsonDomObjItem* head;
    JsonDomObjItem* tail;
    std::size_t count;
  };

  union Storage {
    bool b;
    std::int64_t i;
    std::uint64_t u;
    double d;
    StrVal s;
    ArrVal a;
    ObjVal o;
  } storage{};
  Kind kind_ = Kind::Null;

  Kind kind() const noexcept { return kind_; }
  bool is_null() const noexcept { return kind_ == Kind::Null; }
  bool is_bool() const noexcept { return kind_ == Kind::Bool; }
  bool is_sint() const noexcept { return kind_ == Kind::Int; }
  bool is_uint() const noexcept { return kind_ == Kind::Uint; }
  bool is_num() const noexcept {
    return kind_ == Kind::Int || kind_ == Kind::Uint || kind_ == Kind::Double;
  }
  bool is_str() const noexcept { return kind_ == Kind::String; }
  bool is_arr() const noexcept { return kind_ == Kind::Array; }
  bool is_obj() const noexcept { return kind_ == Kind::Object; }
  bool is_raw() const noexcept { return kind_ == Kind::Raw; }

  bool as_bool() const noexcept { return storage.b; }
  std::int64_t as_sint() const noexcept { return storage.i; }
  std::uint64_t as_uint() const noexcept { return storage.u; }
  double as_num() const noexcept {
    switch (kind_) {
      case Kind::Int:
        return static_cast<double>(storage.i);
      case Kind::Uint:
        return static_cast<double>(storage.u);
      case Kind::Double:
        return storage.d;
      default:
        return 0.0;
    }
  }
  std::string_view as_str() const noexcept {
    return {storage.s.ptr, storage.s.len};
  }
  std::string_view as_raw() const noexcept {
    return {storage.s.ptr, storage.s.len};
  }
  const JsonDomArrItem* arr_head() const noexcept { return storage.a.head; }
  std::size_t arr_size() const noexcept { return storage.a.count; }
  const JsonDomObjItem* obj_head() const noexcept { return storage.o.head; }
  std::size_t obj_size() const noexcept { return storage.o.count; }
};

/// Pointer-stable chunked bump-arena owning all nodes, container links, and
/// strings of a parsed or constructed JSON DOM with O(1) teardown.
struct JsonDomDoc {
  struct Slab;
  Slab* head_ = nullptr;
  char* cur_ = nullptr;
  char* end_ = nullptr;
  JsonDomNode* root = nullptr;

  JsonDomDoc() noexcept = default;
  RFL_API ~JsonDomDoc() noexcept;
  JsonDomDoc(const JsonDomDoc&) = delete;
  JsonDomDoc& operator=(const JsonDomDoc&) = delete;
  JsonDomDoc(JsonDomDoc&& _o) noexcept
      : head_(_o.head_), cur_(_o.cur_), end_(_o.end_), root(_o.root) {
    _o.head_ = nullptr;
    _o.cur_ = nullptr;
    _o.end_ = nullptr;
    _o.root = nullptr;
  }
  JsonDomDoc& operator=(JsonDomDoc&& _o) noexcept {
    if (this != &_o) {
      reset();
      head_ = _o.head_;
      cur_ = _o.cur_;
      end_ = _o.end_;
      root = _o.root;
      _o.head_ = nullptr;
      _o.cur_ = nullptr;
      _o.end_ = nullptr;
      _o.root = nullptr;
    }
    return *this;
  }

  RFL_API void reset() noexcept;
  RFL_API JsonDomNode* alloc_null();
  RFL_API JsonDomNode* alloc_bool(bool _v);
  RFL_API JsonDomNode* alloc_int(std::int64_t _v);
  RFL_API JsonDomNode* alloc_uint(std::uint64_t _v);
  RFL_API JsonDomNode* alloc_double(double _v);
  RFL_API JsonDomNode* alloc_string(std::string_view _sv);
  RFL_API JsonDomNode* alloc_raw(std::string_view _sv);
  RFL_API JsonDomNode* alloc_array();
  RFL_API JsonDomNode* alloc_object();
  RFL_API void arr_push(JsonDomNode* _arr, JsonDomNode* _val);
  RFL_API void obj_push(JsonDomNode* _obj, std::string_view _key,
                        JsonDomNode* _val);
};

/// Parses a JSON document into `_doc` using native zero-dependency scanning.
/// When `_max_depth > 0`, rejects inputs whose container nesting exceeds
/// `_max_depth` before allocating deeper DOM nodes.
/// On failure returns `false` and populates `_err` with a human-readable
/// diagnostic.
RFL_API bool parse_json_dom(std::string_view _json_str, ReadFlag _flag,
                            JsonDomDoc& _doc, std::string& _err,
                            std::size_t _max_depth = 0);

/// Serializes a single `JsonDomNode` subtree to JSON text according to `_flag`
/// (default compact RFC 8259).
RFL_API std::string write_dom_node_to_string(const JsonDomNode* _node,
                                             WriteFlag _flag = 0);

}  // namespace rfl::json::internal

#endif
