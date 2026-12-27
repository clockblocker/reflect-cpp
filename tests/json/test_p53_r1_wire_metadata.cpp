#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <rfl.hpp>
#include <rfl/AddStructName.hpp>
#include <rfl/CamelCaseToKebabCase.hpp>
#include <rfl/Metadata.hpp>
#include <rfl/NoDuplicateKeys.hpp>
#include <rfl/NoExtraFields.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/WireMetadata.hpp>
#include <rfl/field_names_t.hpp>
#include <rfl/internal/flattened_field_docs.hpp>
#include <rfl/introspect.hpp>
#include <rfl/json.hpp>
#include <rfl/schema/make.hpp>
#include <rfl/to_generic.hpp>
#include <rfl/wire.hpp>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace test_p53_r1_wire_metadata {

// ===========================================================================
// 1. Research P1-1: AddStructName + WireMetadata on field 0 of standalone &
//    nested NamedTuple and Readonly<NT> across read, write, and schema.
// ===========================================================================
using DefaultField0NT =
    rfl::NamedTuple<rfl::Field<"slot0", int>, rfl::Field<"keep", std::string>>;

using SkipReadField0NT = rfl::NamedTuple<rfl::Field<"ignored0", int>,
                                         rfl::Field<"keep", std::string>>;

using SkipWriteField0NT = rfl::NamedTuple<rfl::Field<"secret0", std::string>,
                                          rfl::Field<"visible", int>>;

using StructDefaultNT =
    rfl::NamedTuple<rfl::Field<"first", int>, rfl::Field<"second", int>>;

using RoDefaultField0 = rfl::Readonly<DefaultField0NT>;
using RoSkipReadField0 = rfl::Readonly<SkipReadField0NT>;
using RoSkipWriteField0 = rfl::Readonly<SkipWriteField0NT>;
using RoStructDefault = rfl::Readonly<StructDefaultNT>;

using DirectRoBaseNT = rfl::NamedTuple<rfl::Field<"ro_slot0", int>,
                                       rfl::Field<"ro_keep", std::string>>;
using DirectRoField0 = rfl::Readonly<DirectRoBaseNT>;

struct OuterWithNestedNTs {
  int outer_id = 1;
  DefaultField0NT def_nt{rfl::make_field<"slot0">(11),
                         rfl::make_field<"keep">(std::string("init"))};
  SkipReadField0NT sr_nt{rfl::make_field<"ignored0">(22),
                         rfl::make_field<"keep">(std::string("init"))};
  SkipWriteField0NT sw_nt{rfl::make_field<"secret0">(std::string("hidden")),
                          rfl::make_field<"visible">(33)};
  RoDefaultField0 ro_def{rfl::make_field<"slot0">(44),
                         rfl::make_field<"keep">(std::string("ro"))};
  RoSkipWriteField0 ro_sw{rfl::make_field<"secret0">(std::string("ro-hidden")),
                          rfl::make_field<"visible">(55)};
};

// ===========================================================================
// 2. SIMP-268(1): Valid distinct Metadata<T>::fields combining prose + wire
//    traits (duplicate rejection is exercised in repro_before_lane31.cpp).
// ===========================================================================
struct SingleEntryLegacyUser {
  int id = 0;
  std::string token = "secret";
};

// ===========================================================================
// 3. SIMP-268(2): Explicit WireMetadata<Readonly<N>> { default_if_missing =
//    false; } overrides WireMetadata<N> { default_if_missing = true; }.
// ===========================================================================
using SuppressDefaultBaseNT = rfl::NamedTuple<rfl::Field<"x", int>>;
using RoSuppressDefault = rfl::Readonly<SuppressDefaultBaseNT>;

using LegacySuppressBaseNT = rfl::NamedTuple<rfl::Field<"y", int>>;
using RoLegacySuppressDefault = rfl::Readonly<LegacySuppressBaseNT>;

// Orthogonal axis check: default_if_missing and fields resolve independently.
using OrthoBaseDefaultAndSkipNT =
    rfl::NamedTuple<rfl::Field<"x", int>, rfl::Field<"secret", std::string>>;
using RoOrthoSuppressDefaultKeepSkip = rfl::Readonly<OrthoBaseDefaultAndSkipNT>;

using OrthoBaseDefaultOnlyNT =
    rfl::NamedTuple<rfl::Field<"x", long>, rfl::Field<"secret", std::string>>;
using RoOrthoKeepDefaultAddSkip = rfl::Readonly<OrthoBaseDefaultOnlyNT>;

// ===========================================================================
// 4. SIMP-268(3): TaggedUnion alternative wrapping Readonly / structural view
//    honors WireMetadata<NT> skip_write = true (zero field leak).
// ===========================================================================
using TaggedSecretNT =
    rfl::NamedTuple<rfl::Field<"id", int>, rfl::Field<"secret", std::string>>;

// Aggregate HasReadonlyNamedTuple structural view wrapping TaggedSecretNT
// (compiles through has_fields / TaggedUnionWrapperWithFields without editing
// unowned has_fields.hpp).
struct TaggedReadonlyView {
  struct RflReadonlyTag {};
  using NamedTupleType = TaggedSecretNT;
  rfl::Flatten<TaggedSecretNT> inner;
  const TaggedSecretNT& named_tuple() const noexcept { return inner.get(); }
};
static_assert(rfl::internal::HasReadonlyNamedTuple<TaggedReadonlyView>);

using InlineTagSecretNT =
    rfl::NamedTuple<rfl::Field<"kind", rfl::Literal<"ro">>,
                    rfl::Field<"id", int>, rfl::Field<"secret", std::string>>;
using RoInlineTagSecret = rfl::Readonly<InlineTagSecretNT>;

struct TaggedOtherAlt {
  int code = 0;
};

using TaggedRoUnion =
    rfl::TaggedUnion<"kind", TaggedReadonlyView, TaggedOtherAlt>;
using TaggedInlineRoUnion =
    rfl::TaggedUnion<"kind", RoInlineTagSecret, TaggedOtherAlt>;

// ===========================================================================
// 5. SIMP-268(5): Composing transforming processors with custom processors
//    lacking `preserves_bindings` preserves explicit WireMetadata renames.
// ===========================================================================
struct CustomProcPass {
  template <class>
  static auto process(auto _nt) {
    return _nt;
  }
};

struct CustomReverseFields {
  template <class StructType, class... FieldTypes>
  static auto process(const rfl::NamedTuple<FieldTypes...>& _nt) {
    return [&]<std::size_t... I>(std::index_sequence<I...>) {
      return rfl::make_named_tuple(
          rfl::make_field<
              rfl::internal::nth_element_t<sizeof...(FieldTypes) - 1U - I,
                                           FieldTypes...>::name_>(
              rfl::get<sizeof...(FieldTypes) - 1U - I>(_nt.values()))...);
    }(std::make_index_sequence<sizeof...(FieldTypes)>{});
  }
};

struct CustomAppendTag {
  template <class StructType, class... FieldTypes>
  static auto process(const rfl::NamedTuple<FieldTypes...>& _nt) {
    return [&]<std::size_t... I>(std::index_sequence<I...>) {
      return rfl::make_named_tuple(
          rfl::make_field<FieldTypes::name_>(rfl::get<I>(_nt.values()))...,
          rfl::make_field<"appended">(rfl::Literal<"extra">()));
    }(std::make_index_sequence<sizeof...(FieldTypes)>{});
  }
};

struct CustomPrefixRenamer {
  template <class StructType>
  static auto process(const auto& _nt) {
    return _nt.transform([]<class FieldType>(const FieldType& _f) {
      using NewField =
          rfl::Field<rfl::StringLiteral<3>("p_") + FieldType::name_,
                     typename FieldType::Type>;
      return NewField(_f.value());
    });
  }
};

template <class T>
struct is_opt_value : std::false_type {};

template <class U>
struct is_opt_value<std::optional<U>> : std::true_type {};

template <class T>
inline constexpr bool is_opt_field_v =
    is_opt_value<std::remove_cv_t<std::remove_pointer_t<
        std::remove_cvref_t<T>>>>::value;

struct SortOptionalsLast {
  template <class StructType, class... FieldTypes>
  static auto process(const rfl::NamedTuple<FieldTypes...>& _nt) {
    constexpr std::size_t kN = sizeof...(FieldTypes);
    constexpr std::array<bool, kN> kIsOpt = {
        is_opt_field_v<typename FieldTypes::Type>...};
    constexpr auto kOrder = [&]() consteval {
      std::array<std::size_t, kN> ord{};
      std::size_t pos = 0U;
      for (std::size_t i = 0U; i < kN; ++i) {
        if (!kIsOpt[i]) ord[pos++] = i;
      }
      for (std::size_t i = 0U; i < kN; ++i) {
        if (kIsOpt[i]) ord[pos++] = i;
      }
      return ord;
    }();
    return [&]<std::size_t... I>(std::index_sequence<I...>) {
      return rfl::make_named_tuple(
          rfl::make_field<rfl::internal::nth_element_t<kOrder[I],
                                                       FieldTypes...>::name_>(
              rfl::get<kOrder[I]>(_nt.values()))...);
    }(std::make_index_sequence<kN>{});
  }
};

struct RowDto {
  int userId = 10;
  int otherCount = 20;
};

struct ReorderDto {
  int max_clients = 32;
  int min_clients = 1;
};

struct SwapReorderDto {
  int left_val = 1;
  int right_val = 2;
};

struct SortOptDto {
  std::optional<int> optField = std::nullopt;
  int reqField = 7;
};

// ===========================================================================
// 6. Research P2 folds: readonly_unwrap HasReadonlyNamedTuple parity,
//    HasReadonlyNamedTuple write_for_owner forwarding, and requires-guards on
//    custom NamedTuple parsers lacking write_for_owner.
// ===========================================================================
struct IncompleteView;

struct TagOnlyView {
  struct RflReadonlyTag {};
  int v = 1;
};

struct PtrReturningView {
  struct RflReadonlyTag {};
  int raw_val = 42;
  const rfl::NamedTuple<rfl::Field<"x", int>>* named_tuple() const noexcept {
    return nullptr;
  }
};

struct VolatileReturningView {
  struct RflReadonlyTag {};
  using NT = rfl::NamedTuple<rfl::Field<"x", int>>;
  NT nt_{rfl::make_field<"x">(1)};
  const volatile NT& named_tuple() const noexcept { return nt_; }
};

struct NonConstOnlyView {
  struct RflReadonlyTag {};
  using NT = rfl::NamedTuple<rfl::Field<"x", int>>;
  NT nt_{rfl::make_field<"x">(1)};
  const NT& named_tuple() noexcept { return nt_; }
};

class AliasFreeSkipView {
 public:
  struct RflReadonlyTag {};
  using ImplNT = rfl::NamedTuple<rfl::Field<"pub_id", int>,
                                 rfl::Field<"hidden_tok", std::string>>;

  AliasFreeSkipView()
      : values_(rfl::make_field<"pub_id">(7),
                rfl::make_field<"hidden_tok">(std::string("secret"))) {}
  const ImplNT& named_tuple() const noexcept { return values_; }

 private:
  ImplNT values_;
};

class AliasFreeFallbackView {
 public:
  struct RflReadonlyTag {};
  using ImplNT = rfl::NamedTuple<rfl::Field<"fb_id", int>,
                                 rfl::Field<"fb_secret", std::string>>;

  AliasFreeFallbackView()
      : values_(rfl::make_field<"fb_id">(9),
                rfl::make_field<"fb_secret">(std::string("fb-secret"))) {}
  const ImplNT& named_tuple() const noexcept { return values_; }

 private:
  ImplNT values_;
};

struct NoWriteForOwnerMarker {
  static constexpr bool is_marker_processor = true;
};

struct AggWithSkipWrite {
  int id = 1;
  std::string secret = "s";
};

using CustomParserTaggedUnion =
    rfl::TaggedUnion<"kind", AggWithSkipWrite, TaggedOtherAlt>;

}  // namespace test_p53_r1_wire_metadata

// ---- WireMetadata / Metadata specializations at global scope ----

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::DefaultField0NT> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "slot0", .default_if_missing = true},
  };
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::SkipReadField0NT> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "ignored0", .skip_read = true},
  };
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::SkipWriteField0NT> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "secret0", .skip_write = true},
  };
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::StructDefaultNT> {
  static constexpr bool default_if_missing = true;
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::DirectRoField0> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "ro_slot0", .default_if_missing = true, .skip_write = true},
  };
};

template <>
struct rfl::Metadata<test_p53_r1_wire_metadata::SingleEntryLegacyUser> {
  static constexpr rfl::FieldMeta fields[] = {
      {.name = "token", .description = "Private token", .skip_write = true},
  };
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::SuppressDefaultBaseNT> {
  static constexpr bool default_if_missing = true;
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::RoSuppressDefault> {
  static constexpr bool default_if_missing = false;
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::LegacySuppressBaseNT> {
  static constexpr bool default_if_missing = true;
};

template <>
struct rfl::Metadata<test_p53_r1_wire_metadata::RoLegacySuppressDefault> {
  static constexpr bool default_if_missing = false;
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::OrthoBaseDefaultAndSkipNT> {
  static constexpr bool default_if_missing = true;
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "secret", .skip_write = true},
  };
};

template <>
struct rfl::WireMetadata<
    test_p53_r1_wire_metadata::RoOrthoSuppressDefaultKeepSkip> {
  static constexpr bool default_if_missing = false;
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::OrthoBaseDefaultOnlyNT> {
  static constexpr bool default_if_missing = true;
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::RoOrthoKeepDefaultAddSkip> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "secret", .skip_write = true},
  };
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::TaggedSecretNT> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "secret", .skip_write = true},
  };
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::InlineTagSecretNT> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "secret", .skip_write = true},
  };
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::RowDto> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "userId", .rename = "id", .default_if_missing = true},
      {.name = "otherCount", .skip_write = true},
  };
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::ReorderDto> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "max_clients", .rename = "max_conn", .default_if_missing = true},
  };
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::SwapReorderDto> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "left_val", .rename = "right_wire"},
      {.name = "right_val", .rename = "left_wire"},
  };
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::SortOptDto> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "optField", .rename = "opt_wire"},
      {.name = "reqField", .default_if_missing = true},
  };
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::AliasFreeSkipView> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "hidden_tok", .skip_write = true},
  };
};

template <>
struct rfl::WireMetadata<
    test_p53_r1_wire_metadata::AliasFreeFallbackView::ImplNT> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "fb_secret", .skip_write = true},
  };
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::AggWithSkipWrite> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "secret", .skip_write = true},
  };
};

namespace rfl::parsing {

// Custom NamedTuple parser deliberately lacking `write_for_owner` to verify
// `requires` guards in Parser_default::write and ParserTaggedUnion::write_wrapped.
template <class... FieldTypes>
  requires AreReaderAndWriter<rfl::generic::Reader, rfl::generic::Writer,
                              NamedTuple<FieldTypes...>>
struct Parser<rfl::generic::Reader, rfl::generic::Writer,
              NamedTuple<FieldTypes...>,
              Processors<test_p53_r1_wire_metadata::NoWriteForOwnerMarker>> {
  template <class P>
  static void write(const rfl::generic::Writer& _w,
                    const NamedTuple<FieldTypes...>& _tup, const P& _parent) {
    NamedTupleParser<
        rfl::generic::Reader, rfl::generic::Writer, false, false, false,
        Processors<test_p53_r1_wire_metadata::NoWriteForOwnerMarker>,
        FieldTypes...>::write(_w, _tup, _parent);
  }
};

}  // namespace rfl::parsing

namespace test_p53_r1_wire_metadata {

namespace {

const rfl::parsing::schema::Type::Object* resolve_schema_object(
    const rfl::parsing::schema::Definition& _def) {
  if (const auto* obj =
          rfl::get_if<rfl::parsing::schema::Type::Object>(&_def.root_.variant_)) {
    return obj;
  }
  if (const auto* ref = rfl::get_if<rfl::parsing::schema::Type::Reference>(
          &_def.root_.variant_)) {
    const auto it = _def.definitions_.find(ref->name_);
    if (it != _def.definitions_.end()) {
      return rfl::get_if<rfl::parsing::schema::Type::Object>(
          &it->second.variant_);
    }
  }
  return nullptr;
}

const rfl::parsing::schema::Type::Object* resolve_schema_type_object(
    const rfl::parsing::schema::Definition& _def,
    const rfl::parsing::schema::Type& _t) {
  if (const auto* obj =
          rfl::get_if<rfl::parsing::schema::Type::Object>(&_t.variant_)) {
    return obj;
  }
  if (const auto* ref =
          rfl::get_if<rfl::parsing::schema::Type::Reference>(&_t.variant_)) {
    const auto it = _def.definitions_.find(ref->name_);
    if (it != _def.definitions_.end()) {
      return rfl::get_if<rfl::parsing::schema::Type::Object>(
          &it->second.variant_);
    }
  }
  return nullptr;
}

bool contains_string(const std::vector<std::string>& _vec,
                     const std::string_view _target) {
  for (const auto& s : _vec) {
    if (s == _target) return true;
  }
  return false;
}

}  // namespace

TEST(json, p53_r1_p1_1_add_struct_name_named_tuple_and_readonly_field0) {
  // Compile-time BindingProjection::field_offset invariant:
  // Un-prefixed NamedTuple / Readonly<NT> keep field_offset == 0 under
  // AddStructName, while prefixed aggregate Outer keeps field_offset == 1.
  using AddType = rfl::Processors<rfl::AddStructName<"type">>;
  static_assert(
      rfl::wire::BindingProjection<DefaultField0NT, DefaultField0NT,
                                   AddType>::field_offset == 0U);
  static_assert(
      rfl::wire::BindingProjection<RoDefaultField0, DefaultField0NT,
                                   AddType>::field_offset == 0U);
  static_assert(rfl::wire::meta_default_at<DefaultField0NT, DefaultField0NT, 0,
                                           AddType>());
  static_assert(rfl::wire::meta_default_at<RoDefaultField0, DefaultField0NT, 0,
                                           AddType>());
  static_assert(rfl::wire::meta_skip_read_at<SkipReadField0NT, SkipReadField0NT,
                                             0, AddType>());
  static_assert(rfl::wire::meta_skip_write_at<
                SkipWriteField0NT, SkipWriteField0NT, 0, AddType>());
  static_assert(
      rfl::wire::BindingProjection<
          OuterWithNestedNTs,
          rfl::internal::processed_t<OuterWithNestedNTs, AddType>,
          AddType>::field_offset == 1U);

  // 1. Standalone NamedTuple field 0 default_if_missing under AddStructName.
  const auto def_direct =
      rfl::json::read<DefaultField0NT, rfl::AddStructName<"type">>(
          R"({"keep":"ok"})");
  ASSERT_TRUE(def_direct) << def_direct.error().what();
  EXPECT_EQ(rfl::get<"slot0">(*def_direct), 0);
  EXPECT_EQ(rfl::get<"keep">(*def_direct), "ok");

  const auto def_dom =
      rfl::json::read<DefaultField0NT, rfl::AddStructName<"type">,
                      rfl::NoDuplicateKeys>(R"({"keep":"ok"})");
  ASSERT_TRUE(def_dom) << def_dom.error().what();
  EXPECT_EQ(rfl::get<"slot0">(*def_dom), 0);

  const auto def_schema =
      rfl::schema::make<DefaultField0NT, rfl::AddStructName<"type">>();
  const auto* def_obj = resolve_schema_object(def_schema);
  ASSERT_NE(def_obj, nullptr);
  EXPECT_FALSE(contains_string(def_obj->required_, "slot0"));
  EXPECT_TRUE(contains_string(def_obj->required_, "keep"));

  // 2. Standalone NamedTuple field 0 skip_read under AddStructName.
  const auto sr_res =
      rfl::json::read<SkipReadField0NT, rfl::AddStructName<"type">>(
          R"({"ignored0":999,"keep":"ok"})");
  ASSERT_TRUE(sr_res) << sr_res.error().what();
  EXPECT_EQ(rfl::get<"ignored0">(*sr_res), 0);
  EXPECT_EQ(rfl::get<"keep">(*sr_res), "ok");

  const auto sr_schema =
      rfl::schema::make<SkipReadField0NT, rfl::AddStructName<"type">>();
  const auto* sr_obj = resolve_schema_object(sr_schema);
  ASSERT_NE(sr_obj, nullptr);
  EXPECT_FALSE(sr_obj->types_.get("ignored0").has_value());
  EXPECT_TRUE(sr_obj->types_.get("keep").has_value());

  // 3. Standalone NamedTuple field 0 skip_write under AddStructName.
  const SkipWriteField0NT sw_val{rfl::make_field<"secret0">(std::string("top")),
                                 rfl::make_field<"visible">(42)};
  EXPECT_EQ((rfl::json::write<rfl::AddStructName<"type">>(sw_val)),
            R"({"visible":42})");
  constexpr auto kOutPolicy = rfl::parsing::schema::Policy{
      .direction = rfl::parsing::schema::DirectionMode::output};
  const auto sw_out_schema =
      rfl::schema::make_with_policy<kOutPolicy, SkipWriteField0NT,
                                    rfl::AddStructName<"type">>();
  const auto* sw_out_obj = resolve_schema_object(sw_out_schema);
  ASSERT_NE(sw_out_obj, nullptr);
  EXPECT_FALSE(sw_out_obj->types_.get("secret0").has_value());
  EXPECT_TRUE(sw_out_obj->types_.get("visible").has_value());

  // 4. Standalone NamedTuple & Readonly<NT> struct-level default_if_missing
  //    under AddStructName.
  const auto sd_nt =
      rfl::json::read<StructDefaultNT, rfl::AddStructName<"type">>("");
  ASSERT_FALSE(sd_nt);  // empty string invalid JSON
  const auto sd_nt_ok =
      rfl::json::read<StructDefaultNT, rfl::AddStructName<"type">>("{}");
  ASSERT_TRUE(sd_nt_ok) << sd_nt_ok.error().what();
  EXPECT_EQ(rfl::get<"first">(*sd_nt_ok), 0);

  const auto sd_ro_ok =
      rfl::json::read<RoStructDefault, rfl::AddStructName<"type">>("{}");
  ASSERT_TRUE(sd_ro_ok) << sd_ro_ok.error().what();
  EXPECT_EQ(sd_ro_ok->get<"first">(), 0);
  const auto sd_ro_schema =
      rfl::schema::make<RoStructDefault, rfl::AddStructName<"type">>();
  const auto* sd_ro_obj = resolve_schema_object(sd_ro_schema);
  ASSERT_NE(sd_ro_obj, nullptr);
  EXPECT_TRUE(sd_ro_obj->required_.empty());

  // 5. Standalone Readonly<NT> direct & fallback field 0 traits under
  //    AddStructName (read, write, schema).
  const auto ro_def_read =
      rfl::json::read<RoDefaultField0, rfl::AddStructName<"type">>(
          R"({"keep":"ro-ok"})");
  ASSERT_TRUE(ro_def_read) << ro_def_read.error().what();
  EXPECT_EQ(ro_def_read->get<"slot0">(), 0);
  EXPECT_EQ(ro_def_read->get<"keep">(), "ro-ok");

  const RoSkipWriteField0 ro_sw_val(sw_val);
  EXPECT_EQ((rfl::json::write<rfl::AddStructName<"type">>(ro_sw_val)),
            R"({"visible":42})");

  const auto direct_ro_read =
      rfl::json::read<DirectRoField0, rfl::AddStructName<"type">>(
          R"({"ro_keep":"direct"})");
  ASSERT_TRUE(direct_ro_read) << direct_ro_read.error().what();
  EXPECT_EQ(direct_ro_read->get<"ro_slot0">(), 0);
  EXPECT_EQ((rfl::json::write<rfl::AddStructName<"type">>(*direct_ro_read)),
            R"({"ro_keep":"direct"})");

  // 6. Nested NamedTuple & Readonly<NT> inside aggregate struct under
  //    AddStructName<"type"> (read, write, input & output schema).
  const std::string outer_in =
      R"({"type":"OuterWithNestedNTs","outer_id":7,"def_nt":{"keep":"d"},"sr_nt":{"ignored0":999,"keep":"s"},"sw_nt":{"secret0":"sec","visible":10},"ro_def":{"keep":"rd"},"ro_sw":{"secret0":"rsec","visible":20}})";
  const auto outer_parsed =
      rfl::json::read<OuterWithNestedNTs, rfl::AddStructName<"type">>(outer_in);
  ASSERT_TRUE(outer_parsed) << outer_parsed.error().what();
  EXPECT_EQ(outer_parsed->outer_id, 7);
  EXPECT_EQ(rfl::get<"slot0">(outer_parsed->def_nt), 0);
  EXPECT_EQ(rfl::get<"ignored0">(outer_parsed->sr_nt), 0);
  EXPECT_EQ(outer_parsed->ro_def.get<"slot0">(), 0);

  const std::string outer_written =
      rfl::json::write<rfl::AddStructName<"type">>(*outer_parsed);
  EXPECT_NE(outer_written.find(R"("type":"OuterWithNestedNTs")"),
            std::string::npos)
      << outer_written;
  EXPECT_EQ(outer_written.find("secret0"), std::string::npos) << outer_written;
  EXPECT_NE(outer_written.find(R"("visible":10)"), std::string::npos)
      << outer_written;
  EXPECT_NE(outer_written.find(R"("visible":20)"), std::string::npos)
      << outer_written;

  const auto outer_schema =
      rfl::schema::make<OuterWithNestedNTs, rfl::AddStructName<"type">>();
  const auto* outer_obj = resolve_schema_object(outer_schema);
  ASSERT_NE(outer_obj, nullptr);
  ASSERT_TRUE(outer_obj->types_.get("type").has_value());
  const auto def_nt_type = outer_obj->types_.get("def_nt").value();
  const auto* nested_def_obj =
      resolve_schema_type_object(outer_schema, def_nt_type);
  ASSERT_NE(nested_def_obj, nullptr);
  EXPECT_FALSE(contains_string(nested_def_obj->required_, "slot0"));
  EXPECT_TRUE(contains_string(nested_def_obj->required_, "keep"));
  const auto ro_def_type = outer_obj->types_.get("ro_def").value();
  const auto* nested_ro_def_obj =
      resolve_schema_type_object(outer_schema, ro_def_type);
  ASSERT_NE(nested_ro_def_obj, nullptr);
  EXPECT_FALSE(contains_string(nested_ro_def_obj->required_, "slot0"));
  EXPECT_TRUE(contains_string(nested_ro_def_obj->required_, "keep"));
}

TEST(json, p53_r1_simp268_1_legacy_metadata_single_entry_traits) {
  static_assert(rfl::wire::Record<SingleEntryLegacyUser>::fields[1].skip_write);
  const SingleEntryLegacyUser u{.id = 5, .token = "do-not-leak"};
  EXPECT_EQ(rfl::json::write(u), R"({"id":5})");
}

TEST(json, p53_r1_simp268_2_readonly_explicit_false_overrides_true) {
  // Explicit WireMetadata<Readonly<N>> { default_if_missing = false; }
  // overrides WireMetadata<N> { default_if_missing = true; }.
  static_assert(rfl::struct_default_if_missing_v<SuppressDefaultBaseNT>);
  static_assert(rfl::wire_struct_default_if_missing_v<SuppressDefaultBaseNT>);
  static_assert(!rfl::struct_default_if_missing_v<RoSuppressDefault>);
  static_assert(!rfl::wire_struct_default_if_missing_v<RoSuppressDefault>);
  static_assert(
      !rfl::wire::meta_struct_default_if_missing_v<RoSuppressDefault,
                                                   SuppressDefaultBaseNT>);
  static_assert(
      !rfl::wire::meta_default_at<RoSuppressDefault, SuppressDefaultBaseNT, 0>());

  // Base NT accepts "{}" while Readonly<NT> rejects "{}" and marks "x" required.
  EXPECT_TRUE(rfl::json::read<SuppressDefaultBaseNT>("{}").has_value());
  EXPECT_FALSE(rfl::json::read<RoSuppressDefault>("{}").has_value());
  const auto ro_ok = rfl::json::read<RoSuppressDefault>(R"({"x":42})");
  ASSERT_TRUE(ro_ok) << ro_ok.error().what();
  EXPECT_EQ(ro_ok->get<"x">(), 42);

  const auto ro_schema = rfl::schema::make<RoSuppressDefault>();
  const auto* ro_obj = resolve_schema_object(ro_schema);
  ASSERT_NE(ro_obj, nullptr);
  EXPECT_TRUE(contains_string(ro_obj->required_, "x"));

  // Legacy Metadata<Readonly<N>> { default_if_missing = false; } also
  // overrides WireMetadata<N> { default_if_missing = true; }.
  static_assert(!rfl::struct_default_if_missing_v<RoLegacySuppressDefault>);
  static_assert(
      !rfl::wire::meta_struct_default_if_missing_v<RoLegacySuppressDefault,
                                                   LegacySuppressBaseNT>);
  EXPECT_FALSE(rfl::json::read<RoLegacySuppressDefault>("{}").has_value());

  // Orthogonal axes: suppressing default_if_missing on Readonly<N> does NOT
  // wipe out fallback field traits (`secret: skip_write = true`).
  static_assert(
      !rfl::struct_default_if_missing_v<RoOrthoSuppressDefaultKeepSkip>);
  static_assert(!rfl::wire::meta_struct_default_if_missing_v<
                RoOrthoSuppressDefaultKeepSkip, OrthoBaseDefaultAndSkipNT>);
  static_assert(rfl::wire::meta_skip_write_at<
                RoOrthoSuppressDefaultKeepSkip, OrthoBaseDefaultAndSkipNT, 1>());
  EXPECT_FALSE(
      rfl::json::read<RoOrthoSuppressDefaultKeepSkip>("{}").has_value());
  const RoOrthoSuppressDefaultKeepSkip ortho1{
      rfl::make_field<"x">(3), rfl::make_field<"secret">(std::string("s"))};
  EXPECT_EQ(rfl::json::write(ortho1), R"({"x":3})");

  // Reverse orthogonal axis: adding fields on Readonly<N> without declaring
  // default_if_missing inherits default_if_missing = true from N.
  static_assert(rfl::struct_default_if_missing_v<RoOrthoKeepDefaultAddSkip>);
  static_assert(rfl::wire::meta_struct_default_if_missing_v<
                RoOrthoKeepDefaultAddSkip, OrthoBaseDefaultOnlyNT>);
  static_assert(rfl::wire::meta_skip_write_at<RoOrthoKeepDefaultAddSkip,
                                              OrthoBaseDefaultOnlyNT, 1>());
  const auto ortho2_read = rfl::json::read<RoOrthoKeepDefaultAddSkip>("{}");
  ASSERT_TRUE(ortho2_read) << ortho2_read.error().what();
  EXPECT_EQ(rfl::json::write(*ortho2_read), R"({"x":0})");
}

TEST(json, p53_r1_simp268_3_tagged_union_readonly_skip_write) {
  const TaggedReadonlyView ro{rfl::Flatten<TaggedSecretNT>{TaggedSecretNT{
      rfl::make_field<"id">(7),
      rfl::make_field<"secret">(std::string("top-secret"))}}};
  EXPECT_EQ(rfl::json::write(ro), R"({"id":7})");

  const TaggedRoUnion u{ro};
  const std::string written = rfl::json::write(u);
  EXPECT_EQ(written.find("secret"), std::string::npos) << written;
  EXPECT_EQ(written.find("top-secret"), std::string::npos) << written;
  EXPECT_NE(written.find(R"("id":7)"), std::string::npos) << written;

  // Also with AddStructName active on the tagged union write.
  const std::string written_pref =
      rfl::json::write<rfl::AddStructName<"outer">>(u);
  EXPECT_EQ(written_pref.find("secret"), std::string::npos) << written_pref;
  EXPECT_EQ(written_pref.find("top-secret"), std::string::npos) << written_pref;

  // Output schema matches write (omits "secret").
  constexpr auto kOutPolicy = rfl::parsing::schema::Policy{
      .direction = rfl::parsing::schema::DirectionMode::output};
  const auto out_schema = rfl::json::to_schema_internal_schema(
      rfl::schema::make_with_policy<kOutPolicy, TaggedRoUnion>(),
      rfl::json::WriteFlags{});
  EXPECT_EQ(out_schema.find("secret"), std::string::npos) << out_schema;

  // rfl::Readonly<NT> with inline discriminator inside TaggedUnion also omits
  // fallback WireMetadata<NT> skip_write fields.
  const RoInlineTagSecret inline_ro{
      rfl::make_field<"kind">(rfl::Literal<"ro">()),
      rfl::make_field<"id">(9),
      rfl::make_field<"secret">(std::string("inline-secret"))};
  const TaggedInlineRoUnion inline_u{inline_ro};
  const std::string inline_written = rfl::json::write(inline_u);
  EXPECT_EQ(inline_written, R"({"kind":"ro","id":9})");
}

TEST(json, p53_r1_simp268_5_custom_processor_preserves_wire_renames) {
  // 1. CamelCaseToKebabCase + Pass (and reversed Pass + CamelCaseToKebabCase
  //    and nested Processors<...>).
  using Rec1 = rfl::wire::Record<RowDto, rfl::CamelCaseToKebabCase,
                                 CustomProcPass>;
  static_assert(Rec1::names[0] == "id");
  static_assert(Rec1::names[1] == "other-count");
  static_assert(Rec1::fields[0].defaulted);
  static_assert(Rec1::fields[1].skip_write);

  using Rec2 = rfl::wire::Record<RowDto, CustomProcPass,
                                 rfl::CamelCaseToKebabCase>;
  static_assert(Rec2::names[0] == "id");
  static_assert(Rec2::names[1] == "other-count");

  using RecNested = rfl::wire::Record<
      RowDto, rfl::Processors<rfl::CamelCaseToKebabCase>, CustomProcPass>;
  static_assert(RecNested::names[0] == "id");
  static_assert(RecNested::names[1] == "other-count");
  static_assert(RecNested::fields[0].defaulted);
  static_assert(RecNested::fields[1].skip_write);

  const RowDto row{.userId = 77, .otherCount = 88};
  EXPECT_EQ((rfl::json::write<rfl::CamelCaseToKebabCase, CustomProcPass>(row)),
            R"({"id":77})");
  const auto row_read =
      rfl::json::read<RowDto, rfl::CamelCaseToKebabCase, CustomProcPass>(
          R"({"other-count":55})");
  ASSERT_TRUE(row_read) << row_read.error().what();
  EXPECT_EQ(row_read->userId, 10);
  EXPECT_EQ(row_read->otherCount, 55);

  const auto row_schema =
      rfl::schema::make<RowDto, rfl::CamelCaseToKebabCase, CustomProcPass>();
  const auto* row_obj = resolve_schema_object(row_schema);
  ASSERT_NE(row_obj, nullptr);
  EXPECT_TRUE(row_obj->types_.get("id").has_value());
  EXPECT_FALSE(row_obj->types_.get("user-id").has_value());
  EXPECT_FALSE(contains_string(row_obj->required_, "id"));
  EXPECT_TRUE(contains_string(row_obj->required_, "other-count"));

  // 2. SnakeCaseToCamelCase + CustomReverseFields (both orders + AddStructName).
  using RevRec1 = rfl::wire::Record<ReorderDto, rfl::SnakeCaseToCamelCase,
                                    CustomReverseFields>;
  static_assert(RevRec1::names[0] == "minClients");
  static_assert(RevRec1::names[1] == "max_conn");
  static_assert(!RevRec1::fields[0].defaulted);
  static_assert(RevRec1::fields[1].defaulted);

  using RevRec2 = rfl::wire::Record<ReorderDto, CustomReverseFields,
                                    rfl::SnakeCaseToCamelCase>;
  static_assert(RevRec2::names[0] == "minClients");
  static_assert(RevRec2::names[1] == "max_conn");
  static_assert(RevRec2::fields[1].defaulted);

  using PrefRevRec =
      rfl::wire::Record<ReorderDto, rfl::AddStructName<"kind">,
                        rfl::SnakeCaseToCamelCase, CustomReverseFields>;
  static_assert(PrefRevRec::names[0] == "minClients");
  static_assert(PrefRevRec::names[1] == "max_conn");
  static_assert(PrefRevRec::names[2] == "kind");
  static_assert(PrefRevRec::fields[1].defaulted);
  static_assert(!PrefRevRec::fields[2].defaulted);

  const ReorderDto rdto{.max_clients = 64, .min_clients = 2};
  EXPECT_EQ(
      (rfl::json::write<rfl::SnakeCaseToCamelCase, CustomReverseFields>(rdto)),
      R"({"minClients":2,"max_conn":64})");

  // 3. Swap renames under SnakeCaseToCamelCase + CustomReverseFields.
  using SwapRevRec = rfl::wire::Record<SwapReorderDto,
                                       rfl::SnakeCaseToCamelCase,
                                       CustomReverseFields>;
  static_assert(SwapRevRec::names[0] == "left_wire");
  static_assert(SwapRevRec::names[1] == "right_wire");

  // 4. Appending processor preserves WireMetadata rename on original fields.
  using AppRec = rfl::wire::Record<RowDto, rfl::CamelCaseToKebabCase,
                                   CustomAppendTag>;
  static_assert(AppRec::names[0] == "id");
  static_assert(AppRec::names[1] == "other-count");
  static_assert(AppRec::names[2] == "appended");

  // 5. Custom renaming processor without preserves_bindings: WireMetadata
  //    explicit rename still wins via slot-tag tracking.
  using CustomRenRec = rfl::wire::Record<RowDto, CustomPrefixRenamer>;
  static_assert(CustomRenRec::names[0] == "id");
  static_assert(CustomRenRec::names[1] == "p_otherCount");
  static_assert(CustomRenRec::fields[0].defaulted);
  static_assert(CustomRenRec::fields[1].skip_write);

  // 6. Type-inspecting custom processor (SortOptionalsLast) + case transform:
  //    explicit rename + default_if_missing preserved in reordered slots.
  using SortRec = rfl::wire::Record<SortOptDto, rfl::CamelCaseToKebabCase,
                                    SortOptionalsLast>;
  static_assert(SortRec::names[0] == "req-field");
  static_assert(SortRec::names[1] == "opt_wire");
  static_assert(SortRec::fields[0].defaulted);
  static_assert(!SortRec::fields[1].defaulted);

  const SortOptDto sdto{.optField = 9, .reqField = 3};
  EXPECT_EQ(
      (rfl::json::write<rfl::CamelCaseToKebabCase, SortOptionalsLast>(sdto)),
      R"({"req-field":3,"opt_wire":9})");
  const auto sdto_read =
      rfl::json::read<SortOptDto, rfl::CamelCaseToKebabCase, SortOptionalsLast>(
          R"({"opt_wire":12})");
  ASSERT_TRUE(sdto_read) << sdto_read.error().what();
  EXPECT_EQ(sdto_read->reqField, 7);
  ASSERT_TRUE(sdto_read->optField.has_value());
  EXPECT_EQ(*sdto_read->optField, 12);

  // 7. for_each_field agrees with wire::Record on custom processor composition.
  std::vector<std::string_view> visited_names;
  rfl::for_each_field<RowDto, rfl::CamelCaseToKebabCase, CustomProcPass>(
      [&](const auto& _fd) { visited_names.push_back(_fd.name); });
  ASSERT_EQ(visited_names.size(), 2U);
  EXPECT_EQ(visited_names[0], "id");
  EXPECT_EQ(visited_names[1], "other-count");
}

TEST(json, p53_r1_p2_readonly_unwrap_and_custom_parser_write_guards) {
  // 1. readonly_unwrap_t parity with HasReadonlyNamedTuple (SIMP-250).
  static_assert(
      std::is_same_v<rfl::internal::readonly_unwrap_t<AliasFreeSkipView>,
                     AliasFreeSkipView::ImplNT>);
  static_assert(
      std::is_same_v<rfl::internal::readonly_unwrap_t<AliasFreeFallbackView>,
                     AliasFreeFallbackView::ImplNT>);
  static_assert(
      std::is_same_v<rfl::internal::readonly_unwrap_t<TagOnlyView>,
                     TagOnlyView>);
  static_assert(
      std::is_same_v<rfl::internal::readonly_unwrap_t<PtrReturningView>,
                     PtrReturningView>);
  static_assert(
      std::is_same_v<rfl::internal::readonly_unwrap_t<VolatileReturningView>,
                     VolatileReturningView>);
  static_assert(
      std::is_same_v<rfl::internal::readonly_unwrap_t<NonConstOnlyView>,
                     NonConstOnlyView>);
  static_assert(
      std::is_same_v<rfl::internal::readonly_unwrap_t<IncompleteView>,
                     IncompleteView>);

  // 2. HasReadonlyNamedTuple write_for_owner<T> forwarding honors direct &
  //    fallback WireMetadata skip_write on custom structural views.
  const AliasFreeSkipView direct_view{};
  EXPECT_EQ(rfl::json::write(direct_view), R"({"pub_id":7})");

  const AliasFreeFallbackView fb_view{};
  EXPECT_EQ(rfl::json::write(fb_view), R"({"fb_id":9})");

  // 3. Custom NamedTuple Parser lacking write_for_owner compiles cleanly across
  //    plain aggregate, HasReadonlyNamedTuple, and TaggedUnion writes.
  const AggWithSkipWrite agg{.id = 3, .secret = "s"};
  const auto g_agg = rfl::to_generic<NoWriteForOwnerMarker>(agg);
  EXPECT_TRUE(g_agg.to_object().has_value());

  const auto g_view = rfl::to_generic<NoWriteForOwnerMarker>(direct_view);
  EXPECT_TRUE(g_view.to_object().has_value());

  const CustomParserTaggedUnion tu{agg};
  const auto g_tu = rfl::to_generic<NoWriteForOwnerMarker>(tu);
  EXPECT_TRUE(g_tu.to_object().has_value());
}

// ============================================================================
// P5.3 R3 regressions: SIMP-336, SIMP-338, SIMP-340, SIMP-341
// ============================================================================

using R3BaseNT =
    rfl::NamedTuple<rfl::Field<"id", int>, rfl::Field<"name", std::string>>;
using R3BaseRo = rfl::Readonly<R3BaseNT>;

using R3DivNT =
    rfl::NamedTuple<rfl::Field<"id", int>, rfl::Field<"secret", std::string>>;
using R3DivRo = rfl::Readonly<R3DivNT>;

struct R3SwapSecret {
  std::string secret;
  std::string pub;
};

struct R3SwapNamesProc {
  template <class StructType, class NamedTupleType>
  static auto process(NamedTupleType&& _nt) {
    using CleanNT = std::remove_cvref_t<NamedTupleType>;
    using F0 = rfl::tuple_element_t<0, typename CleanNT::Fields>;
    using F1 = rfl::tuple_element_t<1, typename CleanNT::Fields>;
    return rfl::NamedTuple<rfl::Field<"pub", typename F0::Type>,
                           rfl::Field<"secret", typename F1::Type>>(
        std::move(_nt.template get<0>()), std::move(_nt.template get<1>()));
  }
};

struct R3DropAndRenameProc {
  template <class StructType, class NamedTupleType>
  static auto process(NamedTupleType&& _nt) {
    using CleanNT = std::remove_cvref_t<NamedTupleType>;
    using F1 = rfl::tuple_element_t<1, typename CleanNT::Fields>;
    return rfl::NamedTuple<rfl::Field<"secret", typename F1::Type>>(
        std::move(_nt.template get<1>()));
  }
};

struct R3WrappedRename {
  rfl::Description<"desc", rfl::Rename<"fixed_key", int>> a = 1;
  int foo_bar = 2;
};

struct R3CustomCaseNoPreserve {
  template <class StructType, class NamedTupleType>
  static auto process(NamedTupleType&& _nt) {
    return rfl::SnakeCaseToCamelCase::template process<StructType>(
        std::forward<NamedTupleType>(_nt));
  }
};

struct R3CountedVal {
  static inline int copies = 0;
  static inline int moves = 0;
  int v = 0;
  R3CountedVal() = default;
  explicit R3CountedVal(int x) : v(x) {}
  R3CountedVal(const R3CountedVal& o) : v(o.v) { ++copies; }
  R3CountedVal(R3CountedVal&& o) noexcept : v(o.v) { ++moves; }
  R3CountedVal& operator=(const R3CountedVal&) = default;
  R3CountedVal& operator=(R3CountedVal&&) noexcept = default;
};

struct R3DefaultOnlyMeta {
  int x = 1;
};

}  // namespace test_p53_r1_wire_metadata

template <>
struct rfl::SchemaName<test_p53_r1_wire_metadata::R3BaseNT> {
  static constexpr std::string_view value() noexcept { return "R3BaseRecord"; }
};

template <>
struct rfl::SchemaName<test_p53_r1_wire_metadata::R3DivNT> {
  static constexpr std::string_view value() noexcept { return "R3DivRecord"; }
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::R3DivRo> {
  static constexpr std::array<rfl::FieldWireMeta, 1> fields = {{
      {.name = "secret", .default_if_missing = true},
  }};
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::R3SwapSecret> {
  static constexpr std::array<rfl::FieldWireMeta, 1> fields = {{
      {.name = "secret", .skip_write = true},
  }};
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::R3WrappedRename> {
  static constexpr std::array<rfl::FieldWireMeta, 1> fields = {{
      {.name = "foo_bar", .rename = "custom_wire"},
  }};
};

template <>
struct rfl::WireMetadata<test_p53_r1_wire_metadata::R3DefaultOnlyMeta> {
  static constexpr bool default_if_missing = true;
};

namespace test_p53_r1_wire_metadata {

TEST(json, p53_r3_simp336_readonly_parser_schema_name_and_private_keys) {
  std::map<std::string, rfl::parsing::schema::Type> defs;
  const auto t =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, R3BaseRo,
                           rfl::Processors<>>::to_schema(&defs);
  const auto* ref =
      rfl::get_if<rfl::parsing::schema::Type::Reference>(&t.variant_);
  ASSERT_NE(ref, nullptr);
  EXPECT_EQ(ref->name_, "R3BaseRecord");
  rfl::parsing::schema::finalize_definition_names(defs);
  EXPECT_EQ(defs.size(), 1U);
  EXPECT_NE(defs.find("R3BaseRecord"), defs.end());

  // Non-divergent Readonly<BaseNT> shares bare BaseNT's private key.
  std::map<std::string, rfl::parsing::schema::Type> defs_shared;
  (void)rfl::schema::detail::SchemaBuilder<
      rfl::parsing::schema::kDefaultPolicy,
      rfl::Processors<>>::template build<R3BaseNT>(&defs_shared);
  (void)rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, R3BaseRo,
                             rfl::Processors<>>::to_schema(&defs_shared);
  EXPECT_EQ(defs_shared.size(), 1U);
  rfl::parsing::schema::finalize_definition_names(defs_shared);
  EXPECT_EQ(defs_shared.size(), 1U);
  EXPECT_NE(defs_shared.find("R3BaseRecord"), defs_shared.end());

  // Divergent Readonly<DivNT> splits onto its own private key and detects
  // collision against bare DivNT upon finalization.
  std::map<std::string, rfl::parsing::schema::Type> defs_div;
  (void)rfl::schema::detail::SchemaBuilder<
      rfl::parsing::schema::kDefaultPolicy,
      rfl::Processors<>>::template build<R3DivNT>(&defs_div);
  (void)rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, R3DivRo,
                             rfl::Processors<>>::to_schema(&defs_div);
  EXPECT_THROW(rfl::parsing::schema::finalize_definition_names(defs_div),
               std::invalid_argument);
}

TEST(json, p53_r3_simp338_simp340_simp341_processors_origin_tracking) {
  // SIMP-338: SwapNames & DropAndRename must keep skip_write bound to original
  // slot 0 (`secret`), never leaking TOP_SECRET or dropping `pub`.
  const R3SwapSecret s{.secret = "TOP_SECRET", .pub = "PUBLIC_OK"};
  EXPECT_EQ(rfl::json::write<R3SwapNamesProc>(s), R"({"secret":"PUBLIC_OK"})");
  EXPECT_EQ(rfl::json::write<R3DropAndRenameProc>(s),
            R"({"secret":"PUBLIC_OK"})");

  // SIMP-340: Description<..., Rename<...>> under custom non-preserves_bindings
  // case processor preserves WireMetadata rename on sibling fields.
  const R3WrappedRename w{};
  EXPECT_EQ(rfl::json::write<R3CustomCaseNoPreserve>(w),
            R"({"fixed_key":1,"custom_wire":2})");

  // SIMP-341: zero-rename metadata rvalue path avoids redundant copies/moves.
  auto nt_rval = rfl::make_named_tuple(rfl::make_field<"x">(R3CountedVal{7}));
  R3CountedVal::copies = 0;
  R3CountedVal::moves = 0;
  auto out_rval =
      rfl::Processors<>::template process<R3DefaultOnlyMeta>(std::move(nt_rval));
  EXPECT_EQ(out_rval.get<"x">().v, 7);
  EXPECT_EQ(R3CountedVal::copies, 0);
  EXPECT_LE(R3CountedVal::moves, 1);
}

// ---------------------------------------------------------------------------
// SIMP-368 / SIMP-370 / SIMP-371:
// 1. Top-level aggregate HasReadonlyNamedTuple structural view (owner +
//    projected NamedTuple rules) vs nested Outer { Flatten<View>; int sibling; }
//    following actual physical traversal & physical ancestor rules (using
//    actual derived named_tuple_t / to_view and public rfl::json::read/write,
//    with distinct backing-only vs projected-only skipped names so neither
//    masks the other) + flatten-pointer guard retention (SIMP-371, SIMP-373).
// 2. GCC semicolon-containing template arguments for field_names_t AND
//    rfl::Rename raw member-name aliases (SIMP-370).
// ---------------------------------------------------------------------------
struct Simp368Backing {
  int secret = 1;
  int visible = 2;
  int extra = 3;
};

using Simp368ProjectedNT =
    rfl::NamedTuple<rfl::Field<"proj_secret", int>, rfl::Field<"visible", int>>;

struct Simp368AggReadonlyView {
  using RflReadonlyTag = void;
  rfl::Flatten<Simp368Backing> inner{};

  const Simp368ProjectedNT& named_tuple() const noexcept {
    static const Simp368ProjectedNT kNt{10, 20};
    return kNt;
  }
};

struct Simp368OwnerSkipView {
  using RflReadonlyTag = void;
  rfl::Flatten<Simp368Backing> inner{};

  const Simp368ProjectedNT& named_tuple() const noexcept {
    static const Simp368ProjectedNT kNt{10, 20};
    return kNt;
  }
};

struct Simp368OuterWithFlattenView {
  rfl::Flatten<Simp368AggReadonlyView> view{};
  int sibling = 4;
};

struct Simp368AggReadonlyPtrView {
  using RflReadonlyTag = void;
  rfl::Flatten<Simp368Backing*> inner{nullptr};

  const Simp368ProjectedNT& named_tuple() const noexcept {
    static const Simp368ProjectedNT kNt{10, 20};
    return kNt;
  }
};

struct Simp368OuterWithFlattenPtrView {
  rfl::Flatten<Simp368AggReadonlyPtrView> view{};
};

// SIMP-375 / SIMP-376: valid top-level aggregate HasReadonlyNamedTuple views
// containing (a) a non-const reference member and (b) a bit-field (neither
// can be structurally bound by member_type_list_t / num_fields).
struct Simp375RefView {
  using RflReadonlyTag = void;
  Simp368ProjectedNT& ref;

  const Simp368ProjectedNT& named_tuple() const noexcept { return ref; }
};

struct Simp375BitfieldView {
  using RflReadonlyTag = void;
  unsigned flag : 1 = 0;

  const Simp368ProjectedNT& named_tuple() const noexcept {
    static const Simp368ProjectedNT kNt{11, 22};
    return kNt;
  }
};

template <char Sep>
struct Simp370Delimited {
  int count = 0;
};

template <char Sep>
struct Simp370DelimitedRename {
  rfl::Rename<"wire_cnt", int> cpp_cnt = 0;
};

template <class P>
struct Simp370Envelope {
  P data;
};

}  // namespace test_p53_r1_wire_metadata

namespace rfl::wire {
// Distinct isolated skip_input rules:
// - Projected-only top-level rule ("proj_secret") on Simp368ProjectedNT ONLY
// - Owner-level rule ("visible") on Simp368OwnerSkipView ONLY
// - Backing-only physical rule ("secret") on Simp368Backing ONLY
// - Outer sibling rule ("sibling") on Simp368OuterWithFlattenView ONLY
template <>
inline constexpr bool
    skip_input<test_p53_r1_wire_metadata::Simp368ProjectedNT, "proj_secret"> =
        true;
template <>
inline constexpr bool
    skip_input<test_p53_r1_wire_metadata::Simp368OwnerSkipView, "visible"> =
        true;
template <>
inline constexpr bool
    skip_input<test_p53_r1_wire_metadata::Simp368Backing, "secret"> = true;
template <>
inline constexpr bool
    skip_input<test_p53_r1_wire_metadata::Simp368OuterWithFlattenView,
               "sibling"> = true;
}  // namespace rfl::wire

namespace test_p53_r1_wire_metadata {

TEST(json, p6_r4_simp368_simp370_simp371_simp373_wire_readonly_and_semicolon) {
  // 1. Top-level aggregate HasReadonlyNamedTuple (SIMP-368): actual derived
  //    named_tuple_t / to_view exposes projected 2-field shape (proj_secret,
  //    visible) and honors owner + projected-only skip_input rules.
  using AggNT = rfl::named_tuple_t<Simp368AggReadonlyView>;
  using AggView =
      decltype(rfl::to_view(std::declval<Simp368AggReadonlyView&>()));
  static_assert(rfl::internal::HasReadonlyNamedTuple<Simp368AggReadonlyView>);
  static_assert(AggNT::size() == 2U);
  static_assert(AggView::size() == 2U);
  static_assert(
      std::is_same_v<typename AggNT::Names,
                     rfl::Literal<"proj_secret", "visible">>);
  // Projected-only skip_input + visible control
  static_assert(
      rfl::wire::skip_input_at<Simp368AggReadonlyView, AggNT, 0>());
  static_assert(
      !rfl::wire::skip_input_at<Simp368AggReadonlyView, AggNT, 1>());
  // Owner-level skip_input + projected-only skip_input
  static_assert(rfl::wire::skip_input_at<Simp368OwnerSkipView, AggNT, 0>());
  static_assert(rfl::wire::skip_input_at<Simp368OwnerSkipView, AggNT, 1>());
  EXPECT_EQ(rfl::json::write(Simp368AggReadonlyView{}),
            R"({"proj_secret":10,"visible":20})");

  // 2. Nested Outer { Flatten<View>; int sibling; } (SIMP-373): actual derived
  //    named_tuple_t / to_view walks physical backing + sibling (size 4),
  //    matching wire_owner_leaf_count == 4 and physical ancestor skip_input
  //    rules (Backing::secret at index 0, Outer::sibling at index 3).
  using OuterNT = rfl::named_tuple_t<Simp368OuterWithFlattenView>;
  using OuterView =
      decltype(rfl::to_view(std::declval<Simp368OuterWithFlattenView&>()));
  static_assert(
      rfl::wire::detail::wire_owner_has_flatten<Simp368OuterWithFlattenView>());
  static_assert(
      rfl::wire::detail::wire_owner_leaf_count<Simp368OuterWithFlattenView>() ==
      4U);
  static_assert(OuterNT::size() == 4U);
  static_assert(OuterView::size() == 4U);
  static_assert(
      std::is_same_v<typename OuterNT::Names,
                     rfl::Literal<"secret", "visible", "extra", "sibling">>);
  static_assert(
      rfl::wire::skip_input_at<Simp368OuterWithFlattenView, OuterNT, 0>());
  static_assert(
      !rfl::wire::skip_input_at<Simp368OuterWithFlattenView, OuterNT, 1>());
  static_assert(
      !rfl::wire::skip_input_at<Simp368OuterWithFlattenView, OuterNT, 2>());
  static_assert(
      rfl::wire::skip_input_at<Simp368OuterWithFlattenView, OuterNT, 3>());

  // Public write & read integration proof matching fa77e8ac baseline:
  EXPECT_EQ(rfl::json::write(Simp368OuterWithFlattenView{}),
            R"({"secret":1,"visible":2,"extra":3,"sibling":4})");
  const auto parsed = rfl::json::read<Simp368OuterWithFlattenView>(
      R"({"secret":99,"visible":20,"extra":30,"sibling":44})");
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->view.value_.inner.value_.secret, 1);
  EXPECT_EQ(parsed->view.value_.inner.value_.visible, 20);
  EXPECT_EQ(parsed->view.value_.inner.value_.extra, 30);
  EXPECT_EQ(parsed->sibling, 4);

  // 3. SIMP-371: flatten-pointer guard preserved for nested Flatten<View> with
  //    Flatten<Backing*>, while non-pointer control stays false
  static_assert(!rfl::wire::detail::wire_owner_has_flatten_pointer<
                Simp368OuterWithFlattenView>());
  static_assert(rfl::wire::detail::wire_owner_has_flatten_pointer<
                Simp368OuterWithFlattenPtrView>());

  // 4. SIMP-375 / SIMP-376: top-level HasReadonlyNamedTuple aggregates with
  //    reference or bit-field members must never instantiate
  //    wire_owner_has_flatten<U>() / member_type_list_t<U>.
  using RefNT = rfl::named_tuple_t<Simp375RefView>;
  static_assert(rfl::internal::HasReadonlyNamedTuple<Simp375RefView>);
  static_assert(RefNT::size() == 2U);
  static_assert(rfl::wire::skip_input_at<Simp375RefView, RefNT, 0>());
  static_assert(!rfl::wire::skip_input_at<Simp375RefView, RefNT, 1>());
  static_assert(rfl::wire::Record<Simp375RefView>::Field<0>::skip_read);
  static_assert(!rfl::wire::Record<Simp375RefView>::Field<1>::skip_read);
  Simp368ProjectedNT backing_proj{11, 22};
  EXPECT_EQ(rfl::json::write(Simp375RefView{backing_proj}),
            R"({"proj_secret":11,"visible":22})");

  using BfNT = rfl::named_tuple_t<Simp375BitfieldView>;
  static_assert(rfl::internal::HasReadonlyNamedTuple<Simp375BitfieldView>);
  static_assert(BfNT::size() == 2U);
  static_assert(rfl::wire::skip_input_at<Simp375BitfieldView, BfNT, 0>());
  static_assert(!rfl::wire::skip_input_at<Simp375BitfieldView, BfNT, 1>());
  static_assert(rfl::wire::Record<Simp375BitfieldView>::Field<0>::skip_read);
  static_assert(!rfl::wire::Record<Simp375BitfieldView>::Field<1>::skip_read);
  EXPECT_EQ(rfl::json::write(Simp375BitfieldView{1U}),
            R"({"proj_secret":11,"visible":22})");

  // 5. SIMP-370: GCC semicolon-containing template arguments (field_names_t +
  //    rfl::Rename raw member alias)
  using SemiEnv = Simp370Envelope<rfl::Description<"foo; bar", int>>;
  static_assert(std::is_same_v<rfl::field_names_t<Simp370Delimited<';'>>,
                               rfl::Literal<"count">>);
  static_assert(std::is_same_v<rfl::field_names_t<SemiEnv>,
                               rfl::Literal<"data">>);
  static_assert(std::is_same_v<rfl::field_names_t<Simp370DelimitedRename<';'>>,
                               rfl::Literal<"wire_cnt">>);
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  static_assert(
      rfl::internal::DocCheckableFieldNames<
          Simp370DelimitedRename<';'>>::aliases()[0] == "cpp_cnt");
#endif
}

}  // namespace test_p53_r1_wire_metadata
