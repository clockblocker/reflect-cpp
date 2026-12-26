#include <gtest/gtest.h>

#include <cstddef>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/wire.hpp>
#include <string>
#include <vector>

namespace test_r4_173_nodupkeys_bitset_standalone {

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
  std::optional<std::string> opt_s;
};

struct NestedRecord {
  int id;
  std::vector<int> vals;
  LeafRecord inner;
};

struct WithExtraFields {
  int id;
  rfl::ExtraFields<int> extras;
};

struct FlatInner {
  int fx;
  std::string fy;
};

struct FlattenedRecord {
  int outer_id;
  rfl::Flatten<FlatInner> flat;
};

struct SkipReadDto {
  rfl::DefaultVal<int> kept = 0;
  rfl::SkipDeserialization<int> skipped = 42;
};

struct WireSkipReadDto {
  rfl::DefaultVal<int> kept = 0;
  int skipped = 42;
};

struct EmptyDto {};

struct EmptyKeyDto {
  rfl::Rename<"", int> empty_key;
  int other;
};

struct Wide70Dto {
  int f00, f01, f02, f03, f04, f05, f06, f07, f08, f09;
  int f10, f11, f12, f13, f14, f15, f16, f17, f18, f19;
  int f20, f21, f22, f23, f24, f25, f26, f27, f28, f29;
  int f30, f31, f32, f33, f34, f35, f36, f37, f38, f39;
  int f40, f41, f42, f43, f44, f45, f46, f47, f48, f49;
  int f50, f51, f52, f53, f54, f55, f56, f57, f58, f59;
  int f60, f61, f62, f63, f64, f65, f66, f67, f68, f69;
};

}  // namespace test_r4_173_nodupkeys_bitset_standalone

template <>
inline constexpr bool rfl::wire::skip_input<
    test_r4_173_nodupkeys_bitset_standalone::WireSkipReadDto, "skipped"> = true;

namespace test_r4_173_nodupkeys_bitset_standalone {

TEST(r4_173_nodupkeys_bitset, declared_fast_leaf_hint_and_failed_first) {
  const std::string ok_json =
      R"({"a":1,"b":2,"c":3.5,"d":true,"s":"hi","opt":7,"opt_s":"ok"})";
  const auto ok = rfl::json::read<LeafRecord, rfl::NoDuplicateKeys>(ok_json);
  ASSERT_TRUE(ok) << ok.error().what();
  EXPECT_EQ(ok->a, 1);
  EXPECT_EQ(ok->b, 2);
  EXPECT_DOUBLE_EQ(ok->c, 3.5);
  EXPECT_TRUE(ok->d);
  EXPECT_EQ(ok->s, "hi");
  ASSERT_TRUE(ok->opt.has_value());
  EXPECT_EQ(*ok->opt, 7);
  ASSERT_TRUE(ok->opt_s.has_value());
  EXPECT_EQ(*ok->opt_s, "ok");

  // Hint predicts already-seen field `b`: order b -> a -> b!
  // Duplicate `b` has wrong type ("bad"); must report ONLY duplicate key.
  const auto hint_dup = rfl::json::read<LeafRecord, rfl::NoDuplicateKeys>(
      R"({"b":2,"a":1,"b":"bad","c":3.5,"d":true,"s":"hi"})");
  ASSERT_FALSE(hint_dup);
  const auto hint_details = hint_dup.error().details();
  ASSERT_EQ(hint_details.size(), 1U) << hint_dup.error().what();
  EXPECT_EQ(hint_details[0].path, (Path{"b"}));
  EXPECT_EQ(hint_details[0].message, "Duplicate key 'b'.");

  // Escaped key colliding with declared field (both orders).
  for (const auto* payload : {
           R"({"a":1,"\u0061":2,"b":2,"c":3.5,"d":true,"s":"hi"})",
           R"({"\u0061":1,"a":2,"b":2,"c":3.5,"d":true,"s":"hi"})",
       }) {
    const auto r = rfl::json::read<LeafRecord, rfl::NoDuplicateKeys>(payload);
    ASSERT_FALSE(r) << payload;
    ASSERT_EQ(r.error().details().size(), 1U) << r.error().what();
    EXPECT_EQ(r.error().details()[0].path, (Path{"a"}));
    EXPECT_EQ(r.error().details()[0].message, "Duplicate key 'a'.");
  }

  // First occurrence fails conversion, second occurrence is a duplicate.
  const auto fail_first = rfl::json::read<LeafRecord, rfl::NoDuplicateKeys>(
      R"({"a":"wrong","a":1,"b":2,"c":3.5,"d":true,"s":"hi"})");
  ASSERT_FALSE(fail_first);
  const auto ff_details = fail_first.error().details();
  ASSERT_EQ(ff_details.size(), 2U) << fail_first.error().what();
  EXPECT_EQ(ff_details[0].path, (Path{"a"}));
  EXPECT_NE(ff_details[0].message, "Duplicate key 'a'.");
  EXPECT_EQ(ff_details[1].path, (Path{"a"}));
  EXPECT_EQ(ff_details[1].message, "Duplicate key 'a'.");

  // Same input with FailFast stops on the first error.
  const auto fail_first_ff =
      rfl::json::read<LeafRecord, rfl::NoDuplicateKeys, rfl::FailFast>(
          R"({"a":"wrong","a":1,"b":2,"c":3.5,"d":true,"s":"hi"})");
  ASSERT_FALSE(fail_first_ff);
  ASSERT_EQ(fail_first_ff.error().details().size(), 1U)
      << fail_first_ff.error().what();
  EXPECT_NE(fail_first_ff.error().details()[0].message, "Duplicate key 'a'.");

  // Non-fast-leaf declared field duplicate (vector + nested struct).
  const auto non_leaf_dup = rfl::json::read<NestedRecord, rfl::NoDuplicateKeys>(
      R"({"id":1,"vals":[1,2],"vals":[3],"inner":{"a":1,"b":2,"c":3.5,"d":true,"s":"x"}})");
  ASSERT_FALSE(non_leaf_dup);
  ASSERT_EQ(non_leaf_dup.error().details().size(), 1U)
      << non_leaf_dup.error().what();
  EXPECT_EQ(non_leaf_dup.error().details()[0].path, (Path{"vals"}));
  EXPECT_EQ(non_leaf_dup.error().details()[0].message, "Duplicate key 'vals'.");
}

TEST(r4_173_nodupkeys_bitset, skip_read_extra_fields_and_flatten) {
  // SkipDeserialization field: single occurrence ok; duplicate rejected.
  const auto skip_ok = rfl::json::read<SkipReadDto, rfl::NoDuplicateKeys>(
      R"({"kept":9,"skipped":123})");
  ASSERT_TRUE(skip_ok) << skip_ok.error().what();
  EXPECT_EQ(skip_ok->kept.get(), 9);
  EXPECT_EQ(skip_ok->skipped.get(), 42);

  const auto skip_dup = rfl::json::read<SkipReadDto, rfl::NoDuplicateKeys>(
      R"({"kept":9,"skipped":1,"skipped":2})");
  ASSERT_FALSE(skip_dup);
  ASSERT_EQ(skip_dup.error().details().size(), 1U) << skip_dup.error().what();
  EXPECT_EQ(skip_dup.error().details()[0].path, (Path{"skipped"}));
  EXPECT_EQ(skip_dup.error().details()[0].message, "Duplicate key 'skipped'.");

  // wire::skip_input field: single occurrence ok; duplicate rejected.
  const auto wskip_ok = rfl::json::read<WireSkipReadDto, rfl::NoDuplicateKeys>(
      R"({"kept":9,"skipped":123})");
  ASSERT_TRUE(wskip_ok) << wskip_ok.error().what();
  EXPECT_EQ(wskip_ok->kept.get(), 9);
  EXPECT_EQ(wskip_ok->skipped, 42);

  const auto wskip_dup = rfl::json::read<WireSkipReadDto, rfl::NoDuplicateKeys>(
      R"({"kept":9,"skipped":1,"skipped":2})");
  ASSERT_FALSE(wskip_dup);
  ASSERT_EQ(wskip_dup.error().details().size(), 1U) << wskip_dup.error().what();
  EXPECT_EQ(wskip_dup.error().details()[0].path, (Path{"skipped"}));
  EXPECT_EQ(wskip_dup.error().details()[0].message, "Duplicate key 'skipped'.");

  // ExtraFields: unique extras succeed; duplicate extra or declared rejected.
  const auto ex_ok = rfl::json::read<WithExtraFields, rfl::NoDuplicateKeys>(
      R"({"id":5,"k1":10,"k2":20})");
  ASSERT_TRUE(ex_ok) << ex_ok.error().what();
  EXPECT_EQ(ex_ok->id, 5);
  EXPECT_EQ(ex_ok->extras.size(), 2U);

  const auto ex_dup_extra =
      rfl::json::read<WithExtraFields, rfl::NoDuplicateKeys>(
          R"({"id":5,"k1":10,"k1":20})");
  ASSERT_FALSE(ex_dup_extra);
  ASSERT_EQ(ex_dup_extra.error().details().size(), 1U)
      << ex_dup_extra.error().what();
  EXPECT_EQ(ex_dup_extra.error().details()[0].path, (Path{"k1"}));
  EXPECT_EQ(ex_dup_extra.error().details()[0].message, "Duplicate key 'k1'.");

  const auto ex_dup_escaped =
      rfl::json::read<WithExtraFields, rfl::NoDuplicateKeys>(
          R"({"id":5,"plain":1,"\u0070lain":2})");
  ASSERT_FALSE(ex_dup_escaped);
  ASSERT_EQ(ex_dup_escaped.error().details().size(), 1U)
      << ex_dup_escaped.error().what();
  EXPECT_EQ(ex_dup_escaped.error().details()[0].path, (Path{"plain"}));
  EXPECT_EQ(ex_dup_escaped.error().details()[0].message,
            "Duplicate key 'plain'.");

  const auto ex_dup_decl =
      rfl::json::read<WithExtraFields, rfl::NoDuplicateKeys>(
          R"({"id":5,"id":6,"k1":10})");
  ASSERT_FALSE(ex_dup_decl);
  ASSERT_EQ(ex_dup_decl.error().details().size(), 1U)
      << ex_dup_decl.error().what();
  EXPECT_EQ(ex_dup_decl.error().details()[0].path, (Path{"id"}));
  EXPECT_EQ(ex_dup_decl.error().details()[0].message, "Duplicate key 'id'.");

  // Flatten: unique ok; duplicate flattened or outer field rejected.
  const auto flat_ok = rfl::json::read<FlattenedRecord, rfl::NoDuplicateKeys>(
      R"({"outer_id":1,"fx":2,"fy":"three"})");
  ASSERT_TRUE(flat_ok) << flat_ok.error().what();
  EXPECT_EQ(flat_ok->outer_id, 1);
  EXPECT_EQ(flat_ok->flat.value().fx, 2);
  EXPECT_EQ(flat_ok->flat.value().fy, "three");

  const auto flat_dup = rfl::json::read<FlattenedRecord, rfl::NoDuplicateKeys>(
      R"({"outer_id":1,"fx":2,"fy":"three","fx":9})");
  ASSERT_FALSE(flat_dup);
  ASSERT_EQ(flat_dup.error().details().size(), 1U) << flat_dup.error().what();
  EXPECT_EQ(flat_dup.error().details()[0].path, (Path{"fx"}));
  EXPECT_EQ(flat_dup.error().details()[0].message, "Duplicate key 'fx'.");
}

TEST(r4_173_nodupkeys_bitset, unknown_keys_allow_vs_no_extra_and_fail_fast) {
  const auto allow_ok = rfl::json::read<EmptyKeyDto, rfl::NoDuplicateKeys>(
      R"({"":1,"other":2,"u1":10,"u2":{"nested":true}})");
  ASSERT_TRUE(allow_ok) << allow_ok.error().what();

  const auto allow_dup = rfl::json::read<EmptyKeyDto, rfl::NoDuplicateKeys>(
      R"({"":1,"other":2,"u1":10,"u1":20})");
  ASSERT_FALSE(allow_dup);
  ASSERT_EQ(allow_dup.error().details().size(), 1U) << allow_dup.error().what();
  EXPECT_EQ(allow_dup.error().details()[0].path, (Path{"u1"}));
  EXPECT_EQ(allow_dup.error().details()[0].message, "Duplicate key 'u1'.");

  const auto allow_esc = rfl::json::read<EmptyKeyDto, rfl::NoDuplicateKeys>(
      R"({"":1,"other":2,"plain":1,"\u0070lain":2})");
  ASSERT_FALSE(allow_esc);
  ASSERT_EQ(allow_esc.error().details().size(), 1U) << allow_esc.error().what();
  EXPECT_EQ(allow_esc.error().details()[0].path, (Path{"plain"}));
  EXPECT_EQ(allow_esc.error().details()[0].message, "Duplicate key 'plain'.");

  // Duplicate declared empty key "".
  const auto empty_key_dup = rfl::json::read<EmptyKeyDto, rfl::NoDuplicateKeys>(
      R"({"":1,"":2,"other":3})");
  ASSERT_FALSE(empty_key_dup);
  ASSERT_EQ(empty_key_dup.error().details().size(), 1U)
      << empty_key_dup.error().what();
  EXPECT_EQ(empty_key_dup.error().details()[0].path, (Path{""}));
  EXPECT_EQ(empty_key_dup.error().details()[0].message, "Duplicate key ''.");

  // Empty struct (0 declared fields) with duplicate unknown keys.
  EXPECT_TRUE(
      (rfl::json::read<EmptyDto, rfl::NoDuplicateKeys>(R"({"a":1,"b":2})")
           .has_value()));
  const auto empty_dto_dup =
      rfl::json::read<EmptyDto, rfl::NoDuplicateKeys>(R"({"a":1,"a":2})");
  ASSERT_FALSE(empty_dto_dup);
  EXPECT_EQ(empty_dto_dup.error().details()[0].message, "Duplicate key 'a'.");

  // NoExtraFields + NoDuplicateKeys exact diagnostic order: [unused, dup, dup].
  const auto both_res =
      rfl::json::read<EmptyKeyDto, rfl::NoExtraFields, rfl::NoDuplicateKeys>(
          R"({"":1,"other":2,"u":10,"u":20,"u":30})");
  ASSERT_FALSE(both_res);
  const auto details = both_res.error().details();
  ASSERT_EQ(details.size(), 3U) << both_res.error().what();
  EXPECT_EQ(details[0].path, (Path{"u"}));
  EXPECT_EQ(details[0].message, "Value named 'u' not used.");
  EXPECT_EQ(details[1].path, (Path{"u"}));
  EXPECT_EQ(details[1].message, "Duplicate key 'u'.");
  EXPECT_EQ(details[2].path, (Path{"u"}));
  EXPECT_EQ(details[2].message, "Duplicate key 'u'.");

  // With FailFast, stops immediately on 1st error (unused field "u").
  const auto both_ff = rfl::json::read<EmptyKeyDto, rfl::NoExtraFields,
                                       rfl::NoDuplicateKeys, rfl::FailFast>(
      R"({"":1,"other":2,"u":10,"u":20,"u":30})");
  ASSERT_FALSE(both_ff);
  ASSERT_EQ(both_ff.error().details().size(), 1U) << both_ff.error().what();
  EXPECT_EQ(both_ff.error().details()[0].message, "Value named 'u' not used.");

  // >16 unknown keys triggering DuplicateKeySet hash table promotion.
  std::string many_unknown = R"({"":1,"other":2)";
  for (int i = 0; i < 24; ++i) {
    many_unknown += ",\"unk_" + std::to_string(i) + "\":" + std::to_string(i);
  }
  EXPECT_TRUE((rfl::json::read<EmptyKeyDto, rfl::NoDuplicateKeys>(
                   many_unknown + "}")
                   .has_value()));
  const auto many_dup = rfl::json::read<EmptyKeyDto, rfl::NoDuplicateKeys>(
      many_unknown + R"(,"unk_19":999})");
  ASSERT_FALSE(many_dup);
  ASSERT_EQ(many_dup.error().details().size(), 1U) << many_dup.error().what();
  EXPECT_EQ(many_dup.error().details()[0].path, (Path{"unk_19"}));
  EXPECT_EQ(many_dup.error().details()[0].message, "Duplicate key 'unk_19'.");
}

TEST(r4_173_nodupkeys_bitset, wide_70_fields_and_comments_fallback) {
  std::string wide_json = "{";
  for (int i = 0; i < 70; ++i) {
    if (i > 0) wide_json += ",";
    wide_json += "\"f";
    if (i < 10) wide_json += "0";
    wide_json += std::to_string(i) + "\":" + std::to_string(i);
  }

  const auto wide_ok =
      rfl::json::read<Wide70Dto, rfl::NoDuplicateKeys>(wide_json + "}");
  ASSERT_TRUE(wide_ok) << wide_ok.error().what();
  EXPECT_EQ(wide_ok->f00, 0);
  EXPECT_EQ(wide_ok->f63, 63);
  EXPECT_EQ(wide_ok->f64, 64);
  EXPECT_EQ(wide_ok->f69, 69);

  const auto dup_w0 = rfl::json::read<Wide70Dto, rfl::NoDuplicateKeys>(
      wide_json + R"(,"f00":999})");
  ASSERT_FALSE(dup_w0);
  EXPECT_EQ(dup_w0.error().details()[0].message, "Duplicate key 'f00'.");

  const auto dup_w1 = rfl::json::read<Wide70Dto, rfl::NoDuplicateKeys>(
      wide_json + R"(,"f69":999})");
  ASSERT_FALSE(dup_w1);
  EXPECT_EQ(dup_w1.error().details()[0].message, "Duplicate key 'f69'.");

  const std::string with_comments =
      "{\n  // comment\n  \"a\": 1, \"a\": 2, \"b\": 2, \"c\": 3.5, "
      "\"d\": true, \"s\": \"hi\"\n}";
  const auto c_dup = rfl::json::read<LeafRecord, rfl::NoDuplicateKeys>(
      with_comments, rfl::json::allow_comments);
  ASSERT_FALSE(c_dup);
  ASSERT_EQ(c_dup.error().details().size(), 1U) << c_dup.error().what();
  EXPECT_EQ(c_dup.error().details()[0].path, (Path{"a"}));
  EXPECT_EQ(c_dup.error().details()[0].message, "Duplicate key 'a'.");
}

}  // namespace test_r4_173_nodupkeys_bitset_standalone
