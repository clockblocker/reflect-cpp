#ifndef RFL_JSON_INTERNAL_STREAM_IO_HPP_
#define RFL_JSON_INTERNAL_STREAM_IO_HPP_

#include <iosfwd>
#include <string>

#include "../../Result.hpp"
#include "../../common.hpp"
#include "../Flags.hpp"

namespace rfl::json::internal {

struct JsonDomDoc;

RFL_API std::string read_from_istream(std::istream& _stream);

RFL_API Result<std::string> read_from_istream_checked(std::istream& _stream);

RFL_API Result<std::string> load_file_string(const std::string& _fname);

RFL_API Result<Nothing> save_file_via_stream(const std::string& _fname,
                                             const void* _ctx,
                                             void (*_write_fn)(const void*,
                                                               std::ostream&));

RFL_API std::string write_doc_to_string(const JsonDomDoc* _doc,
                                        WriteFlag _flag);

RFL_API void write_doc_to_string_into(const JsonDomDoc* _doc, WriteFlag _flag,
                                      std::string& _out);

RFL_API std::ostream& write_doc_to_ostream(const JsonDomDoc* _doc,
                                           std::ostream& _stream,
                                           WriteFlag _flag);

}  // namespace rfl::json::internal

#endif
