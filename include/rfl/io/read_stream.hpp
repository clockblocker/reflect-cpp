#ifndef RFL_IO_READ_STREAM_HPP_
#define RFL_IO_READ_STREAM_HPP_

#include <cstddef>
#include <exception>
#include <ios>
#include <istream>
#include <streambuf>
#include <string>

#include "../Result.hpp"
#include "../internal/exceptions.hpp"

namespace rfl::io::internal {

/// Reads an entire `std::istream` into `Container` (`std::string` or
/// `std::vector<char>`) using chunked `rdbuf()->sgetn` calls.
/// Preserves `std::istream::sentry(stream, true)` flush/state semantics,
/// partial-chunk reads (`0 < sgetn < chunk`), embedded NUL bytes, and
/// non-throwing `Result` error returns even when `_stream.exceptions()` is set.
template <class Container>
Result<Container> read_stream(
    std::istream& _stream,
    const char* const _err_prefix = "Could not read from stream") {
  const auto set_bad_nothrow = [](std::istream& _s) noexcept {
#if RFL_HAS_EXCEPTIONS
    try {
      _s.setstate(std::ios_base::badbit);
    } catch (...) {
    }
#else
    _s.setstate(std::ios_base::badbit);
#endif
  };
  auto* const rdbuf = _stream.rdbuf();
  if (!rdbuf) {
    set_bad_nothrow(_stream);
    return error(std::string(_err_prefix) + ".");
  }

  Container bytes;
  char buf[4096];
#if RFL_HAS_EXCEPTIONS
  try {
#endif
    // Construct sentry(_stream, true) to flush tied ostreams and validate
    // stream state without skipping whitespace.
    typename std::istream::sentry s(_stream, true);
    if (!s || _stream.fail() || _stream.bad()) {
      return error(std::string(_err_prefix) + ".");
    }
    const std::streamsize avail = rdbuf->in_avail();
    if (avail > 0) {
      constexpr std::streamsize kMaxInitialReserve =
          static_cast<std::streamsize>(64U * 1024U * 1024U);
      const std::size_t clamped = static_cast<std::size_t>(
          avail > kMaxInitialReserve ? kMaxInitialReserve : avail);
      const std::size_t max_sz = bytes.max_size();
      const std::size_t hint = clamped < max_sz ? clamped : max_sz;
      bytes.reserve(hint);
    }
    for (;;) {
      const std::streamsize n =
          rdbuf->sgetn(buf, static_cast<std::streamsize>(sizeof(buf)));
      if (n > 0) {
        const auto count = static_cast<std::size_t>(n);
        if constexpr (requires { bytes.append(buf, count); }) {
          bytes.append(buf, count);
        } else {
          bytes.insert(bytes.end(), buf, buf + count);
        }
      }
      if (_stream.bad() || _stream.fail()) {
        return error(std::string(_err_prefix) + ".");
      }
      if (n <= 0) {
        break;
      }
    }
#if RFL_HAS_EXCEPTIONS
  } catch (const std::exception& e) {
    set_bad_nothrow(_stream);
    return error(std::string(_err_prefix) + ": " + e.what());
  } catch (...) {
    set_bad_nothrow(_stream);
    return error(std::string(_err_prefix) + ".");
  }
#endif

  return bytes;
}

}  // namespace rfl::io::internal

#endif
