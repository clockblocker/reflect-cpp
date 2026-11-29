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

#include "rfl/yaml/Parser.hpp"

namespace rfl::parsing {

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, false, false, false, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, false, false, true>& _ctx) {
  return read_table_common<
      yaml::Reader, false, false, false, true,
      TableViewReader<yaml::Reader, false, false, false, true>>(_r, _var, _ctx);
}

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, false, false, true, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, false, true, true>& _ctx) {
  return read_table_common<
      yaml::Reader, false, false, true, true,
      TableViewReader<yaml::Reader, false, false, true, true>>(_r, _var, _ctx);
}

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, true, false, false, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, false, false, true>& _ctx) {
  return read_table_common<
      yaml::Reader, true, false, false, true,
      TableViewReader<yaml::Reader, true, false, false, true>>(_r, _var, _ctx);
}

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, true, false, true, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, false, true, true>& _ctx) {
  return read_table_common<
      yaml::Reader, true, false, true, true,
      TableViewReader<yaml::Reader, true, false, true, true>>(_r, _var, _ctx);
}

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, false, true, false, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, true, false, true>& _ctx) {
  return read_table_common<
      yaml::Reader, false, true, false, true,
      TableViewReader<yaml::Reader, false, true, false, true>>(_r, _var, _ctx);
}

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, false, true, true, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, true, true, true>& _ctx) {
  return read_table_common<
      yaml::Reader, false, true, true, true,
      TableViewReader<yaml::Reader, false, true, true, true>>(_r, _var, _ctx);
}

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, true, true, false, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, true, false, true>& _ctx) {
  return read_table_common<
      yaml::Reader, true, true, false, true,
      TableViewReader<yaml::Reader, true, true, false, true>>(_r, _var, _ctx);
}

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, true, true, true, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, true, true, true>& _ctx) {
  return read_table_common<
      yaml::Reader, true, true, true, true,
      TableViewReader<yaml::Reader, true, true, true, true>>(_r, _var, _ctx);
}

}  // namespace rfl::parsing
