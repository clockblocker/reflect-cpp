#ifndef RFL_JSON_WRITE_HPP_
#define RFL_JSON_WRITE_HPP_

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "../thirdparty/yyjson.h"
#endif

#include <ostream>
#include <string>

#include "../Processors.hpp"
#include "Parser.hpp"

namespace rfl::json {
inline constexpr yyjson_write_flag pretty = YYJSON_WRITE_PRETTY;

template <class... Ps>
std::string write(const auto& value, yyjson_write_flag flags = 0) {
  using T = std::remove_cvref_t<decltype(value)>;
  Writer sink(flags);
  Parser<T, Processors<Ps...>>::write(sink, value,
                                      parsing::Parent<Writer>::Root{});
  return std::move(sink).finish();
}

template <class... Ps>
std::ostream& write(const auto& value, std::ostream& stream,
                    yyjson_write_flag flags = 0) {
  const auto bytes = write<Ps...>(value, flags);
  return stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

template <class... Ps>
void write_into(const auto& value, std::string& out,
                yyjson_write_flag flags = 0) {
  out = write<Ps...>(value, flags);
}
}  // namespace rfl::json
#endif
