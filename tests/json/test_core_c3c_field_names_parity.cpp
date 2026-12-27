#include <gtest/gtest.h>

#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

#include <rfl/AddStructName.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/Description.hpp>
#include <rfl/Field.hpp>
#include <rfl/Flatten.hpp>
#include <rfl/Literal.hpp>
#include <rfl/NamedTuple.hpp>
#include <rfl/Processors.hpp>
#include <rfl/Rename.hpp>
#include <rfl/field_names_t.hpp>
#include <rfl/internal/get_field_names.hpp>
#include <rfl/json/read.hpp>
#include <rfl/json/write.hpp>
#include <rfl/parsing/RecordSlots.hpp>
#include <rfl/wire.hpp>

namespace test_core_c3c_field_names_parity {

// 1. Empty struct
struct EmptyRec {};

// 2. Plain structs (1..N fields, leading underscores, const/mutable, pointers)
struct SingleField {
  int solo = 0;
};

struct PlainRec {
  int _leading = 0;
  double ratio_value = 0.0;
  bool is_active = false;
  std::string camelName;
  std::optional<int> maybe_n;
  const int fixed_const = 7;
  mutable int mut_counter = 3;
};

struct WithRawPtrMember {
  int* raw_ptr = nullptr;
  int tag = 0;
};

// 3. Nested structs
struct OuterScope {
  struct MiddleScope {
    struct DeepLeaf {
      int deep_x = 0;
      std::string deep_label;
    };
    DeepLeaf leaf;
    int mid_id = 0;
  };
  MiddleScope mid;
  bool top_flag = false;
};

// 4. Templated structs (single arg, multi-arg with nested templates, NTTP)
template <class T>
struct TemplatedSingle {
  int header = 0;
  T payload{};
};

template <class K, class V>
struct TemplatedMulti {
  K first_part{};
  V second_part{};
};

template <int Tag, bool Enabled>
struct TemplatedNttp {
  int nttp_val = Tag;
  bool nttp_flag = Enabled;
};

// 5. Anonymous-namespace structs (including nested anonymous struct)
namespace {

struct AnonSimple {
  int alpha = 0;
  std::string beta;
  rfl::Rename<"gamma-wire", int> gamma = 0;
};

struct AnonOuter {
  struct AnonInner {
    int inner_delta = 0;
    std::string inner_tag;
  };
  AnonInner nested;
  int outer_eps = 0;
};

}  // namespace

// 6. Rename + nested wrapper combinations
struct RenameComboRec {
  rfl::Rename<"wire-a", int> raw_a = 0;
  rfl::Rename<"$schema", std::string> dollar_field;
  rfl::Rename<"a.b:c", bool> punct_field = false;
  rfl::Description<"desc", rfl::Rename<"desc_wire", int>> described = 0;
  rfl::DefaultVal<rfl::Rename<"def_wire", int>> defaulted = 9;
  const rfl::Rename<"const_wire", int> const_renamed = 11;
  int plain_tail = 0;
};

// 7. Flatten combinations (single, multi, nested, empty, pointer, with Rename)
struct FlatLeafA {
  int fa0 = 0;
  rfl::Rename<"fa1-wire", std::string> fa1;
};

struct FlatLeafB {
  double fb0 = 0.0;
  bool fb1 = false;
};

struct FlatMid {
  rfl::Flatten<FlatLeafA> leaf_a;
  int mid_x = 0;
};

struct FlatOuter {
  rfl::Flatten<FlatMid> mid;
  rfl::Rename<"outer_renamed", int> orig_outer = 0;
  rfl::Flatten<FlatLeafB> leaf_b;
  std::string tail;
};

struct FlatDoubleNested {
  rfl::Flatten<rfl::Flatten<FlatLeafA>> dbl;
  int end_mark = 0;
};

struct FlatEmptyOnly {
  rfl::Flatten<EmptyRec> empty_part;
};

struct FlatEmptyAndPlain {
  rfl::Flatten<EmptyRec> empty_part;
  int kept = 0;
};

struct FlatPtrMember {
  rfl::Flatten<FlatLeafA*> ptr_flat;
  int after_ptr = 0;
};

// 8. Scaling 1..64 fields (crossing kRecordLookupThreshold=9, up to Wide64)
struct Fields4 {
  int f0 = 0, f1 = 0, f2 = 0, f3 = 0;
};

struct Fields9 {
  int f0 = 0, f1 = 0, f2 = 0, f3 = 0, f4 = 0, f5 = 0, f6 = 0, f7 = 0, f8 = 0;
};

struct Fields16 {
  int f0 = 0, f1 = 0, f2 = 0, f3 = 0, f4 = 0, f5 = 0, f6 = 0, f7 = 0;
  int f8 = 0, f9 = 0, f10 = 0, f11 = 0, f12 = 0, f13 = 0, f14 = 0, f15 = 0;
};

struct Wide64 {
  int i0 = 0, i1 = 0, i2 = 0, i3 = 0, i4 = 0, i5 = 0, i6 = 0, i7 = 0;
  int i8 = 0, i9 = 0, i10 = 0, i11 = 0, i12 = 0, i13 = 0, i14 = 0, i15 = 0;
  double d0 = 0, d1 = 0, d2 = 0, d3 = 0, d4 = 0, d5 = 0, d6 = 0, d7 = 0;
  double d8 = 0, d9 = 0, d10 = 0, d11 = 0, d12 = 0, d13 = 0, d14 = 0, d15 = 0;
  bool b0 = false, b1 = false, b2 = false, b3 = false, b4 = false, b5 = false,
       b6 = false, b7 = false;
  bool b8 = false, b9 = false, b10 = false, b11 = false, b12 = false,
       b13 = false, b14 = false, b15 = false;
  std::string s0, s1, s2, s3, s4, s5, s6, s7;
  std::string s8, s9, s10, s11, s12, s13, s14, s15;
};

// 9. wire::skip_input parity targets (plain fast path + flattened path)
struct SkipPlainRec {
  int secret = 42;
  int open = 0;
};

struct SkipFlatLeaf {
  int inner_secret = 77;
  int inner_open = 0;
};

struct SkipFlatOuter {
  rfl::Flatten<SkipFlatLeaf> inner;
  int outer_secret = 88;
  int outer_open = 0;
};

}  // namespace test_core_c3c_field_names_parity

template <>
inline constexpr bool
    rfl::wire::skip_input<test_core_c3c_field_names_parity::SkipPlainRec,
                          "secret"> = true;

template <>
inline constexpr bool
    rfl::wire::skip_input<test_core_c3c_field_names_parity::SkipFlatLeaf,
                          "inner_secret"> = true;

template <>
inline constexpr bool
    rfl::wire::skip_input<test_core_c3c_field_names_parity::SkipFlatOuter,
                          "outer_secret"> = true;

namespace test_core_c3c_field_names_parity {

// --- Compile-time field_names_t & internal::get_field_names parity ---

static_assert(std::is_same_v<rfl::field_names_t<EmptyRec>, rfl::Literal<>>);
static_assert(
    std::is_same_v<rfl::field_names_t<SingleField>, rfl::Literal<"solo">>);
static_assert(
    std::is_same_v<rfl::field_names_t<PlainRec>,
                   rfl::Literal<"_leading", "ratio_value", "is_active",
                                "camelName", "maybe_n", "fixed_const",
                                "mut_counter">>);
static_assert(std::is_same_v<rfl::field_names_t<WithRawPtrMember>,
                             rfl::Literal<"raw_ptr", "tag">>);

// Pointer & cvref stripping
static_assert(std::is_same_v<rfl::field_names_t<SingleField*>,
                             rfl::Literal<"solo">>);
static_assert(std::is_same_v<rfl::field_names_t<const SingleField*>,
                             rfl::Literal<"solo">>);
static_assert(std::is_same_v<rfl::field_names_t<SingleField* const>,
                             rfl::Literal<"solo">>);
static_assert(std::is_same_v<rfl::field_names_t<SingleField**>,
                             rfl::Literal<"solo">>);
static_assert(std::is_same_v<rfl::field_names_t<const SingleField&>,
                             rfl::Literal<"solo">>);

// Nested structs
static_assert(
    std::is_same_v<rfl::field_names_t<OuterScope::MiddleScope::DeepLeaf>,
                   rfl::Literal<"deep_x", "deep_label">>);
static_assert(std::is_same_v<rfl::field_names_t<OuterScope::MiddleScope>,
                             rfl::Literal<"leaf", "mid_id">>);
static_assert(std::is_same_v<rfl::field_names_t<OuterScope>,
                             rfl::Literal<"mid", "top_flag">>);

// Templated structs
static_assert(std::is_same_v<rfl::field_names_t<TemplatedSingle<int>>,
                             rfl::Literal<"header", "payload">>);
static_assert(
    std::is_same_v<rfl::field_names_t<TemplatedMulti<
                       std::vector<int>, std::map<std::string, int>>>,
                   rfl::Literal<"first_part", "second_part">>);
static_assert(std::is_same_v<rfl::field_names_t<TemplatedNttp<42, true>>,
                             rfl::Literal<"nttp_val", "nttp_flag">>);

// Anonymous-namespace structs
static_assert(std::is_same_v<rfl::field_names_t<AnonSimple>,
                             rfl::Literal<"alpha", "beta", "gamma-wire">>);
static_assert(std::is_same_v<rfl::field_names_t<AnonOuter::AnonInner>,
                             rfl::Literal<"inner_delta", "inner_tag">>);
static_assert(std::is_same_v<rfl::field_names_t<AnonOuter>,
                             rfl::Literal<"nested", "outer_eps">>);

// Rename + nested wrapper combinations
static_assert(
    std::is_same_v<
        rfl::field_names_t<RenameComboRec>,
        rfl::Literal<"wire-a", "$schema", "a.b:c", "desc_wire", "def_wire",
                     "const_wire", "plain_tail">>);

// Flatten combinations
static_assert(
    std::is_same_v<
        rfl::field_names_t<FlatOuter>,
        rfl::Literal<"fa0", "fa1-wire", "mid_x", "outer_renamed", "fb0", "fb1",
                     "tail">>);
static_assert(std::is_same_v<rfl::field_names_t<FlatDoubleNested>,
                             rfl::Literal<"fa0", "fa1-wire", "end_mark">>);
static_assert(
    std::is_same_v<rfl::field_names_t<FlatEmptyOnly>, rfl::Literal<>>);
static_assert(std::is_same_v<rfl::field_names_t<FlatEmptyAndPlain>,
                             rfl::Literal<"kept">>);
static_assert(std::is_same_v<rfl::field_names_t<FlatPtrMember>,
                             rfl::Literal<"fa0", "fa1-wire", "after_ptr">>);

// 1..64 fields
static_assert(std::is_same_v<rfl::field_names_t<Fields4>,
                             rfl::Literal<"f0", "f1", "f2", "f3">>);
static_assert(
    std::is_same_v<
        rfl::field_names_t<Fields9>,
        rfl::Literal<"f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8">>);
static_assert(
    std::is_same_v<
        rfl::field_names_t<Fields16>,
        rfl::Literal<"f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8",
                     "f9", "f10", "f11", "f12", "f13", "f14", "f15">>);
static_assert(
    std::is_same_v<
        rfl::field_names_t<Wide64>,
        rfl::Literal<
            "i0", "i1", "i2", "i3", "i4", "i5", "i6", "i7", "i8", "i9", "i10",
            "i11", "i12", "i13", "i14", "i15", "d0", "d1", "d2", "d3", "d4",
            "d5", "d6", "d7", "d8", "d9", "d10", "d11", "d12", "d13", "d14",
            "d15", "b0", "b1", "b2", "b3", "b4", "b5", "b6", "b7", "b8", "b9",
            "b10", "b11", "b12", "b13", "b14", "b15", "s0", "s1", "s2", "s3",
            "s4", "s5", "s6", "s7", "s8", "s9", "s10", "s11", "s12", "s13",
            "s14", "s15">>);

#ifndef REFLECTCPP_USE_CPP26_REFLECTION
// Direct cpp20::get_field_names<T>() value-returning API parity
constexpr auto kDirectPlainNames =
    rfl::internal::cpp20::get_field_names<SingleField>();
static_assert(
    std::is_same_v<std::remove_cvref_t<decltype(kDirectPlainNames)>,
                   rfl::Literal<"solo">>);
constexpr auto kDirectEmptyNames =
    rfl::internal::cpp20::get_field_names<EmptyRec>();
static_assert(
    std::is_same_v<std::remove_cvref_t<decltype(kDirectEmptyNames)>,
                   rfl::Literal<>>);
#endif

// wire::kSkipInputFlags fast path (non-flattened, void, empty) + flattened path
static_assert(
    rfl::wire::detail::kSkipInputFlags<SkipPlainRec,
                                       rfl::Literal<"secret", "open">, true,
                                       0U>[0]);
static_assert(
    !rfl::wire::detail::kSkipInputFlags<SkipPlainRec,
                                        rfl::Literal<"secret", "open">, true,
                                        0U>[1]);
static_assert(
    !rfl::wire::detail::kSkipInputFlags<void, rfl::Literal<"secret", "open">,
                                        true, 0U>[0]);
static_assert(
    rfl::wire::detail::kSkipInputFlags<EmptyRec, rfl::Literal<>, true, 0U>
        .empty());
static_assert(
    !rfl::wire::detail::kSkipInputFlags<
        SkipFlatOuter,
        rfl::Literal<"kind", "inner_secret", "inner_open", "outer_secret",
                     "outer_open">,
        true, 1U>[0]);
static_assert(
    rfl::wire::detail::kSkipInputFlags<
        SkipFlatOuter,
        rfl::Literal<"kind", "inner_secret", "inner_open", "outer_secret",
                     "outer_open">,
        true, 1U>[1]);
static_assert(
    !rfl::wire::detail::kSkipInputFlags<
        SkipFlatOuter,
        rfl::Literal<"kind", "inner_secret", "inner_open", "outer_secret",
                     "outer_open">,
        true, 1U>[2]);
static_assert(
    rfl::wire::detail::kSkipInputFlags<
        SkipFlatOuter,
        rfl::Literal<"kind", "inner_secret", "inner_open", "outer_secret",
                     "outer_open">,
        true, 1U>[3]);
static_assert(
    !rfl::wire::detail::kSkipInputFlags<
        SkipFlatOuter,
        rfl::Literal<"kind", "inner_secret", "inner_open", "outer_secret",
                     "outer_open">,
        true, 1U>[4]);
// Non-binding-preserving (reordered) flattened remap path
static_assert(
    rfl::wire::detail::kSkipInputFlags<
        SkipFlatOuter,
        rfl::Literal<"outer_open", "inner_secret", "outer_secret",
                     "inner_open">,
        false, 0U>[1]);
static_assert(
    rfl::wire::detail::kSkipInputFlags<
        SkipFlatOuter,
        rfl::Literal<"outer_open", "inner_secret", "outer_secret",
                     "inner_open">,
        false, 0U>[2]);
static_assert(
    !rfl::wire::detail::kSkipInputFlags<
        SkipFlatOuter,
        rfl::Literal<"outer_open", "inner_secret", "outer_secret",
                     "inner_open">,
        false, 0U>[0]);

// --- Runtime JSON round-trip & RecordCore::kNameBlob parity ---

TEST(core_c3c_field_names_parity, nested_templated_and_anonymous_roundtrip) {
  const OuterScope outer{
      .mid = {.leaf = {.deep_x = 12, .deep_label = "leaf"}, .mid_id = 34},
      .top_flag = true};
  const auto outer_json = rfl::json::write(outer);
  EXPECT_EQ(
      outer_json,
      R"({"mid":{"leaf":{"deep_x":12,"deep_label":"leaf"},"mid_id":34},"top_flag":true})");
  const auto outer_rt = rfl::json::read<OuterScope>(outer_json);
  ASSERT_TRUE(outer_rt) << outer_rt.error().what();
  EXPECT_EQ(outer_rt->mid.leaf.deep_x, 12);
  EXPECT_EQ(outer_rt->mid.leaf.deep_label, "leaf");
  EXPECT_EQ(outer_rt->mid.mid_id, 34);
  EXPECT_TRUE(outer_rt->top_flag);

  using MultiT =
      TemplatedMulti<std::vector<int>, std::map<std::string, int>>;
  const MultiT multi{.first_part = {1, 2, 3}, .second_part = {{"k", 9}}};
  const auto multi_json = rfl::json::write(multi);
  EXPECT_EQ(multi_json, R"({"first_part":[1,2,3],"second_part":{"k":9}})");
  const auto multi_rt = rfl::json::read<MultiT>(multi_json);
  ASSERT_TRUE(multi_rt) << multi_rt.error().what();
  EXPECT_EQ(multi_rt->first_part.size(), 3U);
  EXPECT_EQ(multi_rt->second_part.at("k"), 9);

  const TemplatedNttp<42, true> nttp{};
  const auto nttp_rt =
      rfl::json::read<TemplatedNttp<42, true>>(rfl::json::write(nttp));
  ASSERT_TRUE(nttp_rt) << nttp_rt.error().what();
  EXPECT_EQ(nttp_rt->nttp_val, 42);
  EXPECT_TRUE(nttp_rt->nttp_flag);

  const AnonSimple anon{.alpha = 5, .beta = "hi", .gamma = 99};
  const auto anon_json = rfl::json::write(anon);
  EXPECT_EQ(anon_json, R"({"alpha":5,"beta":"hi","gamma-wire":99})");
  const auto anon_rt = rfl::json::read<AnonSimple>(anon_json);
  ASSERT_TRUE(anon_rt) << anon_rt.error().what();
  EXPECT_EQ(anon_rt->alpha, 5);
  EXPECT_EQ(anon_rt->beta, "hi");
  EXPECT_EQ(anon_rt->gamma.value(), 99);

  const AnonOuter anon_outer{.nested = {.inner_delta = 7, .inner_tag = "ok"},
                             .outer_eps = 8};
  const auto ao_rt =
      rfl::json::read<AnonOuter>(rfl::json::write(anon_outer));
  ASSERT_TRUE(ao_rt) << ao_rt.error().what();
  EXPECT_EQ(ao_rt->nested.inner_delta, 7);
  EXPECT_EQ(ao_rt->nested.inner_tag, "ok");
  EXPECT_EQ(ao_rt->outer_eps, 8);
}

TEST(core_c3c_field_names_parity, rename_flatten_empty_and_skip_input) {
  const auto renamed = rfl::json::read<RenameComboRec>(
      R"({"wire-a":1,"$schema":"s","a.b:c":true,"desc_wire":4,"const_wire":11,"plain_tail":99})");
  ASSERT_TRUE(renamed) << renamed.error().what();
  EXPECT_EQ(renamed->raw_a.value(), 1);
  EXPECT_EQ(renamed->dollar_field.value(), "s");
  EXPECT_TRUE(renamed->punct_field.value());
  EXPECT_EQ(renamed->described.value().value(), 4);
  EXPECT_EQ(renamed->defaulted.value().value(), 9);
  EXPECT_EQ(renamed->const_renamed.value(), 11);
  EXPECT_EQ(renamed->plain_tail, 99);

  const FlatOuter flat{
      .mid = FlatMid{.leaf_a = FlatLeafA{.fa0 = 10, .fa1 = "a1"}, .mid_x = 20},
      .orig_outer = 30,
      .leaf_b = FlatLeafB{.fb0 = 1.5, .fb1 = true},
      .tail = "end"};
  const auto flat_json = rfl::json::write(flat);
  EXPECT_EQ(
      flat_json,
      R"({"fa0":10,"fa1-wire":"a1","mid_x":20,"outer_renamed":30,"fb0":1.5,"fb1":true,"tail":"end"})");
  const auto flat_rt = rfl::json::read<FlatOuter>(flat_json);
  ASSERT_TRUE(flat_rt) << flat_rt.error().what();
  EXPECT_EQ(flat_rt->mid.value().leaf_a.value().fa0, 10);
  EXPECT_EQ(flat_rt->mid.value().leaf_a.value().fa1.value(), "a1");
  EXPECT_EQ(flat_rt->mid.value().mid_x, 20);
  EXPECT_EQ(flat_rt->orig_outer.value(), 30);
  EXPECT_DOUBLE_EQ(flat_rt->leaf_b.value().fb0, 1.5);
  EXPECT_TRUE(flat_rt->leaf_b.value().fb1);
  EXPECT_EQ(flat_rt->tail, "end");

  const auto empty_rt = rfl::json::read<EmptyRec>("{}");
  ASSERT_TRUE(empty_rt) << empty_rt.error().what();
  EXPECT_EQ(rfl::json::write(*empty_rt), "{}");

  const auto flat_empty = rfl::json::read<FlatEmptyAndPlain>(R"({"kept":77})");
  ASSERT_TRUE(flat_empty) << flat_empty.error().what();
  EXPECT_EQ(flat_empty->kept, 77);

  const auto skip_plain =
      rfl::json::read<SkipPlainRec>(R"({"secret":999,"open":12})");
  ASSERT_TRUE(skip_plain) << skip_plain.error().what();
  EXPECT_EQ(skip_plain->secret, 42);
  EXPECT_EQ(skip_plain->open, 12);

  const auto skip_flat =
      rfl::json::read<SkipFlatOuter, rfl::AddStructName<"kind">>(
          R"({"kind":"SkipFlatOuter","inner_secret":1,"inner_open":2,"outer_secret":3,"outer_open":4})");
  ASSERT_TRUE(skip_flat) << skip_flat.error().what();
  EXPECT_EQ(skip_flat->inner.value().inner_secret, 77);
  EXPECT_EQ(skip_flat->inner.value().inner_open, 2);
  EXPECT_EQ(skip_flat->outer_secret, 88);
  EXPECT_EQ(skip_flat->outer_open, 4);
}

TEST(core_c3c_field_names_parity, scaling_1_to_64_wide64_and_packed_name_blob) {
  const auto f9 = rfl::json::read<Fields9>(
      R"({"f8":8,"f0":0,"f4":4,"f1":1,"f7":7,"f2":2,"f6":6,"f3":3,"f5":5})");
  ASSERT_TRUE(f9) << f9.error().what();
  EXPECT_EQ(f9->f0, 0);
  EXPECT_EQ(f9->f8, 8);

  const Wide64 w{
      0,    1,    2,    3,    4,    5,    6,    7,    8,    9,    10,   11,
      12,   13,   14,   15,   0.5,  1.5,  2.5,  3.5,  4.5,  5.5,  6.5,  7.5,
      8.5,  9.5,  10.5, 11.5, 12.5, 13.5, 14.5, 15.5, true, false, true, false,
      true, false, true, false, true, false, true, false, true, false, true,
      false, "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8", "s9", "s10",
      "s11", "s12", "s13", "s14", "s15"};
  const std::string wire = rfl::json::write(w);
  const auto rt = rfl::json::read<Wide64>(wire);
  ASSERT_TRUE(rt) << rt.error().what();
  EXPECT_EQ(rt->i0, 0);
  EXPECT_EQ(rt->i15, 15);
  EXPECT_DOUBLE_EQ(rt->d0, 0.5);
  EXPECT_DOUBLE_EQ(rt->d15, 15.5);
  EXPECT_TRUE(rt->b0);
  EXPECT_FALSE(rt->b15);
  EXPECT_EQ(rt->s0, "s0");
  EXPECT_EQ(rt->s15, "s15");
  EXPECT_EQ(rfl::json::write(*rt), wire);

  // Verify RecordCore::kNameBlob holds exact null-terminated field names.
  using WideCore = rfl::parsing::RecordSlotsFor<Wide64, rfl::Processors<>>;
  EXPECT_EQ(std::string_view(WideCore::kNameBlob.data() +
                                 WideCore::kNameOffsets[0],
                             2),
            "i0");
  EXPECT_EQ(WideCore::kNameBlob[WideCore::kNameOffsets[0] + 2], '\0');
  EXPECT_EQ(std::string_view(WideCore::kNameBlob.data() +
                                 WideCore::kNameOffsets[63],
                             3),
            "s15");
  EXPECT_EQ(WideCore::kNameBlob[WideCore::kNameOffsets[63] + 3], '\0');
}

}  // namespace test_core_c3c_field_names_parity
