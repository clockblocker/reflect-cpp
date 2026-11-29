#include <gtest/gtest.h>

#include <cstddef>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/parsing/find_field_index.hpp>

namespace test_field_name_lookup {

struct SmallWithExtra {
  int a = 1;
  rfl::ExtraFields<int> extra;
};

struct SmallStrict {
  int a = 1;
  int b = 2;
};

struct MediumStrict {
  int f0 = 0;
  int f1 = 1;
  int f2 = 2;
  int f3 = 3;
  int f4 = 4;
  int f5 = 5;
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

TEST(json, test_view_reader_duplicate_keys_small_and_wide) {
  // Small struct (<= 4 fields, inline linear fold path)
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

  // Medium struct (5..8 fields, FieldNameLookup linear scan path)
  const auto ooo_medium =
      rfl::json::read<MediumStrict>(
          R"({"f5":50,"f0":1,"f2":20,"f1":10,"f4":40,"f3":30})")
          .value();
  EXPECT_EQ(ooo_medium.f0, 1);
  EXPECT_EQ(ooo_medium.f3, 30);
  EXPECT_EQ(ooo_medium.f5, 50);

  // Wide struct (> 8 fields, FieldNameLookup sorted binary-search path)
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

  // Empty Literal<> specialization compiles cleanly without warnings.
  std::size_t hint = 0;
  EXPECT_EQ(rfl::parsing::FieldNameLookup<rfl::Literal<>>::find("a"), -1);
  EXPECT_EQ(
      rfl::parsing::FieldNameLookup<rfl::Literal<>>::find_with_hint("a", hint),
      -1);
}

}  // namespace test_field_name_lookup
