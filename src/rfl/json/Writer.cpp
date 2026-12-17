/*

MIT License

Copyright (c) 2023-2024 Code17 GmbH

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

*/

#include "rfl/json/Writer.hpp"
#include "rfl/internal/exceptions.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <istream>
#include <limits>
#include <memory>
#include <new>
#include <ostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "rfl/io/load_string.hpp"
#include "rfl/io/save_string.hpp"
#include "rfl/json/internal/DirectJsonBuf.hpp"
#include "rfl/json/internal/JsonDom.hpp"
#include "rfl/json/internal/stream_io.hpp"

namespace rfl::json {

namespace internal {

static_assert(std::is_trivially_destructible_v<JsonDomNode>);
static_assert(std::is_trivially_destructible_v<JsonDomArrItem>);
static_assert(std::is_trivially_destructible_v<JsonDomObjItem>);

struct JsonDomDoc::Slab {
  Slab* prev;
  std::size_t cap;
};

namespace {

static_assert(alignof(JsonDomNode) <= 8U && alignof(JsonDomArrItem) <= 8U &&
              alignof(JsonDomObjItem) <= 8U &&
              (sizeof(JsonDomDoc::Slab) % 8U) == 0U);

inline void* dom_alloc_bytes(JsonDomDoc& _doc, const std::size_t _bytes) {
  constexpr std::size_t kMax = (std::numeric_limits<std::size_t>::max)();
  if (_bytes > kMax - 7U) [[unlikely]] {
    RFL_THROW_OR_ABORT(std::bad_alloc());
  }
  const std::size_t sz = (_bytes + 7U) & ~std::size_t{7U};
  if (static_cast<std::size_t>(_doc.end_ - _doc.cur_) >= sz) [[likely]] {
    void* const p = _doc.cur_;
    _doc.cur_ += sz;
    return p;
  }
  constexpr std::size_t kHdr = sizeof(JsonDomDoc::Slab);
  if (sz > kMax - kHdr) [[unlikely]] {
    RFL_THROW_OR_ABORT(std::bad_alloc());
  }
  std::size_t next_cap = _doc.head_ ? (_doc.head_->cap * 2U) : 4096U;
  if (next_cap > 65536U) next_cap = 65536U;
  const std::size_t payload_cap = (sz > next_cap) ? sz : next_cap;
  if (payload_cap > kMax - kHdr) [[unlikely]] {
    RFL_THROW_OR_ABORT(std::bad_alloc());
  }
  auto* const slab =
      static_cast<JsonDomDoc::Slab*>(std::malloc(kHdr + payload_cap));
  if (!slab) [[unlikely]] {
    RFL_THROW_OR_ABORT(std::bad_alloc());
  }
  slab->prev = _doc.head_;
  slab->cap = payload_cap;
  _doc.head_ = slab;
  char* const base = reinterpret_cast<char*>(slab) + kHdr;
  _doc.cur_ = base + sz;
  _doc.end_ = base + payload_cap;
  return base;
}

inline const char* dom_copy_str(JsonDomDoc& _doc, const std::string_view _sv) {
  if (_sv.empty()) {
    return "";
  }
  char* const buf = static_cast<char*>(dom_alloc_bytes(_doc, _sv.size() + 1U));
  std::memcpy(buf, _sv.data(), _sv.size());
  buf[_sv.size()] = '\0';
  return buf;
}

inline JsonDomNode* dom_alloc_node(JsonDomDoc& _doc,
                                   const JsonDomNode::Kind _kind) {
  auto* const n =
      new (dom_alloc_bytes(_doc, sizeof(JsonDomNode))) JsonDomNode();
  n->kind_ = _kind;
  return n;
}

bool try_write_dom_scalar(DirectJsonBuf& _buf, const JsonDomNode& _node) {
  switch (_node.kind()) {
    case JsonDomNode::Kind::Null:
      _buf.write_null();
      return true;
    case JsonDomNode::Kind::Bool:
      _buf.write_bool(_node.as_bool());
      return true;
    case JsonDomNode::Kind::Int:
      _buf.write_i64(_node.as_sint());
      return true;
    case JsonDomNode::Kind::Uint:
      _buf.write_u64(_node.as_uint());
      return true;
    case JsonDomNode::Kind::Double:
      _buf.write_double(_node.as_num());
      return true;
    case JsonDomNode::Kind::String: {
      const auto s = _node.as_str();
      _buf.write_string(s.data(), s.size());
      return true;
    }
    case JsonDomNode::Kind::Raw: {
      const auto r = _node.as_raw();
      if (r.empty()) {
        _buf.write_null();
      } else {
        _buf.append(r.data(), r.size());
      }
      return true;
    }
    default:
      return false;
  }
}

void write_dom_iterative(DirectJsonBuf& _buf, const JsonDomNode* _root) {
  struct Frame {
    const void* next;
    bool is_obj;
    bool first;
  };
  constexpr std::size_t kInlineCap = 64U;
  Frame inline_stack[kInlineCap];
  std::size_t sp = 0U;
  std::vector<Frame> heap_stack;

  auto push_frame = [&](const Frame& _f) {
    if (heap_stack.empty() && sp < kInlineCap) [[likely]] {
      inline_stack[sp++] = _f;
    } else {
      if (heap_stack.empty()) {
        heap_stack.reserve(128U);
        heap_stack.insert(heap_stack.end(), inline_stack, inline_stack + sp);
        sp = 0U;
      }
      heap_stack.push_back(_f);
    }
  };
  auto push_node = [&](const JsonDomNode* _node) {
    if (!_node) {
      _buf.write_null();
      return;
    }
    if (try_write_dom_scalar(_buf, *_node)) {
      return;
    }
    if (_node->is_obj()) {
      _buf.put('{');
      push_frame(Frame{_node->obj_head(), true, true});
    } else {
      _buf.put('[');
      push_frame(Frame{_node->arr_head(), false, true});
    }
  };

  push_node(_root);
  while (sp > 0U || !heap_stack.empty()) {
    Frame& f = heap_stack.empty() ? inline_stack[sp - 1U] : heap_stack.back();
    if (f.is_obj) {
      const auto* const kv = static_cast<const JsonDomObjItem*>(f.next);
      if (kv) {
        _buf.write_key(kv->key_sv(), !f.first);
        f.first = false;
        f.next = kv->next;
        push_node(kv->val);
      } else {
        _buf.put('}');
        if (heap_stack.empty())
          --sp;
        else
          heap_stack.pop_back();
      }
    } else {
      const auto* const item = static_cast<const JsonDomArrItem*>(f.next);
      if (item) {
        if (!f.first) _buf.put(',');
        f.first = false;
        f.next = item->next;
        push_node(item->val);
      } else {
        _buf.put(']');
        if (heap_stack.empty())
          --sp;
        else
          heap_stack.pop_back();
      }
    }
  }
}

}  // namespace

JsonDomDoc::~JsonDomDoc() noexcept { reset(); }

void JsonDomDoc::reset() noexcept {
  Slab* s = head_;
  while (s) {
    Slab* const prev = s->prev;
    std::free(s);
    s = prev;
  }
  head_ = nullptr;
  cur_ = nullptr;
  end_ = nullptr;
  root = nullptr;
}

JsonDomNode* JsonDomDoc::alloc_null() {
  return dom_alloc_node(*this, JsonDomNode::Kind::Null);
}

JsonDomNode* JsonDomDoc::alloc_bool(const bool _v) {
  JsonDomNode* const n = dom_alloc_node(*this, JsonDomNode::Kind::Bool);
  n->storage.b = _v;
  return n;
}

JsonDomNode* JsonDomDoc::alloc_int(const std::int64_t _v) {
  JsonDomNode* const n = dom_alloc_node(*this, JsonDomNode::Kind::Int);
  n->storage.i = _v;
  return n;
}

JsonDomNode* JsonDomDoc::alloc_uint(const std::uint64_t _v) {
  JsonDomNode* const n = dom_alloc_node(*this, JsonDomNode::Kind::Uint);
  n->storage.u = _v;
  return n;
}

JsonDomNode* JsonDomDoc::alloc_double(const double _v) {
  JsonDomNode* const n = dom_alloc_node(*this, JsonDomNode::Kind::Double);
  n->storage.d = _v;
  return n;
}

JsonDomNode* JsonDomDoc::alloc_string(const std::string_view _sv) {
  JsonDomNode* const n = dom_alloc_node(*this, JsonDomNode::Kind::String);
  n->storage.s = JsonDomNode::StrVal{dom_copy_str(*this, _sv), _sv.size()};
  return n;
}

JsonDomNode* JsonDomDoc::alloc_raw(const std::string_view _sv) {
  JsonDomNode* const n = dom_alloc_node(*this, JsonDomNode::Kind::Raw);
  n->storage.s = JsonDomNode::StrVal{dom_copy_str(*this, _sv), _sv.size()};
  return n;
}

JsonDomNode* JsonDomDoc::alloc_array() {
  JsonDomNode* const n = dom_alloc_node(*this, JsonDomNode::Kind::Array);
  n->storage.a = JsonDomNode::ArrVal{nullptr, nullptr, 0U};
  return n;
}

JsonDomNode* JsonDomDoc::alloc_object() {
  JsonDomNode* const n = dom_alloc_node(*this, JsonDomNode::Kind::Object);
  n->storage.o = JsonDomNode::ObjVal{nullptr, nullptr, 0U};
  return n;
}

void JsonDomDoc::arr_push(JsonDomNode* const _arr, JsonDomNode* const _val) {
  auto* const item = new (dom_alloc_bytes(*this, sizeof(JsonDomArrItem)))
      JsonDomArrItem{_val, nullptr};
  auto& a = _arr->storage.a;
  if (a.tail) {
    a.tail->next = item;
  } else {
    a.head = item;
  }
  a.tail = item;
  ++a.count;
}

void JsonDomDoc::obj_push(JsonDomNode* const _obj, const std::string_view _key,
                          JsonDomNode* const _val) {
  const char* const kptr = dom_copy_str(*this, _key);
  auto* const item = new (dom_alloc_bytes(*this, sizeof(JsonDomObjItem)))
      JsonDomObjItem{kptr, _key.size(), _val, nullptr};
  auto& o = _obj->storage.o;
  if (o.tail) {
    o.tail->next = item;
  } else {
    o.head = item;
  }
  o.tail = item;
  ++o.count;
}

std::string read_from_istream(std::istream& _stream) {
  std::string out;
  std::istream::sentry s(_stream, /*noskipws=*/true);
  if (!s) {
    return out;
  }
  std::streambuf* const sb = _stream.rdbuf();
  if (!sb) {
    _stream.setstate(std::ios_base::badbit);
    return out;
  }
  char chunk[16384];
#if RFL_HAS_EXCEPTIONS
  try {
#endif
    for (;;) {
      const std::streamsize n = sb->sgetn(chunk, sizeof(chunk));
      if (n <= 0) {
        break;
      }
      out.append(chunk, static_cast<std::size_t>(n));
      if (n < static_cast<std::streamsize>(sizeof(chunk))) {
        if (sb->sgetc() == std::istream::traits_type::eof()) {
          break;
        }
      }
    }
#if RFL_HAS_EXCEPTIONS
  } catch (...) {
    try {
      _stream.setstate(std::ios_base::badbit);
    } catch (const std::ios_base::failure&) {
    }
    throw;
  }
#endif
  return out;
}

Result<std::string> read_from_istream_checked(std::istream& _stream) {
  std::string json_str = read_from_istream(_stream);
  if (_stream.bad()) {
    return error("Could not read JSON from input stream.");
  }
  return json_str;
}

Result<std::string> load_file_string(const std::string& _fname) {
  return rfl::io::load_string(_fname);
}

Result<Nothing> save_file_via_stream(const std::string& _fname,
                                     const void* const _ctx,
                                     void (*const _write_fn)(const void*,
                                                             std::ostream&)) {
  const auto write_cb = [_write_fn](const void* const _p,
                                    std::ostream& _os) -> std::ostream& {
    _write_fn(_p, _os);
    return _os;
  };
  return rfl::io::save_string(_fname, _ctx, write_cb);
}

std::string write_dom_node_to_string(const JsonDomNode* _node,
                                     const WriteFlag _flag) {
  DirectJsonBuf buf;
  buf.allow_inf_and_nan = (_flag & allow_inf_and_nan) != 0U;
  write_dom_iterative(buf, _node);
  return buf.finish_flags_str(_flag);
}

std::string write_doc_to_string(const JsonDomDoc* _doc, const WriteFlag _flag) {
  return write_dom_node_to_string(_doc ? _doc->root : nullptr, _flag);
}

void write_doc_to_string_into(const JsonDomDoc* _doc, const WriteFlag _flag,
                              std::string& _out) {
  DirectJsonBuf buf;
  buf.allow_inf_and_nan = (_flag & allow_inf_and_nan) != 0U;
  write_dom_iterative(buf, _doc ? _doc->root : nullptr);
  buf.finish_flags_into(_flag, _out);
}

std::ostream& write_doc_to_ostream(const JsonDomDoc* _doc,
                                   std::ostream& _stream,
                                   const WriteFlag _flag) {
  DirectJsonBuf buf;
  buf.allow_inf_and_nan = (_flag & allow_inf_and_nan) != 0U;
  write_dom_iterative(buf, _doc ? _doc->root : nullptr);
  buf.finish_flags_stream(_stream, _flag);
  return _stream;
}

}  // namespace internal

Writer::Writer() : doc_(std::make_shared<internal::JsonDomDoc>()) {}

Writer::OutputArrayType Writer::array_as_root(const size_t) const {
  auto* const arr = doc_->alloc_array();
  doc_->root = arr;
  return OutputArrayType(arr);
}

Writer::OutputObjectType Writer::object_as_root(const size_t) const {
  auto* const obj = doc_->alloc_object();
  doc_->root = obj;
  return OutputObjectType(obj);
}

Writer::OutputVarType Writer::null_as_root() const {
  auto* const null = doc_->alloc_null();
  doc_->root = null;
  return OutputVarType(null);
}

Writer::OutputVarType Writer::raw_as_root(const std::string_view& _str) const {
  auto* const raw = doc_->alloc_raw(_str);
  doc_->root = raw;
  return OutputVarType(raw);
}

Writer::OutputArrayType Writer::add_array_to_array(
    const size_t, OutputArrayType* _parent) const {
  auto* const arr = doc_->alloc_array();
  doc_->arr_push(_parent->val_, arr);
  return OutputArrayType(arr);
}

Writer::OutputArrayType Writer::add_array_to_object(
    const std::string_view& _name, const size_t,
    OutputObjectType* _parent) const {
  auto* const arr = doc_->alloc_array();
  doc_->obj_push(_parent->val_, _name, arr);
  return OutputArrayType(arr);
}

Writer::OutputObjectType Writer::add_object_to_array(
    const size_t, OutputArrayType* _parent) const {
  auto* const obj = doc_->alloc_object();
  doc_->arr_push(_parent->val_, obj);
  return OutputObjectType(obj);
}

Writer::OutputObjectType Writer::add_object_to_object(
    const std::string_view& _name, const size_t,
    OutputObjectType* _parent) const {
  auto* const obj = doc_->alloc_object();
  doc_->obj_push(_parent->val_, _name, obj);
  return OutputObjectType(obj);
}

Writer::OutputVarType Writer::add_null_to_array(
    OutputArrayType* _parent) const {
  auto* const null = doc_->alloc_null();
  doc_->arr_push(_parent->val_, null);
  return OutputVarType(null);
}

Writer::OutputVarType Writer::add_null_to_object(
    const std::string_view& _name, OutputObjectType* _parent) const {
  auto* const null = doc_->alloc_null();
  doc_->obj_push(_parent->val_, _name, null);
  return OutputVarType(null);
}

Writer::OutputVarType Writer::add_raw_to_array(const std::string_view& _str,
                                               OutputArrayType* _parent) const {
  auto* const raw = doc_->alloc_raw(_str);
  doc_->arr_push(_parent->val_, raw);
  return OutputVarType(raw);
}

Writer::OutputVarType Writer::add_raw_to_object(
    const std::string_view& _name, const std::string_view& _str,
    OutputObjectType* _parent) const {
  auto* const raw = doc_->alloc_raw(_str);
  doc_->obj_push(_parent->val_, _name, raw);
  return OutputVarType(raw);
}

void Writer::end_array(OutputArrayType*) const noexcept {}

void Writer::end_object(OutputObjectType*) const noexcept {}

}  // namespace rfl::json
