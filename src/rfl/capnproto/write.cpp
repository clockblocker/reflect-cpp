#include "rfl/capnproto/write.hpp"

#include <capnp/message.h>
#include <capnp/serialize-packed.h>
#include <kj/array.h>
#include <kj/io.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <functional>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include "rfl/internal/ptr_cast.hpp"

namespace rfl::internal::capnproto {

namespace {

constexpr std::size_t kDefaultBufferSize = 4096;
constexpr std::size_t kMinHintSize = 256;

/// Writes packed Cap'n Proto bytes directly into a std::vector<char>, avoiding
/// the intermediate kj::VectorOutputStream allocation and final copy.
class VectorCharOutputStream final : public kj::BufferedOutputStream {
 public:
  explicit VectorCharOutputStream(
      const std::size_t _initial_capacity = kDefaultBufferSize) {
    buf_.resize(_initial_capacity > 0 ? _initial_capacity : kDefaultBufferSize);
  }

  VectorCharOutputStream(const VectorCharOutputStream&) = delete;
  VectorCharOutputStream& operator=(const VectorCharOutputStream&) = delete;
  VectorCharOutputStream(VectorCharOutputStream&&) = delete;
  VectorCharOutputStream& operator=(VectorCharOutputStream&&) = delete;

  using kj::OutputStream::write;

  kj::ArrayPtr<kj::byte> getWriteBuffer() override {
    if (pos_ == buf_.size()) {
      constexpr std::size_t kMaxSize = (std::numeric_limits<std::size_t>::max)();
      const std::size_t min_size =
          buf_.size() > kMaxSize - kDefaultBufferSize
              ? kMaxSize
              : buf_.size() + kDefaultBufferSize;
      grow(min_size);
    }
    return kj::arrayPtr(
        rfl::internal::ptr_cast<kj::byte*>(buf_.data() + pos_),
        buf_.size() - pos_);
  }

  void write(const void* _data, const std::size_t _size) override {
    if (_size == 0) {
      return;
    }

    const auto* src = static_cast<const char*>(_data);
    const auto* begin = buf_.data();
    const auto* end = begin + buf_.size();

    if (pos_ < buf_.size() && src == begin + pos_) {
      if (_size > buf_.size() - pos_) {
        throw std::out_of_range(
            "Cap'n Proto write exceeds available write buffer.");
      }
      pos_ += _size;
      return;
    }

    const bool aliases_buf =
        !std::less<const char*>{}(src, begin) &&
        std::less<const char*>{}(src, end);
    const std::size_t alias_offset =
        aliases_buf ? static_cast<std::size_t>(src - begin) : 0;

    if (_size > buf_.size() - pos_) {
      if (_size > (std::numeric_limits<std::size_t>::max)() - pos_) {
        throw std::length_error("Cap'n Proto output buffer size overflow.");
      }
      grow(pos_ + _size);
    }

    if (aliases_buf) {
      std::memmove(buf_.data() + pos_, buf_.data() + alias_offset, _size);
    } else {
      std::memcpy(buf_.data() + pos_, _data, _size);
    }
    pos_ += _size;
  }

  std::vector<char> take() && {
    buf_.resize(pos_);
    return std::move(buf_);
  }

 private:
  void grow(const std::size_t _min_size) {
    constexpr std::size_t kMaxSize = (std::numeric_limits<std::size_t>::max)();
    std::size_t new_cap = buf_.empty() ? kDefaultBufferSize : buf_.size();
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
  std::size_t pos_ = 0;
};

}  // namespace

std::vector<char> write_packed_to_vector(
    capnp::MessageBuilder& _message_builder) {
  const auto segments = _message_builder.getSegmentsForOutput();
  constexpr std::size_t kMaxWords =
      ((std::numeric_limits<std::size_t>::max)() - 64) / sizeof(capnp::word);
  std::size_t total_words = 0;
  for (const auto& seg : segments) {
    total_words += seg.size();
  }
  const std::size_t unpacked_bytes =
      total_words > kMaxWords ? (std::numeric_limits<std::size_t>::max)() - 64
                              : total_words * sizeof(capnp::word);
  const std::size_t hint = std::max<std::size_t>(
      kMinHintSize, unpacked_bytes - unpacked_bytes / 4 + 64);
  VectorCharOutputStream out(hint);
  capnp::writePackedMessage(out, segments);
  return std::move(out).take();
}

}  // namespace rfl::internal::capnproto
