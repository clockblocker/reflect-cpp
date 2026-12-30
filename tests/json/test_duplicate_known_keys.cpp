#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_duplicate_known_keys {

struct PersonWithGenericExtra {
  std::string first_name;
  int age = 10;
  rfl::ExtraFields<rfl::Generic> extra_fields;
};

struct TypedExtra {
  int count = 0;
  rfl::ExtraFields<std::string> extra_fields;
};

struct PersonNoExtra {
  std::string first_name;
  int age = 10;
};

struct PersonWithDefaultVal {
  std::string first_name;
  rfl::DefaultVal<int> age = 10;
  rfl::ExtraFields<std::string> extra_fields;
};

struct PersonWithDefaultValNoExtra {
  std::string first_name;
  rfl::DefaultVal<int> age = 10;
};

TEST(json, duplicate_known_key_does_not_spill_into_extra_fields) {
  const auto res = rfl::json::read<PersonWithGenericExtra>(
      R"({"first_name":"Homer","age":45,"age":99,"town":"Springfield"})");
  ASSERT_TRUE(res) << res.error().what();
  EXPECT_EQ(res->first_name, "Homer");
  EXPECT_EQ(res->age, 45);
  EXPECT_EQ(res->extra_fields.size(), 1u);
  EXPECT_FALSE(res->extra_fields.get("age").has_value());
  ASSERT_TRUE(res->extra_fields.get("town").has_value());
  EXPECT_EQ(
      rfl::from_generic<std::string>(*res->extra_fields.get("town")).value(),
      "Springfield");

  const auto res_no_real_extra = rfl::json::read<PersonWithGenericExtra>(
      R"({"first_name":"Homer","age":45,"age":99})");
  ASSERT_TRUE(res_no_real_extra) << res_no_real_extra.error().what();
  EXPECT_EQ(res_no_real_extra->age, 45);
  EXPECT_TRUE(res_no_real_extra->extra_fields.empty());

  const auto res_typed =
      rfl::json::read<TypedExtra>(R"({"count":1,"count":2,"note":"ok"})");
  ASSERT_TRUE(res_typed) << res_typed.error().what();
  EXPECT_EQ(res_typed->count, 1);
  EXPECT_EQ(res_typed->extra_fields.size(), 1u);
  ASSERT_TRUE(res_typed->extra_fields.get("note").has_value());
  EXPECT_EQ(*res_typed->extra_fields.get("note"), "ok");
}

TEST(json, duplicate_known_key_allowed_with_no_extra_fields) {
  const auto res = rfl::json::read<PersonNoExtra, rfl::NoExtraFields>(
      R"({"first_name":"Homer","age":45,"age":99})");
  ASSERT_TRUE(res) << res.error().what();
  EXPECT_EQ(res->first_name, "Homer");
  EXPECT_EQ(res->age, 45);

  const auto res_with_real_extra =
      rfl::json::read<PersonNoExtra, rfl::NoExtraFields>(
          R"({"first_name":"Homer","age":45,"age":99,"unknown":1})");
  EXPECT_FALSE(res_with_real_extra);

  const auto res_combined =
      rfl::json::read<PersonWithGenericExtra, rfl::NoExtraFields>(
          R"({"first_name":"Homer","age":45,"age":99,"town":"Springfield"})");
  ASSERT_TRUE(res_combined) << res_combined.error().what();
  EXPECT_EQ(res_combined->age, 45);
  EXPECT_EQ(res_combined->extra_fields.size(), 1u);
  EXPECT_FALSE(res_combined->extra_fields.get("age").has_value());
}

TEST(json, duplicate_known_key_with_default_if_missing_extra_fields) {
  const auto res =
      rfl::json::read<PersonWithGenericExtra, rfl::DefaultIfMissing>(
          R"({"first_name":"Homer","age":45,"age":99,"town":"Springfield"})");
  ASSERT_TRUE(res) << res.error().what();
  EXPECT_EQ(res->first_name, "Homer");
  EXPECT_EQ(res->age, 45);
  EXPECT_EQ(res->extra_fields.size(), 1u);
  EXPECT_FALSE(res->extra_fields.get("age").has_value());
  ASSERT_TRUE(res->extra_fields.get("town").has_value());

  const auto res_typed = rfl::json::read<TypedExtra, rfl::DefaultIfMissing>(
      R"({"count":1,"count":2,"note":"ok"})");
  ASSERT_TRUE(res_typed) << res_typed.error().what();
  EXPECT_EQ(res_typed->count, 1);
  EXPECT_EQ(res_typed->extra_fields.size(), 1u);
  EXPECT_FALSE(res_typed->extra_fields.get("count").has_value());
  ASSERT_TRUE(res_typed->extra_fields.get("note").has_value());
  EXPECT_EQ(*res_typed->extra_fields.get("note"), "ok");
}

TEST(json, duplicate_known_key_with_default_if_missing_no_extra_fields) {
  const auto res =
      rfl::json::read<PersonNoExtra, rfl::NoExtraFields, rfl::DefaultIfMissing>(
          R"({"first_name":"Homer","first_name":"Bart"})");
  ASSERT_TRUE(res) << res.error().what();
  EXPECT_EQ(res->first_name, "Homer");
  EXPECT_EQ(res->age, 10);

  const auto res_with_real_extra =
      rfl::json::read<PersonNoExtra, rfl::NoExtraFields, rfl::DefaultIfMissing>(
          R"({"first_name":"Homer","first_name":"Bart","unknown":1})");
  EXPECT_FALSE(res_with_real_extra);
}

TEST(json, duplicate_known_key_with_default_val) {
  const auto res = rfl::json::read<PersonWithDefaultVal>(
      R"({"first_name":"Homer","age":45,"age":99,"note":"ok"})");
  ASSERT_TRUE(res) << res.error().what();
  EXPECT_EQ(res->first_name, "Homer");
  EXPECT_EQ(res->age.value(), 45);
  EXPECT_EQ(res->extra_fields.size(), 1u);
  EXPECT_FALSE(res->extra_fields.get("age").has_value());

  const auto res_no_extra =
      rfl::json::read<PersonWithDefaultValNoExtra, rfl::NoExtraFields>(
          R"({"first_name":"Homer","age":45,"age":99})");
  ASSERT_TRUE(res_no_extra) << res_no_extra.error().what();
  EXPECT_EQ(res_no_extra->first_name, "Homer");
  EXPECT_EQ(res_no_extra->age.value(), 45);
}

TEST(json, duplicate_known_key_after_parse_error_no_spurious_unused_error) {
  const auto res = rfl::json::read<PersonNoExtra, rfl::NoExtraFields>(
      R"({"first_name":"Homer","age":"bad","age":99})");
  ASSERT_FALSE(res);
  ASSERT_EQ(res.error().details().size(), 1u);
  EXPECT_EQ(res.error().details()[0].message, "Could not cast to int.");

  const auto res_default =
      rfl::json::read<PersonNoExtra, rfl::NoExtraFields, rfl::DefaultIfMissing>(
          R"({"first_name":"Homer","age":"bad","age":99})");
  ASSERT_FALSE(res_default);
  ASSERT_EQ(res_default.error().details().size(), 1u);
  EXPECT_EQ(res_default.error().details()[0].message, "Could not cast to int.");
}

}  // namespace test_duplicate_known_keys
