#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <ios>
#include <istream>
#include <ostream>
#include <rfl/internal/exceptions.hpp>
#include <rfl/io/read_stream.hpp>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <vector>

namespace test_r3_172_read_stream {

namespace {

class PartialChunkBuf : public std::streambuf {
 public:
  PartialChunkBuf(std::string data, std::size_t max_chunk)
      : data_(std::move(data)), max_chunk_(max_chunk) {}

 protected:
  std::streamsize xsgetn(char* dst, std::streamsize count) override {
    if (pos_ >= data_.size() || count <= 0) return 0;
    const std::size_t take =
        (std::min)({max_chunk_, data_.size() - pos_,
                    static_cast<std::size_t>(count)});
    std::copy_n(data_.data() + pos_, take, dst);
    pos_ += take;
    return static_cast<std::streamsize>(take);
  }

 private:
  std::string data_;
  std::size_t max_chunk_;
  std::size_t pos_ = 0;
};

class TruncatingStateBuf : public std::streambuf {
 public:
  TruncatingStateBuf(std::istream* owner, std::ios_base::iostate state)
      : owner_(owner), state_(state) {}

 protected:
  std::streamsize xsgetn(char* dst, std::streamsize count) override {
    if (emitted_ || count <= 0) return 0;
    emitted_ = true;
    dst[0] = 'x';
    owner_->setstate(state_);
    return 1;
  }

 private:
  std::istream* owner_;
  std::ios_base::iostate state_;
  bool emitted_ = false;
};

class FlushTrackingBuf : public std::streambuf {
 public:
  int sync_calls = 0;

 protected:
  int sync() override {
    ++sync_calls;
    return 0;
  }
  int_type overflow(int_type ch) override { return ch; }
};

#if RFL_HAS_EXCEPTIONS
class ThrowingBuf : public std::streambuf {
 protected:
  std::streamsize xsgetn(char*, std::streamsize) override {
    throw std::runtime_error("simulated streambuf failure");
  }
};
#endif

}  // namespace

TEST(r3_172_read_stream, empty_partial_multichunk_and_embedded_nuls) {
  // 1. Empty stream -> empty container (not an I/O error).
  {
    std::istringstream empty_str("");
    auto s = rfl::io::internal::read_stream<std::string>(empty_str);
    ASSERT_TRUE(s);
    EXPECT_TRUE(s->empty());

    std::istringstream empty_vec("");
    auto v = rfl::io::internal::read_stream<std::vector<char>>(empty_vec);
    ASSERT_TRUE(v);
    EXPECT_TRUE(v->empty());
  }

  // 2. Partial-chunk streambuf (3 bytes at a time, < 4096) does not truncate.
  {
    std::string payload;
    payload.reserve(10000U);
    for (std::size_t i = 0; i < 10000U; ++i) {
      payload.push_back(static_cast<char>(i & 0xFFU));
    }
    PartialChunkBuf buf(payload, 3U);
    std::istream in(&buf);
    auto v = rfl::io::internal::read_stream<std::vector<char>>(in);
    ASSERT_TRUE(v);
    ASSERT_EQ(v->size(), payload.size());
    EXPECT_TRUE(std::equal(v->begin(), v->end(), payload.begin()));
  }

  // 3. Large multi-chunk (> 16 KiB) with embedded NUL bytes into string & vec.
  {
    std::string bin(20000U, '\0');
    bin[0] = 'A';
    bin[4095] = 'B';
    bin[4096] = '\0';
    bin[8192] = 'C';
    bin[19999] = 'Z';

    std::istringstream s1(bin);
    auto out_s = rfl::io::internal::read_stream<std::string>(s1);
    ASSERT_TRUE(out_s);
    EXPECT_EQ(*out_s, bin);

    std::istringstream s2(bin);
    auto out_v = rfl::io::internal::read_stream<std::vector<char>>(s2);
    ASSERT_TRUE(out_v);
    ASSERT_EQ(out_v->size(), bin.size());
    EXPECT_TRUE(std::equal(out_v->begin(), out_v->end(), bin.begin()));
  }

  // 4. Mid-stream read preserves unread suffix only.
  {
    std::istringstream in("HDR:payload");
    char hdr[4]{};
    in.read(hdr, 4);
    auto out = rfl::io::internal::read_stream<std::string>(in);
    ASSERT_TRUE(out);
    EXPECT_EQ(*out, "payload");
  }
}

TEST(r3_172_read_stream, sentry_flush_failbit_badbit_null_and_exceptions) {
  // 1. Sentry flushes tied ostream.
  {
    FlushTrackingBuf flush_buf;
    std::ostream tied_out(&flush_buf);
    std::istringstream in("data");
    in.tie(&tied_out);
    tied_out << "pending";
    auto out = rfl::io::internal::read_stream<std::string>(in);
    ASSERT_TRUE(out);
    EXPECT_EQ(*out, "data");
    EXPECT_GE(flush_buf.sync_calls, 1);
  }

  // 2. Null streambuf sets badbit and returns error.
  {
    std::istream null_stream(nullptr);
    auto out = rfl::io::internal::read_stream<std::vector<char>>(null_stream);
    EXPECT_FALSE(out);
    EXPECT_TRUE(null_stream.bad());
  }

  // 3. Pre-failed stream (failbit / badbit / eofbit) returns error cleanly.
  for (const auto state :
       {std::ios_base::failbit, std::ios_base::badbit, std::ios_base::eofbit}) {
    std::istringstream in("hello");
    in.setstate(state);
    auto out = rfl::io::internal::read_stream<std::string>(in);
    EXPECT_FALSE(out);
  }

  // 4. Mid-stream badbit and failbit return error instead of partial payload.
  for (const auto state : {std::ios_base::badbit, std::ios_base::failbit}) {
    std::istream st(nullptr);
    TruncatingStateBuf buf(&st, state);
    st.rdbuf(&buf);
    st.clear();
    auto out = rfl::io::internal::read_stream<std::vector<char>>(st);
    EXPECT_FALSE(out);
    EXPECT_NE(st.rdstate() & state, 0);
  }

#if RFL_HAS_EXCEPTIONS
  // 5. Throwing streambuf + stream.exceptions(badbit | failbit) does not leak.
  {
    ThrowingBuf buf;
    std::istream st(&buf);
    st.exceptions(std::ios_base::badbit | std::ios_base::failbit);
    EXPECT_NO_THROW({
      auto out = rfl::io::internal::read_stream<std::string>(st);
      EXPECT_FALSE(out);
      EXPECT_TRUE(st.bad());
    });
  }
#endif
}

}  // namespace test_r3_172_read_stream
