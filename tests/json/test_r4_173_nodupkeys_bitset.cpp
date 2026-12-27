#include <gtest/gtest.h>

#include <cstddef>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

namespace test_r4_173_nodupkeys_bitset {

using Path = std::vector<rfl::ErrorDetail::PathSegment>;

static_assert(rfl::parsing::RecordReader<
              rfl::json::Reader,
              rfl::Processors<rfl::NoDuplicateKeys>>::handles_duplicate_keys);
static_assert(
    rfl::parsing::RecordReader<rfl::json::Reader,
                               rfl::Processors<>>::handles_duplicate_keys);

struct LeafRecord {
  int a;
  int b;
  double c;
  bool d;
  std::string s;
  std::optional<int> opt;
  rfl::Omittable<std::string> om;
};

struct NestedRecord {
  int id;
  std::vector<int> vals;
  LeafRecord inner;
};

struct PresenceDupRecord {
  rfl::Omittable<int> om_int;
  rfl::Omittable<std::optional<std::string>> om_opt;
  rfl::Present<std::optional<int>> present_opt;
};

struct Wide70OmittableDto {
  int f00, f01, f02, f03, f04, f05, f06, f07, f08, f09;
  int f10, f11, f12, f13, f14, f15, f16, f17, f18, f19;
  int f20, f21, f22, f23, f24, f25, f26, f27, f28, f29;
  int f30, f31, f32, f33, f34, f35, f36, f37, f38, f39;
  int f40, f41, f42, f43, f44, f45, f46, f47, f48, f49;
  int f50, f51, f52, f53, f54, f55, f56, f57, f58, f59;
  int f60, f61, f62, f63, f64, f65, f66, f67, f68;
  rfl::Omittable<int> f69;
};

TEST(r4_173_nodupkeys_omittable,
     declared_fast_leaf_omittable_hint_and_failed_first) {
  const std::string ok_json =
      R"({"a":1,"b":2,"c":3.5,"d":true,"s":"hi","opt":7,"om":"ok"})";
  const auto ok = rfl::json::read<LeafRecord, rfl::NoDuplicateKeys>(ok_json);
  ASSERT_TRUE(ok) << ok.error().what();
  EXPECT_EQ(ok->a, 1);
  EXPECT_EQ(ok->b, 2);
  EXPECT_DOUBLE_EQ(ok->c, 3.5);
  EXPECT_TRUE(ok->d);
  EXPECT_EQ(ok->s, "hi");
  ASSERT_TRUE(ok->opt.has_value());
  EXPECT_EQ(*ok->opt, 7);
  ASSERT_TRUE(ok->om.has_value());
  EXPECT_EQ(ok->om.value(), "ok");

  // Omitted Omittable field stays empty under NoDuplicateKeys.
  const auto omitted_ok = rfl::json::read<LeafRecord, rfl::NoDuplicateKeys>(
      R"({"a":1,"b":2,"c":3.5,"d":true,"s":"hi"})");
  ASSERT_TRUE(omitted_ok) << omitted_ok.error().what();
  EXPECT_FALSE(omitted_ok->om.has_value());

  // Duplicate Omittable key (with bad second type) reports ONLY duplicate key.
  const auto om_dup = rfl::json::read<LeafRecord, rfl::NoDuplicateKeys>(
      R"({"a":1,"b":2,"c":3.5,"d":true,"s":"hi","om":"ok","om":123})");
  ASSERT_FALSE(om_dup);
  ASSERT_EQ(om_dup.error().details().size(), 1U) << om_dup.error().what();
  EXPECT_EQ(om_dup.error().details()[0].path, (Path{"om"}));
  EXPECT_EQ(om_dup.error().details()[0].message, "Duplicate key 'om'.");

  // Escaped duplicate on Omittable field (both orders).
  for (const auto* payload : {
           R"({"a":1,"b":2,"c":3.5,"d":true,"s":"hi","om":"1","\u006fm":"2"})",
           R"({"a":1,"b":2,"c":3.5,"d":true,"s":"hi","\u006fm":"1","om":"2"})",
       }) {
    const auto r = rfl::json::read<LeafRecord, rfl::NoDuplicateKeys>(payload);
    ASSERT_FALSE(r) << payload;
    ASSERT_EQ(r.error().details().size(), 1U) << r.error().what();
    EXPECT_EQ(r.error().details()[0].path, (Path{"om"}));
    EXPECT_EQ(r.error().details()[0].message, "Duplicate key 'om'.");
  }

  // First occurrence of Omittable fails (null rejected on non-nullable),
  // second occurrence reports duplicate key.
  const auto om_fail_first = rfl::json::read<LeafRecord, rfl::NoDuplicateKeys>(
      R"({"a":1,"b":2,"c":3.5,"d":true,"s":"hi","om":null,"om":"ok"})");
  ASSERT_FALSE(om_fail_first);
  ASSERT_EQ(om_fail_first.error().details().size(), 2U)
      << om_fail_first.error().what();
  EXPECT_EQ(om_fail_first.error().details()[0].path, (Path{"om"}));
  EXPECT_NE(om_fail_first.error().details()[0].message, "Duplicate key 'om'.");
  EXPECT_EQ(om_fail_first.error().details()[1].path, (Path{"om"}));
  EXPECT_EQ(om_fail_first.error().details()[1].message, "Duplicate key 'om'.");

  // Same input with FailFast stops on the first error.
  const auto om_fail_ff =
      rfl::json::read<LeafRecord, rfl::NoDuplicateKeys, rfl::FailFast>(
          R"({"a":1,"b":2,"c":3.5,"d":true,"s":"hi","om":null,"om":"ok"})");
  ASSERT_FALSE(om_fail_ff);
  ASSERT_EQ(om_fail_ff.error().details().size(), 1U)
      << om_fail_ff.error().what();
  EXPECT_NE(om_fail_ff.error().details()[0].message, "Duplicate key 'om'.");

  // Nested struct containing Omittable: duplicate inner Omittable rejected.
  const auto nested_dup = rfl::json::read<NestedRecord, rfl::NoDuplicateKeys>(
      R"({"id":1,"vals":[1,2],"inner":{"a":1,"b":2,"c":3.5,"d":true,"s":"x","om":"a","om":"b"}})");
  ASSERT_FALSE(nested_dup);
  ASSERT_EQ(nested_dup.error().details().size(), 1U)
      << nested_dup.error().what();
  EXPECT_EQ(nested_dup.error().details()[0].path, (Path{"inner", "om"}));
  EXPECT_EQ(nested_dup.error().details()[0].message, "Duplicate key 'om'.");
}

TEST(r4_173_nodupkeys_omittable, present_readonly_wide70_and_comments) {
  // Omittable<optional<string>> & Present<optional<int>> under NoDuplicateKeys.
  const auto p_ok = rfl::json::read<PresenceDupRecord, rfl::NoDuplicateKeys>(
      R"({"om_opt":null,"present_opt":null})");
  ASSERT_TRUE(p_ok) << p_ok.error().what();
  EXPECT_FALSE(p_ok->om_int.has_value());
  ASSERT_TRUE(p_ok->om_opt.has_value());
  EXPECT_FALSE(p_ok->om_opt->has_value());
  EXPECT_FALSE(p_ok->present_opt->has_value());

  const auto p_dup = rfl::json::read<PresenceDupRecord, rfl::NoDuplicateKeys>(
      R"({"present_opt":null,"present_opt":5})");
  ASSERT_FALSE(p_dup);
  ASSERT_EQ(p_dup.error().details().size(), 1U) << p_dup.error().what();
  EXPECT_EQ(p_dup.error().details()[0].path, (Path{"present_opt"}));
  EXPECT_EQ(p_dup.error().details()[0].message,
            "Duplicate key 'present_opt'.");

  // Readonly DTO under NoDuplicateKeys.
  using RoLeaf = rfl::Readonly<rfl::Pick<LeafRecord, "a", "om">>;
  const auto ro_ok = rfl::json::read<RoLeaf, rfl::NoDuplicateKeys>(
      R"({"a":1,"om":"yes"})");
  ASSERT_TRUE(ro_ok) << ro_ok.error().what();
  EXPECT_EQ(ro_ok->get<"a">(), 1);
  ASSERT_TRUE(ro_ok->get<"om">().has_value());
  EXPECT_EQ(*ro_ok->get<"om">(), "yes");

  const auto ro_dup = rfl::json::read<RoLeaf, rfl::NoDuplicateKeys>(
      R"({"a":1,"om":"x","om":"y"})");
  ASSERT_FALSE(ro_dup);
  ASSERT_EQ(ro_dup.error().details().size(), 1U) << ro_dup.error().what();
  EXPECT_EQ(ro_dup.error().details()[0].path, (Path{"om"}));
  EXPECT_EQ(ro_dup.error().details()[0].message, "Duplicate key 'om'.");

  // Wide 70-field struct with word-1 Omittable field f69 (omitted, present, dup).
  std::string wide_69 = "{";
  for (int i = 0; i < 69; ++i) {
    if (i > 0) wide_69 += ",";
    wide_69 += "\"f";
    if (i < 10) wide_69 += "0";
    wide_69 += std::to_string(i) + "\":" + std::to_string(i);
  }
  const auto wide_omit =
      rfl::json::read<Wide70OmittableDto, rfl::NoDuplicateKeys>(wide_69 + "}");
  ASSERT_TRUE(wide_omit) << wide_omit.error().what();
  EXPECT_FALSE(wide_omit->f69.has_value());

  const auto wide_dup =
      rfl::json::read<Wide70OmittableDto, rfl::NoDuplicateKeys>(
          wide_69 + R"(,"f69":69,"f69":999})");
  ASSERT_FALSE(wide_dup);
  EXPECT_EQ(wide_dup.error().details()[0].path, (Path{"f69"}));
  EXPECT_EQ(wide_dup.error().details()[0].message, "Duplicate key 'f69'.");

  // Comments fallback path with duplicate Omittable field.
  const std::string with_comments =
      "{\n  // comment\n  \"a\": 1, \"b\": 2, \"c\": 3.5, \"d\": true, "
      "\"s\": \"hi\", \"om\": \"v1\", \"om\": \"v2\"\n}";
  const auto c_dup = rfl::json::read<LeafRecord, rfl::NoDuplicateKeys>(
      with_comments, rfl::json::allow_comments);
  ASSERT_FALSE(c_dup);
  ASSERT_EQ(c_dup.error().details().size(), 1U) << c_dup.error().what();
  EXPECT_EQ(c_dup.error().details()[0].path, (Path{"om"}));
  EXPECT_EQ(c_dup.error().details()[0].message, "Duplicate key 'om'.");
}

}  // namespace test_r4_173_nodupkeys_bitset
