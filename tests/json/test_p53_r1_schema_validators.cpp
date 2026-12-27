#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/Box.hpp>
#include <rfl/DefaultIfMissing.hpp>
#include <rfl/DefaultTag.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/Description.hpp>
#include <rfl/ExtraFields.hpp>
#include <rfl/Generic.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Present.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/SchemaName.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/UnqualifiedSchemaNames.hpp>
#include <rfl/Validator.hpp>
#include <rfl/WireMetadata.hpp>
#include <rfl/json.hpp>
#include <rfl/parsing/make_type_name.hpp>
#include <rfl/schema/make.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#if __has_include(<rfl/json/internal/to_schema_writer.hpp>)
#error "SIMP-267: dead internal header to_schema_writer.hpp must be deleted in P5.3."
#endif

namespace test_p53_r1_schema_validators {

// ---------------------------------------------------------------------------
// SIMP-264 fixtures: custom validators passing non-exact arithmetic literals
// directly into ValidationType::BoundValue.
// ---------------------------------------------------------------------------
struct CustomLiteralBounds {
  static rfl::Result<std::int64_t> validate(std::int64_t _v) noexcept {
    return _v;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    using VT = rfl::parsing::schema::ValidationType;
    return VT{VT::AllOf{
        .types_ = {
            VT{VT::Minimum{.value_ = 5'000'000'000LL}},
            VT{VT::Maximum{.value_ = 18'000'000'000'000'000'000ULL}},
        }}};
  }
};

struct CustomU32AndFloatBounds {
  static rfl::Result<double> validate(double _v) noexcept { return _v; }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    using VT = rfl::parsing::schema::ValidationType;
    return VT{VT::AllOf{
        .types_ = {
            VT{VT::Minimum{.value_ = 1.5f}},
            VT{VT::Maximum{.value_ = std::uint32_t{3'000'000'000U}}},
        }}};
  }
};

// ---------------------------------------------------------------------------
// SIMP-265 fixtures: nested single-active AllOf + Size stacks.
// ---------------------------------------------------------------------------
struct NoOpConstraint {
  template <class T>
  static rfl::Result<T> validate(T _v) noexcept {
    return _v;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }
};

using InnerSizedString =
    rfl::Validator<std::string, NoOpConstraint, rfl::Size<rfl::Minimum<1>>>;

struct OuterMax5 {
  static rfl::Result<InnerSizedString> validate(InnerSizedString _v) noexcept {
    return _v.value().size() <= 5 ? rfl::Result<InnerSizedString>(std::move(_v))
                                  : rfl::error("too long");
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::Size<rfl::Maximum<5>>::template to_schema<std::string>();
  }
};

struct StringMapHook {
  static rfl::Result<std::string> validate(std::string _s) noexcept {
    return _s;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }

  template <class T, class SchemaType = rfl::parsing::schema::Type>
  static SchemaType to_schema_type() {
    return SchemaType{typename SchemaType::StringMap{
        rfl::Ref<SchemaType>::make(SchemaType{typename SchemaType::String{}})}};
  }
};

using InnerMapMin1 =
    rfl::Validator<std::string, StringMapHook, rfl::Size<rfl::Minimum<1>>>;

struct OuterMapMax4 {
  static rfl::Result<InnerMapMin1> validate(InnerMapMin1 _v) noexcept {
    return _v;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::Size<rfl::Maximum<4>>::template to_schema<std::string>();
  }
};

using InnerSizeAllOfMin2 =
    rfl::Validator<std::string,
                   rfl::Size<rfl::AllOf<NoOpConstraint, rfl::Minimum<2>>>>;

struct OuterSizeAllOfMax5 {
  static rfl::Result<InnerSizeAllOfMin2> validate(
      InnerSizeAllOfMin2 _v) noexcept {
    return _v;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::Size<rfl::Maximum<5>>::template to_schema<std::string>();
  }
};

// ---------------------------------------------------------------------------
// SIMP-266 + Research P1-2 fixtures: Readonly vs custom structural views,
// inline stdlib resolved_schema_name, and empty/null SchemaName TaggedUnion.
// ---------------------------------------------------------------------------
struct Resp {
  bool ok = true;
  int code = 200;
};

using UnnamedRoResp = rfl::Readonly<Resp>;
using UnnamedRoPick = rfl::Readonly<rfl::Pick<Resp, "ok">>;

struct NamedUnderlyingSrc {
  int val = 0;
};
using NamedUnderlyingNT = rfl::named_tuple_t<NamedUnderlyingSrc>;
using RoOfNamedNT = rfl::Readonly<NamedUnderlyingSrc>;

struct DirectNamedRoSrc {
  std::string key;
};
using DirectNamedRo = rfl::Readonly<DirectNamedRoSrc>;

class MinimalView {
 public:
  struct RflReadonlyTag {};
  using NamedTupleType = NamedUnderlyingNT;

  MinimalView() : values_(rfl::make_field<"val">(1)) {}
  const NamedTupleType& named_tuple() const noexcept { return values_; }

 private:
  NamedTupleType values_;
};
static_assert(!std::is_aggregate_v<MinimalView>);

class AliasFreeView {
 public:
  struct RflReadonlyTag {};
  using ImplNT = rfl::NamedTuple<rfl::Field<"label", std::string>>;

  AliasFreeView() : values_(rfl::make_field<"label">(std::string("ok"))) {}
  const ImplNT& named_tuple() const noexcept { return values_; }

 private:
  ImplNT values_;
};

class RecursiveView {
 public:
  struct RflReadonlyTag {};
  using ImplNT =
      rfl::NamedTuple<rfl::Field<"id", int>,
                      rfl::Field<"next", std::shared_ptr<RecursiveView>>>;

  RecursiveView()
      : values_(rfl::make_field<"id">(1),
                rfl::make_field<"next">(std::shared_ptr<RecursiveView>{})) {}
  const ImplNT& named_tuple() const noexcept { return values_; }

 private:
  ImplNT values_;
};

enum class ReflectedEnum { Alpha, Beta };
enum class PlainEnum { One, Two };

struct EmptySvAlt {
  int id = 0;
};
struct NullPtrAlt {
  int id = 0;
};
struct NullAutoAlt {
  int id = 0;
};
struct RuntimeEmptyAlt {
  int id = 0;
};
struct NamedTagAlt {
  int id = 0;
};

template <class Alt>
struct DualDiscHolder {
  rfl::TaggedUnion<"kind", Alt> by_kind;
  rfl::TaggedUnion<"type", Alt> by_type;
};

// ---------------------------------------------------------------------------
// SIMP-269 fixtures: DefaultTag + DefaultIfMissing / WireMetadata default.
// ---------------------------------------------------------------------------
struct IntrusiveA {
  rfl::Literal<"a"> kind;
};

struct IntrusiveB {
  rfl::Literal<"b"> kind;
};

struct IntrusiveC {
  rfl::Literal<"c"> kind;
};

using IntrusiveAB = rfl::TaggedUnion<"kind", IntrusiveA, IntrusiveB>;
using IntrusiveABC =
    rfl::TaggedUnion<"kind", IntrusiveA, IntrusiveB, IntrusiveC>;

struct WrapA {
  using Tag = rfl::Literal<"a">;
  int x = 1;
};

struct WrapB {
  using Tag = rfl::Literal<"b">;
  int y = 2;
};

using WrappedAB = rfl::TaggedUnion<"kind", WrapA, WrapB>;

struct SharedWithStandaloneB {
  IntrusiveAB tagged;
  IntrusiveB standalone_b;
};

struct MetaDefaultB {
  rfl::Literal<"b"> kind;
  int n = 7;
};
using IntrusiveMetaAB = rfl::TaggedUnion<"kind", IntrusiveA, MetaDefaultB>;

struct RecA;
struct RecB;
using RecUnion = rfl::TaggedUnion<"kind", RecA, RecB>;

struct RecA {
  rfl::Literal<"a"> kind;
};

struct RecB {
  rfl::Literal<"b"> kind;
  std::optional<rfl::Box<RecB>> direct_child;
  std::optional<rfl::Box<RecUnion>> union_child;
};

}  // namespace test_p53_r1_schema_validators

template <>
struct rfl::SchemaName<test_p53_r1_schema_validators::NamedUnderlyingNT> {
  static constexpr std::string_view value = "NamedUnderlyingNT";
};

template <>
struct rfl::SchemaName<test_p53_r1_schema_validators::DirectNamedRo> {
  static constexpr std::string_view value = "DirectNamedRo";
};

template <>
struct rfl::SchemaName<test_p53_r1_schema_validators::EmptySvAlt> {
  static constexpr std::string_view value = "";
};

template <>
struct rfl::SchemaName<test_p53_r1_schema_validators::NullPtrAlt> {
  static constexpr const char* value = nullptr;
};

template <>
struct rfl::SchemaName<test_p53_r1_schema_validators::NullAutoAlt> {
  static constexpr auto value = nullptr;
};

template <>
struct rfl::SchemaName<test_p53_r1_schema_validators::RuntimeEmptyAlt> {
  static std::string value() { return ""; }
};

template <>
struct rfl::SchemaName<test_p53_r1_schema_validators::NamedTagAlt> {
  static constexpr std::string_view value = "NamedTagAlt";
};

template <>
struct rfl::Reflector<test_p53_r1_schema_validators::ReflectedEnum> {
  using ReflType = std::string;
  static std::string from(
      const test_p53_r1_schema_validators::ReflectedEnum _e) {
    return _e == test_p53_r1_schema_validators::ReflectedEnum::Alpha ? "alpha"
                                                                     : "beta";
  }
  static test_p53_r1_schema_validators::ReflectedEnum to(
      const std::string& _s) {
    return _s == "beta" ? test_p53_r1_schema_validators::ReflectedEnum::Beta
                        : test_p53_r1_schema_validators::ReflectedEnum::Alpha;
  }
};

template <>
struct rfl::WireMetadata<test_p53_r1_schema_validators::MetaDefaultB> {
  static constexpr bool default_if_missing = true;
};

namespace test_p53_r1_schema_validators {

namespace {

const rfl::parsing::schema::Type::Object* resolve_object(
    const rfl::parsing::schema::Type& _t,
    const std::map<std::string, rfl::parsing::schema::Type>& _defs) {
  if (const auto* obj =
          rfl::get_if<rfl::parsing::schema::Type::Object>(&_t.variant_)) {
    return obj;
  }
  if (const auto* ref =
          rfl::get_if<rfl::parsing::schema::Type::Reference>(&_t.variant_)) {
    const auto it = _defs.find(ref->name_);
    if (it != _defs.end()) {
      return rfl::get_if<rfl::parsing::schema::Type::Object>(
          &it->second.variant_);
    }
  }
  return nullptr;
}

bool has_required_key(const rfl::parsing::schema::Type::Object& _obj,
                      const std::string_view _key) {
  return std::find(_obj.required_.begin(), _obj.required_.end(), _key) !=
         _obj.required_.end();
}

}  // namespace

TEST(json, simp264_bound_value_lossless_numeric_constructors) {
  using VT = rfl::parsing::schema::ValidationType;

  // bool must never implicitly construct BoundValue.
  static_assert(!std::is_constructible_v<VT::BoundValue, bool>);

  const auto expect_alt = [](const VT::BoundValue& _bv, auto _expected) {
    using ExpectedT = decltype(_expected);
    const auto* ptr = rfl::get_if<ExpectedT>(
        static_cast<const VT::BoundValue::Base*>(&_bv));
    ASSERT_NE(ptr, nullptr);
    if constexpr (std::is_same_v<ExpectedT, double>) {
      EXPECT_DOUBLE_EQ(*ptr, _expected);
    } else {
      EXPECT_EQ(*ptr, _expected);
    }
  };

  // Non-exact signed/unsigned/floating types on LP64 and LLP64.
  expect_alt(VT::BoundValue(5'000'000'000LL), std::int64_t{5'000'000'000LL});
  expect_alt(VT::BoundValue(-5'000'000'000LL), std::int64_t{-5'000'000'000LL});
  expect_alt(VT::BoundValue(18'000'000'000'000'000'000ULL),
             std::uint64_t{18'000'000'000'000'000'000ULL});
  expect_alt(VT::BoundValue(std::uint32_t{3'000'000'000U}),
             std::uint64_t{3'000'000'000ULL});
  expect_alt(VT::BoundValue(1.5f), 1.5);
  expect_alt(VT::BoundValue(3.5L), 3.5);
  expect_alt(VT::BoundValue(std::int8_t{-120}), std::int64_t{-120});
  expect_alt(VT::BoundValue(std::int16_t{-30000}), std::int64_t{-30000});
  expect_alt(VT::BoundValue(42), std::int64_t{42});
  expect_alt(VT::BoundValue(std::uint8_t{250}), std::uint64_t{250});
  expect_alt(VT::BoundValue(std::uint16_t{65000}), std::uint64_t{65000});

  // Exact Base alternatives and legacy Variant<double, int> remain unambiguous.
  const std::int64_t exact_i64 = (std::numeric_limits<std::int64_t>::min)();
  const std::uint64_t exact_u64 = (std::numeric_limits<std::uint64_t>::max)();
  const double exact_dbl = 2.75;
  expect_alt(VT::BoundValue{}, std::int64_t{0});
  expect_alt(VT::BoundValue(exact_i64), exact_i64);
  expect_alt(VT::BoundValue(exact_u64), exact_u64);
  expect_alt(VT::BoundValue(exact_dbl), exact_dbl);
  expect_alt(VT::BoundValue(rfl::Variant<double, int>(7)), std::int64_t{7});
  expect_alt(VT::BoundValue(rfl::Variant<double, int>(3.25)), 3.25);

  // End-to-end JSON Schema emission preserves exact literal bounds.
  const auto s1 =
      rfl::json::to_schema<rfl::Validator<std::int64_t, CustomLiteralBounds>>();
  EXPECT_NE(s1.find(R"("minimum":5000000000)"), std::string::npos) << s1;
  EXPECT_NE(s1.find(R"("maximum":18000000000000000000)"), std::string::npos)
      << s1;

  const auto s2 =
      rfl::json::to_schema<rfl::Validator<double, CustomU32AndFloatBounds>>();
  EXPECT_NE(s2.find(R"("minimum":1.5)"), std::string::npos) << s2;
  EXPECT_NE(s2.find(R"("maximum":3000000000)"), std::string::npos) << s2;
}

TEST(json, simp265_nested_allof_size_validation_and_optional_flattening) {
  // 1. Nested Validator<Validator<string, NoOp, Size<Min<1>>>, OuterMax5>.
  const auto s_nested =
      rfl::json::to_schema<rfl::Validator<InnerSizedString, OuterMax5>>();
  EXPECT_EQ(
      s_nested,
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"string","minLength":1,"maxLength":5,"$defs":{}})");

  // 2. ValidatorSchemaType (StringMap) + Size<Min<1>> wrapped in OuterMapMax4.
  const auto s_map =
      rfl::json::to_schema<rfl::Validator<InnerMapMin1, OuterMapMax4>>();
  EXPECT_EQ(
      s_map,
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{"type":"string"},"minProperties":1,"maxProperties":4,"$defs":{}})");

  // 3. Nested Size<AllOf<NoOp, Minimum<2>>> wrapped in OuterSizeAllOfMax5.
  const auto s_size_allof = rfl::json::to_schema<
      rfl::Validator<InnerSizeAllOfMin2, OuterSizeAllOfMax5>>();
  EXPECT_EQ(
      s_size_allof,
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"string","minLength":2,"maxLength":5,"$defs":{}})");

  // 4. OptionalStyle::nullable_type_array preserves both bounds cleanly.
  using OptNested = std::optional<rfl::Validator<InnerSizedString, OuterMax5>>;
  const auto s_oai = rfl::json::to_schema<OptNested>(
      rfl::json::SchemaOptions::openai_strict());
  EXPECT_EQ(s_oai,
            R"({"type":["string","null"],"minLength":1,"maxLength":5})");

  // 5. emit_optional_anyof_branches unwraps single-active AllOf inside Size.
  using OptSizeAllOfAny = std::optional<rfl::Validator<
      std::string,
      rfl::Size<rfl::AllOf<NoOpConstraint,
                           rfl::AnyOf<rfl::EqualTo<1>, rfl::EqualTo<3>>>>>>;
  const auto s_opt_any = rfl::json::to_schema<OptSizeAllOfAny>();
  EXPECT_EQ(
      s_opt_any,
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","anyOf":[{"type":"string","minLength":1,"maxLength":1},{"type":"string","minLength":3,"maxLength":3},{"type":"null"}],"$defs":{}})");
}

TEST(json, simp266_p1_2_readonly_inline_custom_views_and_resolved_names) {
  // 1. Unnamed rfl::Readonly<T> stays inline like rfl::NamedTuple and agrees
  //    with rfl::resolved_schema_name == "".
  EXPECT_TRUE(rfl::resolved_schema_name<UnnamedRoResp>().empty());
  EXPECT_TRUE(
      (rfl::resolved_schema_name<UnnamedRoResp, rfl::UnqualifiedSchemaNames>()
           .empty()));
  EXPECT_TRUE(rfl::resolved_schema_name<UnnamedRoPick>().empty());

  const auto ro_def = rfl::schema::make<UnnamedRoResp>();
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
      ro_def.root_.variant_));
  EXPECT_TRUE(ro_def.definitions_.empty());

  const auto ro_json = rfl::json::to_schema<UnnamedRoResp>();
  const auto nt_json = rfl::json::to_schema<rfl::named_tuple_t<Resp>>();
  EXPECT_EQ(ro_json, nt_json);
  EXPECT_EQ(ro_json.find("ReadonlyNamedTuple"), std::string::npos);

  // 2. Named rfl::Readonly (direct or fallback via NT) still publishes $defs.
  EXPECT_EQ(rfl::resolved_schema_name<RoOfNamedNT>(), "NamedUnderlyingNT");
  EXPECT_EQ(rfl::resolved_schema_name<DirectNamedRo>(), "DirectNamedRo");
  const auto named_ro_def = rfl::schema::make<RoOfNamedNT>();
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      named_ro_def.root_.variant_));
  EXPECT_TRUE(named_ro_def.definitions_.contains("NamedUnderlyingNT"));

  // 3. Custom HasReadonlyNamedTuple views retain SIMP-243 $defs + cycle
  //    breaking and agree 1:1 with inferred/resolved_schema_name.
  static_assert(rfl::inferred_schema_name<MinimalView>() == "MinimalView");
  static_assert(rfl::inferred_schema_name<AliasFreeView>() == "AliasFreeView");
  static_assert(rfl::inferred_schema_name<RecursiveView>() == "RecursiveView");

  EXPECT_EQ(
      (rfl::resolved_schema_name<MinimalView, rfl::UnqualifiedSchemaNames>()),
      "MinimalView");
  EXPECT_EQ(
      (rfl::resolved_schema_name<AliasFreeView, rfl::UnqualifiedSchemaNames>()),
      "AliasFreeView");
  EXPECT_EQ(
      (rfl::resolved_schema_name<RecursiveView, rfl::UnqualifiedSchemaNames>()),
      "RecursiveView");

  const auto mv_def = rfl::schema::make<MinimalView>();
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      mv_def.root_.variant_));
  const auto& mv_ref =
      rfl::get<rfl::parsing::schema::Type::Reference>(mv_def.root_.variant_);
  EXPECT_EQ(mv_ref.name_, rfl::resolved_schema_name<MinimalView>());
  // MinimalView must NOT inherit SchemaName from its internal NamedTupleType.
  EXPECT_NE(mv_ref.name_, "NamedUnderlyingNT");
  EXPECT_TRUE(mv_def.definitions_.contains(mv_ref.name_));

  const auto rv_def =
      rfl::schema::make<RecursiveView, rfl::UnqualifiedSchemaNames>();
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      rv_def.root_.variant_));
  EXPECT_EQ(
      rfl::get<rfl::parsing::schema::Type::Reference>(rv_def.root_.variant_)
          .name_,
      "RecursiveView");
  EXPECT_TRUE(rv_def.definitions_.contains("RecursiveView"));

  // 4. Inline stdlib and wrapper types return "" from resolved_schema_name.
  EXPECT_TRUE((rfl::resolved_schema_name<std::filesystem::path,
                                         rfl::UnqualifiedSchemaNames>()
                   .empty()));
  EXPECT_TRUE(rfl::resolved_schema_name<std::filesystem::path>().empty());
  EXPECT_TRUE(rfl::resolved_schema_name<std::string>().empty());
  EXPECT_TRUE(rfl::resolved_schema_name<std::wstring>().empty());
  EXPECT_TRUE(rfl::resolved_schema_name<std::string_view>().empty());
  EXPECT_TRUE(rfl::resolved_schema_name<std::vector<int>>().empty());
  EXPECT_TRUE(rfl::resolved_schema_name<rfl::Bytestring>().empty());
  EXPECT_TRUE(rfl::resolved_schema_name<rfl::Vectorstring>().empty());
  EXPECT_TRUE((rfl::resolved_schema_name<std::map<std::string, int>>().empty()));
  EXPECT_TRUE(rfl::resolved_schema_name<std::optional<int>>().empty());
  EXPECT_TRUE((rfl::resolved_schema_name<std::array<int, 3>>().empty()));
  EXPECT_TRUE((rfl::resolved_schema_name<std::tuple<int, double>>().empty()));
  EXPECT_TRUE(
      (rfl::resolved_schema_name<std::variant<int, std::string>>().empty()));
  EXPECT_TRUE((rfl::resolved_schema_name<rfl::Literal<"a", "b">>().empty()));
  EXPECT_TRUE((rfl::resolved_schema_name<
               rfl::Validator<int, rfl::Minimum<1>>>()
                   .empty()));
  EXPECT_TRUE(rfl::resolved_schema_name<rfl::ExtraFields<int>>().empty());
  EXPECT_TRUE(
      (rfl::resolved_schema_name<rfl::Description<"d", std::string>>().empty()));
  EXPECT_TRUE(rfl::resolved_schema_name<rfl::Omittable<int>>().empty());
  EXPECT_TRUE(rfl::resolved_schema_name<rfl::Present<int>>().empty());
  EXPECT_TRUE(rfl::resolved_schema_name<PlainEnum>().empty());

  // Published non-aggregate types still return their exact $defs name.
  EXPECT_EQ(
      (rfl::resolved_schema_name<ReflectedEnum, rfl::UnqualifiedSchemaNames>()),
      "ReflectedEnum");
  EXPECT_EQ(
      (rfl::resolved_schema_name<rfl::Generic, rfl::UnqualifiedSchemaNames>()),
      "Generic");
}

TEST(json, simp266_empty_and_null_schema_name_preserves_tagged_union_disc) {
  static_assert(!rfl::parsing::uses_private_definition_key_v<EmptySvAlt>);
  static_assert(!rfl::parsing::uses_private_definition_key_v<NullPtrAlt>);
  static_assert(!rfl::parsing::uses_private_definition_key_v<NullAutoAlt>);
  static_assert(rfl::parsing::uses_private_definition_key_v<NamedTagAlt>);

  EXPECT_TRUE(rfl::schema_name<EmptySvAlt>().empty());
  EXPECT_TRUE(rfl::schema_name<NullPtrAlt>().empty());
  EXPECT_TRUE(rfl::schema_name<NullAutoAlt>().empty());
  EXPECT_TRUE(rfl::schema_name<RuntimeEmptyAlt>().empty());

  const auto s_empty = rfl::json::to_schema<DualDiscHolder<EmptySvAlt>>();
  EXPECT_NE(s_empty.find("EmptySvAlt__tagged_kind"), std::string::npos)
      << s_empty;
  EXPECT_NE(s_empty.find("EmptySvAlt__tagged_type"), std::string::npos)
      << s_empty;

  const auto s_null = rfl::json::to_schema<DualDiscHolder<NullPtrAlt>>();
  EXPECT_NE(s_null.find("NullPtrAlt__tagged_kind"), std::string::npos)
      << s_null;
  EXPECT_NE(s_null.find("NullPtrAlt__tagged_type"), std::string::npos)
      << s_null;

  const auto s_auto_null = rfl::json::to_schema<DualDiscHolder<NullAutoAlt>>();
  EXPECT_NE(s_auto_null.find("NullAutoAlt__tagged_kind"), std::string::npos)
      << s_auto_null;
  EXPECT_NE(s_auto_null.find("NullAutoAlt__tagged_type"), std::string::npos)
      << s_auto_null;

  const auto s_rt_empty =
      rfl::json::to_schema<DualDiscHolder<RuntimeEmptyAlt>>();
  EXPECT_NE(s_rt_empty.find("RuntimeEmptyAlt__tagged_kind"), std::string::npos)
      << s_rt_empty;
  EXPECT_NE(s_rt_empty.find("RuntimeEmptyAlt__tagged_type"), std::string::npos)
      << s_rt_empty;

#if RFL_HAS_EXCEPTIONS
  EXPECT_THROW(rfl::json::to_schema<DualDiscHolder<NamedTagAlt>>(),
               std::invalid_argument);
#endif
}

TEST(json, simp269_default_tag_with_default_if_missing_non_selected_required) {
  // 1. Intrusive TaggedUnion + DefaultTag<"kind", "a"> + DefaultIfMissing:
  //    selected A drops "kind" from required; non-selected B keeps "kind".
  {
    const auto def = rfl::schema::make<
        IntrusiveAB, rfl::DefaultTag<"kind", "a">, rfl::DefaultIfMissing>();
    ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::AnyOf>(
        def.root_.variant_));
    const auto& one_of =
        rfl::get<rfl::parsing::schema::Type::AnyOf>(def.root_.variant_);
    EXPECT_TRUE(one_of.mutually_exclusive_);
    ASSERT_EQ(one_of.types_.size(), 2U);

    const auto* obj_a = resolve_object(one_of.types_[0], def.definitions_);
    const auto* obj_b = resolve_object(one_of.types_[1], def.definitions_);
    ASSERT_NE(obj_a, nullptr);
    ASSERT_NE(obj_b, nullptr);
    EXPECT_FALSE(has_required_key(*obj_a, "kind"));
    EXPECT_TRUE(has_required_key(*obj_b, "kind"));

    const auto js = rfl::json::to_schema<
        IntrusiveAB, rfl::DefaultTag<"kind", "a">, rfl::DefaultIfMissing>();
    EXPECT_NE(js.find(R"("oneOf")"), std::string::npos) << js;
    EXPECT_NE(js.find(R"("required":["kind"])"), std::string::npos) << js;
  }

  // 2. 3-alternative union: ALL non-selected alternatives (B and C) keep "kind".
  {
    const auto def = rfl::schema::make<
        IntrusiveABC, rfl::DefaultTag<"kind", "a">, rfl::DefaultIfMissing>();
    const auto& one_of =
        rfl::get<rfl::parsing::schema::Type::AnyOf>(def.root_.variant_);
    ASSERT_EQ(one_of.types_.size(), 3U);
    const auto* obj_a = resolve_object(one_of.types_[0], def.definitions_);
    const auto* obj_b = resolve_object(one_of.types_[1], def.definitions_);
    const auto* obj_c = resolve_object(one_of.types_[2], def.definitions_);
    ASSERT_NE(obj_a, nullptr);
    ASSERT_NE(obj_b, nullptr);
    ASSERT_NE(obj_c, nullptr);
    EXPECT_FALSE(has_required_key(*obj_a, "kind"));
    EXPECT_TRUE(has_required_key(*obj_b, "kind"));
    EXPECT_TRUE(has_required_key(*obj_c, "kind"));
  }

  // 3. Non-intrusive wrapped alternatives: WrapB requires ONLY "kind" (not "y").
  {
    const auto def = rfl::schema::make<
        WrappedAB, rfl::DefaultTag<"kind", "a">, rfl::DefaultIfMissing>();
    const auto& one_of =
        rfl::get<rfl::parsing::schema::Type::AnyOf>(def.root_.variant_);
    ASSERT_EQ(one_of.types_.size(), 2U);
    const auto* obj_a = resolve_object(one_of.types_[0], def.definitions_);
    const auto* obj_b = resolve_object(one_of.types_[1], def.definitions_);
    ASSERT_NE(obj_a, nullptr);
    ASSERT_NE(obj_b, nullptr);
    EXPECT_TRUE(obj_a->required_.empty());
    EXPECT_EQ(obj_b->required_, (std::vector<std::string>{"kind"}));
  }

  // 4. Standalone IntrusiveB coexists cleanly alongside TaggedUnion in the same
  //    schema: union branch requires "kind", standalone allows omitting "kind".
  {
    const auto def = rfl::schema::make<
        SharedWithStandaloneB, rfl::DefaultTag<"kind", "a">,
        rfl::DefaultIfMissing>();
    const auto* root_obj = resolve_object(def.root_, def.definitions_);
    ASSERT_NE(root_obj, nullptr);
    const auto tagged_t = root_obj->types_.get("tagged");
    const auto standalone_t = root_obj->types_.get("standalone_b");
    ASSERT_TRUE(tagged_t.has_value());
    ASSERT_TRUE(standalone_t.has_value());

    const auto& one_of =
        rfl::get<rfl::parsing::schema::Type::AnyOf>(tagged_t->variant_);
    const auto* union_b = resolve_object(one_of.types_[1], def.definitions_);
    const auto* standalone_b = resolve_object(*standalone_t, def.definitions_);
    ASSERT_NE(union_b, nullptr);
    ASSERT_NE(standalone_b, nullptr);
    EXPECT_TRUE(has_required_key(*union_b, "kind"));
    EXPECT_FALSE(has_required_key(*standalone_b, "kind"));
  }

  // 5. WireMetadata<MetaDefaultB>::default_if_missing = true without global
  //    DefaultIfMissing still keeps "kind" required on non-selected MetaDefaultB.
  {
    const auto def =
        rfl::schema::make<IntrusiveMetaAB, rfl::DefaultTag<"kind", "a">>();
    const auto& one_of =
        rfl::get<rfl::parsing::schema::Type::AnyOf>(def.root_.variant_);
    const auto* obj_a = resolve_object(one_of.types_[0], def.definitions_);
    const auto* obj_b = resolve_object(one_of.types_[1], def.definitions_);
    ASSERT_NE(obj_a, nullptr);
    ASSERT_NE(obj_b, nullptr);
    EXPECT_FALSE(has_required_key(*obj_a, "kind"));
    EXPECT_EQ(obj_b->required_, (std::vector<std::string>{"kind"}));
  }

  // 6. Without DefaultIfMissing, non-selected IntrusiveB keeps its unsuffixed
  //    $defs name (no redundant __required_tag_ suffix).
  {
    const auto def =
        rfl::schema::make<IntrusiveAB, rfl::DefaultTag<"kind", "a">>();
    const auto& one_of =
        rfl::get<rfl::parsing::schema::Type::AnyOf>(def.root_.variant_);
    const auto& ref_b =
        rfl::get<rfl::parsing::schema::Type::Reference>(one_of.types_[1].variant_);
    EXPECT_EQ(ref_b.name_.find("__required_tag_"), std::string::npos)
        << ref_b.name_;
  }

  // 7. Self-recursive non-selected alternative terminates cleanly and scopes
  //    RequiredTagField strictly to the union alternative (not direct_child).
  {
    const auto def = rfl::schema::make<
        RecUnion, rfl::DefaultTag<"kind", "a">, rfl::DefaultIfMissing>();
    const auto& one_of =
        rfl::get<rfl::parsing::schema::Type::AnyOf>(def.root_.variant_);
    const auto* union_b = resolve_object(one_of.types_[1], def.definitions_);
    ASSERT_NE(union_b, nullptr);
    EXPECT_TRUE(has_required_key(*union_b, "kind"));

    const auto direct_opt = union_b->types_.get("direct_child");
    ASSERT_TRUE(direct_opt.has_value());
    const auto& direct_inner =
        rfl::get<rfl::parsing::schema::Type::Optional>(direct_opt->variant_)
            .type_;
    const auto* direct_b = resolve_object(*direct_inner, def.definitions_);
    ASSERT_NE(direct_b, nullptr);
    EXPECT_FALSE(has_required_key(*direct_b, "kind"));
  }

  // 8. Output direction always requires discriminator on all alternatives.
  {
    constexpr rfl::parsing::schema::Policy kOutPol{
        .direction = rfl::parsing::schema::DirectionMode::output,
    };
    const auto def = rfl::schema::make_with_policy<
        kOutPol, IntrusiveAB, rfl::DefaultTag<"kind", "a">,
        rfl::DefaultIfMissing>();
    const auto& one_of =
        rfl::get<rfl::parsing::schema::Type::AnyOf>(def.root_.variant_);
    const auto* obj_a = resolve_object(one_of.types_[0], def.definitions_);
    const auto* obj_b = resolve_object(one_of.types_[1], def.definitions_);
    ASSERT_NE(obj_a, nullptr);
    ASSERT_NE(obj_b, nullptr);
    EXPECT_TRUE(has_required_key(*obj_a, "kind"));
    EXPECT_TRUE(has_required_key(*obj_b, "kind"));
  }
}

}  // namespace test_p53_r1_schema_validators
