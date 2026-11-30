#include <gtest/gtest.h>

#include <cstdio>
#include <rfl.hpp>
#include <rfl/flexbuf.hpp>
#include <string>
#include <vector>

namespace test_object_lookup {

static std::string make_key(const int _idx) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "field_%02d", _idx);
  return std::string(buf);
}

TEST(flexbuffers, test_object_lookup_64_fields_and_null_vs_missing) {
  flexbuffers::Builder fbb;
  const auto start = fbb.StartMap();
  for (int i = 0; i < 62; ++i) {
    const auto key = make_key(i);
    fbb.Int(key.c_str(), i * 3);
  }
  fbb.Null("field_null");
  fbb.String("field_str", "hello");
  fbb.EndMap(start);
  fbb.Finish();

  const auto& buf = fbb.GetBuffer();
  const auto root = flexbuffers::GetRoot(buf.data(), buf.size());
  const rfl::flexbuf::Reader reader;
  const auto obj_res = reader.to_object(root);
  ASSERT_TRUE(obj_res.has_value()) << obj_res.error().what();
  const auto obj = obj_res.value();

  for (int i = 0; i < 62; ++i) {
    const auto field_res = reader.get_field_from_object(make_key(i), obj);
    ASSERT_TRUE(field_res.has_value())
        << "Missing key index " << i << ": " << field_res.error().what();
    EXPECT_FALSE(reader.is_empty(field_res.value()));
    const auto val_res = reader.to_basic_type<int>(field_res.value());
    ASSERT_TRUE(val_res.has_value()) << val_res.error().what();
    EXPECT_EQ(val_res.value(), i * 3);
  }

  // Explicit null value must be found and reported as empty (not missing).
  const auto null_res = reader.get_field_from_object("field_null", obj);
  ASSERT_TRUE(null_res.has_value()) << null_res.error().what();
  EXPECT_TRUE(reader.is_empty(null_res.value()));

  const auto str_res = reader.get_field_from_object("field_str", obj);
  ASSERT_TRUE(str_res.has_value()) << str_res.error().what();
  const auto str_val = reader.to_basic_type<std::string>(str_res.value());
  ASSERT_TRUE(str_val.has_value()) << str_val.error().what();
  EXPECT_EQ(str_val.value(), "hello");

  // Missing keys at beginning, middle, end, and with embedded NUL.
  EXPECT_FALSE(reader.get_field_from_object("aaa_before", obj).has_value());
  EXPECT_FALSE(
      reader.get_field_from_object("field_30_missing", obj).has_value());
  EXPECT_FALSE(reader.get_field_from_object("zzz_after", obj).has_value());
  EXPECT_FALSE(
      reader.get_field_from_object(std::string("field_00\0extra", 14), obj)
          .has_value());
}

TEST(flexbuffers, test_object_lookup_empty_map) {
  flexbuffers::Builder fbb;
  const auto start = fbb.StartMap();
  fbb.EndMap(start);
  fbb.Finish();

  const auto& buf = fbb.GetBuffer();
  const auto root = flexbuffers::GetRoot(buf.data(), buf.size());
  const rfl::flexbuf::Reader reader;
  const auto obj_res = reader.to_object(root);
  ASSERT_TRUE(obj_res.has_value()) << obj_res.error().what();
  EXPECT_FALSE(reader.get_field_from_object("anything", obj_res.value())
                   .has_value());
}

}  // namespace test_object_lookup
