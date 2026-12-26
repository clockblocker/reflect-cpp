#include <gtest/gtest.h>
#include <msgpack.h>

#include <cstddef>
#include <cstdint>
#include <ios>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/msgpack.hpp>
#include <sstream>
#include <streambuf>
#include <string>
#include <vector>

namespace test_r2_169_write_zero_copy {

struct EmptyRecord {};

struct SmallRecord {
  bool flag = false;
  int64_t signed_val = 0;
  uint64_t unsigned_val = 0;
  double ratio = 0.0;
  std::string label;
  std::optional<std::string> note;
  rfl::Bytestring blob;
  std::vector<int> nums;
  std::map<std::string, int> kv;
};

struct ChunkItem {
  int id = 0;
  std::string key;
  std::vector<int> values;
};

struct LargeRecord {
  std::string text_16k;
  rfl::Bytestring bin_4k;
  std::vector<ChunkItem> items;
};

template <class T, class... Ps>
std::vector<char> reference_sbuffer_write(const T& _obj) {
  using ParentType = rfl::parsing::Parent<rfl::msgpack::Writer>;
  msgpack_sbuffer sbuf;
  msgpack_sbuffer_init(&sbuf);
  msgpack_packer pk;
  msgpack_packer_init(&pk, &sbuf, msgpack_sbuffer_write);
  auto w = rfl::msgpack::Writer(&pk);
  rfl::msgpack::Parser<T, rfl::Processors<Ps...>>::write(
      w, _obj, typename ParentType::Root{});
  std::vector<char> out(sbuf.data, sbuf.data + sbuf.size);
  msgpack_sbuffer_destroy(&sbuf);
  return out;
}

template <class T>
void expect_exact_parity(const T& _obj) {
  const auto expected = reference_sbuffer_write(_obj);
  const auto actual = rfl::msgpack::write(_obj);
  EXPECT_EQ(actual, expected);

  std::ostringstream oss(std::ios::binary);
  rfl::msgpack::write(_obj, oss);
  const std::string streamed_str = oss.str();
  const std::vector<char> streamed(streamed_str.begin(), streamed_str.end());
  EXPECT_EQ(streamed, expected);
}

struct FailingStreamBuf : std::streambuf {
  int_type overflow(int_type) override { return traits_type::eof(); }
  std::streamsize xsputn(const char*, std::streamsize) override { return 0; }
};

TEST(msgpack, r2_169_empty_payloads_byte_parity) {
  expect_exact_parity(EmptyRecord{});
  expect_exact_parity(std::vector<int>{});
  expect_exact_parity(std::optional<int>{});
  expect_exact_parity(std::string{});
}

TEST(msgpack, r2_169_small_payload_byte_parity_and_roundtrip) {
  SmallRecord rec{
      .flag = true,
      .signed_val = -1234567890123LL,
      .unsigned_val = 18446744073709551615ULL,
      .ratio = 3.141592653589793,
      .label = "hello-msgpack",
      .note = std::string("optional-text"),
      .blob = {std::byte{0x00}, std::byte{0x7f}, std::byte{0xff}},
      .nums = {1, -2, 300, -40000},
      .kv = {{"alpha", 1}, {"beta", 2}},
  };
  expect_exact_parity(rec);

  const auto bytes = rfl::msgpack::write(rec);
  const auto parsed = rfl::msgpack::read<SmallRecord>(bytes);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->flag, rec.flag);
  EXPECT_EQ(parsed->signed_val, rec.signed_val);
  EXPECT_EQ(parsed->unsigned_val, rec.unsigned_val);
  EXPECT_DOUBLE_EQ(parsed->ratio, rec.ratio);
  EXPECT_EQ(parsed->label, rec.label);
  EXPECT_EQ(parsed->note, rec.note);
  EXPECT_EQ(parsed->blob, rec.blob);
  EXPECT_EQ(parsed->nums, rec.nums);
  EXPECT_EQ(parsed->kv, rec.kv);
}

TEST(msgpack, r2_169_16kib_payload_byte_parity_and_roundtrip) {
  LargeRecord rec;
  rec.text_16k.resize(16384U);
  for (size_t i = 0; i < rec.text_16k.size(); ++i) {
    rec.text_16k[i] = static_cast<char>('a' + (i % 26U));
  }
  rec.bin_4k.resize(4096U);
  for (size_t i = 0; i < rec.bin_4k.size(); ++i) {
    rec.bin_4k[i] = static_cast<std::byte>(i & 0xFFU);
  }
  rec.items.reserve(256U);
  for (int i = 0; i < 256; ++i) {
    rec.items.push_back(ChunkItem{
        .id = i,
        .key = "item_" + std::to_string(i),
        .values = {i, i * 2, -i},
    });
  }

  expect_exact_parity(rec);

  const auto bytes = rfl::msgpack::write(rec);
  ASSERT_GT(bytes.size(), 20480U);
  const auto parsed = rfl::msgpack::read<LargeRecord>(bytes);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->text_16k, rec.text_16k);
  EXPECT_EQ(parsed->bin_4k, rec.bin_4k);
  ASSERT_EQ(parsed->items.size(), rec.items.size());
  EXPECT_EQ(parsed->items.front().key, "item_0");
  EXPECT_EQ(parsed->items.back().key, "item_255");
  EXPECT_EQ(parsed->items.back().values, rec.items.back().values);
}

TEST(msgpack, r2_169_ostream_failure_semantics) {
  SmallRecord rec;
  rec.label = "stream-check";

  // Stream with failbit set (exceptions disabled) must not throw runtime_error.
  std::ostringstream failed_oss(std::ios::binary);
  failed_oss.setstate(std::ios::failbit);
  EXPECT_NO_THROW(rfl::msgpack::write(rec, failed_oss));
  EXPECT_TRUE(failed_oss.fail());

#if RFL_HAS_EXCEPTIONS
  // Stream with exceptions enabled propagates ios_base::failure on write error.
  FailingStreamBuf bad_buf;
  std::ostream bad_stream(&bad_buf);
  bad_stream.exceptions(std::ios::badbit | std::ios::failbit);
  EXPECT_THROW(rfl::msgpack::write(rec, bad_stream), std::ios_base::failure);
#endif
}

}  // namespace test_r2_169_write_zero_copy
