#ifndef RFL_YAML_PARSER_HPP_
#define RFL_YAML_PARSER_HPP_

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
read_table_unsized<yaml::Reader, false, false, false, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, false, false, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, false, false, true, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, false, true, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, true, false, false, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, false, false, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, true, false, true, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, false, true, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, false, true, false, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, true, false, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, false, true, true, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, true, true, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, true, true, false, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, true, false, true>& _ctx);

template <>
RFL_API std::optional<Error>
read_table_unsized<yaml::Reader, true, true, true, true>(
    const yaml::Reader& _r, const yaml::Reader::InputVarType& _var,
    const TableReadContext<yaml::Reader, true, true, true>& _ctx);

}  // namespace rfl::parsing

namespace rfl {
namespace yaml {

template <class T, class ProcessorsType>
using Parser = parsing::Parser<Reader, Writer, T, ProcessorsType>;

}
}  // namespace rfl

#endif
