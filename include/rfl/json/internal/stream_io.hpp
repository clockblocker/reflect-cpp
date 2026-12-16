#ifndef RFL_JSON_INTERNAL_STREAM_IO_HPP_
#define RFL_JSON_INTERNAL_STREAM_IO_HPP_

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "../../thirdparty/yyjson.h"
#endif

#include <iosfwd>
#include <string>

#include "../../common.hpp"

namespace rfl::json::internal {

RFL_API std::string read_from_istream(std::istream& _stream);

RFL_API std::string write_doc_to_string(yyjson_mut_doc* _doc,
                                        yyjson_write_flag _flag);

RFL_API void write_doc_to_string_into(yyjson_mut_doc* _doc,
                                      yyjson_write_flag _flag,
                                      std::string& _out);

RFL_API std::ostream& write_doc_to_ostream(yyjson_mut_doc* _doc,
                                           std::ostream& _stream,
                                           yyjson_write_flag _flag);

}  // namespace rfl::json::internal

#endif
