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

#include <cstddef>
#include <cstdlib>
#include <istream>
#include <iterator>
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

}  // namespace

Writer::Writer()
    : doc_(std::shared_ptr<yyjson_mut_doc>(yyjson_mut_doc_new(NULL),
                                           yyjson_mut_doc_free)) {}

Writer::OutputArrayType Writer::array_as_root(const size_t) const noexcept {
  const auto arr = yyjson_mut_arr(doc());
  yyjson_mut_doc_set_root(doc(), arr);
  return OutputArrayType(arr);
}

Writer::OutputObjectType Writer::object_as_root(const size_t) const noexcept {
  const auto obj = yyjson_mut_obj(doc());
  yyjson_mut_doc_set_root(doc(), obj);
  return OutputObjectType(obj);
}

Writer::OutputVarType Writer::null_as_root() const noexcept {
  const auto null = yyjson_mut_null(doc());
  yyjson_mut_doc_set_root(doc(), null);
  return OutputVarType(null);
}

Writer::OutputVarType Writer::raw_as_root(
    const std::string_view& _str) const noexcept {
  const auto val = make_raw_or_null(doc(), _str);
  yyjson_mut_doc_set_root(doc(), val);
  return OutputVarType(val);
}

Writer::OutputArrayType Writer::add_array_to_array(
    const size_t, OutputArrayType* _parent) const {
  const auto arr = yyjson_mut_arr(doc());
  const bool ok = yyjson_mut_arr_add_val(_parent->val_, arr);
  if (!ok) {
    throw std::runtime_error("Adding an array to an array failed.");
  }
  return OutputArrayType(arr);
}

Writer::OutputArrayType Writer::add_array_to_object(
    const std::string_view& _name, const size_t,
    OutputObjectType* _parent) const {
  const auto arr = yyjson_mut_arr(doc());
  const bool ok = yyjson_mut_obj_add(
      _parent->val_, yyjson_mut_strncpy(doc(), _name.data(), _name.size()), arr);
  if (!ok) {
    throw std::runtime_error("Could not add field '" + std::string(_name) +
                             "' to object.");
  }
  return OutputArrayType(arr);
}

Writer::OutputObjectType Writer::add_object_to_array(
    const size_t, OutputArrayType* _parent) const {
  const auto obj = yyjson_mut_obj(doc());
  const bool ok = yyjson_mut_arr_add_val(_parent->val_, obj);
  if (!ok) {
    throw std::runtime_error("Adding an object to an array failed.");
  }
  return OutputObjectType(obj);
}

Writer::OutputObjectType Writer::add_object_to_object(
    const std::string_view& _name, const size_t,
    OutputObjectType* _parent) const {
  const auto obj = yyjson_mut_obj(doc());
  const auto ok = yyjson_mut_obj_add(
      _parent->val_, yyjson_mut_strncpy(doc(), _name.data(), _name.size()), obj);
  if (!ok) {
    throw std::runtime_error("Could not add field '" + std::string(_name) +
                             "' to object.");
  }
  return OutputObjectType(obj);
}

Writer::OutputVarType Writer::add_null_to_array(
    OutputArrayType* _parent) const {
  const auto null = yyjson_mut_null(doc());
  const bool ok = yyjson_mut_arr_add_val(_parent->val_, null);
  if (!ok) {
    throw std::runtime_error("Adding null to an array failed.");
  }
  return OutputVarType(null);
}

Writer::OutputVarType Writer::add_null_to_object(
    const std::string_view& _name, OutputObjectType* _parent) const {
  const auto null = yyjson_mut_null(doc());
  const bool ok = yyjson_mut_obj_add(
      _parent->val_, yyjson_mut_strncpy(doc(), _name.data(), _name.size()), null);
  if (!ok) {
    throw std::runtime_error("Could not add field '" + std::string(_name) +
                             "' to object.");
  }
  return OutputVarType(null);
}

Writer::OutputVarType Writer::add_raw_to_array(
    const std::string_view& _str, OutputArrayType* _parent) const {
  const auto val = make_raw_or_null(doc(), _str);
  const bool ok = yyjson_mut_arr_add_val(_parent->val_, val);
  if (!ok) {
    throw std::runtime_error("Adding raw JSON to an array failed.");
  }
  return OutputVarType(val);
}

Writer::OutputVarType Writer::add_raw_to_object(
    const std::string_view& _name, const std::string_view& _str,
    OutputObjectType* _parent) const {
  const auto val = make_raw_or_null(doc(), _str);
  const bool ok = yyjson_mut_obj_add(
      _parent->val_, yyjson_mut_strncpy(doc(), _name.data(), _name.size()),
      val);
  if (!ok) {
    throw std::runtime_error("Could not add field '" + std::string(_name) +
                             "' to object.");
  }
  return OutputVarType(val);
}

void Writer::end_array(OutputArrayType*) const noexcept {}

void Writer::end_object(OutputObjectType*) const noexcept {}

namespace internal {

std::string read_from_istream(std::istream& _stream) {
  return std::string(std::istreambuf_iterator<char>(_stream),
                     std::istreambuf_iterator<char>());
}

std::string write_doc_to_string(yyjson_mut_doc* _doc,
                                const yyjson_write_flag _flag) {
  yyjson_write_err err{};
  std::size_t len = 0;
  char* json_c_str =
      yyjson_mut_write_opts(_doc, _flag, nullptr, &len, &err);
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
