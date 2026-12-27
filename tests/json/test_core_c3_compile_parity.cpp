#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <type_traits>
#include <vector>

#include <rfl/AddStructName.hpp>
#include <rfl/DefaultIfMissing.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/ExtraFields.hpp>
#include <rfl/Field.hpp>
#include <rfl/Flatten.hpp>
#include <rfl/Literal.hpp>
#include <rfl/NamedTuple.hpp>
#include <rfl/NoFieldNames.hpp>
#include <rfl/NoOptionals.hpp>
#include <rfl/Processors.hpp>
#include <rfl/Rename.hpp>
#include <rfl/Variant.hpp>
#include <rfl/get.hpp>
#include <rfl/json/read.hpp>
#include <rfl/json/write.hpp>
#include <rfl/wire.hpp>

namespace test_core_c3_compile_parity {

struct EmptyRecord {};

struct PlainLeaf {
  int x = 0;
  std::string label;
  std::optional<int> opt;
};

struct NestedLiveRecord {
  PlainLeaf direct;
  std::optional<PlainLeaf> maybe_leaf;
  std::vector<PlainLeaf> items;
};

struct RawModeRecord {
  rfl::DefaultVal<int> count = 7;
  rfl::Rename<"wire_name", std::string> name;
  const int fixed = 11;
  rfl::ExtraFields<int> extras;
};

struct SkippedDirectRecord {
  int secret = 42;
  int visible = 0;
};

struct FlatInnerSkipped {
  int hidden = 99;
  int shown = 0;
};

struct FlatOuterSkipped {
  rfl::Flatten<FlatInnerSkipped> inner;
  std::string tag;
};

struct DefaultedRecord {
  int a = 10;
  std::string b = "default_b";
};

}  // namespace test_core_c3_compile_parity

template <>
inline constexpr bool rfl::wire::skip_input<
    test_core_c3_compile_parity::SkippedDirectRecord, "secret"> = true;

template <>
inline constexpr bool rfl::wire::skip_input<
    test_core_c3_compile_parity::FlatInnerSkipped, "hidden"> = true;

namespace test_core_c3_compile_parity {

// Compile-time invariants for named_tuple_names_t & PolicyNTP parity.
static_assert(std::is_same_v<rfl::wire::detail::named_tuple_names_t<rfl::NamedTuple<>>,
                             rfl::Literal<>>);
static_assert(
    std::is_same_v<rfl::wire::detail::named_tuple_names_t<
                       rfl::NamedTuple<rfl::Field<"a", int>,
                                       rfl::Field<"b", std::string>>>,
                   rfl::Literal<"a", "b">>);
static_assert(
    std::is_same_v<rfl::wire::detail::named_tuple_names_t<
                       const rfl::NamedTuple<rfl::Field<"k", int>>&>,
                   rfl::Literal<"k">>);

template <class ProcessorsType>
consteval bool policy_probe_matches_populated_named_tuple() {
  using EmptyNTP = rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                                        rfl::NamedTuple<>, ProcessorsType>;
  using PopulatedNTP =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                           rfl::NamedTuple<rfl::Field<"x", int>>,
                           ProcessorsType>;
  return EmptyNTP::all_required_ == PopulatedNTP::all_required_ &&
         EmptyNTP::ignore_empty_containers_ ==
             PopulatedNTP::ignore_empty_containers_ &&
         EmptyNTP::no_field_names_ == PopulatedNTP::no_field_names_;
}

static_assert(policy_probe_matches_populated_named_tuple<rfl::Processors<>>());
static_assert(
    policy_probe_matches_populated_named_tuple<rfl::Processors<rfl::NoOptionals>>());
static_assert(
    policy_probe_matches_populated_named_tuple<rfl::Processors<rfl::NoFieldNames>>());
static_assert(policy_probe_matches_populated_named_tuple<
              rfl::Processors<rfl::NoOptionals, rfl::NoFieldNames>>());

static_assert(
    rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, PlainLeaf,
                         rfl::Processors<>>::expected_tok_mask() ==
    rfl::parsing::detail::TokMask::kObject);
static_assert(
    rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, PlainLeaf,
                         rfl::Processors<rfl::NoFieldNames>>::expected_tok_mask() ==
    rfl::parsing::detail::TokMask::kArray);
static_assert(
    rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, PlainLeaf,
                         rfl::Processors<>>::supports_read_into());

static_assert(
    rfl::wire::skip_input_at<
        SkippedDirectRecord,
        rfl::internal::processed_t<SkippedDirectRecord, rfl::Processors<>>, 0U,
        rfl::Processors<>>());
static_assert(
    !rfl::wire::skip_input_at<
        SkippedDirectRecord,
        rfl::internal::processed_t<SkippedDirectRecord, rfl::Processors<>>, 1U,
        rfl::Processors<>>());

TEST(core_c3_compile_parity, plain_and_nested_live_read_roundtrip) {
  const auto parsed = rfl::json::read<NestedLiveRecord>(
      R"({"direct":{"x":3,"label":"a","opt":9},"maybe_leaf":{"x":4,"label":"b"},"items":[{"x":5,"label":"c"}]})");
  ASSERT_TRUE(parsed) << parsed.error().what();
  EXPECT_EQ(parsed->direct.x, 3);
  EXPECT_EQ(parsed->direct.label, "a");
  ASSERT_TRUE(parsed->direct.opt.has_value());
  EXPECT_EQ(*parsed->direct.opt, 9);
  ASSERT_TRUE(parsed->maybe_leaf.has_value());
  EXPECT_EQ(parsed->maybe_leaf->x, 4);
  EXPECT_FALSE(parsed->maybe_leaf->opt.has_value());
  ASSERT_EQ(parsed->items.size(), 1U);
  EXPECT_EQ(parsed->items[0].x, 5);
  EXPECT_EQ(parsed->items[0].label, "c");

  const auto wrong_kind = rfl::json::read<NestedLiveRecord>(
      R"({"direct":123,"items":[]})");
  EXPECT_FALSE(wrong_kind.has_value());
}

TEST(core_c3_compile_parity, raw_mode_default_rename_const_and_extras) {
  const auto parsed = rfl::json::read<RawModeRecord>(
      R"({"wire_name":"ok","fixed":99,"extra_k":12})");
  ASSERT_TRUE(parsed) << parsed.error().what();
  EXPECT_EQ(parsed->count.value(), 7);
  EXPECT_EQ(parsed->name.value(), "ok");
  EXPECT_EQ(parsed->fixed, 99);
  EXPECT_EQ(parsed->extras.get("extra_k").value(), 12);
}

TEST(core_c3_compile_parity, empty_struct_and_direct_named_tuple) {
  const auto empty_res = rfl::json::read<EmptyRecord>("{}");
  ASSERT_TRUE(empty_res) << empty_res.error().what();
  EXPECT_EQ(rfl::json::write(*empty_res), "{}");

  using DirectNT =
      rfl::NamedTuple<rfl::Field<"k", int>, rfl::Field<"v", std::string>>;
  const auto nt_res = rfl::json::read<DirectNT>(R"({"k":8,"v":"hi"})");
  ASSERT_TRUE(nt_res) << nt_res.error().what();
  EXPECT_EQ(rfl::get<"k">(*nt_res), 8);
  EXPECT_EQ(rfl::get<"v">(*nt_res), "hi");
}

TEST(core_c3_compile_parity, no_optionals_no_field_names_and_default_if_missing) {
  const auto missing_opt =
      rfl::json::read<PlainLeaf, rfl::NoOptionals>(R"({"x":1,"label":"m"})");
  EXPECT_FALSE(missing_opt.has_value());

  const auto present_opt = rfl::json::read<PlainLeaf, rfl::NoOptionals>(
      R"({"x":1,"label":"m","opt":null})");
  ASSERT_TRUE(present_opt) << present_opt.error().what();
  EXPECT_FALSE(present_opt->opt.has_value());

  const auto pos =
      rfl::json::read<PlainLeaf, rfl::NoFieldNames>(R"([12,"pos",34])");
  ASSERT_TRUE(pos) << pos.error().what();
  EXPECT_EQ(pos->x, 12);
  EXPECT_EQ(pos->label, "pos");
  ASSERT_TRUE(pos->opt.has_value());
  EXPECT_EQ(*pos->opt, 34);

  using VarT = rfl::Variant<PlainLeaf, int>;
  const auto var_obj = rfl::json::read<VarT>(R"({"x":2,"label":"v"})");
  ASSERT_TRUE(var_obj) << var_obj.error().what();
  ASSERT_TRUE(rfl::holds_alternative<PlainLeaf>(*var_obj));
  EXPECT_EQ(rfl::get<PlainLeaf>(*var_obj).x, 2);

  const auto var_pos =
      rfl::json::read<VarT, rfl::NoFieldNames>(R"([6,"vp",null])");
  ASSERT_TRUE(var_pos) << var_pos.error().what();
  ASSERT_TRUE(rfl::holds_alternative<PlainLeaf>(*var_pos));
  EXPECT_EQ(rfl::get<PlainLeaf>(*var_pos).x, 6);

  const auto def_res =
      rfl::json::read<DefaultedRecord, rfl::DefaultIfMissing>(R"({"a":55})");
  ASSERT_TRUE(def_res) << def_res.error().what();
  EXPECT_EQ(def_res->a, 55);
  EXPECT_EQ(def_res->b, "default_b");
}

TEST(core_c3_compile_parity, wire_skip_input_direct_flatten_and_add_struct_name) {
  const auto direct = rfl::json::read<SkippedDirectRecord>(
      R"({"secret":999,"visible":5})");
  ASSERT_TRUE(direct) << direct.error().what();
  EXPECT_EQ(direct->secret, 42);
  EXPECT_EQ(direct->visible, 5);

  const auto flat = rfl::json::read<FlatOuterSkipped>(
      R"({"hidden":123,"shown":7,"tag":"t"})");
  ASSERT_TRUE(flat) << flat.error().what();
  EXPECT_EQ(flat->inner.value().hidden, 99);
  EXPECT_EQ(flat->inner.value().shown, 7);
  EXPECT_EQ(flat->tag, "t");

  const auto prefixed =
      rfl::json::read<FlatOuterSkipped, rfl::AddStructName<"kind">>(
          R"({"kind":"FlatOuterSkipped","hidden":123,"shown":8,"tag":"p"})");
  ASSERT_TRUE(prefixed) << prefixed.error().what();
  EXPECT_EQ(prefixed->inner.value().hidden, 99);
  EXPECT_EQ(prefixed->inner.value().shown, 8);
  EXPECT_EQ(prefixed->tag, "p");
}

}  // namespace test_core_c3_compile_parity
