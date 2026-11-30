#include <gtest/gtest.h>

#include <cstdio>
#include <rfl.hpp>
#include <rfl/ubjson.hpp>
#include <string>
#include <vector>

namespace test_object_lookup {

static std::string make_key(const int _idx) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "field_%02d", _idx);
  return std::string(buf);
}

TEST(ubjson, test_object_lookup_64_fields_and_null_vs_missing) {
  rfl::Generic::Object obj_map;
  for (int i = 0; i < 62; ++i) {
    obj_map[make_key(i)] = i * 3;
  }
  obj_map["field_null"] = rfl::Generic();
  obj_map["field_str"] = std::string("hello");

  const auto encoded = rfl::ubjson::write(obj_map);
  const auto* p = reinterpret_cast<const uint8_t*>(encoded.data());
  auto decoded =
      jsoncons::ubjson::decode_ubjson<jsoncons::json>(p, p + encoded.size());

  const rfl::ubjson::Reader reader;
  const auto obj_res =
      reader.to_object(rfl::ubjson::Reader::InputVarType{&decoded});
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

  // Missing keys at beginning, middle, and end.
  EXPECT_FALSE(reader.get_field_from_object("aaa_before", obj).has_value());
  EXPECT_FALSE(
      reader.get_field_from_object("field_30_missing", obj).has_value());
  EXPECT_FALSE(reader.get_field_from_object("zzz_after", obj).has_value());
}

TEST(ubjson, test_object_lookup_empty_object) {
  jsoncons::json j(jsoncons::json_object_arg);
  const rfl::ubjson::Reader reader;
  const auto obj_res = reader.to_object(rfl::ubjson::Reader::InputVarType{&j});
  ASSERT_TRUE(obj_res.has_value()) << obj_res.error().what();
  EXPECT_FALSE(reader.get_field_from_object("anything", obj_res.value())
                   .has_value());
}

}  // namespace test_object_lookup
