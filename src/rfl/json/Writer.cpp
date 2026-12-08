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

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <istream>
#include <iterator>
#include <limits>
#include <new>
#include <ostream>
#include <stdexcept>
#include <string>

#include "rfl/json/internal/stream_io.hpp"

namespace rfl::json {

namespace {

yyjson_mut_val* make_raw_or_null(yyjson_mut_doc* _doc,
                                 const std::string_view _str) noexcept {
  return _str.empty() ? yyjson_mut_null(_doc)
                      : yyjson_mut_rawncpy(_doc, _str.data(), _str.size());
}

[[noreturn]] RFL_COLD void throw_invalid_utf8() {
  throw std::runtime_error(
      "An error occured while writing to JSON: invalid UTF-8 encoding in "
      "string");
}

RFL_COLD std::size_t validate_utf8_sequence(const char* _s,
                                            const std::size_t _i,
                                            const std::size_t _len) {
  const auto byte = [_s](const std::size_t _idx) noexcept {
    return static_cast<unsigned char>(_s[_idx]);
  };
  const unsigned char b0 = byte(_i);
  if (b0 >= 0xC2 && b0 <= 0xDF) {
    if (_i + 1 < _len && (byte(_i + 1) & 0xC0) == 0x80) return 2;
  } else if (b0 >= 0xE0 && b0 <= 0xEF) {
    if (_i + 2 < _len) {
      const unsigned char b1 = byte(_i + 1);
      const unsigned char b2 = byte(_i + 2);
      if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 &&
          !(b0 == 0xE0 && b1 < 0xA0) && !(b0 == 0xED && b1 >= 0xA0)) {
        return 3;
      }
    }
  } else if (b0 >= 0xF0 && b0 <= 0xF4) {
    if (_i + 3 < _len) {
      const unsigned char b1 = byte(_i + 1);
      const unsigned char b2 = byte(_i + 2);
      const unsigned char b3 = byte(_i + 3);
      if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80 &&
          !(b0 == 0xF0 && b1 < 0x90) && !(b0 == 0xF4 && b1 >= 0x90)) {
        return 4;
      }
    }
  }
  throw_invalid_utf8();
}

Writer::OutputVarType add_val_to_arr(yyjson_mut_val* _val,
                                     Writer::OutputArrayType* _parent) {
  const bool ok = yyjson_mut_arr_add_val(_parent->val_, _val);
  if (!ok) {
    throw std::runtime_error("Could not add value to array.");
  }
  return Writer::OutputVarType(_val);
}

Writer::OutputVarType add_val_to_obj(yyjson_mut_doc* _doc,
                                     const std::string_view& _name,
                                     yyjson_mut_val* _val,
                                     Writer::OutputObjectType* _parent) {
  const bool ok = yyjson_mut_obj_add(
      _parent->val_, yyjson_mut_strncpy(_doc, _name.data(), _name.size()),
      _val);
  if (!ok) {
    throw std::runtime_error("Could not add field '" + std::string(_name) +
                             "' to object.");
  }
  return Writer::OutputVarType(_val);
}

}  // namespace

namespace internal {

RFL_COLD void DirectJsonBuf::grow(const std::size_t _need) {
  const std::size_t cur_len = static_cast<std::size_t>(ptr - data);
  const std::size_t cur_cap = static_cast<std::size_t>(end - data);
  constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
  if (_need > kMax - 16 || _need > kMax - 16 - cur_len) [[unlikely]] {
    throw std::bad_alloc();
  }
  const std::size_t min_cap = cur_len + _need;
  std::size_t new_cap = (cur_cap <= kMax / 2) ? (cur_cap * 2) : kMax;
  if (!on_heap && new_cap < 65536) {
    new_cap = 65536;
  }
  if (new_cap < min_cap) {
    new_cap = (min_cap <= kMax - 256) ? (min_cap + 256) : min_cap;
  }
  if (!on_heap) {
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
    heap_.resize_and_overwrite(
        new_cap, [this, cur_len](char* _p, const std::size_t _n) noexcept {
          if (cur_len > 0) {
            std::memcpy(_p, stack_, cur_len);
          }
          return _n;
        });
#else
    heap_.resize(new_cap);
    if (cur_len > 0) {
      std::memcpy(heap_.data(), stack_, cur_len);
    }
#endif
    on_heap = true;
  } else {
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
    heap_.resize_and_overwrite(
        new_cap, [](char*, const std::size_t _n) noexcept { return _n; });
#else
    heap_.resize(new_cap);
#endif
  }
  data = heap_.data();
  ptr = data + cur_len;
  end = data + heap_.size();
}

RFL_COLD void DirectJsonBuf::write_string_slow(const char* _s,
                                               const std::size_t _len,
                                               const std::size_t _pos) {
  std::size_t chunk_start = _pos;
  for (std::size_t i = _pos; i < _len; ++i) {
    const unsigned char c = static_cast<unsigned char>(_s[i]);
    if (c >= 0x20 && c < 0x80 && c != '"' && c != '\\') [[likely]] {
      continue;
    }
    if (c >= 0x80) [[unlikely]] {
      i += validate_utf8_sequence(_s, i, _len) - 1;
      continue;
    }
    const std::size_t n = i - chunk_start;
    ensure(n + 8);
    if (n > 0) {
      std::memcpy(ptr, _s + chunk_start, n);
      ptr += n;
    }
    char esc = 0;
    switch (c) {
      case '"':
        esc = '"';
        break;
      case '\\':
        esc = '\\';
        break;
      case '\b':
        esc = 'b';
        break;
      case '\f':
        esc = 'f';
        break;
      case '\n':
        esc = 'n';
        break;
      case '\r':
        esc = 'r';
        break;
      case '\t':
        esc = 't';
        break;
      default:
        break;
    }
    if (esc != 0) {
      *ptr++ = '\\';
      *ptr++ = esc;
    } else {
      static constexpr char kHex[] = "0123456789ABCDEF";
      *ptr++ = '\\';
      *ptr++ = 'u';
      *ptr++ = '0';
      *ptr++ = '0';
      *ptr++ = kHex[c >> 4];
      *ptr++ = kHex[c & 0x0F];
    }
    chunk_start = i + 1;
  }
  const std::size_t tail = _len - chunk_start;
  ensure(tail + 1);
  if (tail > 0) {
    std::memcpy(ptr, _s + chunk_start, tail);
    ptr += tail;
  }
  *ptr++ = '"';
}

void DirectJsonBuf::write_double(const double _v) {
  if (_v >= -9007199254740991.0 && _v <= 9007199254740991.0) {
    const std::int64_t iv = static_cast<std::int64_t>(_v);
    if (static_cast<double>(iv) == _v) {
      ensure(32);
      char* p = ptr;
      std::uint64_t u;
      if (iv < 0) {
        *p++ = '-';
        u = static_cast<std::uint64_t>(-iv);
      } else {
        if (iv == 0 && std::signbit(_v)) [[unlikely]] {
          *p++ = '-';
        }
        u = static_cast<std::uint64_t>(iv);
      }
      p = write_u64_raw(p, u);
      *p++ = '.';
      *p++ = '0';
      ptr = p;
      return;
    }
  }
  if (!std::isfinite(_v)) [[unlikely]] {
    throw std::runtime_error(
        "An error occured while writing to JSON: nan or inf number is not "
        "allowed");
  }
  ensure(48);
#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000A00
  yyjson_val jv;
  jv.tag = static_cast<std::uint64_t>(YYJSON_TYPE_NUM) |
           static_cast<std::uint64_t>(YYJSON_SUBTYPE_REAL);
  jv.uni.f64 = _v;
  char* next = yyjson_write_number(&jv, ptr);
  if (!next) [[unlikely]] {
    throw std::runtime_error(
        "An error occured while writing to JSON: failed to format number");
  }
  ptr = next;
#else
  throw std::runtime_error(
      "An error occured while writing to JSON: yyjson >= 0.10.0 required for "
      "direct buffer double serialization");
#endif
}

void DirectJsonBuf::write_to_ostream(std::ostream& _stream) const {
  std::size_t rem = size();
  const char* p = data;
  constexpr auto kMaxChunk =
      static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max());
  while (rem > 0) {
    const std::size_t chunk = rem > kMaxChunk ? kMaxChunk : rem;
    _stream.write(p, static_cast<std::streamsize>(chunk));
    p += chunk;
    rem -= chunk;
  }
}

}  // namespace internal

Writer::Writer()
    : doc_(std::shared_ptr<yyjson_mut_doc>(yyjson_mut_doc_new(NULL),
                                           yyjson_mut_doc_free)) {}

RFL_COLD Writer::OutputArrayType Writer::array_as_root_dom(
    const size_t) const noexcept {
  const auto arr = yyjson_mut_arr(doc());
  yyjson_mut_doc_set_root(doc(), arr);
  return OutputArrayType(arr);
}

RFL_COLD Writer::OutputObjectType Writer::object_as_root_dom(
    const size_t) const noexcept {
  const auto obj = yyjson_mut_obj(doc());
  yyjson_mut_doc_set_root(doc(), obj);
  return OutputObjectType(obj);
}

RFL_COLD Writer::OutputVarType Writer::null_as_root_dom() const noexcept {
  const auto null = yyjson_mut_null(doc());
  yyjson_mut_doc_set_root(doc(), null);
  return OutputVarType(null);
}

RFL_COLD Writer::OutputVarType Writer::raw_as_root_dom(
    const std::string_view& _str) const noexcept {
  const auto val = make_raw_or_null(doc(), _str);
  yyjson_mut_doc_set_root(doc(), val);
  return OutputVarType(val);
}

RFL_COLD Writer::OutputVarType Writer::value_as_root_dom_str(
    const std::string_view _v) const noexcept {
  const auto val = yyjson_mut_strncpy(doc(), _v.data(), _v.size());
  yyjson_mut_doc_set_root(doc(), val);
  return OutputVarType(val);
}

RFL_COLD Writer::OutputVarType Writer::value_as_root_dom_bytes(
    const Bytestring& _v) const {
  const auto encoded = rfl::internal::encode_base64(_v);
  const auto val = yyjson_mut_strncpy(doc(), encoded.data(), encoded.size());
  yyjson_mut_doc_set_root(doc(), val);
  return OutputVarType(val);
}

RFL_COLD Writer::OutputVarType Writer::value_as_root_dom_bool(
    const bool _v) const noexcept {
  const auto val = yyjson_mut_bool(doc(), _v);
  yyjson_mut_doc_set_root(doc(), val);
  return OutputVarType(val);
}

RFL_COLD Writer::OutputVarType Writer::value_as_root_dom_double(
    const double _v) const noexcept {
  const auto val = yyjson_mut_real(doc(), _v);
  yyjson_mut_doc_set_root(doc(), val);
  return OutputVarType(val);
}

RFL_COLD Writer::OutputVarType Writer::value_as_root_dom_u64(
    const std::uint64_t _v) const noexcept {
  const auto val = yyjson_mut_uint(doc(), _v);
  yyjson_mut_doc_set_root(doc(), val);
  return OutputVarType(val);
}

RFL_COLD Writer::OutputVarType Writer::value_as_root_dom_i64(
    const std::int64_t _v) const noexcept {
  const auto val = yyjson_mut_int(doc(), _v);
  yyjson_mut_doc_set_root(doc(), val);
  return OutputVarType(val);
}

RFL_COLD Writer::OutputArrayType Writer::add_array_to_array_dom(
    const size_t, OutputArrayType* _parent) const {
  const auto arr = yyjson_mut_arr(doc());
  const bool ok = yyjson_mut_arr_add_val(_parent->val_, arr);
  if (!ok) {
    throw std::runtime_error("Adding an array to an array failed.");
  }
  return OutputArrayType(arr);
}

RFL_COLD Writer::OutputArrayType Writer::add_array_to_object_dom(
    const std::string_view& _name, const size_t,
    OutputObjectType* _parent) const {
  const auto arr = yyjson_mut_arr(doc());
  const bool ok = yyjson_mut_obj_add(
      _parent->val_, yyjson_mut_strncpy(doc(), _name.data(), _name.size()),
      arr);
  if (!ok) {
    throw std::runtime_error("Could not add field '" + std::string(_name) +
                             "' to object.");
  }
  return OutputArrayType(arr);
}

RFL_COLD Writer::OutputObjectType Writer::add_object_to_array_dom(
    const size_t, OutputArrayType* _parent) const {
  const auto obj = yyjson_mut_obj(doc());
  const bool ok = yyjson_mut_arr_add_val(_parent->val_, obj);
  if (!ok) {
    throw std::runtime_error("Adding an object to an array failed.");
  }
  return OutputObjectType(obj);
}

RFL_COLD Writer::OutputObjectType Writer::add_object_to_object_dom(
    const std::string_view& _name, const size_t,
    OutputObjectType* _parent) const {
  const auto obj = yyjson_mut_obj(doc());
  const auto ok = yyjson_mut_obj_add(
      _parent->val_, yyjson_mut_strncpy(doc(), _name.data(), _name.size()),
      obj);
  if (!ok) {
    throw std::runtime_error("Could not add field '" + std::string(_name) +
                             "' to object.");
  }
  return OutputObjectType(obj);
}

RFL_COLD Writer::OutputVarType Writer::add_value_to_array_dom_str(
    const std::string_view _v, OutputArrayType* _parent) const {
  return add_val_to_arr(yyjson_mut_strncpy(doc(), _v.data(), _v.size()),
                        _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_value_to_array_dom_bytes(
    const Bytestring& _v, OutputArrayType* _parent) const {
  const auto encoded = rfl::internal::encode_base64(_v);
  return add_val_to_arr(
      yyjson_mut_strncpy(doc(), encoded.data(), encoded.size()), _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_value_to_array_dom_bool(
    const bool _v, OutputArrayType* _parent) const {
  return add_val_to_arr(yyjson_mut_bool(doc(), _v), _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_value_to_array_dom_double(
    const double _v, OutputArrayType* _parent) const {
  return add_val_to_arr(yyjson_mut_real(doc(), _v), _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_value_to_array_dom_u64(
    const std::uint64_t _v, OutputArrayType* _parent) const {
  return add_val_to_arr(yyjson_mut_uint(doc(), _v), _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_value_to_array_dom_i64(
    const std::int64_t _v, OutputArrayType* _parent) const {
  return add_val_to_arr(yyjson_mut_int(doc(), _v), _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_value_to_object_dom_str(
    const std::string_view& _name, const std::string_view _v,
    OutputObjectType* _parent) const {
  return add_val_to_obj(doc(), _name,
                        yyjson_mut_strncpy(doc(), _v.data(), _v.size()),
                        _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_value_to_object_dom_bytes(
    const std::string_view& _name, const Bytestring& _v,
    OutputObjectType* _parent) const {
  const auto encoded = rfl::internal::encode_base64(_v);
  return add_val_to_obj(
      doc(), _name, yyjson_mut_strncpy(doc(), encoded.data(), encoded.size()),
      _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_value_to_object_dom_bool(
    const std::string_view& _name, const bool _v,
    OutputObjectType* _parent) const {
  return add_val_to_obj(doc(), _name, yyjson_mut_bool(doc(), _v), _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_value_to_object_dom_double(
    const std::string_view& _name, const double _v,
    OutputObjectType* _parent) const {
  return add_val_to_obj(doc(), _name, yyjson_mut_real(doc(), _v), _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_value_to_object_dom_u64(
    const std::string_view& _name, const std::uint64_t _v,
    OutputObjectType* _parent) const {
  return add_val_to_obj(doc(), _name, yyjson_mut_uint(doc(), _v), _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_value_to_object_dom_i64(
    const std::string_view& _name, const std::int64_t _v,
    OutputObjectType* _parent) const {
  return add_val_to_obj(doc(), _name, yyjson_mut_int(doc(), _v), _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_null_to_array_dom(
    OutputArrayType* _parent) const {
  const auto null = yyjson_mut_null(doc());
  const bool ok = yyjson_mut_arr_add_val(_parent->val_, null);
  if (!ok) {
    throw std::runtime_error("Adding null to an array failed.");
  }
  return OutputVarType(null);
}

RFL_COLD Writer::OutputVarType Writer::add_null_to_object_dom(
    const std::string_view& _name, OutputObjectType* _parent) const {
  return add_val_to_obj(doc(), _name, yyjson_mut_null(doc()), _parent);
}

RFL_COLD Writer::OutputVarType Writer::add_raw_to_array_dom(
    const std::string_view& _str, OutputArrayType* _parent) const {
  const auto val = make_raw_or_null(doc(), _str);
  const bool ok = yyjson_mut_arr_add_val(_parent->val_, val);
  if (!ok) {
    throw std::runtime_error("Adding raw JSON to an array failed.");
  }
  return OutputVarType(val);
}

RFL_COLD Writer::OutputVarType Writer::add_raw_to_object_dom(
    const std::string_view& _name, const std::string_view& _str,
    OutputObjectType* _parent) const {
  return add_val_to_obj(doc(), _name, make_raw_or_null(doc(), _str), _parent);
}

namespace internal {

std::string read_from_istream(std::istream& _stream) {
  return std::string(std::istreambuf_iterator<char>(_stream),
                     std::istreambuf_iterator<char>());
}

std::string write_doc_to_string(yyjson_mut_doc* _doc,
                                const yyjson_write_flag _flag) {
  yyjson_write_err err{};
  std::size_t len = 0;
  char* json_c_str = yyjson_mut_write_opts(_doc, _flag, nullptr, &len, &err);
  if (!json_c_str) {
    throw std::runtime_error("An error occured while writing to JSON: " +
                             std::string(err.msg ? err.msg : "write error"));
  }
  std::string json_str;
  try {
    json_str.assign(json_c_str, len);
  } catch (...) {
    std::free(json_c_str);
    throw;
  }
  std::free(json_c_str);
  return json_str;
}

std::ostream& write_doc_to_ostream(yyjson_mut_doc* _doc, std::ostream& _stream,
                                   const yyjson_write_flag _flag) {
  yyjson_write_err err{};
  char* json_c_str =
      yyjson_mut_write_opts(_doc, _flag, nullptr, nullptr, &err);
  if (!json_c_str) {
    throw std::runtime_error("An error occured while writing to JSON: " +
                             std::string(err.msg ? err.msg : "write error"));
  }
  try {
    _stream << json_c_str;
  } catch (...) {
    std::free(json_c_str);
    throw;
  }
  std::free(json_c_str);
  return _stream;
}

}  // namespace internal

}  // namespace rfl::json
