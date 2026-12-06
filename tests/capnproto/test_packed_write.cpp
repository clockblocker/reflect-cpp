#include <capnp/message.h>
#include <capnp/serialize-packed.h>
#include <gtest/gtest.h>
#include <kj/io.h>

#include <cstdint>
#include <optional>
#include <rfl.hpp>
#include <rfl/capnproto.hpp>
#include <sstream>
#include <string>
#include <vector>

namespace test_packed_write {

struct SmallRecord {
  int id;
  double score;
  std::string label;
  std::optional<std::string> note;

  bool operator==(const SmallRecord&) const = default;
};

struct EmptyRecord {};

struct ZeroHeavyRecord {
  int a = 0;
  std::int64_t b = 0;
  double c = 0.0;
  std::string empty_text;
  std::vector<std::uint64_t> zeros;

  bool operator==(const ZeroHeavyRecord&) const = default;
};

struct LargePayload {
  std::string title;
  std::vector<std::uint64_t> values;
  std::vector<std::string> tags;

  bool operator==(const LargePayload&) const = default;
};

template <class T>
std::pair<std::vector<char>, std::size_t> write_reference_packed(
    const T& _obj, const rfl::capnproto::Schema<T>& _schema) {
  capnp::MallocMessageBuilder builder;
  rfl::internal::capnproto::populate_message(_obj, _schema, &builder);
  const auto segment_count = builder.getSegmentsForOutput().size();
  kj::VectorOutputStream output_stream;
  capnp::writePackedMessage(output_stream, builder);
  const auto arr = output_stream.getArray();
  return {std::vector<char>(rfl::internal::ptr_cast<const char*>(arr.begin()),
                            rfl::internal::ptr_cast<const char*>(arr.end())),
          segment_count};
}

TEST(capnproto, packed_write_small_struct_and_ostream) {
  const auto schema = rfl::capnproto::to_schema<SmallRecord>();
  const SmallRecord record{
      .id = 42, .score = 3.25, .label = "widget", .note = "packed"};

  const auto actual = rfl::capnproto::write(record, schema);
  const auto [expected, segment_count] = write_reference_packed(record, schema);
  EXPECT_GE(segment_count, 1u);
  EXPECT_EQ(actual, expected);
  EXPECT_EQ(rfl::capnproto::write(record), expected);

  const auto round_tripped = rfl::capnproto::read<SmallRecord>(actual, schema);
  ASSERT_TRUE(round_tripped) << round_tripped.error().what();
  EXPECT_EQ(round_tripped.value(), record);

  std::ostringstream oss_default;
  rfl::capnproto::write(record, oss_default);
  const auto oss_default_str = oss_default.str();
  EXPECT_EQ(std::vector<char>(oss_default_str.begin(), oss_default_str.end()),
            expected);

  std::ostringstream oss_schema;
  rfl::capnproto::write(record, schema, oss_schema);
  const auto oss_schema_str = oss_schema.str();
  EXPECT_EQ(std::vector<char>(oss_schema_str.begin(), oss_schema_str.end()),
            expected);

  std::istringstream iss(oss_schema_str);
  const auto from_stream = rfl::capnproto::read<SmallRecord>(iss, schema);
  ASSERT_TRUE(from_stream) << from_stream.error().what();
  EXPECT_EQ(from_stream.value(), record);
}

TEST(capnproto, packed_write_empty_and_zero_heavy) {
  const auto empty_schema = rfl::capnproto::to_schema<EmptyRecord>();
  const EmptyRecord empty{};
  const auto empty_actual = rfl::capnproto::write(empty, empty_schema);
  const auto [empty_expected, empty_segments] =
      write_reference_packed(empty, empty_schema);
  EXPECT_GE(empty_segments, 1u);
  EXPECT_EQ(empty_actual, empty_expected);
  EXPECT_TRUE(rfl::capnproto::read<EmptyRecord>(empty_actual, empty_schema));

  const auto zero_schema = rfl::capnproto::to_schema<ZeroHeavyRecord>();
  const ZeroHeavyRecord zero_heavy{.zeros = std::vector<std::uint64_t>(4096, 0)};
  const auto zero_actual = rfl::capnproto::write(zero_heavy, zero_schema);
  const auto [zero_expected, zero_segments] =
      write_reference_packed(zero_heavy, zero_schema);
  EXPECT_GE(zero_segments, 1u);
  EXPECT_EQ(zero_actual, zero_expected);

  const auto round_tripped =
      rfl::capnproto::read<ZeroHeavyRecord>(zero_actual, zero_schema);
  ASSERT_TRUE(round_tripped) << round_tripped.error().what();
  EXPECT_EQ(round_tripped.value(), zero_heavy);
}

TEST(capnproto, packed_write_large_multi_segment_payload) {
  const auto schema = rfl::capnproto::to_schema<LargePayload>();
  LargePayload payload;
  payload.title = "multi-segment-dense-payload";
  payload.values.resize(20000);
  for (std::size_t i = 0; i < payload.values.size(); ++i) {
    // Keep every byte non-zero so packed output exceeds the initial 75%
    // unpacked hint, forcing VectorCharOutputStream buffer growth.
    const auto v = static_cast<std::uint64_t>(i + 1) * 0x01030507090B0D0FULL;
    payload.values[i] = v | 0x0101010101010101ULL;
  }
  payload.tags.reserve(256);
  for (int i = 0; i < 256; ++i) {
    payload.tags.push_back("tag-" + std::to_string(i) + "-abcdefghijklmnopqrstuvwxyz");
  }

  const auto actual = rfl::capnproto::write(payload, schema);
  const auto [expected, segment_count] = write_reference_packed(payload, schema);
  EXPECT_GT(segment_count, 1u);
  EXPECT_GT(actual.size(), 65536u);
  EXPECT_EQ(actual, expected);

  const auto round_tripped = rfl::capnproto::read<LargePayload>(actual, schema);
  ASSERT_TRUE(round_tripped) << round_tripped.error().what();
  EXPECT_EQ(round_tripped.value(), payload);

  std::ostringstream oss;
  rfl::capnproto::write(payload, schema, oss);
  const auto streamed = oss.str();
  EXPECT_EQ(std::vector<char>(streamed.begin(), streamed.end()), expected);
}

}  // namespace test_packed_write
