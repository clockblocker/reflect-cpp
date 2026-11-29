#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_extra_fields_key_collision {

struct GenericExtraFields {
  int a = 0;
  rfl::ExtraFields<rfl::Generic> extra_fields;
};

struct GenericExtraFieldsWithDefault {
  rfl::DefaultVal<int> a = 7;
  rfl::ExtraFields<rfl::Generic> extra_fields;
};

struct WideWithExtra {
  int f0 = 0;
  int f1 = 1;
  int f2 = 2;
  int f3 = 3;
  int f4 = 4;
  int f5 = 5;
  int f6 = 6;
  int f7 = 7;
  int f8 = 8;
  int f9 = 9;
  rfl::ExtraFields<int> extra;
};

TEST(json, test_extra_fields_literal_key_collision) {
  // ViewReader (no defaults): an input key literally matching the C++ member
  // name of the ExtraFields slot must be captured into ExtraFields.
  const auto parsed = rfl::json::read<GenericExtraFields>(
                          R"({"a":42,"extra_fields":"literal_value","other":9})")
                          .value();
  EXPECT_EQ(parsed.a, 42);
  EXPECT_EQ(parsed.extra_fields.at("extra_fields").to_string().value(),
            "literal_value");
  EXPECT_EQ(parsed.extra_fields.at("other").to_int().value(), 9);

  // ViewReaderWithDefault via DefaultVal.
  const auto parsed_def =
      rfl::json::read<GenericExtraFieldsWithDefault>(
          R"({"extra_fields":"from_default_reader","k":true})")
          .value();
  EXPECT_EQ(parsed_def.a.value(), 7);
  EXPECT_EQ(parsed_def.extra_fields.at("extra_fields").to_string().value(),
            "from_default_reader");
  EXPECT_EQ(parsed_def.extra_fields.at("k").to_bool().value(), true);

  // ViewReaderWithDefault via DefaultIfMissing.
  const auto parsed_dim =
      rfl::json::read<GenericExtraFields, rfl::DefaultIfMissing>(
          R"({"extra_fields":123})")
          .value();
  EXPECT_EQ(parsed_dim.a, 0);
  EXPECT_EQ(parsed_dim.extra_fields.at("extra_fields").to_int().value(), 123);

  // Wide struct (> 4 fields): literal key "extra" captured into ExtraFields.
  const auto parsed_wide =
      rfl::json::read<WideWithExtra>(
          R"({"f0":0,"f1":1,"f2":2,"f3":3,"f4":4,"f5":5,"f6":6,"f7":7,"f8":8,"f9":9,"extra":42,"other":99})")
          .value();
  EXPECT_EQ(parsed_wide.f0, 0);
  EXPECT_EQ(parsed_wide.f9, 9);
  EXPECT_EQ(parsed_wide.extra.at("extra"), 42);
  EXPECT_EQ(parsed_wide.extra.at("other"), 99);

  const auto parsed_wide_dim =
      rfl::json::read<WideWithExtra, rfl::DefaultIfMissing>(
          R"({"f3":33,"extra":77,"other":88})")
          .value();
  EXPECT_EQ(parsed_wide_dim.f3, 33);
  EXPECT_EQ(parsed_wide_dim.extra.at("extra"), 77);
  EXPECT_EQ(parsed_wide_dim.extra.at("other"), 88);
}

}  // namespace test_extra_fields_key_collision
