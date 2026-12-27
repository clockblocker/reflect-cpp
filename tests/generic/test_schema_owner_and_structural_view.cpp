#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/schema/make.hpp>
#include <rfl/wire.hpp>
#include <string>
#include <type_traits>
#include <utility>
#include <version>

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)
#include <expected>
#endif

namespace test_schema_owner_and_structural_view {

// ---------------------------------------------------------------------------
// 1. SIMP-234 / SIMP-242: Standalone & nested NamedTuple owner-scoped
//    wire::skip_input and SkipDeserialization parity under processors.
// ---------------------------------------------------------------------------
using OwnerSkipNT =
    rfl::NamedTuple<rfl::Field<"id", int>, rfl::Field<"secret", std::string>>;

using SnakeOwnerSkipNT =
    rfl::NamedTuple<rfl::Field<"my_id", int>,
                    rfl::Field<"my_secret", std::string>>;

struct OuterWithNestedSkipNT {
  int id = 0;
  rfl::NamedTuple<rfl::Field<"a", rfl::SkipDeserialization<int>>,
                  rfl::Field<"b", std::string>>
      nested{rfl::make_field<"a">(1), rfl::make_field<"b">(std::string("hi"))};
};

// ---------------------------------------------------------------------------
// 2. SIMP-235 / SIMP-243: Minimal non-aggregate structural views carrying
//    RflReadonlyTag without any downstream Readonly.hpp header.
// ---------------------------------------------------------------------------
class MinimalView {
 public:
  struct RflReadonlyTag {};
  using NamedTupleType =
      rfl::NamedTuple<rfl::Field<"x", int>, rfl::Field<"label", std::string>>;

  explicit MinimalView(NamedTupleType _nt) : values_(std::move(_nt)) {}
  const NamedTupleType& named_tuple() const noexcept { return values_; }

 private:
  NamedTupleType values_;
};
static_assert(!std::is_aggregate_v<MinimalView>);

class MinimalViewOwnerSkip {
 public:
  struct RflReadonlyTag {};
  using NamedTupleType =
      rfl::NamedTuple<rfl::Field<"x", int>, rfl::Field<"hidden", std::string>>;

  explicit MinimalViewOwnerSkip(NamedTupleType _nt) : values_(std::move(_nt)) {}
  const NamedTupleType& named_tuple() const noexcept { return values_; }

 private:
  NamedTupleType values_;
};
static_assert(!std::is_aggregate_v<MinimalViewOwnerSkip>);

class MinimalViewParserNoToSchema {
 public:
  struct RflReadonlyTag {};
  using NamedTupleType =
      rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", bool>>;

  explicit MinimalViewParserNoToSchema(NamedTupleType _nt)
      : values_(std::move(_nt)) {}
  const NamedTupleType& named_tuple() const noexcept { return values_; }

 private:
  NamedTupleType values_;
};

class MinimalViewCustomParser {
 public:
  struct RflReadonlyTag {};
  using NamedTupleType = rfl::NamedTuple<rfl::Field<"raw", int>>;

  explicit MinimalViewCustomParser(NamedTupleType _nt)
      : values_(std::move(_nt)) {}
  const NamedTupleType& named_tuple() const noexcept { return values_; }

 private:
  NamedTupleType values_;
};

class MinimalViewOverride {
 public:
  struct RflReadonlyTag {};
  using NamedTupleType = rfl::NamedTuple<rfl::Field<"raw", int>>;

  explicit MinimalViewOverride(NamedTupleType _nt) : values_(std::move(_nt)) {}
  const NamedTupleType& named_tuple() const noexcept { return values_; }

 private:
  NamedTupleType values_;
};

// Alias-free structural view: NO nested `using NamedTupleType` alias!
class AliasFreeView {
 public:
  struct RflReadonlyTag {};
  using ImplNT = rfl::NamedTuple<rfl::Field<"first_name", std::string>,
                                 rfl::Field<"item_count", int>>;

  AliasFreeView()
      : values_(rfl::make_field<"first_name">(std::string("alice")),
                rfl::make_field<"item_count">(3)) {}
  const ImplNT& named_tuple() const noexcept { return values_; }

 private:
  ImplNT values_;
};
static_assert(!std::is_aggregate_v<AliasFreeView>);

// Self-recursive structural view through shared_ptr (also alias-free).
class RecursiveView {
 public:
  struct RflReadonlyTag {};
  using ImplNT =
      rfl::NamedTuple<rfl::Field<"val", int>,
                      rfl::Field<"next", std::shared_ptr<RecursiveView>>>;

  RecursiveView()
      : values_(rfl::make_field<"val">(1),
                rfl::make_field<"next">(std::shared_ptr<RecursiveView>{})) {}
  const ImplNT& named_tuple() const noexcept { return values_; }

 private:
  ImplNT values_;
};
static_assert(!std::is_aggregate_v<RecursiveView>);

// Structural view with explicit Reflector<T>: reflector MUST win over fallback.
class ReflectedView {
 public:
  struct RflReadonlyTag {};
  using ImplNT = rfl::NamedTuple<rfl::Field<"internal_raw", int>>;

  ReflectedView() : values_(rfl::make_field<"internal_raw">(5)) {}
  const ImplNT& named_tuple() const noexcept { return values_; }

 private:
  ImplNT values_;
};

// Structural view with ReflectionType: ReflectionType MUST win over fallback.
class ReflTypeView {
 public:
  struct RflReadonlyTag {};
  using ReflectionType = std::string;
  using ImplNT = rfl::NamedTuple<rfl::Field<"internal_raw", int>>;

  ReflTypeView() : values_(rfl::make_field<"internal_raw">(7)) {}
  const ImplNT& named_tuple() const noexcept { return values_; }
  std::string reflection() const { return "reflected-text"; }

 private:
  ImplNT values_;
};

struct StructuralDefaultHolder {
  rfl::DefaultVal<AliasFreeView> view{};
  rfl::DefaultVal<ReflectedView> refl{};
  rfl::DefaultVal<ReflTypeView> rtype{};
};

// SIMP-247: Negative structural-view types (must NOT satisfy
// HasReadonlyNamedTuple).
struct IncompleteStructuralView;

struct PtrReturningView {
  struct RflReadonlyTag {};
  int raw_val = 42;
  const rfl::NamedTuple<rfl::Field<"x", int>>* named_tuple() const noexcept {
    return nullptr;
  }
};

struct NonNtReturningView {
  struct RflReadonlyTag {};
  int named_tuple() const noexcept { return 0; }
};

struct VoidReturningView {
  struct RflReadonlyTag {};
  void named_tuple() const noexcept {}
};

// SIMP-248: Nested snake_case fields holding AliasFreeView, ReflectedView,
// and ReflTypeView to verify outer processor transformation vs inner raw
// view / reflector / ReflectionType parity across write, schema, and defaults.
struct NestedStructuralHolder {
  rfl::DefaultVal<AliasFreeView> view_field{};
  rfl::DefaultVal<ReflectedView> refl_field{};
  rfl::DefaultVal<ReflTypeView> rtype_field{};
};

// SIMP-250(1)-(5): Additional structural-view fixtures covering volatile
// return rejection, const-only overload dispatch, by-value named_tuple(),
// aggregate RflReadonlyTag guard, snake-case owner skip, nested ordinary
// aggregate inside a structural view, NoFieldNames/NoOptionals, move-only
// fields, empty NamedTuple<>, and Flatten<PtrReturningView>.
class MinimalSnakeViewOwnerSkip {
 public:
  struct RflReadonlyTag {};
  using NamedTupleType =
      rfl::NamedTuple<rfl::Field<"my_value", int>,
                      rfl::Field<"my_hidden", std::string>>;

  explicit MinimalSnakeViewOwnerSkip(NamedTupleType _nt)
      : values_(std::move(_nt)) {}
  const NamedTupleType& named_tuple() const noexcept { return values_; }

 private:
  NamedTupleType values_;
};
static_assert(!std::is_aggregate_v<MinimalSnakeViewOwnerSkip>);

struct InnerSnakeAgg {
  int sub_count = 9;
};

class OuterViewWithNestedAgg {
 public:
  struct RflReadonlyTag {};
  using ImplNT = rfl::NamedTuple<rfl::Field<"outer_key", InnerSnakeAgg>>;

  OuterViewWithNestedAgg()
      : values_(rfl::make_field<"outer_key">(InnerSnakeAgg{})) {}
  const ImplNT& named_tuple() const noexcept { return values_; }

 private:
  ImplNT values_;
};

class OptionalFieldView {
 public:
  struct RflReadonlyTag {};
  using ImplNT =
      rfl::NamedTuple<rfl::Field<"req_id", int>,
                      rfl::Field<"opt_tag", std::optional<std::string>>>;

  OptionalFieldView()
      : values_(rfl::make_field<"req_id">(7),
                rfl::make_field<"opt_tag">(std::nullopt)) {}
  const ImplNT& named_tuple() const noexcept { return values_; }

 private:
  ImplNT values_;
};

struct VolatileReturningView {
  struct RflReadonlyTag {};
  int raw_val = 5;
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

struct TagOnlyView {
  struct RflReadonlyTag {};
  int v = 1;
};

struct ByValueView {
  struct RflReadonlyTag {};
  int x = 42;
  rfl::NamedTuple<rfl::Field<"x", int>> named_tuple() const {
    return rfl::make_named_tuple(rfl::make_field<"x">(x));
  }
};

struct ConstOnlyOverloadView {
  struct RflReadonlyTag {};
  using NT = rfl::NamedTuple<rfl::Field<"x", int>>;
  NT nt_{rfl::make_field<"x">(11)};
  const NT& named_tuple() const noexcept { return nt_; }
  void named_tuple() = delete;
};

struct AggReadonlyView {
  struct RflReadonlyTag {};
  using NT = rfl::NamedTuple<rfl::Field<"a", int>>;
  NT nt_{rfl::make_field<"a">(3)};
  const NT& named_tuple() const noexcept { return nt_; }
};
static_assert(std::is_aggregate_v<AggReadonlyView>);

class EmptyNamedTupleView {
 public:
  struct RflReadonlyTag {};
  using NT = rfl::NamedTuple<>;
  const NT& named_tuple() const noexcept { return nt_; }

 private:
  NT nt_{};
};

class MoveOnlyFieldView {
 public:
  struct RflReadonlyTag {};
  using NT = rfl::NamedTuple<rfl::Field<"ptr", std::unique_ptr<int>>>;
  MoveOnlyFieldView()
      : nt_(rfl::make_field<"ptr">(std::make_unique<int>(99))) {}
  const NT& named_tuple() const noexcept { return nt_; }

 private:
  NT nt_;
};

struct FlattenPtrReturningHolder {
  rfl::Flatten<PtrReturningView> sub{};
  int extra = 7;
};

// ---------------------------------------------------------------------------
// 3. P4-P2-1: Local PresenceMode::present wrapper around SkipDeserialization
//    to verify DirectionMode::output uses !Rules::presence_optional.
// ---------------------------------------------------------------------------
template <class T>
struct LocalPresent {
  using Type = T;
  T val_{};
  const T& value() const noexcept { return val_; }
};

struct OutputPresentSkipRec {
  int id = 0;
  LocalPresent<rfl::SkipDeserialization<int>> computed{42};
};

}  // namespace test_schema_owner_and_structural_view

template <>
inline constexpr bool
    rfl::wire::skip_input<test_schema_owner_and_structural_view::OwnerSkipNT,
                          "secret"> = true;

template <>
inline constexpr bool rfl::wire::skip_input<
    test_schema_owner_and_structural_view::SnakeOwnerSkipNT, "my_secret"> =
    true;

template <>
inline constexpr bool rfl::wire::skip_input<
    test_schema_owner_and_structural_view::MinimalViewOwnerSkip, "hidden"> =
    true;

template <>
inline constexpr bool rfl::wire::skip_input<
    test_schema_owner_and_structural_view::MinimalSnakeViewOwnerSkip,
    "my_hidden"> = true;

template <>
struct rfl::Reflector<test_schema_owner_and_structural_view::ReflectedView> {
  using ReflType = std::string;
  static std::string from(
      const test_schema_owner_and_structural_view::ReflectedView&) {
    return "from-reflector";
  }
  static test_schema_owner_and_structural_view::ReflectedView to(
      const std::string&) {
    return test_schema_owner_and_structural_view::ReflectedView{};
  }
};

template <class T>
struct rfl::internal::UnwrapFieldImpl<
    test_schema_owner_and_structural_view::LocalPresent<T>> {
  using Inner = T;
  using ValueType = typename UnwrapField<T>::ValueType;
  using RenameName = typename UnwrapField<T>::RenameName;
  static constexpr bool defaulted = UnwrapField<T>::defaulted;
  static constexpr bool skip_read = UnwrapField<T>::skip_read;
  static constexpr bool skip_write = UnwrapField<T>::skip_write;
  static constexpr PresenceMode presence = PresenceMode::present;
};

namespace rfl::parsing {

// Mirrors Phase 5 ParserReadonly: custom Parser specialization WITHOUT
// `to_schema`, verifying SchemaBuilder falls back cleanly without recursion.
template <class R, class W, class ProcessorsType>
struct Parser<
    R, W, test_schema_owner_and_structural_view::MinimalViewParserNoToSchema,
    ProcessorsType> {
  using View =
      test_schema_owner_and_structural_view::MinimalViewParserNoToSchema;
  using InputVarType = typename R::InputVarType;

  static Result<View> read(const R& _r, const InputVarType& _var) noexcept {
    return Parser<R, W, typename View::NamedTupleType, ProcessorsType>::read(
               _r, _var)
        .transform([](auto&& _nt) { return View(std::move(_nt)); });
  }

  template <class P>
  static void write(const W& _w, const View& _v, const P& _parent) {
    Parser<R, W, typename View::NamedTupleType, ProcessorsType>::write(
        _w, _v.named_tuple(), _parent);
  }
};

// Legitimate custom Parser::to_schema on a RflReadonlyTag view must retain
// Priority 2 precedence over the structural-view fallback without recursion.
template <class R, class W, class ProcessorsType>
struct Parser<R, W,
              test_schema_owner_and_structural_view::MinimalViewCustomParser,
              ProcessorsType> {
  using View = test_schema_owner_and_structural_view::MinimalViewCustomParser;
  using InputVarType = typename R::InputVarType;

  static Result<View> read(const R&, const InputVarType&) noexcept {
    return error("unused");
  }

  template <class P>
  static void write(const W& _w, const View&, const P& _parent) {
    Parser<R, W, std::string, ProcessorsType>::write(
        _w, std::string("custom-parser-write"), _parent);
  }

  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::String{}};
  }
};

// Custom Parser::to_schema ALSO present on MinimalViewOverride to verify
// explicit SchemaOverride retains Priority 1 precedence over BOTH custom
// Parser::to_schema and the structural-view fallback.
template <class R, class W, class ProcessorsType>
struct Parser<R, W, test_schema_owner_and_structural_view::MinimalViewOverride,
              ProcessorsType> {
  using View = test_schema_owner_and_structural_view::MinimalViewOverride;
  using InputVarType = typename R::InputVarType;

  static Result<View> read(const R&, const InputVarType&) noexcept {
    return error("unused");
  }

  template <class P>
  static void write(const W&, const View&, const P&) {}

  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::Boolean{}};
  }
};

}  // namespace rfl::parsing

template <>
struct rfl::SchemaOverride<
    test_schema_owner_and_structural_view::MinimalViewOverride> {
  static constexpr bool enabled = true;
  static parsing::schema::Type to_schema(
      std::map<std::string, parsing::schema::Type>*) {
    return parsing::schema::Type{parsing::schema::Type::String{}};
  }
};

namespace test_schema_owner_and_structural_view {

static const rfl::parsing::schema::Type::Object* resolve_ref_object(
    const rfl::parsing::schema::Definition& def) {
  if (!rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
          def.root_.variant_)) {
    return nullptr;
  }
  const auto& ref =
      rfl::get<rfl::parsing::schema::Type::Reference>(def.root_.variant_);
  const auto it = def.definitions_.find(ref.name_);
  if (it == def.definitions_.end()) return nullptr;
  if (!rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
          it->second.variant_)) {
    return nullptr;
  }
  return &rfl::get<rfl::parsing::schema::Type::Object>(it->second.variant_);
}

TEST(generic, simp234_standalone_named_tuple_skip_input_parity) {
  // Read path: "secret" is skipped on input and stays default-constructed.
  const auto parsed =
      rfl::json::read<OwnerSkipNT>(R"({"id":7,"secret":"ignored"})");
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(rfl::get<"id">(*parsed), 7);
  EXPECT_EQ(rfl::get<"secret">(*parsed), "");

  // Codec-free input schema must omit "secret" identically to read.
  const auto made = rfl::schema::make<OwnerSkipNT>();
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
      made.root_.variant_));
  const auto& obj =
      rfl::get<rfl::parsing::schema::Type::Object>(made.root_.variant_);
  EXPECT_EQ(obj.types_.size(), 1U);
  EXPECT_TRUE(obj.types_.get("id").has_value());
  EXPECT_FALSE(obj.types_.get("secret").has_value());

  // JSON schema matches codec-free make.
  const auto js = rfl::json::to_schema<OwnerSkipNT>();
  EXPECT_NE(js.find("\"id\""), std::string::npos);
  EXPECT_EQ(js.find("\"secret\""), std::string::npos);
}

TEST(generic,
     p4r2_p1_1_named_tuple_skip_under_add_struct_name_and_snake_to_camel) {
  // 1. Nested NamedTuple with SkipDeserialization followed by ordinary visible
  //    sibling "b" under AddStructName<"type">: "a" omitted, "b" preserved!
  const auto outer_js =
      rfl::json::to_schema<OuterWithNestedSkipNT, rfl::AddStructName<"type">>();
  EXPECT_EQ(outer_js.find("\"a\""), std::string::npos) << outer_js;
  EXPECT_NE(outer_js.find("\"b\""), std::string::npos) << outer_js;

  // 2. Owner-scoped wire::skip_input under prefixing processor AddStructName:
  //    read and input schema match, ordinary sibling "id" stays present.
  const auto p_read =
      rfl::json::read<OwnerSkipNT, rfl::AddStructName<"type">>(
          R"({"id":7,"secret":"ignored"})");
  ASSERT_TRUE(p_read.has_value()) << p_read.error().what();
  EXPECT_EQ(rfl::get<"id">(*p_read), 7);
  EXPECT_EQ(rfl::get<"secret">(*p_read), "");

  const auto p_made =
      rfl::schema::make<OwnerSkipNT, rfl::AddStructName<"type">>();
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
      p_made.root_.variant_));
  const auto& p_obj =
      rfl::get<rfl::parsing::schema::Type::Object>(p_made.root_.variant_);
  EXPECT_EQ(p_obj.types_.size(), 1U);
  EXPECT_TRUE(p_obj.types_.get("id").has_value());
  EXPECT_FALSE(p_obj.types_.get("secret").has_value());

  const auto p_js =
      rfl::json::to_schema<OwnerSkipNT, rfl::AddStructName<"type">>();
  EXPECT_NE(p_js.find("\"id\""), std::string::npos) << p_js;
  EXPECT_EQ(p_js.find("\"secret\""), std::string::npos) << p_js;

  // 3. Owner-scoped wire::skip_input under renaming processor
  //    SnakeCaseToCamelCase: read and input schema match, "my_id" stays.
  const auto s_read =
      rfl::json::read<SnakeOwnerSkipNT, rfl::SnakeCaseToCamelCase>(
          R"({"my_id":9,"my_secret":"ignored"})");
  ASSERT_TRUE(s_read.has_value()) << s_read.error().what();
  EXPECT_EQ(rfl::get<"my_id">(*s_read), 9);
  EXPECT_EQ(rfl::get<"my_secret">(*s_read), "");

  const auto s_made =
      rfl::schema::make<SnakeOwnerSkipNT, rfl::SnakeCaseToCamelCase>();
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
      s_made.root_.variant_));
  const auto& s_obj =
      rfl::get<rfl::parsing::schema::Type::Object>(s_made.root_.variant_);
  EXPECT_EQ(s_obj.types_.size(), 1U);
  EXPECT_TRUE(s_obj.types_.get("my_id").has_value());
  EXPECT_FALSE(s_obj.types_.get("my_secret").has_value());

  const auto s_js =
      rfl::json::to_schema<SnakeOwnerSkipNT, rfl::SnakeCaseToCamelCase>();
  EXPECT_NE(s_js.find("\"my_id\""), std::string::npos) << s_js;
  EXPECT_EQ(s_js.find("\"my_secret\""), std::string::npos) << s_js;
}

TEST(generic, simp235_structural_view_codec_free_json_and_precedence) {
  // (a) Codec-free rfl::schema::make (NoLegacyHook) on minimal non-aggregate
  // view resolves cleanly via shared make_reference ($ref + $defs).
  const auto made = rfl::schema::make<MinimalView>();
  const auto* obj = resolve_ref_object(made);
  ASSERT_NE(obj, nullptr);
  EXPECT_EQ(obj->types_.size(), 2U);
  EXPECT_TRUE(obj->types_.get("x").has_value());
  EXPECT_TRUE(obj->types_.get("label").has_value());

  // (b) JSON schema on minimal non-aggregate view (default dispatch, no
  // recursion).
  const auto js = rfl::json::to_schema<MinimalView>();
  EXPECT_NE(js.find("\"x\""), std::string::npos);
  EXPECT_NE(js.find("\"label\""), std::string::npos);

  // (c) Owner-scoped wire::skip_input applies to structural view fallback.
  const auto made_skip = rfl::schema::make<MinimalViewOwnerSkip>();
  const auto* skip_obj = resolve_ref_object(made_skip);
  ASSERT_NE(skip_obj, nullptr);
  EXPECT_EQ(skip_obj->types_.size(), 1U);
  EXPECT_TRUE(skip_obj->types_.get("x").has_value());
  EXPECT_FALSE(skip_obj->types_.get("hidden").has_value());

  // (d) Custom Parser without to_schema (mirrors Phase 5 ParserReadonly) falls
  // back to structural-view builder cleanly.
  const auto made_no_ts =
      rfl::schema::make<MinimalViewParserNoToSchema>();
  const auto* no_ts_obj = resolve_ref_object(made_no_ts);
  ASSERT_NE(no_ts_obj, nullptr);
  const auto js_no_ts =
      rfl::json::to_schema<MinimalViewParserNoToSchema>();
  EXPECT_NE(js_no_ts.find("\"a\""), std::string::npos);
  EXPECT_NE(js_no_ts.find("\"b\""), std::string::npos);

  // (e) Legitimate custom Parser::to_schema retains Priority 2 precedence over
  // fallback in codec-aware to_schema (returns String, not Object), while
  // codec-free make uses the structural-view fallback.
  const auto js_custom = rfl::json::to_schema<MinimalViewCustomParser>();
  EXPECT_NE(js_custom.find("\"type\":\"string\""), std::string::npos);
  EXPECT_EQ(js_custom.find("\"raw\""), std::string::npos);
  const auto made_custom = rfl::schema::make<MinimalViewCustomParser>();
  EXPECT_NE(resolve_ref_object(made_custom), nullptr);

  // (f) Explicit SchemaOverride retains Priority 1 precedence over BOTH custom
  // Parser::to_schema (Boolean) and fallback (Object) in codec-free AND JSON.
  const auto made_ovr = rfl::schema::make<MinimalViewOverride>();
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::String>(
      made_ovr.root_.variant_));
  const auto js_ovr = rfl::json::to_schema<MinimalViewOverride>();
  EXPECT_NE(js_ovr.find("\"type\":\"string\""), std::string::npos);
  EXPECT_EQ(js_ovr.find("\"type\":\"boolean\""), std::string::npos);
}

TEST(generic, simp243_recursive_reflected_alias_free_and_transform_defaults) {
  // 1. Self-recursive structural view through shared_ptr: bounded via
  //    make_reference placeholder, $ref resolves cleanly in $defs.
  const auto rec_made = rfl::schema::make<RecursiveView>();
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      rec_made.root_.variant_));
  const auto& rec_root_ref =
      rfl::get<rfl::parsing::schema::Type::Reference>(rec_made.root_.variant_);
  const auto* rec_obj = resolve_ref_object(rec_made);
  ASSERT_NE(rec_obj, nullptr);
  EXPECT_TRUE(rec_obj->types_.get("val").has_value());
  const auto next_t = rec_obj->types_.get("next");
  ASSERT_TRUE(next_t.has_value());
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Optional>(
      next_t->variant_));
  const auto& inner_next =
      rfl::get<rfl::parsing::schema::Type::Optional>(next_t->variant_).type_;
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      inner_next->variant_));
  EXPECT_EQ(
      rfl::get<rfl::parsing::schema::Type::Reference>(inner_next->variant_)
          .name_,
      rec_root_ref.name_);

  const auto rec_js = rfl::json::to_schema<RecursiveView>();
  EXPECT_NE(rec_js.find("\"$ref\":\"#/$defs/" + rec_root_ref.name_ + "\""),
            std::string::npos)
      << rec_js;
  EXPECT_NE(rec_js.find("\"val\""), std::string::npos) << rec_js;
  EXPECT_NE(rec_js.find("\"next\""), std::string::npos) << rec_js;

  // 2. Reflector<T> and ReflectionType retain precedence over structural-view
  //    fallback in both codec-free make and json::to_schema.
  const auto refl_js = rfl::json::to_schema<ReflectedView>();
  EXPECT_NE(refl_js.find("\"type\":\"string\""), std::string::npos) << refl_js;
  EXPECT_EQ(refl_js.find("internal_raw"), std::string::npos) << refl_js;

  const auto rtype_js = rfl::json::to_schema<ReflTypeView>();
  EXPECT_NE(rtype_js.find("\"type\":\"string\""), std::string::npos)
      << rtype_js;
  EXPECT_EQ(rtype_js.find("internal_raw"), std::string::npos) << rtype_js;

  // 3. Alias-free view (no NamedTupleType alias) + transforming processors
  //    (SnakeCaseToCamelCase & AddStructName<"type">) keep schema keys and
  //    emitted DefaultVal JSON keys aligned on raw named_tuple() names, while
  //    ReflectedView / ReflTypeView emit their reflected string defaults.
  const auto s_camel =
      rfl::json::to_schema<StructuralDefaultHolder, rfl::SnakeCaseToCamelCase>();
  EXPECT_NE(s_camel.find("\"first_name\""), std::string::npos) << s_camel;
  EXPECT_EQ(s_camel.find("\"firstName\""), std::string::npos) << s_camel;
  EXPECT_NE(
      s_camel.find(R"("default":{"first_name":"alice","item_count":3})"),
      std::string::npos)
      << s_camel;
  EXPECT_NE(s_camel.find(R"("default":"from-reflector")"), std::string::npos)
      << s_camel;
  EXPECT_NE(s_camel.find(R"("default":"reflected-text")"), std::string::npos)
      << s_camel;

  const auto s_pref =
      rfl::json::to_schema<StructuralDefaultHolder, rfl::AddStructName<"type">>();
  EXPECT_NE(s_pref.find("\"first_name\""), std::string::npos) << s_pref;
  EXPECT_NE(s_pref.find(R"("default":{"first_name":"alice","item_count":3})"),
            std::string::npos)
      << s_pref;
  EXPECT_NE(s_pref.find(R"("default":"from-reflector")"), std::string::npos)
      << s_pref;
  EXPECT_NE(s_pref.find(R"("default":"reflected-text")"), std::string::npos)
      << s_pref;
}

TEST(generic, simp247_simp248_concept_bounds_and_wire_schema_default_parity) {
  // SIMP-247: HasReadonlyNamedTuple must reject incomplete types, pointer-
  // returning named_tuple(), non-NamedTuple returns, and void returns, while
  // accepting valid structural views without altering global is_named_tuple_v.
  static_assert(rfl::internal::HasReadonlyNamedTuple<AliasFreeView>);
  static_assert(!rfl::internal::HasReadonlyNamedTuple<IncompleteStructuralView>);
  static_assert(!rfl::internal::HasReadonlyNamedTuple<PtrReturningView>);
  static_assert(!rfl::internal::HasReadonlyNamedTuple<NonNtReturningView>);
  static_assert(!rfl::internal::HasReadonlyNamedTuple<VoidReturningView>);
  static_assert(
      rfl::internal::is_named_tuple_v<
          const rfl::NamedTuple<rfl::Field<"x", int>>*>);

  // PtrReturningView falls through cleanly as an ordinary aggregate.
  PtrReturningView ptr_agg{};
  EXPECT_EQ(rfl::json::write(ptr_agg), R"({"raw_val":42})");
  const auto ptr_made = rfl::schema::make<PtrReturningView>();
  const auto* ptr_obj = resolve_ref_object(ptr_made);
  ASSERT_NE(ptr_obj, nullptr);
  EXPECT_TRUE(ptr_obj->types_.get("raw_val").has_value());
  EXPECT_FALSE(ptr_obj->types_.get("x").has_value());

  // SIMP-248: Emitted JSON keys, codec-free schema, JSON schema, and default
  // values must agree for AliasFreeView both top-level and nested under
  // default, SnakeCaseToCamelCase, and AddStructName<"type">.
  const AliasFreeView view{};
  const std::string expected_raw_view = R"({"first_name":"alice","item_count":3})";
  EXPECT_EQ(rfl::json::write(view), expected_raw_view);
  EXPECT_EQ(rfl::json::write<rfl::SnakeCaseToCamelCase>(view),
            expected_raw_view);
  EXPECT_EQ(rfl::json::write<rfl::AddStructName<"type">>(view),
            expected_raw_view);

  // Top-level schema keys match emitted wire keys under transforming
  // processors (no camelCase rename, no injected "type").
  const auto top_camel_schema =
      rfl::json::to_schema<AliasFreeView, rfl::SnakeCaseToCamelCase>();
  EXPECT_NE(top_camel_schema.find("\"first_name\""), std::string::npos)
      << top_camel_schema;
  EXPECT_EQ(top_camel_schema.find("\"firstName\""), std::string::npos)
      << top_camel_schema;
  const auto top_pref_schema =
      rfl::json::to_schema<AliasFreeView, rfl::AddStructName<"type">>();
  EXPECT_NE(top_pref_schema.find("\"first_name\""), std::string::npos)
      << top_pref_schema;
  EXPECT_EQ(top_pref_schema.find("\"enum\":[\"AliasFreeView\"]"),
            std::string::npos)
      << top_pref_schema;

  // Nested holder: outer aggregate keys follow processor, inner AliasFreeView
  // stays raw across write, schema, and default; Reflector & ReflectionType
  // retain precedence in write, codec-free schema::make, and json::to_schema.
  const NestedStructuralHolder holder{};
  EXPECT_EQ(
      rfl::json::write<rfl::SnakeCaseToCamelCase>(holder),
      R"({"viewField":{"first_name":"alice","item_count":3},"reflField":"from-reflector","rtypeField":"reflected-text"})");
  EXPECT_EQ(
      rfl::json::write<rfl::AddStructName<"type">>(holder),
      R"({"type":"NestedStructuralHolder","view_field":{"first_name":"alice","item_count":3},"refl_field":"from-reflector","rtype_field":"reflected-text"})");

  const auto nested_camel_schema =
      rfl::json::to_schema<NestedStructuralHolder, rfl::SnakeCaseToCamelCase>();
  EXPECT_NE(nested_camel_schema.find("\"viewField\""), std::string::npos)
      << nested_camel_schema;
  EXPECT_NE(nested_camel_schema.find("\"first_name\""), std::string::npos)
      << nested_camel_schema;
  EXPECT_EQ(nested_camel_schema.find("\"firstName\""), std::string::npos)
      << nested_camel_schema;
  EXPECT_NE(nested_camel_schema.find(
                R"("default":{"first_name":"alice","item_count":3})"),
            std::string::npos)
      << nested_camel_schema;

  const auto nested_pref_schema =
      rfl::json::to_schema<NestedStructuralHolder, rfl::AddStructName<"type">>();
  EXPECT_NE(nested_pref_schema.find("\"enum\":[\"NestedStructuralHolder\"]"),
            std::string::npos)
      << nested_pref_schema;
  EXPECT_EQ(nested_pref_schema.find("\"enum\":[\"AliasFreeView\"]"),
            std::string::npos)
      << nested_pref_schema;
  EXPECT_NE(nested_pref_schema.find(
                R"("default":{"first_name":"alice","item_count":3})"),
            std::string::npos)
      << nested_pref_schema;

  // Codec-free schema::make precedence for Reflector & ReflectionType views.
  auto check_ref_is_string = [](const rfl::parsing::schema::Definition& def) {
    ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
        def.root_.variant_));
    const auto& ref =
        rfl::get<rfl::parsing::schema::Type::Reference>(def.root_.variant_);
    const auto it = def.definitions_.find(ref.name_);
    ASSERT_NE(it, def.definitions_.end());
    EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::String>(
        it->second.variant_));
  };
  check_ref_is_string(rfl::schema::make<ReflectedView>());
  check_ref_is_string(rfl::schema::make<ReflTypeView>());

  // Custom Parser::write retains precedence over Parser_default's
  // HasReadonlyNamedTuple branch.
  const MinimalViewCustomParser custom_v{
      MinimalViewCustomParser::NamedTupleType{rfl::make_field<"raw">(1)}};
  EXPECT_EQ(rfl::json::write(custom_v), R"("custom-parser-write")");
  EXPECT_EQ(rfl::json::write<rfl::SnakeCaseToCamelCase>(custom_v),
            R"("custom-parser-write")");

  // Owner-scoped wire::skip_input remains intact on structural views under
  // transforming processors.
  const auto skip_camel =
      rfl::schema::make<MinimalViewOwnerSkip, rfl::SnakeCaseToCamelCase>();
  const auto* skip_camel_obj = resolve_ref_object(skip_camel);
  ASSERT_NE(skip_camel_obj, nullptr);
  EXPECT_TRUE(skip_camel_obj->types_.get("x").has_value());
  EXPECT_FALSE(skip_camel_obj->types_.get("hidden").has_value());
}

TEST(generic, simp250_concept_guards_dispatch_and_processor_parity) {
  // SIMP-250(3): Concept bounds reject void, pointers, volatile returns,
  // non-const-only accessors, and tag-only structs while accepting cv/ref
  // qualifiers, by-value, empty, move-only, and const-only-overload views.
  static_assert(!rfl::internal::HasReadonlyNamedTuple<void>);
  static_assert(!rfl::internal::HasReadonlyNamedTuple<const void>);
  static_assert(!rfl::internal::HasReadonlyNamedTuple<AliasFreeView*>);
  static_assert(!rfl::internal::HasReadonlyNamedTuple<VolatileReturningView>);
  static_assert(!rfl::internal::HasReadonlyNamedTuple<NonConstOnlyView>);
  static_assert(!rfl::internal::HasReadonlyNamedTuple<TagOnlyView>);
  static_assert(rfl::internal::HasReadonlyNamedTuple<const AliasFreeView&>);
  static_assert(rfl::internal::HasReadonlyNamedTuple<AliasFreeView&&>);
  static_assert(rfl::internal::HasReadonlyNamedTuple<ByValueView>);
  static_assert(rfl::internal::HasReadonlyNamedTuple<ConstOnlyOverloadView>);
  static_assert(rfl::internal::HasReadonlyNamedTuple<AggReadonlyView>);
  static_assert(rfl::internal::HasReadonlyNamedTuple<EmptyNamedTupleView>);
  static_assert(rfl::internal::HasReadonlyNamedTuple<MoveOnlyFieldView>);

  // SIMP-250(1): Aggregate carrying RflReadonlyTag is excluded from
  // is_plain_aggregate_record() (supports_read_into == false, kAny mask).
  using AggViewParser =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                           AggReadonlyView, rfl::Processors<>>;
  static_assert(!AggViewParser::supports_read_into());
  static_assert(AggViewParser::expected_tok_mask() ==
                rfl::parsing::detail::TokMask::kAny);
  EXPECT_EQ(rfl::json::write(AggReadonlyView{}), R"({"a":3})");

  // SIMP-250(2): Const-only overload works via std::as_const in to_view /
  // ptr_named_tuple_t / named_tuple_t; by-value named_tuple() works on write,
  // schema, and to_named_tuple.
  ConstOnlyOverloadView cv{};
  const auto cv_view = rfl::to_view(cv);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(rfl::get<"x">(cv_view))>,
                     const int*>);
  EXPECT_EQ(*rfl::get<"x">(cv_view), 11);
  static_assert(std::is_same_v<rfl::named_tuple_t<ConstOnlyOverloadView>,
                               ConstOnlyOverloadView::NT>);
  EXPECT_EQ(rfl::get<"x">(rfl::to_named_tuple(cv)), 11);
  EXPECT_EQ(rfl::json::write(cv), R"({"x":11})");

  EXPECT_EQ(rfl::json::write(ByValueView{}), R"({"x":42})");
  EXPECT_EQ(rfl::get<"x">(rfl::to_named_tuple(ByValueView{})), 42);
  const auto bv_made = rfl::schema::make<ByValueView>();
  const auto* bv_obj = resolve_ref_object(bv_made);
  ASSERT_NE(bv_obj, nullptr);
  EXPECT_EQ(bv_obj->types_.size(), 1U);
  EXPECT_TRUE(bv_obj->types_.get("x").has_value());

  EXPECT_EQ(rfl::json::write(EmptyNamedTupleView{}), "{}");
  EXPECT_EQ(rfl::json::write(MoveOnlyFieldView{}), R"({"ptr":99})");

  // SIMP-250(4): to_named_tuple & processed_t gate on HasReadonlyNamedTuple
  // so PtrReturningView / VoidReturningView fall through as ordinary structs.
  const PtrReturningView ptr_agg{};
  const auto nt_from_ptr = rfl::to_named_tuple(PtrReturningView{});
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(nt_from_ptr)>,
                               rfl::NamedTuple<rfl::Field<"raw_val", int>>>);
  EXPECT_EQ(rfl::get<"raw_val">(nt_from_ptr), 42);
  EXPECT_EQ(
      rfl::get<"raw_val">(rfl::to_named_tuple<rfl::Processors<>>(ptr_agg)), 42);
  EXPECT_EQ(rfl::to_named_tuple(VoidReturningView{}).size(), 0U);

  static_assert(
      std::is_same_v<rfl::named_tuple_t<FlattenPtrReturningHolder>,
                     rfl::NamedTuple<rfl::Field<"raw_val", int>,
                                     rfl::Field<"extra", int>>>);
  EXPECT_EQ(rfl::json::write(FlattenPtrReturningHolder{}),
            R"({"raw_val":42,"extra":7})");

  // SIMP-250(5a): Direct codec-free property checks on AliasFreeView under
  // SnakeCaseToCamelCase and AddStructName<"type"> (independent of JSON
  // default-value substrings).
  const auto af_camel =
      rfl::schema::make<AliasFreeView, rfl::SnakeCaseToCamelCase>();
  const auto* af_camel_obj = resolve_ref_object(af_camel);
  ASSERT_NE(af_camel_obj, nullptr);
  EXPECT_EQ(af_camel_obj->types_.size(), 2U);
  EXPECT_TRUE(af_camel_obj->types_.get("first_name").has_value());
  EXPECT_TRUE(af_camel_obj->types_.get("item_count").has_value());
  EXPECT_FALSE(af_camel_obj->types_.get("firstName").has_value());

  const auto af_pref =
      rfl::schema::make<AliasFreeView, rfl::AddStructName<"type">>();
  const auto* af_pref_obj = resolve_ref_object(af_pref);
  ASSERT_NE(af_pref_obj, nullptr);
  EXPECT_EQ(af_pref_obj->types_.size(), 2U);
  EXPECT_TRUE(af_pref_obj->types_.get("first_name").has_value());
  EXPECT_TRUE(af_pref_obj->types_.get("item_count").has_value());
  EXPECT_FALSE(af_pref_obj->types_.get("type").has_value());

  // SIMP-250(5b): NoFieldNames and NoOptionals processor parity on views.
  EXPECT_EQ(rfl::json::write<rfl::NoFieldNames>(AliasFreeView{}),
            R"(["alice",3])");
  const auto af_pos = rfl::schema::make<AliasFreeView, rfl::NoFieldNames>();
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      af_pos.root_.variant_));
  const auto& af_pos_ref =
      rfl::get<rfl::parsing::schema::Type::Reference>(af_pos.root_.variant_);
  const auto af_pos_it = af_pos.definitions_.find(af_pos_ref.name_);
  ASSERT_NE(af_pos_it, af_pos.definitions_.end());
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Tuple>(
      af_pos_it->second.variant_));
  EXPECT_EQ(
      rfl::get<rfl::parsing::schema::Type::Tuple>(af_pos_it->second.variant_)
          .types_.size(),
      2U);

  const OptionalFieldView opt_view{};
  EXPECT_EQ(rfl::json::write(opt_view), R"({"req_id":7})");
  EXPECT_EQ(rfl::json::write<rfl::NoOptionals>(opt_view),
            R"({"req_id":7,"opt_tag":null})");
  const auto opt_default_def = rfl::schema::make<OptionalFieldView>();
  const auto* opt_default_obj = resolve_ref_object(opt_default_def);
  ASSERT_NE(opt_default_obj, nullptr);
  EXPECT_EQ(opt_default_obj->required_.size(), 1U);
  const auto opt_noopt_def =
      rfl::schema::make<OptionalFieldView, rfl::NoOptionals>();
  const auto* opt_noopt_obj = resolve_ref_object(opt_noopt_def);
  ASSERT_NE(opt_noopt_obj, nullptr);
  EXPECT_EQ(opt_noopt_obj->required_.size(), 2U);

  // SIMP-250(5c): Nested ordinary aggregate inside a structural view keeps the
  // view's own key raw while propagating transforming processors into child
  // aggregates across write, codec-free schema::make, and json::to_schema.
  const OuterViewWithNestedAgg nested_agg_v{};
  EXPECT_EQ(rfl::json::write<rfl::SnakeCaseToCamelCase>(nested_agg_v),
            R"({"outer_key":{"subCount":9}})");
  EXPECT_EQ(rfl::json::write<rfl::AddStructName<"type">>(nested_agg_v),
            R"({"outer_key":{"type":"InnerSnakeAgg","sub_count":9}})");

  const auto na_camel =
      rfl::schema::make<OuterViewWithNestedAgg, rfl::SnakeCaseToCamelCase>();
  const auto* na_camel_obj = resolve_ref_object(na_camel);
  ASSERT_NE(na_camel_obj, nullptr);
  EXPECT_EQ(na_camel_obj->types_.size(), 1U);
  const auto na_child_prop = na_camel_obj->types_.get("outer_key");
  ASSERT_TRUE(na_child_prop.has_value());
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      na_child_prop->variant_));
  const auto& na_child_ref = rfl::get<rfl::parsing::schema::Type::Reference>(
      na_child_prop->variant_);
  const auto na_child_it = na_camel.definitions_.find(na_child_ref.name_);
  ASSERT_NE(na_child_it, na_camel.definitions_.end());
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
      na_child_it->second.variant_));
  const auto& na_child_obj =
      rfl::get<rfl::parsing::schema::Type::Object>(na_child_it->second.variant_);
  EXPECT_TRUE(na_child_obj.types_.get("subCount").has_value());
  EXPECT_FALSE(na_child_obj.types_.get("sub_count").has_value());

  const auto na_pref =
      rfl::schema::make<OuterViewWithNestedAgg, rfl::AddStructName<"type">>();
  const auto* na_pref_obj = resolve_ref_object(na_pref);
  ASSERT_NE(na_pref_obj, nullptr);
  EXPECT_EQ(na_pref_obj->types_.size(), 1U);
  EXPECT_FALSE(na_pref_obj->types_.get("type").has_value());
  const auto na_pref_child = na_pref_obj->types_.get("outer_key");
  ASSERT_TRUE(na_pref_child.has_value());
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      na_pref_child->variant_));
  const auto& na_pref_ref = rfl::get<rfl::parsing::schema::Type::Reference>(
      na_pref_child->variant_);
  const auto na_pref_it = na_pref.definitions_.find(na_pref_ref.name_);
  ASSERT_NE(na_pref_it, na_pref.definitions_.end());
  const auto& na_pref_child_obj =
      rfl::get<rfl::parsing::schema::Type::Object>(na_pref_it->second.variant_);
  EXPECT_TRUE(na_pref_child_obj.types_.get("type").has_value());
  EXPECT_TRUE(na_pref_child_obj.types_.get("sub_count").has_value());

  // SIMP-250(5d): Snake-case MinimalSnakeViewOwnerSkip under default,
  // SnakeCaseToCamelCase, and AddStructName<"type"> proves owner-scoped
  // skip_input works on underscore keys without camelCase corruption.
  for (const auto& def : {
           rfl::schema::make<MinimalSnakeViewOwnerSkip>(),
           rfl::schema::make<MinimalSnakeViewOwnerSkip,
                             rfl::SnakeCaseToCamelCase>(),
           rfl::schema::make<MinimalSnakeViewOwnerSkip,
                             rfl::AddStructName<"type">>(),
       }) {
    const auto* obj = resolve_ref_object(def);
    ASSERT_NE(obj, nullptr);
    EXPECT_EQ(obj->types_.size(), 1U);
    EXPECT_TRUE(obj->types_.get("my_value").has_value());
    EXPECT_FALSE(obj->types_.get("my_hidden").has_value());
    EXPECT_FALSE(obj->types_.get("myValue").has_value());
    EXPECT_FALSE(obj->types_.get("myHidden").has_value());
    EXPECT_FALSE(obj->types_.get("type").has_value());
  }
}

TEST(generic, p4_p2_1_output_direction_present_skip_read_is_required) {
  constexpr rfl::parsing::schema::Policy kOutPol{
      .direction = rfl::parsing::schema::DirectionMode::output,
  };
  const auto out =
      rfl::schema::make_with_policy<kOutPol, OutputPresentSkipRec>();
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      out.root_.variant_));
  const auto& ref =
      rfl::get<rfl::parsing::schema::Type::Reference>(out.root_.variant_);
  const auto it = out.definitions_.find(ref.name_);
  ASSERT_NE(it, out.definitions_.end());
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
      it->second.variant_));
  const auto& obj =
      rfl::get<rfl::parsing::schema::Type::Object>(it->second.variant_);
  EXPECT_TRUE(obj.types_.get("computed").has_value());
  EXPECT_NE(std::find(obj.required_.begin(), obj.required_.end(), "computed"),
            obj.required_.end());
}

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)
struct ExpectedDefaultTagged {
  rfl::DefaultVal<std::expected<int, std::string>> ok_res =
      std::expected<int, std::string>(42);
  rfl::DefaultVal<std::expected<int, std::string>> err_res =
      std::expected<int, std::string>(std::unexpected(std::string("boom")));
};

template <class TagProc>
void verify_expected_tagged_default_nodes() {
  const auto def = rfl::schema::make<ExpectedDefaultTagged, TagProc>();
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      def.root_.variant_));
  const auto& ref =
      rfl::get<rfl::parsing::schema::Type::Reference>(def.root_.variant_);
  const auto it = def.definitions_.find(ref.name_);
  ASSERT_NE(it, def.definitions_.end());
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
      it->second.variant_));
  const auto& obj =
      rfl::get<rfl::parsing::schema::Type::Object>(it->second.variant_);

  // 1. Value branch: actual default node MUST be tagged object {"int": 42},
  //    NOT bare 42!
  const auto ok_field = obj.types_.get("ok_res");
  ASSERT_TRUE(ok_field.has_value());
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::DefaultVal>(
      ok_field->variant_));
  const auto& ok_dv =
      rfl::get<rfl::parsing::schema::Type::DefaultVal>(ok_field->variant_);
  ASSERT_TRUE(ok_dv.default_value_.has_value());
  const auto ok_def_json = rfl::json::write(*ok_dv.default_value_);
  EXPECT_EQ(ok_def_json, R"({"int":42})");

  // 2. Unexpected-error branch: actual default node MUST be tagged object
  //    {<error_alt_tag>: {"error": "boom"}}, matching the 2nd anyOf alt tag!
  const auto err_field = obj.types_.get("err_res");
  ASSERT_TRUE(err_field.has_value());
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::DefaultVal>(
      err_field->variant_));
  const auto& err_dv =
      rfl::get<rfl::parsing::schema::Type::DefaultVal>(err_field->variant_);
  ASSERT_TRUE(err_dv.default_value_.has_value());
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::AnyOf>(
      err_dv.type_->variant_));
  const auto& anyof =
      rfl::get<rfl::parsing::schema::Type::AnyOf>(err_dv.type_->variant_);
  ASSERT_EQ(anyof.types_.size(), 2U);
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
      anyof.types_[1].variant_));
  const auto& err_alt_obj =
      rfl::get<rfl::parsing::schema::Type::Object>(anyof.types_[1].variant_);
  ASSERT_EQ(err_alt_obj.required_.size(), 1U);
  const std::string& expected_err_tag = err_alt_obj.required_[0];
  const std::string err_tag_json = rfl::json::write(expected_err_tag);
  const auto err_def_json = rfl::json::write(*err_dv.default_value_);
  EXPECT_EQ(err_def_json, "{" + err_tag_json + R"(:{"error":"boom"}})");

  // Also check serialized JSON Schema embeds both exact default nodes.
  const auto js = rfl::json::to_schema<ExpectedDefaultTagged, TagProc>();
  EXPECT_NE(js.find(R"("default":{"int":42})"), std::string::npos) << js;
  EXPECT_NE(js.find("\"default\":{" + err_tag_json + R"(:{"error":"boom"}})"),
            std::string::npos)
      << js;
}

TEST(generic, simp239_expected_default_val_respects_add_tags_to_variants) {
  verify_expected_tagged_default_nodes<rfl::AddTagsToVariants>();
  verify_expected_tagged_default_nodes<rfl::AddNamespacedTagsToVariants>();
}
#endif

}  // namespace test_schema_owner_and_structural_view
