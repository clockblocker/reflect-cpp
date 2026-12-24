#ifndef RFL_JSON_DOCUMENT_HPP_
#define RFL_JSON_DOCUMENT_HPP_

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "../thirdparty/yyjson.h"
#endif

#include <memory>
#include <string_view>

#include "Parser.hpp"

namespace rfl::json {
namespace detail {
struct Nodes {
  template <class T>
  static constexpr bool obsolete_hook = Bytes::obsolete_hook<T>;
  struct Value {
    yyjson_val* node = nullptr;
    bool is_null() const { return yyjson_is_null(node); }
    bool is_array() const { return yyjson_is_arr(node); }
    bool is_object() const { return yyjson_is_obj(node); }
    Result<std::string> string() const {
      if (!yyjson_is_str(node)) return error("Could not cast to string.");
      return std::string(yyjson_get_str(node), yyjson_get_len(node));
    }
    Result<bool> boolean() const {
      if (!yyjson_is_bool(node)) return error("Could not cast to boolean.");
      return yyjson_get_bool(node);
    }
    Token number_token() const {
      return Token{{yyjson_get_raw(node), yyjson_get_len(node)}};
    }
    bool is_integer() const {
      return yyjson_is_raw(node) ? number_token().is_integer()
                                 : yyjson_is_int(node);
    }
    Result<double> real() const {
      if (yyjson_is_raw(node)) return number_token().real();
      if (!yyjson_is_num(node)) return error("Could not cast to double.");
      return yyjson_get_num(node);
    }
    Result<parsing::Integer> integer() const {
      if (yyjson_is_raw(node)) return number_token().integer();
      if (yyjson_is_uint(node))
        return parsing::Integer{yyjson_get_uint(node), false};
      if (!yyjson_is_sint(node)) return error("Could not cast to int.");
      return parsing::Integer::from_signed(yyjson_get_sint(node));
    }
  };
  struct Array {
    explicit Array(Value value) : iter(yyjson_arr_iter_with(value.node)) {}
    size_t size() const { return iter.max; }
    bool next(Value& item) {
      item.node = yyjson_arr_iter_next(&iter);
      return item.node != nullptr;
    }
    yyjson_arr_iter iter;
  };
  struct Object {
    explicit Object(Value value) : iter(yyjson_obj_iter_with(value.node)) {}
    bool next(std::string_view& key, Value& item) {
      auto* name = yyjson_obj_iter_next(&iter);
      if (!name) return false;
      key = {yyjson_get_str(name), yyjson_get_len(name)};
      item.node = yyjson_obj_iter_get_val(name);
      return true;
    }
    yyjson_obj_iter iter;
  };
};
}  // namespace detail

/// Borrow a node from a caller-owned document for this call only.
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read_document(yyjson_val* node) {
  if (!node) return error("Null JSON document node.");
  using Nodes = parsing::PullReader<detail::Nodes>;
  using P = Processors<Ps...>;
  return parsing::read_root<parsing::Parser<Nodes, Writer, T, P>, P>(Nodes{},
                                                                     {node});
}

using Document = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
inline Result<Document> parse_document(std::string_view bytes,
                                       yyjson_read_flag flags = 0) {
  if (flags & YYJSON_READ_INSITU)
    return error("In-situ parsing requires mutable storage.");
  // Keep the spelling until the target is known. Otherwise yyjson may
  // silently turn an out-of-range integer into a rounded binary64 node.
  flags |= YYJSON_READ_NUMBER_AS_RAW;
  yyjson_read_err err{};
  Document doc(yyjson_read_opts(const_cast<char*>(bytes.data()), bytes.size(),
                                flags, nullptr, &err),
               yyjson_doc_free);
  if (!doc) return error("Could not parse document: " + std::string(err.msg));
  return doc;
}

template <class T, class... Ps>
auto read_document(const Document& doc) {
  return read_document<T, Ps...>(yyjson_doc_get_root(doc.get()));
}
}  // namespace rfl::json
#endif
