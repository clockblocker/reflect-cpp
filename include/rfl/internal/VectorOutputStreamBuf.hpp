#ifndef RFL_INTERNAL_VECTOR_OUTPUT_STREAM_BUF_HPP_
#define RFL_INTERNAL_VECTOR_OUTPUT_STREAM_BUF_HPP_

#include <cstddef>
#include <stdexcept>
#include <streambuf>
#include <utility>
#include <vector>

namespace rfl::internal {

/// A lightweight std::streambuf that appends directly into a single
/// std::vector<char>, eliminating intermediate stringstream and std::string
/// copies when serializing archive-based formats to byte buffers.
class VectorOutputStreamBuf final : public std::streambuf {
 public:
  explicit VectorOutputStreamBuf(const std::size_t _initial_capacity = 256) {
    if (_initial_capacity > 0) {
      buf_.reserve(_initial_capacity);
    }
  }

  VectorOutputStreamBuf(const VectorOutputStreamBuf&) = delete;
  VectorOutputStreamBuf& operator=(const VectorOutputStreamBuf&) = delete;

  std::vector<char> take() && noexcept { return std::move(buf_); }

 protected:
  int_type overflow(const int_type _ch) override {
    if (traits_type::eq_int_type(_ch, traits_type::eof())) {
      return traits_type::not_eof(_ch);
    }
    if (buf_.size() >= buf_.max_size()) {
      return traits_type::eof();
    }
    buf_.push_back(traits_type::to_char_type(_ch));
    return _ch;
  }

  std::streamsize xsputn(const char* _s,
                         const std::streamsize _count) override {
    if (_count <= 0) {
      return 0;
    }
    const auto max_sz = buf_.max_size();
    if constexpr (sizeof(std::streamsize) > sizeof(std::size_t)) {
      if (_count > static_cast<std::streamsize>(max_sz)) {
        throw std::length_error("VectorOutputStreamBuf overflow");
      }
    }
    const auto n = static_cast<std::size_t>(_count);
    if (n > max_sz - buf_.size()) {
      throw std::length_error("VectorOutputStreamBuf overflow");
    }
    buf_.insert(buf_.end(), _s, _s + n);
    return _count;
  }

 private:
  std::vector<char> buf_;
};

}  // namespace rfl::internal

#endif
