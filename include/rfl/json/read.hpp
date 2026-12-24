#ifndef RFL_JSON_READ_HPP_
#define RFL_JSON_READ_HPP_

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "../thirdparty/yyjson.h"
#endif

#include <istream>
#include <iterator>
#include <string_view>

#include "../Processors.hpp"
#include "../internal/wrap_in_rfl_array_t.hpp"
#include "Parser.hpp"

namespace rfl::json {

/// Validate grammar before running any user code. The byte view and container
/// checkpoints are borrowed only during this call.
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(std::string_view bytes,
                                                   yyjson_read_flag flags = 0) {
  if (flags != 0) return error("Unsupported direct JSON read flags.");
  std::vector<detail::Boundary> bounds;
  auto root = detail::scan(bytes, bounds);
  if (!root) return error(std::move(root).error());
  using P = Processors<Ps...>;
  return parsing::read_root<Parser<T, P>, P>(Reader{}, *root);
}

template <class T, class... Ps>
auto read(std::istream& stream, yyjson_read_flag flags = 0) {
  return read<T, Ps...>(std::string(std::istreambuf_iterator<char>(stream),
                                    std::istreambuf_iterator<char>()),
                        flags);
}

}  // namespace rfl::json
#endif
