#ifndef RFL_JSON_PARSER_HPP_
#define RFL_JSON_PARSER_HPP_

#include <optional>

#include "../Result.hpp"
#include "../common.hpp"
#include "../parsing/Parser.hpp"
#include "../parsing/TableStructParser.hpp"
#include "Reader.hpp"
#include "Writer.hpp"

namespace rfl::parsing {

template <>
RFL_API std::optional<Error>
read_table_unsized<json::Reader, false, false, false, true>(
    const json::Reader& _r, const json::Reader::InputVarType& _var,
    const TableReadContext<json::Reader, false, false, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<json::Reader, false, false, true, true>(
    const json::Reader& _r, const json::Reader::InputVarType& _var,
    const TableReadContext<json::Reader, false, true, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<json::Reader, true, false, false, true>(
    const json::Reader& _r, const json::Reader::InputVarType& _var,
    const TableReadContext<json::Reader, false, false, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<json::Reader, true, false, true, true>(
    const json::Reader& _r, const json::Reader::InputVarType& _var,
    const TableReadContext<json::Reader, false, true, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<json::Reader, false, true, false, true>(
    const json::Reader& _r, const json::Reader::InputVarType& _var,
    const TableReadContext<json::Reader, true, false, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<json::Reader, false, true, true, true>(
    const json::Reader& _r, const json::Reader::InputVarType& _var,
    const TableReadContext<json::Reader, true, true, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<json::Reader, true, true, false, true>(
    const json::Reader& _r, const json::Reader::InputVarType& _var,
    const TableReadContext<json::Reader, true, false, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<json::Reader, true, true, true, true>(
    const json::Reader& _r, const json::Reader::InputVarType& _var,
    const TableReadContext<json::Reader, true, true, true>& _ctx);

}  // namespace rfl::parsing

namespace rfl::json {

template <class T, class ProcessorsType>
using Parser = parsing::Parser<Reader, Writer, T, ProcessorsType>;

}  // namespace rfl::json

#endif
