#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <ios>
#include <ostream>
#include <rfl.hpp>
#include <rfl/internal/exceptions.hpp>
#include <rfl/ubjson.hpp>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <vector>

namespace test_ubjson_ostream_error {

namespace {

struct Payload {
  int id = 0;
  std::string text;
  std::vector<int> values;
};

/// Streambuf that always fails writes and tracks write attempts and syncs.
class FailingWriteBuf : public std::streambuf {
 public:
  int write_calls = 0;
  int sync_calls = 0;

 protected:
  int_type overflow(int_type) override {
    ++write_calls;
    return traits_type::eof();
  }
  std::streamsize xsputn(const char*, std::streamsize) override {
    ++write_calls;
    return 0;
  }
  int sync() override {
    ++sync_calls;
    return -1;
  }
};

/// Streambuf that records all bytes written and counts explicit sync() flushes.
class RecordingWriteBuf : public std::streambuf {
 public:
  std::string data;
  int sync_calls = 0;

 protected:
  int_type overflow(int_type _ch) override {
    if (_ch != traits_type::eof()) {
      data.push_back(static_cast<char>(_ch));
    }
    return _ch;
  }

  std::streamsize xsputn(const char* _s, std::streamsize _n) override {
    if (_n > 0) {
      data.append(_s, static_cast<std::size_t>(_n));
    }
    return _n;
  }

  int sync() override {
    ++sync_calls;
    return 0;
  }
};

#if RFL_HAS_EXCEPTIONS
struct ThrowingLeaf {
  using ReflectionType = int;
  int reflection() const {
    throw std::runtime_error("simulated ubjson reflection failure");
  }
};

struct ThrowingPayload {
  std::string large_prefix;
  ThrowingLeaf fail_here;
};
#endif

}  // namespace

TEST(ubjson, ostream_roundtrip_small_and_large_no_spurious_flush) {
  for (const std::size_t text_len : {std::size_t{12U}, std::size_t{32768U}}) {
    const Payload obj{
        .id = static_cast<int>(text_len),
        .text = std::string(text_len, 'u'),
        .values = {1, -2, 300, -40000},
    };
    const auto expected_bytes = rfl::ubjson::write(obj);

    RecordingWriteBuf rec_buf;
    std::ostream out(&rec_buf);
    rfl::ubjson::write(obj, out);
    EXPECT_TRUE(out.good());
    EXPECT_EQ(rec_buf.sync_calls, 0);

    const std::vector<char> actual_bytes(rec_buf.data.begin(),
                                         rec_buf.data.end());
    EXPECT_EQ(actual_bytes, expected_bytes);

    std::istringstream in(rec_buf.data, std::ios::binary);
    const auto parsed = rfl::ubjson::read<Payload>(in);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(parsed->id, obj.id);
    EXPECT_EQ(parsed->text, obj.text);
    EXPECT_EQ(parsed->values, obj.values);
  }
}

TEST(ubjson, ostream_failure_semantics_no_terminate_no_partial_bytes) {
  const Payload small_obj{.id = 1, .text = "hello", .values = {1, 2, 3}};
  const Payload large_obj{
      .id = 2, .text = std::string(32768U, 'y'), .values = {4, 5, 6}};

  // Exceptions disabled: sets fail/bad state without throwing.
  {
    FailingWriteBuf bad_buf;
    std::ostream bad_stream(&bad_buf);
    EXPECT_NO_THROW(rfl::ubjson::write(large_obj, bad_stream));
    EXPECT_TRUE(bad_stream.fail());
    EXPECT_EQ(bad_buf.write_calls, 1);
    EXPECT_EQ(bad_buf.sync_calls, 0);
  }

#if RFL_HAS_EXCEPTIONS
  // Exceptions enabled (small & >16 KiB payloads): throws ios_base::failure
  // cleanly (must NEVER std::terminate() via ~binary_stream_sink()).
  for (const auto* obj_ptr : {&small_obj, &large_obj}) {
    FailingWriteBuf bad_buf;
    std::ostream bad_stream(&bad_buf);
    bad_stream.exceptions(std::ios::badbit | std::ios::failbit);
    EXPECT_THROW(rfl::ubjson::write(*obj_ptr, bad_stream),
                 std::ios_base::failure);
    EXPECT_EQ(bad_buf.write_calls, 1);
    EXPECT_EQ(bad_buf.sync_calls, 0);
  }

  // Strong exception guarantee: mid-serialization exception writes ZERO partial
  // bytes to the stream and leaves the stream state intact.
  {
    ThrowingPayload obj{.large_prefix = std::string(32768U, 'w'),
                        .fail_here = {}};
    RecordingWriteBuf rec_buf;
    std::ostream out(&rec_buf);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    EXPECT_THROW(rfl::ubjson::write(obj, out), std::runtime_error);
    EXPECT_TRUE(rec_buf.data.empty());
    EXPECT_EQ(rec_buf.sync_calls, 0);
    EXPECT_TRUE(out.good());
  }
#endif
}

}  // namespace test_ubjson_ostream_error
