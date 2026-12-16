// Include save.hpp BEFORE read.hpp and Writer.hpp to catch namespace shadowing
// regressions (W3C-6: stream_io.hpp opening rfl::json::internal).
#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <rfl.hpp>
#include <rfl/json/Writer.hpp>
#include <rfl/json/internal/stream_io.hpp>
#include <rfl/json/load.hpp>
#include <rfl/json/read.hpp>
#include <rfl/json/save.hpp>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <string_view>

namespace test_json_stream_io {

namespace {

struct CountingBuf : std::streambuf {
  int sync_count = 0;
  int sync() override {
    ++sync_count;
    return 0;
  }
};

struct TruncatingBadBuf : std::streambuf {
  std::istream* owner = nullptr;
  bool sent_prefix = false;
  std::streamsize xsgetn(char* _s, std::streamsize _n) override {
    if (!sent_prefix && _n > 0) {
      sent_prefix = true;
      _s[0] = '1';
      return 1;
    }
    if (owner) {
      owner->setstate(std::ios_base::badbit);
    }
    return 0;
  }
  int_type underflow() override {
    if (owner) {
      owner->setstate(std::ios_base::badbit);
    }
    return traits_type::eof();
  }
};

struct ThrowingBuf : std::streambuf {
  bool sent_prefix = false;
  std::streamsize xsgetn(char* _s, std::streamsize _n) override {
    if (!sent_prefix && _n > 0) {
      sent_prefix = true;
      _s[0] = '1';
      return 1;
    }
    throw std::runtime_error("streambuf io failure");
  }
  int_type underflow() override {
    throw std::runtime_error("streambuf underflow failure");
  }
};

struct SampleRec {
  int a = 0;
  std::string b;
};

struct NulTagA {
  int v = 0;
};
struct NulTagB {
  std::string s;
};

}  // namespace

TEST(json, read_from_istream_empty_chunks_tie_and_errors) {
  {
    std::istringstream empty_ss("");
    empty_ss.exceptions(std::ios_base::eofbit);
    const std::string out = rfl::json::internal::read_from_istream(empty_ss);
    EXPECT_TRUE(out.empty());
    EXPECT_FALSE(empty_ss.eof());
    EXPECT_FALSE(empty_ss.bad());
  }
  {
    std::istringstream ss(R"({"a":7,"b":"ok"})");
    ss.exceptions(std::ios_base::eofbit);
    const auto r = rfl::json::read<SampleRec>(ss);
    ASSERT_TRUE(r.has_value()) << r.error().what();
    EXPECT_EQ(r->a, 7);
    EXPECT_EQ(r->b, "ok");
  }
  {
    std::string big(40000, 'x');
    big[0] = '"';
    big.back() = '"';
    std::istringstream ss(big);
    const std::string out = rfl::json::internal::read_from_istream(ss);
    EXPECT_EQ(out, big);
    EXPECT_FALSE(ss.bad());
  }
  {
    // Tied ostream must be flushed by istream::sentry before reading.
    CountingBuf cbuf;
    std::ostream tied_out(&cbuf);
    std::istringstream ss(R"({"a":3,"b":"tied"})");
    ss.tie(&tied_out);
    const auto r = rfl::json::read<SampleRec>(ss);
    ASSERT_TRUE(r.has_value()) << r.error().what();
    EXPECT_EQ(r->a, 3);
    EXPECT_GE(cbuf.sync_count, 1);
  }
  {
    std::istringstream failed("abc");
    failed.setstate(std::ios_base::failbit);
    const std::string out = rfl::json::internal::read_from_istream(failed);
    EXPECT_TRUE(out.empty());
  }
  {
    std::istream null_stream(nullptr);
    const auto r = rfl::json::read<int>(null_stream);
    EXPECT_FALSE(r.has_value());
    EXPECT_TRUE(null_stream.bad());
  }
  {
    // Truncated stream setting badbit mid-number must fail, not parse "1".
    TruncatingBadBuf tbuf;
    std::istream ts(&tbuf);
    tbuf.owner = &ts;
    const auto r = rfl::json::read<int>(ts);
    EXPECT_FALSE(r.has_value());
    EXPECT_TRUE(ts.bad());
  }
  {
    // Throwing streambuf must propagate exception (not swallow it) and set
    // badbit even when exceptions(badbit) is enabled.
    ThrowingBuf thbuf;
    std::istream ths(&thbuf);
    EXPECT_THROW((void)rfl::json::read<int>(ths), std::runtime_error);
    EXPECT_TRUE(ths.bad());

    ThrowingBuf thbuf2;
    std::istream ths2(&thbuf2);
    ths2.exceptions(std::ios_base::badbit);
    EXPECT_THROW((void)rfl::json::read<int>(ths2), std::runtime_error);
    EXPECT_TRUE(ths2.bad());
  }
}

TEST(json, write_into_ostream_and_save_load_overloads) {
  const SampleRec rec{123, "hi"};

  std::string buf;
  buf.reserve(512);
  const std::size_t cap_before = buf.capacity();
  std::string& out_ref = rfl::json::write(rec, buf);
  EXPECT_EQ(&out_ref, &buf);
  EXPECT_EQ(buf, R"({"a":123,"b":"hi"})");
  EXPECT_EQ(buf.capacity(), cap_before);
  EXPECT_EQ(rfl::json::write(rec), buf);

  std::ostringstream oss;
  rfl::json::write(rec, oss);
  EXPECT_EQ(oss.str(), buf);

  // Exercise W3C-6 include-order: C-array read + Bytestring write.
  const auto arr = rfl::json::read<int[2]>("[4,5]");
  ASSERT_TRUE(arr.has_value());
  EXPECT_EQ(arr->arr_[0], 4);
  EXPECT_EQ(arr->arr_[1], 5);

  const rfl::Bytestring bs{std::byte{0x41}, std::byte{0x42}};
  EXPECT_EQ(rfl::json::write(bs), R"("QUI=")");

  // 2-arg compact and 3-arg pretty save/load roundtrip.
  const auto tmp_dir = std::filesystem::temp_directory_path();
  const std::string p_compact =
      (tmp_dir / "rfl_stream_io_compact.json").string();
  const std::string p_pretty = (tmp_dir / "rfl_stream_io_pretty.json").string();
  ASSERT_TRUE(rfl::json::save(p_compact, rec).has_value());
  ASSERT_TRUE(rfl::json::save(p_pretty, rec, rfl::json::pretty).has_value());
  const auto loaded_c = rfl::json::load<SampleRec>(p_compact);
  const auto loaded_p = rfl::json::load<SampleRec>(p_pretty);
  std::remove(p_compact.c_str());
  std::remove(p_pretty.c_str());
  ASSERT_TRUE(loaded_c.has_value());
  ASSERT_TRUE(loaded_p.has_value());
  EXPECT_EQ(loaded_c->a, 123);
  EXPECT_EQ(loaded_c->b, "hi");
  EXPECT_EQ(loaded_p->a, 123);
  EXPECT_EQ(loaded_p->b, "hi");
}

TEST(json, reader_nul_key_and_writer_null_string_view_parity) {
  // W2-R5: embedded-NUL discriminator lookup via native JSON DOM.
  using NulUnion = rfl::TaggedUnion<rfl::internal::StringLiteral<4>{"a\0b"},
                                    NulTagA, NulTagB>;
  const NulUnion orig = NulTagA{99};
  const std::string js = rfl::json::write(orig, rfl::json::pretty);
  const auto parsed = rfl::json::read<NulUnion>(js);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  ASSERT_TRUE(rfl::holds_alternative<NulTagA>(parsed->variant()));
  EXPECT_EQ(rfl::get<NulTagA>(parsed->variant()).v, 99);

  // R2: default-constructed string_view{} (data() == nullptr) in Writer DOM.
  rfl::json::Writer w;
  auto root = w.object_as_root(4);
  const std::string_view empty_sv{};
  EXPECT_EQ(empty_sv.data(), nullptr);
  w.add_value_to_object(empty_sv, 1, &root);
  auto sub_arr = w.add_array_to_object(empty_sv, 0, &root);
  w.end_array(&sub_arr);
  auto sub_obj = w.add_object_to_object(empty_sv, 0, &root);
  w.end_object(&sub_obj);
  w.add_null_to_object(empty_sv, &root);
  w.end_object(&root);
  EXPECT_EQ(rfl::json::internal::write_doc_to_string(w.doc(), 0),
            R"({"":1,"":[],"":{},"":null})");
}

}  // namespace test_json_stream_io
