#ifndef RFL_INTERNAL_VECTOR_OUTPUT_STREAM_BUF_HPP_
#define RFL_INTERNAL_VECTOR_OUTPUT_STREAM_BUF_HPP_

#include <cstddef>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <streambuf>
#include <utility>
#include <vector>

#include "exceptions.hpp"

namespace rfl::internal {

/// A lightweight std::streambuf that writes directly into a single
/// std::vector<char>, eliminating intermediate stringstream and std::string
/// copies when serializing archive-based formats to byte buffers.
class VectorOutputStreamBuf final : public std::streambuf {
 public:
  explicit VectorOutputStreamBuf(const std::size_t _initial_capacity = 256) {
    if (_initial_capacity > 0) {
      buf_.resize(_initial_capacity);
      setp(buf_.data(), buf_.data() + buf_.size());
    }
  }

  VectorOutputStreamBuf(const VectorOutputStreamBuf&) = delete;
  VectorOutputStreamBuf& operator=(const VectorOutputStreamBuf&) = delete;

  std::vector<char> take() && {
    const std::size_t total =
        written_ + static_cast<std::size_t>(pptr() - pbase());
    buf_.resize(total);
    written_ = 0;
    setp(nullptr, nullptr);
    return std::move(buf_);
  }

 protected:
  int_type overflow(const int_type _ch) override {
    if (traits_type::eq_int_type(_ch, traits_type::eof())) {
      return traits_type::not_eof(_ch);
    }
    flush_put_area();
    grow(written_ + 1);
    buf_[written_] = traits_type::to_char_type(_ch);
    ++written_;
    setp(buf_.data() + written_, buf_.data() + buf_.size());
    return _ch;
  }

  std::streamsize xsputn(const char* _s,
                         const std::streamsize _count) override {
    if (_count <= 0) {
      return 0;
    }
    if constexpr (sizeof(std::streamsize) > sizeof(std::size_t)) {
      if (_count >
          static_cast<std::streamsize>(std::numeric_limits<std::size_t>::max())) {
        RFL_THROW_OR_ABORT(std::length_error("VectorOutputStreamBuf overflow"));
      }
    }
    const auto n = static_cast<std::size_t>(_count);
    const auto avail = static_cast<std::size_t>(epptr() - pptr());
    if (n <= avail) {
      std::memcpy(pptr(), _s, n);
      if (n <= static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        pbump(static_cast<int>(n));
      } else {
        written_ += static_cast<std::size_t>(pptr() - pbase()) + n;
        setp(buf_.data() + written_, buf_.data() + buf_.size());
      }
      return _count;
    }
    flush_put_area();
    if (n > std::numeric_limits<std::size_t>::max() - written_) {
      RFL_THROW_OR_ABORT(std::length_error("VectorOutputStreamBuf overflow"));
    }
    grow(written_ + n);
    std::memcpy(buf_.data() + written_, _s, n);
    written_ += n;
    setp(buf_.data() + written_, buf_.data() + buf_.size());
    return _count;
  }

 private:
  void flush_put_area() noexcept {
    written_ += static_cast<std::size_t>(pptr() - pbase());
    setp(nullptr, nullptr);
  }

  void grow(const std::size_t _min_size) {
    constexpr std::size_t kMaxSize = std::numeric_limits<std::size_t>::max();
    std::size_t new_cap = buf_.empty() ? std::size_t{256} : buf_.size();
    while (new_cap < _min_size) {
      if (new_cap > kMaxSize / 2) {
        new_cap = _min_size;
        break;
      }
      new_cap *= 2;
    }
    buf_.resize(new_cap);
  }

  std::vector<char> buf_;
  std::size_t written_ = 0;
};

}  // namespace rfl::internal

#endif
