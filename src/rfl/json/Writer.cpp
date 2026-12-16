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

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <istream>
#include <memory>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rfl/json/internal/DirectJsonBuf.hpp"
#include "rfl/json/internal/DirectJsonPrimitives.hpp"
#include "rfl/json/internal/JsonDom.hpp"
#include "rfl/json/internal/stream_io.hpp"

namespace rfl::json {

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

Writer::OutputArrayType Writer::add_array_to_array(
    const size_t, OutputArrayType* _parent) const {
  auto* const arr = doc_->alloc_array();
  _parent->val_->as_arr().push_back(arr);
  return OutputArrayType(arr);
}

Writer::OutputArrayType Writer::add_array_to_object(
    const std::string_view& _name, const size_t,
    OutputObjectType* _parent) const {
  auto* const arr = doc_->alloc_array();
  _parent->val_->as_obj().emplace_back(
      std::string(_name.empty() ? "" : _name.data(), _name.size()), arr);
  return OutputArrayType(arr);
}

Writer::OutputObjectType Writer::add_object_to_array(
    const size_t, OutputArrayType* _parent) const {
  auto* const obj = doc_->alloc_object();
  _parent->val_->as_arr().push_back(obj);
  return OutputObjectType(obj);
}

Writer::OutputObjectType Writer::add_object_to_object(
    const std::string_view& _name, const size_t,
    OutputObjectType* _parent) const {
  auto* const obj = doc_->alloc_object();
  _parent->val_->as_obj().emplace_back(
      std::string(_name.empty() ? "" : _name.data(), _name.size()), obj);
  return OutputObjectType(obj);
}

Writer::OutputVarType Writer::add_null_to_array(
    OutputArrayType* _parent) const {
  auto* const null = doc_->alloc_null();
  _parent->val_->as_arr().push_back(null);
  return OutputVarType(null);
}

Writer::OutputVarType Writer::add_null_to_object(
    const std::string_view& _name, OutputObjectType* _parent) const {
  auto* const null = doc_->alloc_null();
  _parent->val_->as_obj().emplace_back(
      std::string(_name.empty() ? "" : _name.data(), _name.size()), null);
  return OutputVarType(null);
}

void Writer::end_array(OutputArrayType*) const noexcept {}

void Writer::end_object(OutputObjectType*) const noexcept {}

namespace internal {

namespace {

constexpr int kDomWriteMaxDepth = 256;

/// Parses a single JSON number into `JsonDomDoc`, preserving exact `uint64_t`
/// (`[0, UINT64_MAX]`), negative `int64_t` (`[INT64_MIN, -1]` plus bare `"-0"`
/// as `int64_t{0}`), and IEEE-754 `double` (fractional, exponential, or
/// >64-bit integers).
const char* parse_dom_number(const char* p, const char* const _end,
                             JsonDomDoc& _doc, JsonDomNode*& _node_out,
                             const bool _allow_inf_nan, std::string& _err) {
  const char* const start = p;
  if (p >= _end) {
    _err = "Could not parse document: unexpected end of data";
    return nullptr;
  }
  bool neg = false;
  if (*p == '-') {
    neg = true;
    ++p;
    if (p >= _end) {
      _err = "Could not parse document: invalid number";
      return nullptr;
    }
  }
  const unsigned d0 =
      static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
  if (d0 > 9U) {
    if (_allow_inf_nan) {
      double dv = 0.0;
      const char* nxt = finish_scan_f64_fail_cold(start, _end, false, dv);
      if (nxt) {
        _node_out = _doc.alloc_double(dv);
        return nxt;
      }
    }
    _err = "Could not parse document: invalid number";
    return nullptr;
  }
  ++p;

  if (d0 == 0U) {
    if (p < _end) {
      const unsigned char nxt = static_cast<unsigned char>(*p);
      if (nxt == '.' || nxt == 'e' || nxt == 'E') {
        DirectBailoutGuard oor_guard(false);
        double dv = 0.0;
        const char* after = scan_f64_hot(start, _end, dv);
        if (!after) {
          _err = oor_guard.flag
                     ? "Could not parse document: number out of range"
                     : "Could not parse document: invalid number";
          return nullptr;
        }
        _node_out = _doc.alloc_double(dv);
        return after;
      }
      if (static_cast<unsigned>(nxt - '0') <= 9U) {
        _err = "Could not parse document: invalid number";
        return nullptr;
      }
    }
    _node_out = neg ? _doc.alloc_int(0) : _doc.alloc_uint(0ULL);
    return p;
  }

  std::uint64_t val = d0;
  bool overflow = false;
  const std::uint64_t limit =
      neg ? 9223372036854775808ULL : 18446744073709551615ULL;

  while (p < _end) {
    const unsigned d =
        static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
    if (d > 9U) break;
    if (val > limit / 10ULL || (val == limit / 10ULL && d > (limit % 10ULL))) {
      overflow = true;
      break;
    }
    val = val * 10ULL + d;
    ++p;
  }

  if (overflow || (p < _end && (*p == '.' || *p == 'e' || *p == 'E'))) {
    DirectBailoutGuard oor_guard(false);
    double dv = 0.0;
    const char* after = scan_f64_hot(start, _end, dv);
    if (!after) {
      _err = oor_guard.flag ? "Could not parse document: number out of range"
                            : "Could not parse document: invalid number";
      return nullptr;
    }
    _node_out = _doc.alloc_double(dv);
    return after;
  }

  if (neg) {
    _node_out = _doc.alloc_int(static_cast<std::int64_t>(std::uint64_t{0} - val));
  } else {
    _node_out = _doc.alloc_uint(val);
  }
  return p;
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
      const auto& s = _node.as_str();
      _buf.write_string(s.data(), s.size());
      return true;
    }
    default:
      return false;
  }
}

void write_dom_iterative(DirectJsonBuf& _buf, const JsonDomNode* _root) {
  struct Frame {
    const JsonDomNode* node;
    std::size_t idx;
  };
  std::vector<Frame> stack;
  stack.reserve(64);
  stack.push_back(Frame{_root, 0U});
  while (!stack.empty()) {
    Frame& f = stack.back();
    if (!f.node) {
      _buf.write_null();
      stack.pop_back();
      continue;
    }
    if (try_write_dom_scalar(_buf, *f.node)) {
      stack.pop_back();
      continue;
    }
    if (f.node->is_obj()) {
      const auto& obj = f.node->as_obj();
      if (f.idx == 0U) _buf.put('{');
      if (f.idx < obj.size()) {
        const auto& kv = obj[f.idx];
        _buf.write_key(kv.first, f.idx > 0U);
        ++f.idx;
        stack.push_back(Frame{kv.second, 0U});
      } else {
        _buf.put('}');
        stack.pop_back();
      }
    } else {
      const auto& arr = f.node->as_arr();
      if (f.idx == 0U) _buf.put('[');
      if (f.idx < arr.size()) {
        if (f.idx > 0U) _buf.put(',');
        const JsonDomNode* child = arr[f.idx];
        ++f.idx;
        stack.push_back(Frame{child, 0U});
      } else {
        _buf.put(']');
        stack.pop_back();
      }
    }
  }
}

void write_dom_into_buf(DirectJsonBuf& _buf, const JsonDomNode* _node,
                        const int _depth = 0) {
  if (!_node) {
    _buf.write_null();
    return;
  }
  if (_depth >= kDomWriteMaxDepth) [[unlikely]] {
    write_dom_iterative(_buf, _node);
    return;
  }
  if (try_write_dom_scalar(_buf, *_node)) {
    return;
  }
  if (_node->is_obj()) {
    _buf.put('{');
    bool comma = false;
    for (const auto& [k, v] : _node->as_obj()) {
      _buf.write_key(k, comma);
      comma = true;
      write_dom_into_buf(_buf, v, _depth + 1);
    }
    _buf.put('}');
  } else {
    _buf.put('[');
    bool comma = false;
    for (const JsonDomNode* elem : _node->as_arr()) {
      if (comma) _buf.put(',');
      comma = true;
      write_dom_into_buf(_buf, elem, _depth + 1);
    }
    _buf.put(']');
  }
}

}  // namespace

bool parse_json_dom(const std::string_view _json_str, const ReadFlag _flag,
                    JsonDomDoc& _doc, std::string& _err) {
  _doc.nodes.clear();
  _doc.root = nullptr;

  std::string pre_storage;
  std::string_view sv = _json_str;
  if (_flag & (allow_bom | allow_comments | allow_trailing_commas)) {
    if (!preprocess_json_read_flags(_json_str, _flag, pre_storage, sv, _err)) {
      return false;
    }
  }
  const bool allow_inf_nan = (_flag & allow_inf_and_nan) != 0U;
  DirectAllowInfNanGuard inf_guard(allow_inf_nan);

  const char* const end = sv.data() + sv.size();
  const char* p = skip_ws_fast(sv.data(), end);
  if (p >= end) {
    _err = "Could not parse document: input data is empty";
    return false;
  }

  struct Frame {
    JsonDomNode* container;
    bool is_obj;
  };
  std::vector<Frame> stack;
  stack.reserve(64);
  std::string pending_key;

  auto attach = [&](JsonDomNode* _node) {
    if (stack.empty()) {
      _doc.root = _node;
    } else if (stack.back().is_obj) {
      stack.back().container->as_obj().emplace_back(std::move(pending_key),
                                                    _node);
      pending_key.clear();
    } else {
      stack.back().container->as_arr().push_back(_node);
    }
  };

  auto read_key = [&]() -> bool {
    if (p >= end) {
      _err = "Could not parse document: unexpected end of data";
      return false;
    }
    if (*p != '"') {
      _err = "Could not parse document: unexpected character, expected '\"'";
      return false;
    }
    const char* nxt = scan_string_into_fast(p, end, pending_key);
    if (!nxt) {
      _err =
          "Could not parse document: invalid string escape or UTF-8 sequence";
      return false;
    }
    p = skip_ws_fast(nxt, end);
    if (p >= end) {
      _err = "Could not parse document: unexpected end of data";
      return false;
    }
    if (*p != ':') {
      _err = "Could not parse document: unexpected character, expected ':'";
      return false;
    }
    ++p;
    return true;
  };

  for (;;) {
    p = skip_ws_fast(p, end);
    if (p >= end) {
      _err = "Could not parse document: unexpected end of data";
      return false;
    }
    const char c = *p;
    if (c == '{') {
      JsonDomNode* obj = _doc.alloc_object();
      attach(obj);
      p = skip_ws_fast(p + 1, end);
      if (p >= end) {
        _err = "Could not parse document: unexpected end of data";
        return false;
      }
      if (*p == '}') {
        ++p;
      } else {
        if (*p != '"') {
          _err =
              "Could not parse document: unexpected character, expected '\"' "
              "or '}'";
          return false;
        }
        stack.push_back(Frame{obj, true});
        if (!read_key()) return false;
        continue;
      }
    } else if (c == '[') {
      JsonDomNode* arr = _doc.alloc_array();
      attach(arr);
      p = skip_ws_fast(p + 1, end);
      if (p >= end) {
        _err = "Could not parse document: unexpected end of data";
        return false;
      }
      if (*p == ']') {
        ++p;
      } else {
        stack.push_back(Frame{arr, false});
        continue;
      }
    } else if (c == '"') {
      std::string s;
      const char* nxt = scan_string_into_fast(p, end, s);
      if (!nxt) {
        _err =
            "Could not parse document: invalid string escape or UTF-8 sequence";
        return false;
      }
      p = nxt;
      attach(_doc.alloc_string_owned(std::move(s)));
    } else {
      const std::size_t rem = static_cast<std::size_t>(end - p);
      if (c == 't' && rem >= 4 && std::memcmp(p, "true", 4) == 0) {
        p += 4;
        attach(_doc.alloc_bool(true));
      } else if (c == 'f' && rem >= 5 && std::memcmp(p, "false", 5) == 0) {
        p += 5;
        attach(_doc.alloc_bool(false));
      } else if (c == 'n' && rem >= 4 && std::memcmp(p, "null", 4) == 0) {
        p += 4;
        attach(_doc.alloc_null());
      } else if ((c >= '0' && c <= '9') || c == '-' ||
                 (allow_inf_nan &&
                  (c == '+' || c == 'N' || c == 'n' || c == 'I' || c == 'i'))) {
        JsonDomNode* num = nullptr;
        p = parse_dom_number(p, end, _doc, num, allow_inf_nan, _err);
        if (!p) return false;
        attach(num);
      } else {
        _err = "Could not parse document: unexpected character";
        return false;
      }
    }

    while (!stack.empty()) {
      p = skip_ws_fast(p, end);
      if (p >= end) {
        _err = "Could not parse document: unexpected end of data";
        return false;
      }
      if (stack.back().is_obj) {
        if (*p == '}') {
          ++p;
          stack.pop_back();
          continue;
        }
        if (*p != ',') {
          _err =
              "Could not parse document: unexpected character, expected ',' or "
              "'}'";
          return false;
        }
        p = skip_ws_fast(p + 1, end);
        if (!read_key()) return false;
        break;
      } else {
        if (*p == ']') {
          ++p;
          stack.pop_back();
          continue;
        }
        if (*p != ',') {
          _err =
              "Could not parse document: unexpected character, expected ',' or "
              "']'";
          return false;
        }
        ++p;
        break;
      }
    }
    if (stack.empty()) {
      p = skip_ws_fast(p, end);
      if (p != end) {
        _err = "Could not parse document: unexpected content after document";
        return false;
      }
      return true;
    }
  }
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
  try {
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
  } catch (...) {
    try {
      _stream.setstate(std::ios_base::badbit);
    } catch (const std::ios_base::failure&) {
    }
    throw;
  }
  return out;
}

std::string write_doc_to_string(const JsonDomDoc* _doc,
                                const WriteFlag _flag) {
  DirectJsonBuf buf;
  buf.allow_inf_and_nan = (_flag & allow_inf_and_nan) != 0U;
  write_dom_into_buf(buf, _doc ? _doc->root : nullptr);
  if ((_flag & ~allow_inf_and_nan) == 0U) {
    return buf.to_string();
  }
  return format_json_with_flags_str(std::string_view(buf.data, buf.size()),
                                    _flag);
}

void write_doc_to_string_into(const JsonDomDoc* _doc, const WriteFlag _flag,
                              std::string& _out) {
  DirectJsonBuf buf;
  buf.allow_inf_and_nan = (_flag & allow_inf_and_nan) != 0U;
  write_dom_into_buf(buf, _doc ? _doc->root : nullptr);
  if ((_flag & ~allow_inf_and_nan) == 0U) {
    buf.to_string_into(_out);
    return;
  }
  format_json_with_flags_into(std::string_view(buf.data, buf.size()), _flag,
                              _out);
}

std::ostream& write_doc_to_ostream(const JsonDomDoc* _doc,
                                   std::ostream& _stream,
                                   const WriteFlag _flag) {
  DirectJsonBuf buf;
  buf.allow_inf_and_nan = (_flag & allow_inf_and_nan) != 0U;
  write_dom_into_buf(buf, _doc ? _doc->root : nullptr);
  if ((_flag & ~allow_inf_and_nan) == 0U) {
    buf.write_to_ostream(_stream);
    return _stream;
  }
  write_formatted_to_ostream(std::string_view(buf.data, buf.size()), _stream,
                             _flag);
  return _stream;
}

}  // namespace internal

}  // namespace rfl::json
