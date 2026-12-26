#include <gtest/gtest.h>

#include <cstddef>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/avro.hpp>
#include <string>
#include <variant>
#include <vector>

namespace test_r4_175_avro_writer {

struct InnerRecord {
  int value;
  std::string note;
};

struct AvroWriterPayload {
  rfl::Bytestring blob;
  rfl::Bytestring empty_blob;
  rfl::Vectorstring vec_bytes;
  rfl::Vectorstring empty_vec_bytes;
  std::string very_long_field_name_exceeding_sso_threshold_alpha;
  std::vector<int> numbers;
  std::map<std::string, int> counts;
  std::map<std::string, std::vector<int>> grouped;
  std::map<std::string, InnerRecord> records;
  std::map<std::string, std::optional<int>> opt_map;
  InnerRecord nested;
  std::optional<int> missing_opt;
  std::variant<int, std::string> choice;
};

struct SchemaOrderAB {
  int alpha;
  std::string beta;
};

struct SchemaOrderBA {
  std::string beta;
  int alpha;
};

TEST(r4_175_avro_writer, bytestring_zero_copy_maps_and_long_names) {
  rfl::Bytestring blob(4096U);
  for (std::size_t i = 0U; i < blob.size(); ++i) {
    blob[i] = static_cast<std::byte>((i * 29U + 7U) & 0xffU);
  }
  rfl::Vectorstring vec_bytes(1024U, 'z');

  const std::string long_key(160U, 'k');
  const AvroWriterPayload input{
      .blob = blob,
      .empty_blob = {},
      .vec_bytes = vec_bytes,
      .empty_vec_bytes = {},
      .very_long_field_name_exceeding_sso_threshold_alpha = "ok",
      .numbers = {1, 2, 3, 4},
      .counts = {{"", 0}, {"short", 1}, {long_key, 2}},
      .grouped = {{"g1", {10, 20}}, {long_key, {30}}},
      .records = {{"r1", InnerRecord{7, "inner"}}},
      .opt_map = {{"present", 9}, {"absent", std::nullopt}},
      .nested = InnerRecord{42, "nested"},
      .missing_opt = std::nullopt,
      .choice = std::string("variant_text"),
  };

  const auto bytes = rfl::avro::write(input);
  const auto decoded = rfl::avro::read<AvroWriterPayload>(bytes);
  ASSERT_TRUE(decoded) << decoded.error().what();
  EXPECT_EQ(decoded->blob, input.blob);
  EXPECT_TRUE(decoded->empty_blob.empty());
  EXPECT_EQ(decoded->vec_bytes, input.vec_bytes);
  EXPECT_TRUE(decoded->empty_vec_bytes.empty());
  EXPECT_EQ(decoded->very_long_field_name_exceeding_sso_threshold_alpha, "ok");
  EXPECT_EQ(decoded->numbers, input.numbers);
  EXPECT_EQ(decoded->counts, input.counts);
  EXPECT_EQ(decoded->grouped, input.grouped);
  EXPECT_EQ(decoded->records.at("r1").value, 7);
  EXPECT_EQ(decoded->records.at("r1").note, "inner");
  ASSERT_TRUE(decoded->opt_map.at("present").has_value());
  EXPECT_EQ(*decoded->opt_map.at("present"), 9);
  EXPECT_FALSE(decoded->opt_map.at("absent").has_value());
  EXPECT_EQ(decoded->nested.value, 42);
  EXPECT_EQ(decoded->nested.note, "nested");
  EXPECT_FALSE(decoded->missing_opt.has_value());
  ASSERT_TRUE(std::holds_alternative<std::string>(decoded->choice));
  EXPECT_EQ(std::get<std::string>(decoded->choice), "variant_text");
}

TEST(r4_175_avro_writer, custom_reordered_schema_fallback) {
  // Hand-authored schema with fields in reverse order [beta, alpha] relative
  // to SchemaOrderAB {alpha, beta} exercises get_object_field's fallback to
  // avro_value_get_by_name.
  const std::string reordered_json =
      R"({"type":"record","name":"Reordered","fields":[)"
      R"({"name":"beta","type":"string"},)"
      R"({"name":"alpha","type":"int"}]})";
  const auto write_schema =
      rfl::avro::Schema<SchemaOrderAB>::from_json(reordered_json);
  ASSERT_TRUE(write_schema) << write_schema.error().what();

  const auto read_schema =
      rfl::avro::Schema<SchemaOrderBA>::from_json(reordered_json);
  ASSERT_TRUE(read_schema) << read_schema.error().what();

  const SchemaOrderAB src{.alpha = 123, .beta = "reordered_ok"};
  const auto bytes = rfl::avro::write(src, *write_schema);
  const auto dst = rfl::avro::read<SchemaOrderBA>(bytes, *read_schema);
  ASSERT_TRUE(dst) << dst.error().what();
  EXPECT_EQ(dst->alpha, 123);
  EXPECT_EQ(dst->beta, "reordered_ok");
}

}  // namespace test_r4_175_avro_writer
