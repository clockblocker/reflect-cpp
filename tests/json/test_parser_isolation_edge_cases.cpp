#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

namespace test_parser_isolation_edge_cases {

struct SmallWithExtra {
  int a = 1;
  rfl::ExtraFields<int> extra;
};

struct SmallStrict {
  int a = 1;
  int b = 2;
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

struct WideStrict {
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
};

struct DefaultValEdgeScalars {
  rfl::DefaultVal<uint64_t> big_u64 =
      static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 42ULL;
  rfl::DefaultVal<char> tag_char = 'Z';
  rfl::DefaultVal<bool> flag = true;
  rfl::DefaultVal<float> ratio = 1.5f;
  rfl::DefaultVal<std::string> label = "hello";
  rfl::DefaultVal<std::vector<std::string>> tags =
      std::vector<std::string>{"a", "b"};
  rfl::DefaultVal<std::optional<int>> opt_set = 9;
  rfl::DefaultVal<std::optional<int>> opt_empty = std::nullopt;
  rfl::Rename<"renamedCount", rfl::DefaultVal<int>> renamed_count = 7;
};

struct AddStructNameWithDefault {
  rfl::DefaultVal<int> count = 7;
  std::string name = "ok";
};

TEST(json, test_view_reader_duplicate_keys_small_and_wide) {
  // Small struct (<= 8 fields, linear scan path)
  const auto dup_strict_small =
      rfl::json::read<SmallStrict, rfl::NoExtraFields>(
          R"({"a":10,"b":20,"a":30})");
  EXPECT_FALSE(dup_strict_small.has_value());

  const auto dup_def_small =
      rfl::json::read<SmallStrict, rfl::DefaultIfMissing, rfl::NoExtraFields>(
          R"({"a":10,"a":30})");
  EXPECT_FALSE(dup_def_small.has_value());

  const auto dup_extra_small =
      rfl::json::read<SmallWithExtra>(R"({"a":10,"a":30})").value();
  EXPECT_EQ(dup_extra_small.a, 10);
  EXPECT_EQ(dup_extra_small.extra.at("a"), 30);

  // Wide struct (> 8 fields, sorted binary-search path)
  const auto dup_strict_wide = rfl::json::read<WideStrict, rfl::NoExtraFields>(
      R"({"f0":0,"f1":1,"f2":2,"f3":3,"f4":4,"f5":5,"f6":6,"f7":7,"f8":8,"f9":9,"f5":55})");
  EXPECT_FALSE(dup_strict_wide.has_value());

  const auto dup_def_wide =
      rfl::json::read<WideStrict, rfl::DefaultIfMissing, rfl::NoExtraFields>(
          R"({"f5":5,"f5":55})");
  EXPECT_FALSE(dup_def_wide.has_value());

  const auto dup_extra_wide =
      rfl::json::read<WideWithExtra, rfl::DefaultIfMissing>(
          R"({"f5":5,"f5":55,"z":99})")
          .value();
  EXPECT_EQ(dup_extra_wide.f5, 5);
  EXPECT_EQ(dup_extra_wide.extra.at("f5"), 55);
  EXPECT_EQ(dup_extra_wide.extra.at("z"), 99);

  // Out-of-order and interleaved unknown keys exercising cursor hint fallback.
  const auto ooo_wide =
      rfl::json::read<WideStrict>(
          R"({"f9":90,"f0":1,"unknown":123,"f1":10,"f2":20,"f8":80,"f3":30,"f4":40,"f5":50,"f6":60,"f7":70})")
          .value();
  EXPECT_EQ(ooo_wide.f0, 1);
  EXPECT_EQ(ooo_wide.f1, 10);
  EXPECT_EQ(ooo_wide.f5, 50);
  EXPECT_EQ(ooo_wide.f9, 90);
}

struct VariedKeyLengths {
  int a = 0;
  int ab = 0;
  int abc = 0;
  int abcd = 0;
  int abcdefg = 0;
  int abcdefgh = 0;
  int abcdefghi = 0;
  int abcdefghijklmnop = 0;
  int abcdefghijklmnopqrstuvwxyz = 0;
};

TEST(json, test_field_name_lookup_varied_key_lengths) {
  const auto in_order =
      rfl::json::read<VariedKeyLengths>(
          R"({"a":1,"ab":2,"abc":3,"abcd":4,"abcdefg":7,"abcdefgh":8,"abcdefghi":9,"abcdefghijklmnop":16,"abcdefghijklmnopqrstuvwxyz":26})")
          .value();
  EXPECT_EQ(in_order.a, 1);
  EXPECT_EQ(in_order.ab, 2);
  EXPECT_EQ(in_order.abc, 3);
  EXPECT_EQ(in_order.abcd, 4);
  EXPECT_EQ(in_order.abcdefg, 7);
  EXPECT_EQ(in_order.abcdefgh, 8);
  EXPECT_EQ(in_order.abcdefghi, 9);
  EXPECT_EQ(in_order.abcdefghijklmnop, 16);
  EXPECT_EQ(in_order.abcdefghijklmnopqrstuvwxyz, 26);

  const auto reversed =
      rfl::json::read<VariedKeyLengths, rfl::DefaultIfMissing>(
          R"({"abcdefghijklmnopqrstuvwxyz":126,"abcdefghijklmnop":116,"abcdefghi":109,"abcdefgh":108,"abcdefg":107,"abcd":104,"abc":103,"ab":102,"a":101})")
          .value();
  EXPECT_EQ(reversed.a, 101);
  EXPECT_EQ(reversed.abcdefgh, 108);
  EXPECT_EQ(reversed.abcdefghijklmnopqrstuvwxyz, 126);
}

struct GenericExtraFields {
  int a = 0;
  rfl::ExtraFields<rfl::Generic> extra_fields;
};

struct GenericExtraFieldsWithDefault {
  rfl::DefaultVal<int> a = 7;
  rfl::ExtraFields<rfl::Generic> extra_fields;
};

TEST(json, test_extra_fields_literal_key_collision) {
  // ViewReader (no defaults): input JSON key literally named "extra_fields"
  // must be captured into ExtraFields rather than colliding with the C++
  // member name of the ExtraFields slot.
  const auto parsed = rfl::json::read<GenericExtraFields>(
                          R"({"a":42,"extra_fields":"literal_value","other":9})")
                          .value();
  EXPECT_EQ(parsed.a, 42);
  EXPECT_EQ(parsed.extra_fields.at("extra_fields").to_string().value(),
            "literal_value");
  EXPECT_EQ(parsed.extra_fields.at("other").to_int().value(), 9);

  // ViewReaderWithDefault: same literal key collision with DefaultVal /
  // DefaultIfMissing.
  const auto parsed_def =
      rfl::json::read<GenericExtraFieldsWithDefault>(
          R"({"extra_fields":"from_default_reader","k":true})")
          .value();
  EXPECT_EQ(parsed_def.a.value(), 7);
  EXPECT_EQ(parsed_def.extra_fields.at("extra_fields").to_string().value(),
            "from_default_reader");
  EXPECT_EQ(parsed_def.extra_fields.at("k").to_bool().value(), true);

  const auto parsed_dim =
      rfl::json::read<GenericExtraFields, rfl::DefaultIfMissing>(
          R"({"extra_fields":123})")
          .value();
  EXPECT_EQ(parsed_dim.a, 0);
  EXPECT_EQ(parsed_dim.extra_fields.at("extra_fields").to_int().value(), 123);

  // Wide struct (> 4 fields, FieldNameLookup path): literal key "extra"
  // matching the ExtraFields member name must be captured into ExtraFields on
  // both ViewReader and ViewReaderWithDefault.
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
  EXPECT_EQ(parsed_wide_dim.f0, 0);
  EXPECT_EQ(parsed_wide_dim.f3, 33);
  EXPECT_EQ(parsed_wide_dim.extra.at("extra"), 77);
  EXPECT_EQ(parsed_wide_dim.extra.at("other"), 88);
}

TEST(json, test_to_default_generic_edge_values_and_add_struct_name) {
  const auto schema = rfl::json::to_schema<DefaultValEdgeScalars>();
  const auto root =
      rfl::json::read<rfl::Generic>(schema).value().to_object().value();
  const auto defs = root.get("$defs").value().to_object().value();
  ASSERT_EQ(defs.size(), 1u);
  const auto def_obj = defs.begin()->second.to_object().value();
  const auto props = def_obj.get("properties").value().to_object().value();
  const auto default_json = [&](const std::string& _field) {
    const auto f = props.get(_field).value().to_object().value();
    return rfl::json::write(f.get("default").value());
  };

  EXPECT_EQ(default_json("tag_char"), "90");
  EXPECT_EQ(default_json("flag"), "true");
  EXPECT_EQ(default_json("ratio"), "1.5");
  EXPECT_EQ(default_json("label"), "\"hello\"");
  EXPECT_EQ(default_json("tags"), "[\"a\",\"b\"]");
  EXPECT_EQ(default_json("opt_set"), "9");
  EXPECT_EQ(default_json("opt_empty"), "null");
  EXPECT_EQ(default_json("renamedCount"), "7");
  // uint64_t > INT64_MAX must match rfl::to_generic fallback:
  const auto expected_u64 = rfl::json::write(rfl::to_generic(
      static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 42ULL));
  EXPECT_EQ(default_json("big_u64"), expected_u64);

  const auto asn_schema = rfl::json::to_schema<AddStructNameWithDefault,
                                               rfl::AddStructName<"type">>();
  EXPECT_NE(asn_schema.find("\"type\":{\"type\":\"string\",\"enum\":["
                            "\"AddStructNameWithDefault\"]}"),
            std::string::npos);
  EXPECT_NE(asn_schema.find("\"default\":7"), std::string::npos);

  const auto parsed =
      rfl::json::read<AddStructNameWithDefault, rfl::AddStructName<"type">>(
          R"({"type":"AddStructNameWithDefault","name":"hi"})")
          .value();
  EXPECT_EQ(parsed.count.get(), 7);
  EXPECT_EQ(parsed.name, "hi");
}

}  // namespace test_parser_isolation_edge_cases
