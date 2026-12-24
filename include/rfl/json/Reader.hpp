#ifndef RFL_JSON_READER_HPP_
#define RFL_JSON_READER_HPP_

#include <string>
#include <string_view>
#include <vector>

#include "../common.hpp"
#include "../parsing/PullReader.hpp"

namespace rfl::json::detail {

// Only nested containers need a checkpoint. No nodes, copied keys or
// converted values. Independent cursors may retry an untagged choice.
struct Boundary {
  const char* end;
  size_t count;
  size_t subtree;
};

struct RFL_API Token {
  std::string_view bytes;
  const Boundary* children = nullptr;
  size_t count = 0;
  bool is_null() const { return bytes == "null"; }
  bool is_array() const { return bytes.starts_with('['); }
  bool is_object() const { return bytes.starts_with('{'); }
  Result<std::string> string() const;
  Result<bool> boolean() const;
  Result<parsing::Integer> integer() const;
  bool is_integer() const {
    return !bytes.empty() &&
           (bytes.front() == '-' ||
            (bytes.front() >= '0' && bytes.front() <= '9')) &&
           bytes.find_first_of(".eE") == bytes.npos;
  }
  Result<double> real() const;
};

struct RFL_API ArrayCursor {
  explicit ArrayCursor(Token value) : rest(value) {
    rest.bytes.remove_prefix(1);
  }
  size_t size() const { return rest.count; }
  bool next(Token&);
  Token rest;
};

struct RFL_API ObjectCursor {
  explicit ObjectCursor(Token value) : rest(value) {
    rest.bytes.remove_prefix(1);
  }
  bool next(std::string_view&, Token&);
  Token rest;
  std::string scratch;
};

struct Bytes {
  template <class T>
  static constexpr bool obsolete_hook = requires(Token t) {
    T::from_json_obj(t);
  } || requires { &T::from_json_obj; };
  using Value = Token;
  using Array = ArrayCursor;
  using Object = ObjectCursor;
};

RFL_API Result<Token> scan(std::string_view bytes,
                           std::vector<Boundary>& bounds);
}  // namespace rfl::json::detail

namespace rfl::json {
using Reader = parsing::PullReader<detail::Bytes>;
}
#endif
