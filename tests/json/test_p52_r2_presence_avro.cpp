#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/parsing/schema/default_to_generic.hpp>
#include <rfl/schema/make.hpp>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>
#include <version>

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)
#include <expected>
#endif

// Test Avro union-detection traits directly via the single-guarded internal
// header without requiring <avro.h>, libavro-c, or any test-only macro
// (SIMP-297; live libavro-c runtime execution is NOT performed on this host).
#include <rfl/avro/detail/is_avro_union_type.hpp>

namespace test_p52_r2_presence_avro {

// ---------------------------------------------------------------------------
// 1. Custom D3 presence wrappers mirroring Standing D3 (`WbOmittable`) and
//    `test_schema_owner_and_structural_view.cpp` (`LocalPresent`, whose
//    `UnwrapFieldImpl` sets `Inner = T` and omits `is_wrapper`/`is_commented`).
// ---------------------------------------------------------------------------
template <class T>
struct WbOmittable {
  using Type = T;
  std::optional<T> val_;
  constexpr WbOmittable() noexcept = default;
  explicit WbOmittable(T _v) : val_(std::move(_v)) {}
  bool has_value() const noexcept { return val_.has_value(); }
  const T& operator*() const& { return *val_; }
  T& operator*() & { return *val_; }
  const T& value() const& { return *val_; }
};

template <class T>
struct LocalPresent {
  using Type = T;
  T val_{};
  const T& value() const noexcept { return val_; }
};

template <class T>
struct LocalOmittable {
  using Type = T;
  std::optional<T> val_;
  bool has_value() const noexcept { return val_.has_value(); }
  const T& operator*() const& { return *val_; }
  const T& value() const& { return val_.value(); }
};

struct OutputLocalPresentSkipRec {
  int id = 0;
  LocalPresent<rfl::SkipDeserialization<int>> computed{42};
};

struct LocalPresentDefaultRec {
  LocalPresent<rfl::DefaultVal<int>> count{rfl::DefaultVal<int>(5)};
  rfl::Description<"lp_def", LocalPresent<rfl::DefaultVal<int>>> desc_count{
      LocalPresent<rfl::DefaultVal<int>>{rfl::DefaultVal<int>(8)}};
};

struct LocalOmittableDefaultRec {
  LocalOmittable<rfl::DefaultVal<int>> count;
};

// ---------------------------------------------------------------------------
// 2. SIMP-282 / SIMP-299 JSON Schema & default_to_generic fixture covering all
//    outer passthrough wrappers around Omittable / Present plus 3-state control
//    and reversed Description<..., DefaultVal<Omittable<int>>>.
// ---------------------------------------------------------------------------
struct JsonWrappedPresenceRec {
  rfl::Rename<"wire_count", rfl::Omittable<int>> count;
  rfl::Description<"desc_omit", rfl::Omittable<int>> desc_omit;
  rfl::Deprecated<"use_v2", "dep_omit", rfl::Omittable<int>> dep_omit;
  rfl::DefaultVal<rfl::Omittable<int>> def_omit{rfl::Omittable<int>(7)};
  rfl::DefaultVal<rfl::Description<"def_desc_omit", rfl::Omittable<int>>>
      def_desc_omit{rfl::Description<"def_desc_omit", rfl::Omittable<int>>(
          rfl::Omittable<int>(42))};
  rfl::Description<"desc_def_omit", rfl::DefaultVal<rfl::Omittable<int>>>
      desc_def_omit{rfl::DefaultVal<rfl::Omittable<int>>(
          rfl::Omittable<int>(99))};
  rfl::Skip<rfl::Omittable<int>> skipped_omit;
  rfl::SkipSerialization<rfl::Omittable<int>> skip_ser_omit;
  rfl::SkipDeserialization<rfl::Omittable<int>> skip_deser_omit;
  rfl::Description<"desc_present", rfl::Present<int>> desc_present{
      rfl::Present<int>(11)};
  rfl::Deprecated<"old_p", "dep_present", rfl::Present<int>> dep_present{
      rfl::Present<int>(12)};
  rfl::DefaultVal<rfl::Present<int>> def_present{rfl::Present<int>(13)};
  rfl::DefaultVal<rfl::Description<"def_desc_pres", rfl::Present<int>>>
      def_desc_pres{rfl::Description<"def_desc_pres", rfl::Present<int>>(
          rfl::Present<int>(14))};
  rfl::Omittable<std::optional<int>> tri_control;
};

// ---------------------------------------------------------------------------
// 3. SIMP-288 / Research P2-4 Avro union-detection probe types.
// ---------------------------------------------------------------------------
struct CustomOptRefl {
  int x = 0;
};

struct ReadOnlyOptRefl {
  int x = 0;
};

struct WriteOnlyOptRefl {
  int x = 0;
};

struct WriteOnlyNoReflType {
  int x = 0;
};

struct CustomStrRefl {
  int x = 0;
};

struct VariantRefl {
  int x = 0;
};

struct ChainedOptRefl {
  int x = 0;
};

struct SelfReflCycle {
  int x = 0;
};

struct MutualReflB;

struct MutualReflA {
  int x = 0;
};

struct MutualReflB {
  int x = 0;
};

struct MaybeId {
  using ReflectionType = std::optional<int>;
  std::optional<int> v;
  const auto& reflection() const { return v; }
};

struct AggMaybeId {
  using ReflectionType = std::optional<int>;
  std::optional<int> v;
};

struct VariantReflType {
  using ReflectionType = rfl::Variant<int, std::string>;
  rfl::Variant<int, std::string> v{0};
  const auto& reflection() const { return v; }
};

struct NestedReflTypeOpt {
  using ReflectionType = rfl::Description<"nested", MaybeId>;
  rfl::Description<"nested", MaybeId> v{};
  const auto& reflection() const { return v; }
};

struct NonUnionReflId {
  using ReflectionType = int;
  int v = 0;
  int reflection() const { return v; }
};

struct MutualReflTypeB;

struct MutualReflTypeA {
  using ReflectionType = MutualReflTypeB;
};

struct MutualReflTypeB {
  using ReflectionType = MutualReflTypeA;
};

struct PassOptValidator {
  static rfl::Result<std::optional<int>> validate(
      const std::optional<int>& _v) {
    return _v;
  }
};

struct PassOptValidatorRefl {
  static rfl::Result<std::optional<int>> validate(
      const std::optional<int>& _v) {
    return _v;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    using VT = rfl::parsing::schema::ValidationType;
    return VT{VT::AllOf{.types_ = {}}};
  }
};

using ValidatedOptWithScalarRefl =
    rfl::Validator<std::optional<int>, PassOptValidatorRefl>;

struct TagA {
  int a = 0;
};

struct TagB {
  std::string b;
};

struct PlainRecordWithOptField {
  std::optional<int> opt;
};

// SIMP-297: 8+-deep finite wrapper stacks, recursive record/container cycles,
// and Reflector-vs-direct-presence precedence probes.
template <class T>
using FourPresent =
    rfl::Present<rfl::Present<rfl::Present<rfl::Present<T>>>>;

template <class T>
using BoxRef2 = rfl::Box<rfl::Ref<T>>;

using EightPresentOpt = FourPresent<FourPresent<std::optional<int>>>;
using EightPresentInt = FourPresent<FourPresent<int>>;
using DeepOpt10 = BoxRef2<BoxRef2<BoxRef2<BoxRef2<BoxRef2<std::optional<int>>>>>>;
using DeepInt10 = BoxRef2<BoxRef2<BoxRef2<BoxRef2<BoxRef2<int>>>>>;

struct RecursiveBoxNode {
  rfl::Box<RecursiveBoxNode> next;
};

struct RecursiveVecNode {
  std::vector<RecursiveVecNode> children;
};

struct SelfBoxReflCycle {
  int x = 0;
};

struct PresentReflTag {
  int v = 0;
};

using PresentOptWithScalarRefl = rfl::Present<std::optional<PresentReflTag>>;
using WrapperWithScalarReflector =
    rfl::Description<"scalar_opt", std::optional<int>>;
using ReflectedDescOmit =
    rfl::Description<"scalar_omit", rfl::Omittable<int>>;
using RenamedReflectedDescOmit =
    rfl::Rename<"wire_scalar_omit", ReflectedDescOmit>;

struct CustomVecWithOptReflType : std::vector<int> {
  using ReflectionType = std::optional<int>;
};

enum class EnumWithOptRefl { alpha, beta };
enum class PlainAvroEnum { alpha, beta };
enum class AvroByteTag : unsigned char {};

}  // namespace test_p52_r2_presence_avro

template <class T>
struct rfl::internal::UnwrapFieldImpl<
    test_p52_r2_presence_avro::WbOmittable<T>> {
  using InnerInfo = UnwrapField<T>;
  static constexpr bool is_wrapper = false;
  static constexpr bool is_commented = false;
  static constexpr bool defaulted = false;
  static constexpr bool skip_read = InnerInfo::skip_read;
  static constexpr bool skip_write = InnerInfo::skip_write;
  static constexpr bool is_attribute = InnerInfo::is_attribute;
  static constexpr PresenceMode presence = PresenceMode::omittable;
  using Inner = test_p52_r2_presence_avro::WbOmittable<T>;
  using ValueType = typename InnerInfo::ValueType;
  using DefaultValType = void;
  using RenameName = typename InnerInfo::RenameName;
};

template <class T>
struct rfl::internal::UnwrapFieldImpl<
    test_p52_r2_presence_avro::LocalPresent<T>> {
  using Inner = T;
  using ValueType = typename UnwrapField<T>::ValueType;
  using RenameName = typename UnwrapField<T>::RenameName;
  static constexpr bool defaulted = UnwrapField<T>::defaulted;
  static constexpr bool skip_read = UnwrapField<T>::skip_read;
  static constexpr bool skip_write = UnwrapField<T>::skip_write;
  static constexpr PresenceMode presence = PresenceMode::present;
};

template <class T>
struct rfl::internal::UnwrapFieldImpl<
    test_p52_r2_presence_avro::LocalOmittable<T>> {
  using Inner = T;
  using ValueType = typename UnwrapField<T>::ValueType;
  using RenameName = typename UnwrapField<T>::RenameName;
  static constexpr bool defaulted = UnwrapField<T>::defaulted;
  static constexpr bool skip_read = UnwrapField<T>::skip_read;
  static constexpr bool skip_write = UnwrapField<T>::skip_write;
  static constexpr PresenceMode presence = PresenceMode::omittable;
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::CustomOptRefl> {
  using ReflType = std::optional<int>;
  static std::optional<int> from(
      const test_p52_r2_presence_avro::CustomOptRefl& _v) {
    return _v.x;
  }
  static test_p52_r2_presence_avro::CustomOptRefl to(
      const std::optional<int>& _o) {
    return {_o.value_or(0)};
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::ReadOnlyOptRefl> {
  using ReflType = std::optional<int>;
  static test_p52_r2_presence_avro::ReadOnlyOptRefl to(
      const std::optional<int>& _o) {
    return {_o.value_or(0)};
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::WriteOnlyOptRefl> {
  using ReflType = std::optional<int>;
  static std::optional<int> from(
      const test_p52_r2_presence_avro::WriteOnlyOptRefl& _v) {
    return _v.x;
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::WriteOnlyNoReflType> {
  static int from(const test_p52_r2_presence_avro::WriteOnlyNoReflType& _v) {
    return _v.x;
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::CustomStrRefl> {
  using ReflType = std::string;
  static std::string from(const test_p52_r2_presence_avro::CustomStrRefl&) {
    return "ok";
  }
  static test_p52_r2_presence_avro::CustomStrRefl to(const std::string&) {
    return {1};
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::VariantRefl> {
  using ReflType = rfl::Variant<int, std::string>;
  static ReflType from(const test_p52_r2_presence_avro::VariantRefl& _v) {
    return _v.x;
  }
  static test_p52_r2_presence_avro::VariantRefl to(const ReflType&) {
    return {0};
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::ChainedOptRefl> {
  using ReflType = test_p52_r2_presence_avro::CustomOptRefl;
  static ReflType from(const test_p52_r2_presence_avro::ChainedOptRefl& _v) {
    return {_v.x};
  }
  static test_p52_r2_presence_avro::ChainedOptRefl to(const ReflType& _v) {
    return {_v.x};
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::SelfReflCycle> {
  using ReflType = test_p52_r2_presence_avro::SelfReflCycle;
  static ReflType from(const ReflType& _v) { return _v; }
  static ReflType to(const ReflType& _v) { return _v; }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::MutualReflA> {
  using ReflType = test_p52_r2_presence_avro::MutualReflB;
  static ReflType from(const test_p52_r2_presence_avro::MutualReflA& _v) {
    return {_v.x};
  }
  static test_p52_r2_presence_avro::MutualReflA to(const ReflType& _v) {
    return {_v.x};
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::MutualReflB> {
  using ReflType = test_p52_r2_presence_avro::MutualReflA;
  static ReflType from(const test_p52_r2_presence_avro::MutualReflB& _v) {
    return {_v.x};
  }
  static test_p52_r2_presence_avro::MutualReflB to(const ReflType& _v) {
    return {_v.x};
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::SelfBoxReflCycle> {
  using ReflType = rfl::Box<test_p52_r2_presence_avro::SelfBoxReflCycle>;
  static ReflType from(const test_p52_r2_presence_avro::SelfBoxReflCycle& _v) {
    return ReflType::make(_v);
  }
  static test_p52_r2_presence_avro::SelfBoxReflCycle to(const ReflType& _v) {
    return *_v;
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::PresentOptWithScalarRefl> {
  using ReflType = int;
  static int from(
      const test_p52_r2_presence_avro::PresentOptWithScalarRefl& _v) {
    return _v.value().has_value() ? _v.value()->v : 0;
  }
  static test_p52_r2_presence_avro::PresentOptWithScalarRefl to(int _x) {
    return test_p52_r2_presence_avro::PresentOptWithScalarRefl(
        std::optional<test_p52_r2_presence_avro::PresentReflTag>(
            test_p52_r2_presence_avro::PresentReflTag{_x}));
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::WrapperWithScalarReflector> {
  using ReflType = int;
  static int from(
      const test_p52_r2_presence_avro::WrapperWithScalarReflector& _v) {
    return _v.value().value_or(0);
  }
  static test_p52_r2_presence_avro::WrapperWithScalarReflector to(int _x) {
    return test_p52_r2_presence_avro::WrapperWithScalarReflector(
        std::optional<int>(_x));
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::ReflectedDescOmit> {
  using ReflType = int;
  static int from(const test_p52_r2_presence_avro::ReflectedDescOmit& _v) {
    return _v.value().value_or(0);
  }
  static test_p52_r2_presence_avro::ReflectedDescOmit to(int _x) {
    return test_p52_r2_presence_avro::ReflectedDescOmit(
        rfl::Omittable<int>(_x));
  }
};

template <>
class rfl::parsing::is_vector_like<
    test_p52_r2_presence_avro::CustomVecWithOptReflType>
    : public std::true_type {};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::EnumWithOptRefl> {
  using ReflType = std::optional<int>;
  static std::optional<int> from(
      const test_p52_r2_presence_avro::EnumWithOptRefl _e) {
    return static_cast<int>(_e);
  }
  static test_p52_r2_presence_avro::EnumWithOptRefl to(
      const std::optional<int>& _o) {
    return _o.value_or(0) == 0
               ? test_p52_r2_presence_avro::EnumWithOptRefl::alpha
               : test_p52_r2_presence_avro::EnumWithOptRefl::beta;
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::AvroByteTag> {
  using ReflType = std::optional<int>;
  static std::optional<int> from(
      const test_p52_r2_presence_avro::AvroByteTag _b) {
    return static_cast<int>(_b);
  }
  static test_p52_r2_presence_avro::AvroByteTag to(
      const std::optional<int>& _o) {
    return static_cast<test_p52_r2_presence_avro::AvroByteTag>(
        _o.value_or(0));
  }
};

template <>
struct rfl::Reflector<test_p52_r2_presence_avro::ValidatedOptWithScalarRefl> {
  using ReflType = int;
  static int from(
      const test_p52_r2_presence_avro::ValidatedOptWithScalarRefl& _v) {
    return _v.value().value_or(0);
  }
  static test_p52_r2_presence_avro::ValidatedOptWithScalarRefl to(
      const int _x) {
    return test_p52_r2_presence_avro::ValidatedOptWithScalarRefl(
        std::optional<int>(_x));
  }
};

namespace test_p52_r2_presence_avro {

namespace {

/// Mirrors `LegacyParserHook<avro::Reader, avro::Writer>` for `Omittable<T>`
/// without requiring `<avro.h>`: returns `Type::Null` as a rejection sentinel
/// whenever `avro/Parser.hpp`'s nested-union `static_assert` specialization
/// would be selected.
struct MockAvroHook {
  template <class U, class ProcessorsType>
  static constexpr bool is_custom() noexcept {
    if constexpr (rfl::parsing::avro_detail::is_omittable_type<U>::value) {
      return rfl::parsing::avro_detail::is_avro_union_type<typename U::Type>();
    } else {
      return false;
    }
  }

  template <class U, class ProcessorsType>
  static rfl::parsing::schema::Type to_schema(
      std::map<std::string, rfl::parsing::schema::Type>*) {
    return rfl::parsing::schema::Type{rfl::parsing::schema::Type::Null{}};
  }
};

int optional_depth(const rfl::parsing::schema::Type& _t) {
  int depth = 0;
  const rfl::parsing::schema::Type* cur = &_t;
  while (const auto* opt =
             rfl::get_if<rfl::parsing::schema::Type::Optional>(&cur->variant_)) {
    ++depth;
    cur = opt->type_.get();
  }
  return depth;
}

}  // namespace

// ============================================================================
// SIMP-282: Schemaful outer wrappers apply presence ONCE at the owning layer.
// ============================================================================

TEST(p52_r2_presence_avro, simp282_schemaful_single_optional_and_3state_control) {
  using Type = rfl::parsing::schema::Type;
  constexpr auto kPol = rfl::parsing::schema::kSchemafulBinaryPolicy;

  // Rename / Commented / Attribute / Short / Positional around Omittable<int>:
  // exactly 1 Type::Optional wrapping Type::Int32.
  {
    const auto d1 = rfl::schema::make_with_policy<
        kPol, rfl::Rename<"wire_count", rfl::Omittable<int>>>();
    EXPECT_EQ(optional_depth(d1.root_), 1);

    const auto d2 = rfl::schema::make_with_policy<
        kPol, rfl::Commented<rfl::Omittable<int>>>();
    EXPECT_EQ(optional_depth(d2.root_), 1);

    const auto d3 = rfl::schema::make_with_policy<
        kPol, rfl::Attribute<rfl::Omittable<int>>>();
    EXPECT_EQ(optional_depth(d3.root_), 1);

    const auto d4 = rfl::schema::make_with_policy<
        kPol, rfl::Short<"c", rfl::Omittable<int>>>();
    EXPECT_EQ(optional_depth(d4.root_), 1);

    const auto d5 = rfl::schema::make_with_policy<
        kPol, rfl::Positional<rfl::Omittable<int>>>();
    EXPECT_EQ(optional_depth(d5.root_), 1);
  }

  // Description / Deprecated / DefaultVal around Omittable<int>: preserve
  // outer metadata node AND wrap Type::Optional exactly once.
  {
    const auto d = rfl::schema::make_with_policy<
        kPol, rfl::Description<"desc", rfl::Omittable<int>>>();
    const auto* desc = rfl::get_if<Type::Description>(&d.root_.variant_);
    ASSERT_NE(desc, nullptr);
    EXPECT_EQ(desc->description_, "desc");
    EXPECT_EQ(optional_depth(*desc->type_), 1);
  }
  {
    const auto d = rfl::schema::make_with_policy<
        kPol, rfl::Deprecated<"use_v2", "old", rfl::Omittable<int>>>();
    const auto* dep = rfl::get_if<Type::Deprecated>(&d.root_.variant_);
    ASSERT_NE(dep, nullptr);
    EXPECT_EQ(dep->deprecation_message_, "use_v2");
    EXPECT_EQ(dep->description_, "old");
    EXPECT_EQ(optional_depth(*dep->type_), 1);
  }
  {
    const auto d = rfl::schema::make_with_policy<
        kPol, rfl::DefaultVal<rfl::Omittable<int>>>();
    const auto* dv = rfl::get_if<Type::DefaultVal>(&d.root_.variant_);
    ASSERT_NE(dv, nullptr);
    EXPECT_EQ(optional_depth(*dv->type_), 1);
  }
  {
    const auto d = rfl::schema::make_with_policy<
        kPol, rfl::DefaultVal<rfl::Description<"d", rfl::Omittable<int>>>>();
    const auto* dv = rfl::get_if<Type::DefaultVal>(&d.root_.variant_);
    ASSERT_NE(dv, nullptr);
    const auto* desc = rfl::get_if<Type::Description>(&dv->type_->variant_);
    ASSERT_NE(desc, nullptr);
    EXPECT_EQ(desc->description_, "d");
    EXPECT_EQ(optional_depth(*desc->type_), 1);
  }
  {
    const auto d = rfl::schema::make_with_policy<
        kPol, rfl::Description<"d", rfl::DefaultVal<rfl::Omittable<int>>>>();
    const auto* desc = rfl::get_if<Type::Description>(&d.root_.variant_);
    ASSERT_NE(desc, nullptr);
    EXPECT_EQ(desc->description_, "d");
    const auto* dv = rfl::get_if<Type::DefaultVal>(&desc->type_->variant_);
    ASSERT_NE(dv, nullptr);
    EXPECT_EQ(optional_depth(*dv->type_), 1);
  }

  // 3-state control: Omittable<std::optional<int>> AND wrapped variants emit
  // depth 2 (never depth 3!).
  {
    const auto ctrl = rfl::schema::make_with_policy<
        kPol, rfl::Omittable<std::optional<int>>>();
    EXPECT_EQ(optional_depth(ctrl.root_), 2);

    const auto ren = rfl::schema::make_with_policy<
        kPol, rfl::Rename<"wire_score", rfl::Omittable<std::optional<int>>>>();
    EXPECT_EQ(optional_depth(ren.root_), 2);

    const auto desc_opt = rfl::schema::make_with_policy<
        kPol, rfl::Description<"score", rfl::Omittable<std::optional<int>>>>();
    const auto* desc = rfl::get_if<Type::Description>(&desc_opt.root_.variant_);
    ASSERT_NE(desc, nullptr);
    EXPECT_EQ(optional_depth(*desc->type_), 2);
  }

  // Present<int> and wrapped Present<int>: depth 0, metadata preserved.
  {
    const auto bare = rfl::schema::make_with_policy<kPol, rfl::Present<int>>();
    EXPECT_TRUE(rfl::holds_alternative<Type::Int32>(bare.root_.variant_));

    const auto desc_p = rfl::schema::make_with_policy<
        kPol, rfl::Description<"pdesc", rfl::Present<int>>>();
    const auto* desc = rfl::get_if<Type::Description>(&desc_p.root_.variant_);
    ASSERT_NE(desc, nullptr);
    EXPECT_EQ(desc->description_, "pdesc");
    EXPECT_TRUE(rfl::holds_alternative<Type::Int32>(desc->type_->variant_));

    const auto dep_p = rfl::schema::make_with_policy<
        kPol, rfl::Deprecated<"old_p", "pdep", rfl::Present<int>>>();
    const auto* dep = rfl::get_if<Type::Deprecated>(&dep_p.root_.variant_);
    ASSERT_NE(dep, nullptr);
    EXPECT_EQ(dep->deprecation_message_, "old_p");
    EXPECT_EQ(dep->description_, "pdep");
    EXPECT_TRUE(rfl::holds_alternative<Type::Int32>(dep->type_->variant_));

    const auto dv_p = rfl::schema::make_with_policy<
        kPol, rfl::DefaultVal<rfl::Present<int>>>();
    const auto* dv = rfl::get_if<Type::DefaultVal>(&dv_p.root_.variant_);
    ASSERT_NE(dv, nullptr);
    EXPECT_TRUE(rfl::holds_alternative<Type::Int32>(dv->type_->variant_));
  }
}

// ============================================================================
// SIMP-282: JSON Schema metadata, DefaultVal<Description<Omittable>>, Skip,
//           and direct default_to_generic[_if_non_empty].
// ============================================================================

TEST(p52_r2_presence_avro, simp282_json_schema_metadata_defaults_and_skip) {
  const std::string js = rfl::json::to_schema<JsonWrappedPresenceRec>();

  // All metadata and defaults around Omittable / Present are preserved.
  EXPECT_NE(js.find(R"("wire_count":{"type":"integer"})"), std::string::npos)
      << js;
  EXPECT_NE(js.find(R"("desc_omit":{"type":"integer","description":"desc_omit"})"),
            std::string::npos)
      << js;
  EXPECT_NE(js.find(R"("description":"dep_omit","deprecated":true,"deprecationMessage":"use_v2")"),
            std::string::npos)
      << js;
  EXPECT_NE(js.find(R"("def_omit":{"type":"integer","default":7})"),
            std::string::npos)
      << js;
  EXPECT_NE(js.find(R"("def_desc_omit":{"type":"integer","description":"def_desc_omit","default":42})"),
            std::string::npos)
      << js;
  EXPECT_NE(js.find(R"("desc_def_omit":{"type":"integer","description":"desc_def_omit","default":99})"),
            std::string::npos)
      << js;
  EXPECT_NE(js.find(R"("desc_present":{"type":"integer","description":"desc_present"})"),
            std::string::npos)
      << js;
  EXPECT_NE(js.find(R"("description":"dep_present","deprecated":true,"deprecationMessage":"old_p")"),
            std::string::npos)
      << js;
  EXPECT_NE(js.find(R"("def_present":{"type":"integer","default":13})"),
            std::string::npos)
      << js;
  EXPECT_NE(js.find(R"("def_desc_pres":{"type":"integer","description":"def_desc_pres","default":14})"),
            std::string::npos)
      << js;

  // Skip rules respected for input schema (Skip & SkipDeserialization omitted,
  // SkipSerialization retained).
  EXPECT_EQ(js.find("\"skipped_omit\""), std::string::npos) << js;
  EXPECT_EQ(js.find("\"skip_deser_omit\""), std::string::npos) << js;
  EXPECT_NE(js.find("\"skip_ser_omit\""), std::string::npos) << js;

  // Required list contains only non-defaulted Present fields.
  EXPECT_NE(js.find(R"("required":["desc_present","dep_present"])"),
            std::string::npos)
      << js;

  // Direct default_to_generic and default_to_generic_if_non_empty on outer
  // wrappers around Omittable / Present.
  const auto g_engaged =
      rfl::parsing::schema::default_to_generic<rfl::Processors<>>(
          rfl::Description<"d", rfl::Omittable<int>>(rfl::Omittable<int>(42)));
  EXPECT_EQ(rfl::json::write(g_engaged), "42");

  const auto g_omitted =
      rfl::parsing::schema::default_to_generic<rfl::Processors<>>(
          rfl::Description<"d", rfl::Omittable<int>>(
              rfl::Omittable<int>(rfl::omitted)));
  EXPECT_TRUE(g_omitted.is_null());

  const auto opt_engaged =
      rfl::parsing::schema::default_to_generic_if_non_empty<rfl::Processors<>>(
          rfl::Description<"d", rfl::Omittable<int>>(rfl::Omittable<int>(42)));
  ASSERT_TRUE(opt_engaged.has_value());
  EXPECT_EQ(rfl::json::write(*opt_engaged), "42");

  const auto opt_omitted =
      rfl::parsing::schema::default_to_generic_if_non_empty<rfl::Processors<>>(
          rfl::Description<"d", rfl::Omittable<int>>(
              rfl::Omittable<int>(rfl::omitted)));
  EXPECT_FALSE(opt_omitted.has_value());

  const auto opt_commented_omitted =
      rfl::parsing::schema::default_to_generic_if_non_empty<rfl::Processors<>>(
          rfl::Commented<rfl::Omittable<int>>(
              rfl::Omittable<int>(rfl::omitted)));
  EXPECT_FALSE(opt_commented_omitted.has_value());

  const auto opt_dep_engaged =
      rfl::parsing::schema::default_to_generic_if_non_empty<rfl::Processors<>>(
          rfl::Deprecated<"m", "d", rfl::Omittable<int>>(
              rfl::Omittable<int>(5)));
  ASSERT_TRUE(opt_dep_engaged.has_value());
  EXPECT_EQ(rfl::json::write(*opt_dep_engaged), "5");

  const auto opt_pres_null =
      rfl::parsing::schema::default_to_generic_if_non_empty<rfl::Processors<>>(
          rfl::Description<"d", rfl::Present<std::optional<int>>>(
              rfl::Present<std::optional<int>>(std::nullopt)));
  ASSERT_TRUE(opt_pres_null.has_value());
  EXPECT_TRUE(opt_pres_null->is_null());

  // JSON read/write roundtrip keeps 3-state tri_control and defaults intact.
  const auto parsed = rfl::json::read<JsonWrappedPresenceRec>(
      R"({"desc_present":1,"dep_present":2,"tri_control":null})");
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_FALSE(parsed->count.value().has_value());
  ASSERT_TRUE(parsed->def_omit.value().has_value());
  EXPECT_EQ(*parsed->def_omit.value(), 7);
  ASSERT_TRUE(parsed->def_desc_omit.value().value().has_value());
  EXPECT_EQ(*parsed->def_desc_omit.value().value(), 42);
  ASSERT_TRUE(parsed->desc_def_omit.value().value().has_value());
  EXPECT_EQ(*parsed->desc_def_omit.value().value(), 99);
  EXPECT_EQ(parsed->desc_present.value().value(), 1);
  EXPECT_EQ(parsed->dep_present.value().value(), 2);
  EXPECT_EQ(parsed->def_present.value().value(), 13);
  EXPECT_EQ(parsed->def_desc_pres.value().value().value(), 14);
  ASSERT_TRUE(parsed->tri_control.has_value());
  EXPECT_FALSE(parsed->tri_control->has_value());
}

// ============================================================================
// SIMP-282: Standing D3 custom wrappers (`WbOmittable` & `LocalPresent` where
//           `LocalPresent` sets `Inner = T` and omits `is_wrapper`/`is_commented`).
// ============================================================================

TEST(p52_r2_presence_avro, simp282_custom_d3_wrappers_wbomittable_and_localpresent) {
  namespace sd = rfl::parsing::schema::detail;
  using Type = rfl::parsing::schema::Type;
  constexpr auto kPol = rfl::parsing::schema::kSchemafulBinaryPolicy;

  static_assert(sd::is_direct_presence_wrapper<rfl::Omittable<int>>());
  static_assert(sd::is_direct_presence_wrapper<rfl::Present<int>>());
  static_assert(sd::is_direct_presence_wrapper<WbOmittable<int>>());
  static_assert(sd::is_direct_presence_wrapper<LocalPresent<int>>());
  static_assert(
      sd::is_direct_presence_wrapper<LocalPresent<rfl::SkipDeserialization<int>>>());
  static_assert(
      !sd::is_direct_presence_wrapper<rfl::Rename<"x", rfl::Omittable<int>>>());
  static_assert(!sd::is_direct_presence_wrapper<
                rfl::Description<"d", rfl::Omittable<int>>>());
  static_assert(!sd::is_direct_presence_wrapper<
                rfl::Deprecated<"m", "d", rfl::Omittable<int>>>());
  static_assert(!sd::is_direct_presence_wrapper<
                rfl::DefaultVal<rfl::Omittable<int>>>());
  static_assert(
      !sd::is_direct_presence_wrapper<rfl::Skip<rfl::Omittable<int>>>());
  static_assert(
      !sd::is_direct_presence_wrapper<rfl::Commented<rfl::Omittable<int>>>());
  static_assert(
      !sd::is_direct_presence_wrapper<rfl::Description<"d", WbOmittable<int>>>());
  static_assert(
      !sd::is_direct_presence_wrapper<rfl::Description<"d", LocalPresent<int>>>());
  static_assert(
      !sd::is_direct_presence_wrapper<rfl::Commented<LocalPresent<int>>>());

  // WbOmittable: 1-level Optional both bare and inside Description.
  {
    const auto bare = rfl::schema::make_with_policy<kPol, WbOmittable<int>>();
    EXPECT_EQ(optional_depth(bare.root_), 1);

    const auto wrapped = rfl::schema::make_with_policy<
        kPol, rfl::Description<"wb", WbOmittable<int>>>();
    const auto* desc = rfl::get_if<Type::Description>(&wrapped.root_.variant_);
    ASSERT_NE(desc, nullptr);
    EXPECT_EQ(desc->description_, "wb");
    EXPECT_EQ(optional_depth(*desc->type_), 1);

    const auto g_empty =
        rfl::parsing::schema::default_to_generic_if_non_empty<rfl::Processors<>>(
            rfl::Description<"wb", WbOmittable<int>>(WbOmittable<int>{}));
    EXPECT_FALSE(g_empty.has_value());

    const auto g_val =
        rfl::parsing::schema::default_to_generic_if_non_empty<rfl::Processors<>>(
            rfl::Description<"wb", WbOmittable<int>>(WbOmittable<int>{19}));
    ASSERT_TRUE(g_val.has_value());
    EXPECT_EQ(rfl::json::write(*g_val), "19");
  }

  // LocalPresent (Inner == T, no is_wrapper/is_commented): output direction
  // and wrapped Description both work without failing or dropping metadata.
  {
    constexpr rfl::parsing::schema::Policy kOutPol{
        .direction = rfl::parsing::schema::DirectionMode::output,
    };
    const auto out =
        rfl::schema::make_with_policy<kOutPol, OutputLocalPresentSkipRec>();
    const auto* ref = rfl::get_if<Type::Reference>(&out.root_.variant_);
    ASSERT_NE(ref, nullptr);
    const auto it = out.definitions_.find(ref->name_);
    ASSERT_NE(it, out.definitions_.end());
    const auto* obj = rfl::get_if<Type::Object>(&it->second.variant_);
    ASSERT_NE(obj, nullptr);
    const auto comp = obj->types_.get("computed");
    ASSERT_TRUE(comp.has_value());
    EXPECT_TRUE(rfl::holds_alternative<Type::Int32>(comp->variant_));
    EXPECT_NE(std::find(obj->required_.begin(), obj->required_.end(), "computed"),
              obj->required_.end());

    const auto desc_lp = rfl::schema::make_with_policy<
        kPol, rfl::Description<"lp", LocalPresent<int>>>();
    const auto* desc = rfl::get_if<Type::Description>(&desc_lp.root_.variant_);
    ASSERT_NE(desc, nullptr);
    EXPECT_EQ(desc->description_, "lp");
    EXPECT_TRUE(rfl::holds_alternative<Type::Int32>(desc->type_->variant_));

    const auto g_lp =
        rfl::parsing::schema::default_to_generic<rfl::Processors<>>(
            rfl::Description<"lp", LocalPresent<int>>(LocalPresent<int>{23}));
    EXPECT_EQ(rfl::json::write(g_lp), "23");

    // SIMP-299: can_emit_default peels direct presence wrappers cleanly
    // (including LocalPresent omitting is_wrapper / is_commented).
    static_assert(sd::can_emit_default<LocalPresent<rfl::DefaultVal<int>>,
                                       rfl::Processors<>,
                                       rfl::schema::detail::NoLegacyHook>());
    static_assert(
        sd::can_emit_default<
            rfl::Description<"lp_def", LocalPresent<rfl::DefaultVal<int>>>,
            rfl::Processors<>, rfl::schema::detail::NoLegacyHook>());
    static_assert(!sd::can_emit_default<rfl::Omittable<rfl::DefaultVal<int>>,
                                        rfl::Processors<>,
                                        rfl::schema::detail::NoLegacyHook>());
    static_assert(!sd::can_emit_default<rfl::Present<rfl::DefaultVal<int>>,
                                        rfl::Processors<>,
                                        rfl::schema::detail::NoLegacyHook>());
    static_assert(
        sd::can_emit_default<
            rfl::Description<"d", rfl::DefaultVal<rfl::Omittable<int>>>,
            rfl::Processors<>, rfl::schema::detail::NoLegacyHook>());

    // SIMP-305: Disengaged custom omittables (even when propagating defaulted)
    // must NOT pass can_emit_default, avoiding noexcept get_default_val() UB /
    // std::terminate() during schema generation.
    static_assert(!sd::can_emit_default<LocalOmittable<rfl::DefaultVal<int>>,
                                        rfl::Processors<>,
                                        rfl::schema::detail::NoLegacyHook>());
    static_assert(!sd::can_emit_default<
                  rfl::Description<"lo_def", LocalOmittable<rfl::DefaultVal<int>>>,
                  rfl::Processors<>, rfl::schema::detail::NoLegacyHook>());
    const std::string lo_js = rfl::json::to_schema<LocalOmittableDefaultRec>();
    EXPECT_NE(lo_js.find(R"("count":{"type":"integer"})"), std::string::npos)
        << lo_js;
    EXPECT_EQ(lo_js.find("\"default\""), std::string::npos) << lo_js;

    const std::string lp_js = rfl::json::to_schema<LocalPresentDefaultRec>();
    EXPECT_NE(lp_js.find(R"("count":{"type":"integer","default":5})"),
              std::string::npos)
        << lp_js;
    EXPECT_NE(
        lp_js.find(
            R"("desc_count":{"type":"integer","description":"lp_def","default":8})"),
        std::string::npos)
        << lp_js;
  }
}

// ============================================================================
// SIMP-288 / SIMP-297 / Research P2-4: Avro union-detection traits via the
//   single-guarded <rfl/avro/detail/is_avro_union_type.hpp> header (Reflector,
//   ReflectionType, std::atomic<std::optional<T>>, 8+-deep finite wrapper
//   stacks, exact Seen... cycle termination, Reflector-vs-direct-presence
//   precedence, and SchemaBuilder/MockAvroHook dispatch parity).
// Note: Compile-time trait & MockAvroHook verification ONLY (zero <avro.h>
//       inclusion; live libavro-c runtime execution is NOT run on this host).
// ============================================================================

TEST(p52_r2_presence_avro, simp288_avro_union_detection_traits_and_wrapper_dispatch) {
  using rfl::parsing::avro_detail::is_avro_union_type;
  using Type = rfl::parsing::schema::Type;
  constexpr auto kPol = rfl::parsing::schema::kSchemafulBinaryPolicy;

  // Core nullable / variant / nested-Omittable types -> true.
  static_assert(is_avro_union_type<std::optional<int>>());
  static_assert(is_avro_union_type<const std::optional<int>&>());
  static_assert(is_avro_union_type<std::unique_ptr<int>>());
  static_assert(is_avro_union_type<std::shared_ptr<int>>());
  static_assert(is_avro_union_type<rfl::Omittable<int>>());
  static_assert(is_avro_union_type<WbOmittable<int>>());
  static_assert(is_avro_union_type<rfl::Variant<int, std::string>>());
  static_assert(is_avro_union_type<std::variant<int, std::string>>());
  static_assert(is_avro_union_type<rfl::TaggedUnion<"tag", TagA, TagB>>());
#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)
  static_assert(is_avro_union_type<std::expected<int, std::string>>());
#endif

  // Transparent wrappers around unions -> true.
  static_assert(is_avro_union_type<rfl::Rename<"x", std::optional<int>>>());
  static_assert(is_avro_union_type<rfl::Description<"d", std::optional<int>>>());
  static_assert(
      is_avro_union_type<rfl::Deprecated<"m", "d", std::optional<int>>>());
  static_assert(is_avro_union_type<rfl::DefaultVal<std::optional<int>>>());
  static_assert(is_avro_union_type<rfl::Commented<std::optional<int>>>());
  static_assert(is_avro_union_type<rfl::Present<std::optional<int>>>());
  static_assert(is_avro_union_type<LocalPresent<std::optional<int>>>());
  static_assert(is_avro_union_type<rfl::Box<std::optional<int>>>());
  static_assert(is_avro_union_type<rfl::Ref<std::optional<int>>>());
  static_assert(is_avro_union_type<std::optional<int>*>());
  static_assert(
      is_avro_union_type<std::reference_wrapper<std::optional<int>>>());
  static_assert(is_avro_union_type<rfl::Result<std::optional<int>>>());
  static_assert(
      is_avro_union_type<rfl::Validator<std::optional<int>, PassOptValidator>>());

  // SIMP-288 / P2-4 fixes: union-valued Reflector, non-validator ReflectionType,
  // and std::atomic<std::optional<T>> -> true.
  static_assert(is_avro_union_type<CustomOptRefl>());
  static_assert(is_avro_union_type<ReadOnlyOptRefl>());
  static_assert(is_avro_union_type<WriteOnlyOptRefl>());
  static_assert(is_avro_union_type<VariantRefl>());
  static_assert(is_avro_union_type<ChainedOptRefl>());
  static_assert(is_avro_union_type<MaybeId>());
  static_assert(is_avro_union_type<AggMaybeId>());
  static_assert(is_avro_union_type<VariantReflType>());
  static_assert(is_avro_union_type<NestedReflTypeOpt>());
  static_assert(is_avro_union_type<std::atomic<std::optional<int>>>());
  static_assert(is_avro_union_type<const std::atomic<std::optional<int>>&>());
  static_assert(is_avro_union_type<std::atomic<rfl::Omittable<int>>>());
  static_assert(is_avro_union_type<rfl::Description<"d", CustomOptRefl>>());
  static_assert(is_avro_union_type<rfl::Rename<"x", MaybeId>>());
  static_assert(
      is_avro_union_type<rfl::Box<std::atomic<std::optional<int>>>>());

  // SIMP-297: 8+-deep finite wrapper stacks return true accurately (no Depth>=8
  // cutoff false negatives) while non-union deep stacks stay false.
  static_assert(is_avro_union_type<EightPresentOpt>());
  static_assert(!is_avro_union_type<EightPresentInt>());
  static_assert(is_avro_union_type<DeepOpt10>());
  static_assert(!is_avro_union_type<DeepInt10>());

  // SIMP-297: Precedence alignment with SchemaBuilder::build:
  // - Direct Present beats Reflector (PresentOptWithScalarRefl -> true).
  // - Outer Rename/Description without Reflector peels to inner Omittable -> true.
  // - Wrapper with custom scalar Reflector (WrapperWithScalarReflector) -> false.
  // - Outer Rename around reflected Description<Omittable> stops at Reflector -> false.
  // - Container (is_vector_like) takes precedence over ReflectionType -> false.
  // - Enum with union-valued Reflector -> true; plain enum -> false.
  static_assert(is_avro_union_type<PresentOptWithScalarRefl>());
  static_assert(is_avro_union_type<rfl::Rename<"x", rfl::Omittable<int>>>());
  static_assert(is_avro_union_type<rfl::Omittable<CustomOptRefl>>());
  static_assert(!is_avro_union_type<WrapperWithScalarReflector>());
  static_assert(!is_avro_union_type<ReflectedDescOmit>());
  static_assert(!is_avro_union_type<RenamedReflectedDescOmit>());
  static_assert(!is_avro_union_type<CustomVecWithOptReflType>());
  static_assert(is_avro_union_type<EnumWithOptRefl>());
  static_assert(!is_avro_union_type<PlainAvroEnum>());

  // SIMP-309 / SIMP-310(2) / SIMP-318(5): Unspecialized std::byte is non-union
  // (no global Reflector<std::byte> ODR hazard in multi-TU test targets), while
  // a test-local unsigned-char enum tag with union Reflector and Validator
  // precedence align 1:1 with SchemaBuilder::build.
  static_assert(!is_avro_union_type<std::byte>());
  static_assert(is_avro_union_type<AvroByteTag>());
  static_assert(is_avro_union_type<ValidatedOptWithScalarRefl>());
  static_assert(rfl::internal::is_direct_presence_wrapper<LocalPresent<int>>());
  static_assert(
      rfl::internal::is_passthrough_or_commented_wrapper<rfl::Commented<int>>());

  // Non-union types, named Avro records/enums, arrays/maps, and cycle guards -> false.
  static_assert(!is_avro_union_type<int>());
  static_assert(!is_avro_union_type<std::string>());
  static_assert(!is_avro_union_type<rfl::Rename<"x", int>>());
  static_assert(!is_avro_union_type<rfl::Description<"d", int>>());
  static_assert(!is_avro_union_type<rfl::Present<int>>());
  static_assert(!is_avro_union_type<LocalPresent<int>>());
  static_assert(!is_avro_union_type<rfl::DefaultVal<int>>());
  static_assert(!is_avro_union_type<rfl::Commented<int>>());
  static_assert(!is_avro_union_type<rfl::Skip<int>>());
  static_assert(!is_avro_union_type<rfl::Result<int>>());
  static_assert(!is_avro_union_type<rfl::Email>());
  static_assert(!is_avro_union_type<rfl::Literal<"a", "b">>());
  static_assert(!is_avro_union_type<CustomStrRefl>());
  static_assert(!is_avro_union_type<WriteOnlyNoReflType>());
  static_assert(!is_avro_union_type<NonUnionReflId>());
  static_assert(!is_avro_union_type<std::atomic<int>>());
  static_assert(!is_avro_union_type<SelfReflCycle>());
  static_assert(!is_avro_union_type<MutualReflA>());
  static_assert(!is_avro_union_type<MutualReflTypeA>());
  static_assert(!is_avro_union_type<SelfBoxReflCycle>());
  static_assert(!is_avro_union_type<RecursiveBoxNode>());
  static_assert(!is_avro_union_type<rfl::Box<RecursiveBoxNode>>());
  static_assert(!is_avro_union_type<RecursiveVecNode>());
  static_assert(!is_avro_union_type<std::vector<RecursiveVecNode>>());
  static_assert(!is_avro_union_type<PlainRecordWithOptField>());
  static_assert(
      !is_avro_union_type<rfl::NamedTuple<rfl::Field<"x", std::optional<int>>>>());
  static_assert(!is_avro_union_type<rfl::Readonly<PlainRecordWithOptField>>());
  static_assert(!is_avro_union_type<std::vector<std::optional<int>>>());
  static_assert(!is_avro_union_type<std::map<std::string, std::optional<int>>>());
  static_assert(!is_avro_union_type<rfl::Generic>());
  static_assert(!is_avro_union_type<void*>());

  // SchemaBuilder + MockAvroHook dispatch proof:
  // 1) Wrapper-outside-Omittable<int> peels wrapper first -> 1-level Optional
  //    (NOT rejected and NOT double-wrapped!).
  // 2) Both Rename<Omittable<optional<int>>> AND Omittable<Rename<optional<int>>>
  //    (plus Description, CustomOptRefl, MaybeId, atomic<optional<int>>) reach
  //    Avro's rejecting specialization (sentinel Type::Null).
  using AvroBuilder =
      rfl::schema::detail::SchemaBuilder<kPol, rfl::Processors<>, MockAvroHook>;
  std::map<std::string, Type> defs;

  {
    const auto t = AvroBuilder::build<
        rfl::Rename<"wire_count", rfl::Omittable<int>>>(&defs);
    EXPECT_EQ(optional_depth(t), 1);
  }
  {
    const auto t = AvroBuilder::build<
        rfl::Description<"desc", rfl::Omittable<int>>>(&defs);
    const auto* desc = rfl::get_if<Type::Description>(&t.variant_);
    ASSERT_NE(desc, nullptr);
    EXPECT_EQ(optional_depth(*desc->type_), 1);
  }
  {
    const auto t1 = AvroBuilder::build<
        rfl::Rename<"wire_score", rfl::Omittable<std::optional<int>>>>(&defs);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(t1.variant_));

    const auto t2 = AvroBuilder::build<
        rfl::Omittable<rfl::Rename<"wire_score", std::optional<int>>>>(&defs);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(t2.variant_));

    const auto t3 = AvroBuilder::build<
        rfl::Description<"d", rfl::Omittable<std::optional<int>>>>(&defs);
    const auto* desc = rfl::get_if<Type::Description>(&t3.variant_);
    ASSERT_NE(desc, nullptr);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(desc->type_->variant_));

    const auto t4 =
        AvroBuilder::build<rfl::Omittable<CustomOptRefl>>(&defs);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(t4.variant_));

    const auto t5 =
        AvroBuilder::build<rfl::Omittable<MaybeId>>(&defs);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(t5.variant_));

    const auto t6 = AvroBuilder::build<
        rfl::Omittable<std::atomic<std::optional<int>>>>(&defs);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(t6.variant_));

    const auto t7 = AvroBuilder::build<
        rfl::Rename<"x", rfl::Omittable<CustomOptRefl>>>(&defs);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(t7.variant_));

    const auto t8 = AvroBuilder::build<
        rfl::Omittable<PlainRecordWithOptField>>(&defs);
    EXPECT_EQ(optional_depth(t8), 1);

    // SIMP-297: 8+-deep finite wrapper stacks and Reflector-vs-direct-presence
    // dispatch parity with SchemaBuilder::build.
    const auto t9 =
        AvroBuilder::build<rfl::Omittable<EightPresentOpt>>(&defs);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(t9.variant_));

    const auto t10 = AvroBuilder::build<rfl::Omittable<DeepOpt10>>(&defs);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(t10.variant_));

    const auto t11 =
        AvroBuilder::build<rfl::Omittable<EightPresentInt>>(&defs);
    EXPECT_EQ(optional_depth(t11), 1);

    const auto t12 = AvroBuilder::build<rfl::Omittable<DeepInt10>>(&defs);
    EXPECT_EQ(optional_depth(t12), 1);

    const auto t13 =
        AvroBuilder::build<rfl::Omittable<PresentOptWithScalarRefl>>(&defs);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(t13.variant_));
    const auto s_pres_refl =
        rfl::schema::make_with_policy<kPol, PresentOptWithScalarRefl>();
    EXPECT_EQ(optional_depth(s_pres_refl.root_), 1);

    const auto t14 =
        AvroBuilder::build<rfl::Omittable<WrapperWithScalarReflector>>(&defs);
    EXPECT_EQ(optional_depth(t14), 1);
    const auto s_wrap_refl =
        rfl::schema::make_with_policy<kPol, WrapperWithScalarReflector>();
    const auto* wrap_ref =
        rfl::get_if<Type::Reference>(&s_wrap_refl.root_.variant_);
    ASSERT_NE(wrap_ref, nullptr);
    const auto wrap_it = s_wrap_refl.definitions_.find(wrap_ref->name_);
    ASSERT_NE(wrap_it, s_wrap_refl.definitions_.end());
    EXPECT_TRUE(rfl::holds_alternative<Type::Int32>(wrap_it->second.variant_));

    const auto t15 =
        AvroBuilder::build<rfl::Omittable<RenamedReflectedDescOmit>>(&defs);
    EXPECT_EQ(optional_depth(t15), 1);
    const auto s_ren_refl =
        rfl::schema::make_with_policy<kPol, RenamedReflectedDescOmit>();
    const auto* ren_ref =
        rfl::get_if<Type::Reference>(&s_ren_refl.root_.variant_);
    ASSERT_NE(ren_ref, nullptr);
    const auto ren_it = s_ren_refl.definitions_.find(ren_ref->name_);
    ASSERT_NE(ren_it, s_ren_refl.definitions_.end());
    EXPECT_TRUE(rfl::holds_alternative<Type::Int32>(ren_it->second.variant_));

    const auto t16 = AvroBuilder::build<
        rfl::Omittable<rfl::Rename<"x", rfl::Omittable<int>>>>(&defs);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(t16.variant_));

    const auto s_vec_refl =
        rfl::schema::make_with_policy<kPol, CustomVecWithOptReflType>();
    EXPECT_TRUE(rfl::holds_alternative<Type::TypedArray>(
        s_vec_refl.root_.variant_));

    // SIMP-309 / SIMP-310(2) / SIMP-318(5): SchemaBuilder + MockAvroHook parity
    // for Reflector<AvroByteTag> and Validator<std::optional<int>, V> with
    // scalar custom Reflector.
    const auto t17 = AvroBuilder::build<rfl::Omittable<AvroByteTag>>(&defs);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(t17.variant_));
    const auto s_byte_refl =
        rfl::schema::make_with_policy<kPol, AvroByteTag>();
    const auto* byte_ref =
        rfl::get_if<Type::Reference>(&s_byte_refl.root_.variant_);
    ASSERT_NE(byte_ref, nullptr);
    const auto byte_it = s_byte_refl.definitions_.find(byte_ref->name_);
    ASSERT_NE(byte_it, s_byte_refl.definitions_.end());
    EXPECT_EQ(optional_depth(byte_it->second), 1);

    const auto t18 =
        AvroBuilder::build<rfl::Omittable<ValidatedOptWithScalarRefl>>(&defs);
    EXPECT_TRUE(rfl::holds_alternative<Type::Null>(t18.variant_));
    const auto s_val_refl =
        rfl::schema::make_with_policy<kPol, ValidatedOptWithScalarRefl>();
    const auto* val_node =
        rfl::get_if<Type::Validated>(&s_val_refl.root_.variant_);
    ASSERT_NE(val_node, nullptr);
    EXPECT_EQ(optional_depth(*val_node->type_), 1);
  }
}

}  // namespace test_p52_r2_presence_avro
