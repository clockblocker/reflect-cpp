#ifndef RFL_JSON_WRITE_HPP_
#define RFL_JSON_WRITE_HPP_

#include <ostream>
#include <string>
#include <type_traits>
#include <utility>

#include "../Processors.hpp"
#include "Flags.hpp"
#include "Parser.hpp"

namespace rfl::json {

template <class... Ps>
std::string write(const auto& value, WriteFlags flags = write_default) {
  using T = std::remove_cvref_t<decltype(value)>;
  Writer sink(flags);
  Parser<T, Processors<Ps...>>::write(sink, value,
                                      parsing::Parent<Writer>::Root{});
  return std::move(sink).finish();
}

template <class... Ps>
std::ostream& write(const auto& value, std::ostream& stream,
                    WriteFlags flags = write_default) {
  using T = std::remove_cvref_t<decltype(value)>;
  Writer sink(flags);
  Parser<T, Processors<Ps...>>::write(sink, value,
                                      parsing::Parent<Writer>::Root{});
  std::move(sink).finish_stream(stream);
  return stream;
}

template <class... Ps>
void write_into(const auto& value, std::string& out,
                WriteFlags flags = write_default) {
  using T = std::remove_cvref_t<decltype(value)>;
  Writer sink(flags);
  Parser<T, Processors<Ps...>>::write(sink, value,
                                      parsing::Parent<Writer>::Root{});
  std::move(sink).finish_into(out);
}

}  // namespace rfl::json
#endif
