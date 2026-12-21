#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <sstream>
#include <string>

#include <rfl/ExtraFields.hpp>
#include <rfl/Flatten.hpp>
#include <rfl/NamedTuple.hpp>
#include <rfl/NoOptionals.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Rename.hpp>
#include <rfl/Skip.hpp>
#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/WireMetadata.hpp>
#include <rfl/json.hpp>
#include <rfl/num_fields.hpp>

namespace test_wide_struct_write {

enum class WideMode { alpha, beta, gamma };

#define RFL_TEST_MIXED_BLOCK_8(base)                                \
  bool b_##base = ((base) % 2 == 0);                                \
  int i_##base = static_cast<int>(base);                            \
  std::int64_t i64_##base = static_cast<std::int64_t>(base) * 1000; \
  double d_##base = static_cast<double>(base) + 0.25;               \
  std::string s_##base = "val_" #base;                              \
  std::optional<int> oi_##base =                                    \
      ((base) % 3 == 0) ? std::optional<int>{base} : std::nullopt;  \
  std::optional<std::string> os_##base =                            \
      ((base) % 4 == 0) ? std::optional<std::string>{"opt_" #base}  \
                        : std::nullopt;                             \
  WideMode e_##base = static_cast<WideMode>((base) % 3)

#define RFL_TEST_MIXED_32(p)  \
  RFL_TEST_MIXED_BLOCK_8(p##0); \
  RFL_TEST_MIXED_BLOCK_8(p##1); \
  RFL_TEST_MIXED_BLOCK_8(p##2); \
  RFL_TEST_MIXED_BLOCK_8(p##3)

#define RFL_TEST_MIXED_128 \
  RFL_TEST_MIXED_32(1);    \
  RFL_TEST_MIXED_32(2);    \
  RFL_TEST_MIXED_32(3);    \
  RFL_TEST_MIXED_32(4)

struct Mixed128 {
  RFL_TEST_MIXED_128;
};

struct Mixed129 {
  RFL_TEST_MIXED_128;
  std::map<std::string, int> tail_map = {{"k1", 1}, {"k2", 2}};
};

struct Mixed240 {
  RFL_TEST_MIXED_128;
  RFL_TEST_MIXED_32(5);
  RFL_TEST_MIXED_32(6);
  RFL_TEST_MIXED_32(7);
  RFL_TEST_MIXED_BLOCK_8(80);
  rfl::Rename<"renamed_wire_tail", std::string> cpp_tail_str =
      "quote\"slash\\nl\n";
  std::map<std::string, int> tail_map = {{"alpha", 7}, {"beta", 9}};
  rfl::Skip<int> skipped_field = 999;
  int tail_int = 240;
  std::optional<std::string> tail_opt_present = std::string{"present"};
  std::optional<std::string> tail_opt_empty = std::nullopt;
  bool tail_bool = true;
  WideMode tail_mode = WideMode::gamma;
};

struct Mixed256 {
  RFL_TEST_MIXED_128;
  RFL_TEST_MIXED_32(5);
  RFL_TEST_MIXED_32(6);
  RFL_TEST_MIXED_32(7);
  RFL_TEST_MIXED_32(8);
};

// Compact 129-field struct with short keys so `direct_struct_flat_str_fixed_v`
// stays <= 2048 B and exercises the single-ensure flat-string writer > 128.
#define RFL_TEST_BOOL_16(blk) \
  bool a##blk = false;        \
  bool b##blk = true;         \
  bool c##blk = false;        \
  bool d##blk = true;         \
  bool e##blk = false;        \
  bool f##blk = true;         \
  bool g##blk = false;        \
  bool h##blk = true;         \
  bool i##blk = false;        \
  bool j##blk = true;         \
  bool k##blk = false;        \
  bool l##blk = true;         \
  bool m##blk = false;        \
  bool n##blk = true;         \
  bool o##blk = false;        \
  bool p##blk = true

struct CompactFlatStr129 {
  RFL_TEST_BOOL_16(0);
  RFL_TEST_BOOL_16(1);
  RFL_TEST_BOOL_16(2);
  RFL_TEST_BOOL_16(3);
  RFL_TEST_BOOL_16(4);
  RFL_TEST_BOOL_16(5);
  RFL_TEST_BOOL_16(6);
  RFL_TEST_BOOL_16(7);
  std::string z = "hello";
};

struct WideMeta130 {
  RFL_TEST_BOOL_16(0);
  RFL_TEST_BOOL_16(1);
  RFL_TEST_BOOL_16(2);
  RFL_TEST_BOOL_16(3);
  RFL_TEST_BOOL_16(4);
  RFL_TEST_BOOL_16(5);
  RFL_TEST_BOOL_16(6);
  RFL_TEST_BOOL_16(7);
  int tail_skip_128 = 128;
  int tail_keep_129 = 129;
};

struct Flattened140 {
  rfl::Flatten<Mixed128> head{};
  RFL_TEST_MIXED_BLOCK_8(90);
  int x1 = 1;
  int x2 = 2;
  int x3 = 3;
  int x4 = 4;
};

struct MixedUpper128 {
  RFL_TEST_MIXED_32(5);
  RFL_TEST_MIXED_32(6);
  RFL_TEST_MIXED_32(7);
  RFL_TEST_MIXED_32(8);
};

struct Flattened257 {
  rfl::Flatten<Mixed129> first{};
  rfl::Flatten<MixedUpper128> second{};
};

struct NonMovableLeaf {
  int val;
  explicit NonMovableLeaf(int _v) : val(_v) {}
  NonMovableLeaf(const NonMovableLeaf&) = delete;
  NonMovableLeaf(NonMovableLeaf&&) = delete;
};

struct ConstAndNonMovableStruct {
  const int id;
  const std::string label;
  NonMovableLeaf leaf;
};

struct SmallAlt {
  int code = 42;
};

}  // namespace test_wide_struct_write

namespace rfl {
template <>
struct WireMetadata<test_wide_struct_write::WideMeta130> {
  static constexpr std::array<FieldWireMeta, 6> fields = {{
      {.name = "a0", .skip_write = true},
      {.name = "p3", .skip_write = true},
      {.name = "a4", .skip_write = true},
      {.name = "p7", .skip_write = true},
      {.name = "tail_skip_128", .skip_write = true},
      {.name = "tail_keep_129", .rename = "renamed_tail_129"},
  }};
};
}  // namespace rfl

namespace test_wide_struct_write {

namespace direct = rfl::internal::direct;

// ---------------------------------------------------------------------------
// Compile-time boundary & FieldMask checks
// ---------------------------------------------------------------------------

static_assert(direct::kMaxStructFields == 128U);
static_assert(direct::kMaxWriteStructFields == 256U);

static_assert(rfl::num_fields<Mixed128> == 128U);
static_assert(rfl::num_fields<Mixed129> == 129U);
static_assert(rfl::num_fields<Mixed240> == 240U);
static_assert(rfl::num_fields<Mixed256> == 256U);
static_assert(rfl::num_fields<CompactFlatStr129> == 129U);
static_assert(rfl::num_fields<WideMeta130> == 130U);

// Direct reader remains capped at 128; direct writer handles 1..256.
static_assert(direct::is_direct_struct_base_v<Mixed128, rfl::Processors<>>);
static_assert(
    direct::is_direct_write_struct_base_v<Mixed128, rfl::Processors<>>);
static_assert(
    rfl::json::internal::is_direct_json_write_root_v<Mixed128,
                                                     rfl::Processors<>>);
static_assert(
    rfl::json::internal::is_direct_json_read_root_v<Mixed128,
                                                    rfl::Processors<>>);

static_assert(!direct::is_direct_struct_base_v<Mixed129, rfl::Processors<>>);
static_assert(
    direct::is_direct_write_struct_base_v<Mixed129, rfl::Processors<>>);
static_assert(
    rfl::json::internal::is_direct_json_write_root_v<Mixed129,
                                                     rfl::Processors<>>);
static_assert(
    !rfl::json::internal::is_direct_json_read_root_v<Mixed129,
                                                     rfl::Processors<>>);

static_assert(!direct::is_direct_struct_base_v<Mixed240, rfl::Processors<>>);
static_assert(
    direct::is_direct_write_struct_base_v<Mixed240, rfl::Processors<>>);
static_assert(
    rfl::json::internal::is_direct_json_write_root_v<Mixed240,
                                                     rfl::Processors<>>);
static_assert(
    !rfl::json::internal::is_direct_json_read_root_v<Mixed240,
                                                     rfl::Processors<>>);

static_assert(!direct::is_direct_struct_base_v<Mixed256, rfl::Processors<>>);
static_assert(
    direct::is_direct_write_struct_base_v<Mixed256, rfl::Processors<>>);

// > 256 flattened fields cleanly falls back to DOM parser.
static_assert(
    !direct::is_direct_write_struct_base_v<Flattened257, rfl::Processors<>>);
static_assert(
    direct::is_direct_write_struct_base_v<Flattened140, rfl::Processors<>>);

// Compact 129-field struct hits the flat-string single-ensure path.
static_assert(
    rfl::json::internal::direct_struct_flat_str_fixed_v<CompactFlatStr129,
                                                        rfl::Processors<>>() >
    0U);

// Writer decouples from read-only const-field & move-reconstructibility gates.
static_assert(!direct::is_direct_struct_base_v<ConstAndNonMovableStruct,
                                               rfl::Processors<>>);
static_assert(direct::is_direct_write_struct_base_v<ConstAndNonMovableStruct,
                                                    rfl::Processors<>>);
static_assert(!direct::is_direct_struct_base_v<
              ConstAndNonMovableStruct, rfl::Processors<rfl::DefaultIfMissing>>);
static_assert(direct::is_direct_write_struct_base_v<
              ConstAndNonMovableStruct, rfl::Processors<rfl::DefaultIfMissing>>);

// Generalized FieldMask across 1..4 words (0, 63, 64, 127, 128, 191, 192, 255).
constexpr bool verify_field_mask_wide() {
  static_assert(direct::FieldMask<64>::kWords == 1U);
  static_assert(direct::FieldMask<65>::kWords == 2U);
  static_assert(direct::FieldMask<128>::kWords == 2U);
  static_assert(direct::FieldMask<129>::kWords == 3U);
  static_assert(direct::FieldMask<192>::kWords == 3U);
  static_assert(direct::FieldMask<193>::kWords == 4U);
  static_assert(direct::FieldMask<256>::kWords == 4U);

  direct::FieldMask<256> m{};
  if (m.any()) return false;
  m.set(0);
  m.set(63);
  m.set(64);
  m.set(127);
  m.set(128);
  m.set(191);
  m.set(192);
  m.set(255);
  if (!m.any()) return false;
  if (!m.test_c<0>() || !m.test_c<63>() || !m.test_c<64>() ||
      !m.test_c<127>() || !m.test_c<128>() || !m.test_c<191>() ||
      !m.test_c<192>() || !m.test_c<255>()) {
    return false;
  }
  if (m.test(1) || m.test(129) || m.test(254)) return false;
  m.clear(128);
  m.clear(255);
  if (m.test_c<128>() || m.test_c<255>()) return false;

  const auto all129 = direct::FieldMask<129>::all_low();
  if (!all129.test_c<0>() || !all129.test_c<64>() || !all129.test_c<127>() ||
      !all129.test_c<128>()) {
    return false;
  }
  const auto all256 = direct::FieldMask<256>::all_low();
  if (!all256.test_c<0>() || !all256.test_c<128>() || !all256.test_c<255>()) {
    return false;
  }
  if (all256.and_not(all256).any()) return false;
  return true;
}
static_assert(verify_field_mask_wide());

// ---------------------------------------------------------------------------
// Runtime tests: wide direct JSON write parity & round-trip
// ---------------------------------------------------------------------------

TEST(wide_struct_write, parity_128_129_240_256) {
  Mixed128 m128{};
  m128.s_10 = "quote\"back\\tab\tctrl\x01utf8_\xC3\xA9";
  EXPECT_EQ(rfl::json::write(m128),
            (rfl::json::internal::write_dom_str_fallback<Mixed128>(m128, 0)));
  const auto r128 = rfl::json::read<Mixed128>(rfl::json::write(m128));
  ASSERT_TRUE(r128.has_value()) << r128.error().what();
  EXPECT_EQ(rfl::json::write(*r128), rfl::json::write(m128));

  Mixed129 m129{};
  m129.s_43 = "escaped\n\"line\"\\end";
  m129.tail_map["extra"] = 42;
  const std::string j129 = rfl::json::write(m129);
  EXPECT_EQ(j129,
            (rfl::json::internal::write_dom_str_fallback<Mixed129>(m129, 0)));
  const auto r129 = rfl::json::read<Mixed129>(j129);
  ASSERT_TRUE(r129.has_value()) << r129.error().what();
  EXPECT_EQ(rfl::json::write(*r129), j129);

  Mixed240 m240{};
  m240.s_73 = "wide_\n\r\t\"\\";
  m240.oi_73 = 730;
  const std::string j240 = rfl::json::write(m240);
  EXPECT_EQ(j240,
            (rfl::json::internal::write_dom_str_fallback<Mixed240>(m240, 0)));
  EXPECT_EQ(rfl::json::write<rfl::SnakeCaseToCamelCase>(m240),
            (rfl::json::internal::write_dom_str_fallback<
                Mixed240, rfl::SnakeCaseToCamelCase>(m240, 0)));
  EXPECT_EQ(rfl::json::write<rfl::NoOptionals>(m240),
            (rfl::json::internal::write_dom_str_fallback<Mixed240,
                                                         rfl::NoOptionals>(
                m240, 0)));

  // Write-into, ostream, and pretty flag paths.
  std::string reused(4096, 'x');
  rfl::json::write(m240, reused);
  EXPECT_EQ(reused, j240);

  std::ostringstream oss;
  rfl::json::write(m240, oss);
  EXPECT_EQ(oss.str(), j240);

  EXPECT_EQ(rfl::json::write(m240, rfl::json::pretty),
            (rfl::json::internal::write_dom_str_fallback<Mixed240>(
                m240, rfl::json::pretty)));

  // Reader fallback round-trip at 240 fields.
  const auto r240 = rfl::json::read<Mixed240>(j240);
  ASSERT_TRUE(r240.has_value()) << r240.error().what();
  EXPECT_EQ(r240->cpp_tail_str.value(), m240.cpp_tail_str.value());
  EXPECT_EQ(r240->tail_map, m240.tail_map);
  EXPECT_EQ(r240->tail_int, 240);
  EXPECT_EQ(r240->tail_mode, WideMode::gamma);

  Mixed256 m256{};
  m256.s_83 = "slot_256";
  EXPECT_EQ(rfl::json::write(m256),
            (rfl::json::internal::write_dom_str_fallback<Mixed256>(m256, 0)));
}

TEST(wide_struct_write, compact_flat_str_129_and_wire_metadata_130) {
  CompactFlatStr129 clean{};
  EXPECT_EQ(rfl::json::write(clean),
            (rfl::json::internal::write_dom_str_fallback<CompactFlatStr129>(
                clean, 0)));

  // Exercise flat-string escape slow path on the 129th field.
  CompactFlatStr129 escaped{};
  escaped.z = "needs\"escape\\and\nnewline";
  EXPECT_EQ(rfl::json::write(escaped),
            (rfl::json::internal::write_dom_str_fallback<CompactFlatStr129>(
                escaped, 0)));

  // WireMetadata skip_write bits across words 0, 1, and 2 (indices 0,63,64,127,128).
  WideMeta130 meta{};
  const std::string jm = rfl::json::write(meta);
  EXPECT_EQ(jm,
            (rfl::json::internal::write_dom_str_fallback<WideMeta130>(meta, 0)));
  EXPECT_EQ(jm.find("\"a0\":"), std::string::npos);
  EXPECT_EQ(jm.find("\"p3\":"), std::string::npos);
  EXPECT_EQ(jm.find("\"a4\":"), std::string::npos);
  EXPECT_EQ(jm.find("\"p7\":"), std::string::npos);
  EXPECT_EQ(jm.find("\"tail_skip_128\":"), std::string::npos);
  EXPECT_NE(jm.find("\"renamed_tail_129\":129"), std::string::npos);
}

TEST(wide_struct_write, flatten_tagged_union_and_const_nonmovable) {
  Flattened140 f140{};
  EXPECT_EQ(
      rfl::json::write(f140),
      (rfl::json::internal::write_dom_str_fallback<Flattened140>(f140, 0)));

  Flattened257 f257{};
  EXPECT_EQ(
      rfl::json::write(f257),
      (rfl::json::internal::write_dom_str_fallback<Flattened257>(f257, 0)));

  using WideTU = rfl::TaggedUnion<"kind", Mixed129, SmallAlt>;
  WideTU tu = Mixed129{};
  EXPECT_EQ(rfl::json::write(tu),
            (rfl::json::internal::write_dom_str_fallback<WideTU>(tu, 0)));

  ConstAndNonMovableStruct cnd{7, "const_label", NonMovableLeaf{99}};
  EXPECT_EQ(
      rfl::json::write(cnd),
      (rfl::json::internal::write_dom_str_fallback<ConstAndNonMovableStruct>(
          cnd, 0)));
  EXPECT_EQ(rfl::json::write(cnd),
            "{\"id\":7,\"label\":\"const_label\",\"leaf\":{\"val\":99}}");
}

struct EscapedKeyAndExtraStruct {
  rfl::Rename<"key\"slash\\nl\n", int> first = 11;
  rfl::Omittable<int> maybe_empty;
  rfl::Rename<"caf\xC3\xA9", std::string> utf8_key = "latte";
  std::string plain = "ok";
  rfl::ExtraFields<std::string> extra;
};

struct LeadingExtraAndOptionalStruct {
  rfl::ExtraFields<int> extra;
  rfl::Omittable<int> a;
  rfl::Omittable<std::string> b;
  rfl::Skip<int> skipped = 77;
};

struct FlattenedWithExtra {
  rfl::Flatten<EscapedKeyAndExtraStruct> inner;
  int tail = 99;
};

struct SparseTaggedAlt {
  rfl::Omittable<int> x;
  rfl::Omittable<std::string> y;
  std::map<std::string, int> m;
};

TEST(wide_struct_write, escaped_keys_extra_fields_and_named_tuple_parity) {
  EscapedKeyAndExtraStruct esc{};
  esc.extra["dyn\"k"] = "v\\1";
  esc.extra["z"] = "2";
  EXPECT_EQ(
      rfl::json::write(esc),
      (rfl::json::internal::write_dom_str_fallback<EscapedKeyAndExtraStruct>(
          esc, 0)));

  LeadingExtraAndOptionalStruct lead{};
  EXPECT_EQ(rfl::json::write(lead),
            (rfl::json::internal::write_dom_str_fallback<
                LeadingExtraAndOptionalStruct>(lead, 0)));
  lead.b = "second";
  EXPECT_EQ(rfl::json::write(lead),
            (rfl::json::internal::write_dom_str_fallback<
                LeadingExtraAndOptionalStruct>(lead, 0)));
  lead.extra["e0"] = 5;
  EXPECT_EQ(rfl::json::write(lead),
            (rfl::json::internal::write_dom_str_fallback<
                LeadingExtraAndOptionalStruct>(lead, 0)));
  EXPECT_EQ(rfl::json::write<rfl::NoOptionals>(lead),
            (rfl::json::internal::write_dom_str_fallback<
                LeadingExtraAndOptionalStruct, rfl::NoOptionals>(lead, 0)));

  FlattenedWithExtra flat{.inner = esc, .tail = 99};
  EXPECT_EQ(rfl::json::write(flat),
            (rfl::json::internal::write_dom_str_fallback<FlattenedWithExtra>(
                flat, 0)));

  // NamedTuple with simple + escaped keys + optional fields (non-flat-str map).
  using NT = rfl::NamedTuple<
      rfl::Field<"k\"0", int>, rfl::Field<"opt1", std::optional<int>>,
      rfl::Field<"map2", std::map<std::string, int>>>;
  const NT nt{1, std::nullopt, std::map<std::string, int>{{"a", 2}}};
  EXPECT_EQ(rfl::json::write(nt),
            (rfl::json::internal::write_dom_str_fallback<NT>(nt, 0)));

  // TaggedUnion (_has_prefix=true) with all-Omittable leading fields.
  using SparseTU = rfl::TaggedUnion<"type", SparseTaggedAlt, SmallAlt>;
  SparseTU stu = SparseTaggedAlt{.x = rfl::omitted, .y = "hi", .m = {{"k", 3}}};
  EXPECT_EQ(rfl::json::write(stu),
            (rfl::json::internal::write_dom_str_fallback<SparseTU>(stu, 0)));
}

}  // namespace test_wide_struct_write
