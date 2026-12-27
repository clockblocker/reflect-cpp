#include <gtest/gtest.h>

#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <variant>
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
#include <rfl/json/to_schema.hpp>
#include <rfl/json/write.hpp>
#include <rfl/parsing/NamedTupleParser.hpp>
#include <rfl/parsing/RecordPolicy.hpp>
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

struct PlainPoint {
  int x = 0;
  int y = 0;
};

struct BoxX {
  int x = 0;
};

struct ReflectedBoxX {
  using ReflectionType = rfl::NamedTuple<rfl::Field<"x", int>>;
  int x = 0;
  ReflectedBoxX() = default;
  explicit ReflectedBoxX(const ReflectionType& _r) : x(rfl::get<"x">(_r)) {}
  ReflectionType reflection() const {
    return ReflectionType(rfl::Field<"x", int>(x));
  }
};

struct CustomEmptyNtMinimalProc {
  static constexpr bool is_marker_processor = true;
};

struct CustomEmptyNtPoisonedFlagsProc {
  static constexpr bool is_marker_processor = true;
};

struct CustomSpecificNtProc {
  static constexpr bool is_marker_processor = true;
};

struct CustomFormatWideNtProc {
  static constexpr bool is_marker_processor = true;
};

}  // namespace test_core_c3_compile_parity

namespace rfl::parsing {

// Case 1: User specializes Parser<R, W, NamedTuple<>, P> without inheriting
// NamedTupleParser (no all_required_ / ignore_empty_containers_ /
// no_field_names_ / DefaultNamedTupleDispatch). Unrelated aggregates must
// still compile and keep normal codec flags & token masks.
template <>
struct Parser<rfl::json::Reader, rfl::json::Writer, rfl::NamedTuple<>,
              rfl::Processors<
                  test_core_c3_compile_parity::CustomEmptyNtMinimalProc>> {
  using InputVarType = typename rfl::json::Reader::InputVarType;

  static Result<rfl::NamedTuple<>> read(const rfl::json::Reader& _r,
                                        const InputVarType& _var) {
    auto s = _r.template to_basic_type<std::string>(_var);
    if (!s || *s != "EMPTY") {
      return error("Expected EMPTY sentinel.");
    }
    return rfl::NamedTuple<>{};
  }

  template <class P>
  static void write(const rfl::json::Writer& _w, const rfl::NamedTuple<>&,
                    const P& _parent) {
    Parent<rfl::json::Writer>::add_value(_w, std::string("EMPTY"), _parent);
  }
};

// Case 2: User specializes Parser<R, W, NamedTuple<>, P> inheriting
// NamedTupleParser with poisoned flags (all_required=true, ignore_empty=true,
// no_field_names=true) + DefaultNamedTupleDispatch. Must NOT corrupt record
// flags, expected_tok_mask, variant first-success order, or schema policy for
// unrelated aggregates.
template <>
struct Parser<rfl::json::Reader, rfl::json::Writer, rfl::NamedTuple<>,
              rfl::Processors<
                  test_core_c3_compile_parity::CustomEmptyNtPoisonedFlagsProc>>
    : public NamedTupleParser<
          rfl::json::Reader, rfl::json::Writer,
          /*_ignore_empty_containers=*/true,
          /*_all_required=*/true,
          /*_no_field_names=*/true,
          rfl::Processors<
              test_core_c3_compile_parity::CustomEmptyNtPoisonedFlagsProc>> {
  using DefaultNamedTupleDispatch = Parser;
};

// Case 3: User specializes Parser<R, W, NamedTuple<Field<"x", int>>, P> for a
// specific concrete NamedTuple. Direct NamedTuple and ReflectionType structs
// must invoke the hook; matching-shape plain aggregates must remain unaffected.
template <>
struct Parser<rfl::json::Reader, rfl::json::Writer,
              rfl::NamedTuple<rfl::Field<"x", int>>,
              rfl::Processors<
                  test_core_c3_compile_parity::CustomSpecificNtProc>> {
  using NT = rfl::NamedTuple<rfl::Field<"x", int>>;
  using InputVarType = typename rfl::json::Reader::InputVarType;

  static Result<NT> read(const rfl::json::Reader& _r,
                         const InputVarType& _var) {
    auto v = _r.template to_basic_type<int>(_var);
    if (!v) return error(std::move(v).error());
    return NT(rfl::Field<"x", int>(*v));
  }

  template <class P>
  static void write(const rfl::json::Writer& _w, const NT& _nt,
                    const P& _parent) {
    Parent<rfl::json::Writer>::add_value(_w, rfl::get<"x">(_nt), _parent);
  }
};

// Case 4: Third-party / format-wide variadic NamedTuple Parser specialization
// inheriting NamedTupleParser without internal DefaultNamedTupleDispatch.
// RecordReaderPolicy must honor its flags and conservatively report
// default_named_tuple_dispatch == false (TokMask::kAny).
template <class... FieldTypes>
  requires AreReaderAndWriter<rfl::json::Reader, rfl::json::Writer,
                              rfl::NamedTuple<FieldTypes...>>
struct Parser<rfl::json::Reader, rfl::json::Writer,
              rfl::NamedTuple<FieldTypes...>,
              rfl::Processors<
                  test_core_c3_compile_parity::CustomFormatWideNtProc>>
    : public NamedTupleParser<
          rfl::json::Reader, rfl::json::Writer,
          /*_ignore_empty_containers=*/false,
          /*_all_required=*/true,
          /*_no_field_names=*/false,
          rfl::Processors<
              test_core_c3_compile_parity::CustomFormatWideNtProc>,
          FieldTypes...> {};

}  // namespace rfl::parsing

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
  using Policy = rfl::parsing::RecordReaderPolicy<rfl::json::Reader,
                                                  rfl::json::Writer,
                                                  ProcessorsType>;
  using PopulatedNTP =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                           rfl::NamedTuple<rfl::Field<"x", int>>,
                           ProcessorsType>;
  return Policy::all_required == PopulatedNTP::all_required_ &&
         Policy::ignore_empty_containers ==
             PopulatedNTP::ignore_empty_containers_ &&
         Policy::no_field_names == PopulatedNTP::no_field_names_ &&
         Policy::default_named_tuple_dispatch;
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

// Compile-time customization isolation checks for RecordReaderPolicy.
static_assert(
    !rfl::parsing::RecordReaderPolicy<
        rfl::json::Reader, rfl::json::Writer,
        rfl::Processors<CustomEmptyNtMinimalProc>>::all_required);
static_assert(
    rfl::parsing::RecordReaderPolicy<
        rfl::json::Reader, rfl::json::Writer,
        rfl::Processors<CustomEmptyNtMinimalProc>>::default_named_tuple_dispatch);
static_assert(
    rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, PlainLeaf,
                         rfl::Processors<CustomEmptyNtMinimalProc>>::
        expected_tok_mask() == rfl::parsing::detail::TokMask::kObject);

static_assert(
    !rfl::parsing::RecordReaderPolicy<
        rfl::json::Reader, rfl::json::Writer,
        rfl::Processors<CustomEmptyNtPoisonedFlagsProc>>::all_required);
static_assert(
    !rfl::parsing::RecordReaderPolicy<
        rfl::json::Reader, rfl::json::Writer,
        rfl::Processors<CustomEmptyNtPoisonedFlagsProc>>::ignore_empty_containers);
static_assert(
    !rfl::parsing::RecordReaderPolicy<
        rfl::json::Reader, rfl::json::Writer,
        rfl::Processors<CustomEmptyNtPoisonedFlagsProc>>::no_field_names);
static_assert(
    rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, PlainPoint,
                         rfl::Processors<CustomEmptyNtPoisonedFlagsProc>>::
        expected_tok_mask() == rfl::parsing::detail::TokMask::kObject);
static_assert(
    !rfl::parsing::schema::detail::policy_for_codec<
        rfl::json::Reader, rfl::json::Writer,
        rfl::Processors<CustomEmptyNtPoisonedFlagsProc>>()
         .all_required);
static_assert(
    !rfl::parsing::schema::detail::policy_for_codec<
        rfl::json::Reader, rfl::json::Writer,
        rfl::Processors<CustomEmptyNtPoisonedFlagsProc>>()
         .ignore_empty_containers);

static_assert(
    rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, BoxX,
                         rfl::Processors<CustomSpecificNtProc>>::
        expected_tok_mask() == rfl::parsing::detail::TokMask::kObject);
static_assert(
    rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, ReflectedBoxX,
                         rfl::Processors<CustomSpecificNtProc>>::
        expected_tok_mask() == rfl::parsing::detail::TokMask::kAny);

static_assert(
    rfl::parsing::RecordReaderPolicy<
        rfl::json::Reader, rfl::json::Writer,
        rfl::Processors<CustomFormatWideNtProc>>::all_required);
static_assert(
    !rfl::parsing::RecordReaderPolicy<
        rfl::json::Reader, rfl::json::Writer,
        rfl::Processors<CustomFormatWideNtProc>>::default_named_tuple_dispatch);
static_assert(
    rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, PlainLeaf,
                         rfl::Processors<CustomFormatWideNtProc>>::
        expected_tok_mask() == rfl::parsing::detail::TokMask::kAny);
static_assert(
    rfl::parsing::schema::detail::policy_for_codec<
        rfl::json::Reader, rfl::json::Writer,
        rfl::Processors<CustomFormatWideNtProc>>()
        .all_required);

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

TEST(core_c3_compile_parity, empty_named_tuple_specialization_isolated_from_aggregates) {
  // Minimal Parser<..., NamedTuple<>, P> without NamedTupleParser flags:
  // unrelated aggregates still compile & read normally; direct NamedTuple<>
  // and variant<NamedTuple<>, std::string> still invoke the user hook.
  const auto leaf = rfl::json::read<PlainLeaf, CustomEmptyNtMinimalProc>(
      R"({"x":3,"label":"ok"})");
  ASSERT_TRUE(leaf) << leaf.error().what();
  EXPECT_EQ(leaf->x, 3);
  EXPECT_EQ(leaf->label, "ok");
  EXPECT_FALSE(leaf->opt.has_value());

  const auto empty_rec =
      rfl::json::read<EmptyRecord, CustomEmptyNtMinimalProc>("{}");
  ASSERT_TRUE(empty_rec) << empty_rec.error().what();

  const auto empty_nt =
      rfl::json::read<rfl::NamedTuple<>, CustomEmptyNtMinimalProc>("\"EMPTY\"");
  ASSERT_TRUE(empty_nt) << empty_nt.error().what();

  using NtVar = std::variant<rfl::NamedTuple<>, std::string>;
  const auto nt_var =
      rfl::json::read<NtVar, CustomEmptyNtMinimalProc>("\"EMPTY\"");
  ASSERT_TRUE(nt_var) << nt_var.error().what();
  EXPECT_TRUE(std::holds_alternative<rfl::NamedTuple<>>(*nt_var));

  // Poisoned-flags Parser<..., NamedTuple<>, P> must NOT flip record flags or
  // variant first-success order for unrelated aggregates.
  const auto leaf_ok =
      rfl::json::read<PlainLeaf, CustomEmptyNtPoisonedFlagsProc>(
          R"({"x":4,"label":"fine"})");
  ASSERT_TRUE(leaf_ok) << leaf_ok.error().what();
  EXPECT_FALSE(leaf_ok->opt.has_value());

  using PtOrMap = std::variant<PlainPoint, std::map<std::string, int>>;
  const auto pt_var =
      rfl::json::read<PtOrMap, CustomEmptyNtPoisonedFlagsProc>(
          R"({"x":1,"y":2})");
  ASSERT_TRUE(pt_var) << pt_var.error().what();
  ASSERT_TRUE(std::holds_alternative<PlainPoint>(*pt_var));
  EXPECT_EQ(std::get<PlainPoint>(*pt_var).x, 1);
  EXPECT_EQ(std::get<PlainPoint>(*pt_var).y, 2);
}

TEST(core_c3_compile_parity, specific_and_format_wide_named_tuple_specializations) {
  // Specific concrete NamedTuple<Field<"x", int>> specialization:
  // matching-shape plain aggregate BoxX remains unaffected; direct NamedTuple
  // and ReflectionType struct invoke the user hook with variant first-success
  // preserved.
  const auto box =
      rfl::json::read<BoxX, CustomSpecificNtProc>(R"({"x":7})");
  ASSERT_TRUE(box) << box.error().what();
  EXPECT_EQ(box->x, 7);

  using SpecNT = rfl::NamedTuple<rfl::Field<"x", int>>;
  const auto direct_nt =
      rfl::json::read<SpecNT, CustomSpecificNtProc>("42");
  ASSERT_TRUE(direct_nt) << direct_nt.error().what();
  EXPECT_EQ(rfl::get<"x">(*direct_nt), 42);

  using SpecNtVar = std::variant<SpecNT, int>;
  const auto spec_nt_var =
      rfl::json::read<SpecNtVar, CustomSpecificNtProc>("42");
  ASSERT_TRUE(spec_nt_var) << spec_nt_var.error().what();
  ASSERT_TRUE(std::holds_alternative<SpecNT>(*spec_nt_var));
  EXPECT_EQ(rfl::get<"x">(std::get<SpecNT>(*spec_nt_var)), 42);

  using ReflVar = std::variant<ReflectedBoxX, int>;
  const auto refl_var =
      rfl::json::read<ReflVar, CustomSpecificNtProc>("42");
  ASSERT_TRUE(refl_var) << refl_var.error().what();
  ASSERT_TRUE(std::holds_alternative<ReflectedBoxX>(*refl_var));
  EXPECT_EQ(std::get<ReflectedBoxX>(*refl_var).x, 42);

  // Format-wide variadic NamedTuple specialization without
  // DefaultNamedTupleDispatch still propagates all_required = true.
  const auto missing_opt =
      rfl::json::read<PlainLeaf, CustomFormatWideNtProc>(
          R"({"x":1,"label":"m"})");
  EXPECT_FALSE(missing_opt.has_value());

  const auto present_opt =
      rfl::json::read<PlainLeaf, CustomFormatWideNtProc>(
          R"({"x":1,"label":"m","opt":null})");
  ASSERT_TRUE(present_opt) << present_opt.error().what();
  EXPECT_FALSE(present_opt->opt.has_value());
}

}  // namespace test_core_c3_compile_parity
