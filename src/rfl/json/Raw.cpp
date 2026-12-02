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

#include "rfl/json/Raw.hpp"

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "rfl/thirdparty/yyjson.h"
#endif

#include <cstddef>
#include <cstdlib>
#include <exception>
#include <memory>
#include <string>

#include "rfl/json/read.hpp"
#include "rfl/json/write.hpp"

namespace rfl::json {

Result<Raw> Raw::from_string(const std::string_view _str) {
  if (_str.empty()) {
    return error("Invalid raw JSON: input is empty.");
  }
  yyjson_read_err err{};
  yyjson_doc* doc = yyjson_read_opts(const_cast<char*>(_str.data()),
                                     _str.size(), 0, nullptr, &err);
  if (!doc) {
    return error("Invalid raw JSON: " +
                 std::string(err.msg ? err.msg : "parse error"));
  }
  yyjson_doc_free(doc);
  return Raw(std::string(_str));
}

Result<Raw> Raw::from_json_obj(const Reader::YYJSONInputVar& _var) {
  if (!_var.val_) {
    return error("Cannot construct rfl::json::Raw from null JSON value.");
  }
  struct FreeDeleter {
    void operator()(char* _p) const noexcept { std::free(_p); }
  };
  yyjson_write_err err{};
  size_t len = 0;
  std::unique_ptr<char, FreeDeleter> buf(
      yyjson_val_write_opts(_var.val_, 0, nullptr, &len, &err));
  if (!buf) {
    return error("Could not serialize JSON value into rfl::json::Raw: " +
                 std::string(err.msg ? err.msg : "write error"));
  }
  return Raw(std::string(buf.get(), len));
}

Result<Generic> Raw::to_generic() const {
  if (value_.empty()) {
    return Generic();
  }
  return rfl::json::read<Generic>(value_);
}

Result<Raw> Raw::from_generic(const Generic& _g) noexcept {
  try {
    return Raw(rfl::json::write(_g));
  } catch (const std::exception& _e) {
    return error(
        std::string("Could not serialize rfl::Generic into rfl::json::Raw: ") +
        _e.what());
  } catch (...) {
    return error("Could not serialize rfl::Generic into rfl::json::Raw.");
  }
}

}  // namespace rfl::json
