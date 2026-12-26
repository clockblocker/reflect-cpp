#ifndef RFL_JSON_READ_HPP_
#define RFL_JSON_READ_HPP_

#include <istream>
#include <string>
#include <string_view>
#include <utility>

#include "../Processors.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/wrap_in_rfl_array_t.hpp"
#include "../io/read_stream.hpp"
#include "Flags.hpp"
#include "Parser.hpp"

namespace rfl::json {

/// Validate grammar before running any user code. The byte view and container
/// checkpoints are borrowed only during this call.
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    std::string_view bytes, ReadFlags flags = read_default) {
  using P = Processors<Ps...>;
  detail::BoundaryBuf bounds;
  detail::Token root;
  detail::ScanErrorInfo err;
  if (!detail::scan_fast(bytes, bounds, flags, root, err,
                         rfl::internal::max_depth_v<P>)) [[unlikely]] {
    return error(detail::make_scan_error(bytes, err));
  }
  return parsing::read_root<Parser<T, P>, P>(Reader{}, root);
}

template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    std::istream& stream, ReadFlags flags = read_default) {
  return io::internal::read_stream<std::string>(
             stream, "Could not read JSON from stream")
      .and_then([flags](const std::string& bytes) {
        return read<T, Ps...>(bytes, flags);
      });
}

}  // namespace rfl::json
#endif
