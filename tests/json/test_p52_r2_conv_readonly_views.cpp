#include <gtest/gtest.h>

#include <any>
#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/Description.hpp>
#include <rfl/Flatten.hpp>
#include <rfl/Omit.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Partial.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Present.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/Rename.hpp>
#include <rfl/Validator.hpp>
#include <rfl/as.hpp>
#include <rfl/replace.hpp>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace test_p52_r2_conv_readonly_views {

struct BoolAlwaysValid {
  static rfl::Result<bool> validate(const bool _v) noexcept { return _v; }
};

struct OptBoolAlwaysValid {
  static rfl::Result<std::optional<bool>> validate(
      const std::optional<bool> _v) noexcept {
    return _v;
  }
};

using ValidatedBool = rfl::Validator<bool, BoolAlwaysValid>;
using ValidatedOptBool = rfl::Validator<std::optional<bool>, OptBoolAlwaysValid>;

struct BoolFlag {
  bool enabled;
};

struct OmFlag {
  rfl::Omittable<bool> enabled;
};

struct OptFlag {
  std::optional<bool> enabled;
};

struct PrFlag {
  rfl::Present<bool> enabled;
};

struct ValFlag {
  ValidatedBool enabled;
};

struct TwoFlags {
  int id;
  bool enabled;
};

struct DummyMem {
  int m;
  void fn() {}
};

inline void dummy_free_fn() {}

struct FlagRef {
  using value_type = bool;
  bool* ptr = nullptr;
  FlagRef(bool* _p) : ptr(_p) {}
  bool has_value() const noexcept { return ptr != nullptr; }
  void reset() noexcept { ptr = nullptr; }
};

struct FlagParser {
  using value_type = bool;
  std::string raw;
  FlagParser(const char* _s) : raw(_s) {}
  bool has_value() const noexcept { return !raw.empty(); }
  void reset() noexcept { raw.clear(); }
};

struct ImmovableAlias {
  std::unique_ptr<int> p;
  ImmovableAlias(const int* _q) : p(std::make_unique<int>(*_q)) {}
  ImmovableAlias(const ImmovableAlias&) = delete;
  ImmovableAlias(ImmovableAlias&&) = delete;
  ImmovableAlias& operator=(const ImmovableAlias&) = delete;
  ImmovableAlias& operator=(ImmovableAlias&&) = delete;
};

struct TwoOptFlags {
  int id;
  std::optional<bool> enabled;
};

struct TwoValFlags {
  int id;
  ValidatedBool enabled;
};

struct PtFlag {
  struct Coord {
    int x;
    int y;
  };
  Coord pt;
  bool enabled;
};

struct VecAndFlag {
  std::vector<int> items;
  bool enabled;
};

struct PtrAndFlag {
  std::unique_ptr<int> ptr;
  bool enabled;
};

struct PairOptFlag {
  std::vector<int> v;
  std::optional<bool> enabled;
};

struct PairValFlag {
  std::vector<int> v;
  ValidatedBool enabled;
};

struct MoveOnlyAgg {
  std::unique_ptr<int> p;
};

struct MoveOnlyFlag {
  MoveOnlyAgg m;
  bool enabled;
};

struct MixedVecAndPtr {
  std::vector<int> v;
  std::unique_ptr<int> p;
};

struct SingleStr {
  std::string s;
};

struct SingleOpt {
  std::optional<int> x;
};

struct PairStr {
  std::string a;
  std::string b;
};

struct PairStrOpt {
  std::string a;
  std::optional<int> b;
};

struct CopyOnlyVal {
  std::string s;
  CopyOnlyVal(const char* _p) : s(_p) {}
  CopyOnlyVal(const CopyOnlyVal&) = default;
  CopyOnlyVal(CopyOnlyVal&&) = delete;
};

struct CopyOnlyHolder {
  CopyOnlyVal c;
};

struct CopyOnlyPair {
  CopyOnlyVal a;
  CopyOnlyVal b;
};

struct CopyOnlyDefaultVal {
  std::string s;
  CopyOnlyDefaultVal() : s("defaulted") {}
  CopyOnlyDefaultVal(const char* _p) : s(_p) {}
  CopyOnlyDefaultVal(const CopyOnlyDefaultVal&) = default;
  CopyOnlyDefaultVal(CopyOnlyDefaultVal&&) = delete;
};

struct CopyOnlyDefaultHolder {
  CopyOnlyDefaultVal c;
};

struct ImmovableOnly {
  int v = 0;
  ImmovableOnly(const int _x) : v(_x) {}
  ImmovableOnly(const ImmovableOnly&) = delete;
  ImmovableOnly(ImmovableOnly&&) = delete;
};

struct ImmovableHolder {
  ImmovableOnly x;
};

struct BigCArray {
  int a[300];
};

struct SmallCArray {
  int a[4];
};

struct FourIntsRec {
  int a;
  int b;
  int c;
  int d;
};

struct EmptyFlattenInner {};

struct OuterWithEmptyFlatten {
  int x;
  rfl::Flatten<EmptyFlattenInner> e;
};

struct BigNonDefault {
  char buf[256];
  int& r;
};

struct RefMemberAgg {
  int& r;
};

struct ConstRefMemberAgg {
  const int& r;
};

inline const int kZeroConstInt = 0;

struct DefaultedConstRefAgg {
  const int& r = kZeroConstInt;
};

struct RvalRefMemberAgg {
  int&& r;
};

struct StrRefMemberAgg {
  const std::string& s;
};

struct TrivNonStd {
  int a = 0;
 private:
  [[maybe_unused]] int b = 0;
};

struct TrivNonStdTarget {
  TrivNonStd x;
};

struct TrivNonStdRefAgg {
  TrivNonStd& x;
};

struct InheritBase {
  int a;
};

struct InheritDerived : InheritBase {
  int b;
};

struct EmptyInheritBase {};

struct DerivedFromEmpty : EmptyInheritBase {
  int x;
};

struct MidInheritA : EmptyInheritBase {};
struct MidInheritB : EmptyInheritBase {};

struct DerivedWithConst : MidInheritA, MidInheritB {
  const int id;
};

struct DerivedWithRvalRef : EmptyInheritBase {
  int&& r;
};

struct AnyCtor {
  int origin = 0;
  AnyCtor() = default;
  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, AnyCtor>)
  AnyCtor(U&&) : origin(99) {}
};

struct RecordWithAnyCtor {
  AnyCtor payload;
  int id;
};

struct WrapperWithAnyCtor {
  AnyCtor payload;
};

struct RecordWithOptAnyCtor {
  std::optional<AnyCtor> payload;
  int id;
};

struct RecordWithOmAnyCtor {
  rfl::Omittable<AnyCtor> payload;
  int id;
};

struct RecordWithPrAnyCtor {
  rfl::Present<AnyCtor> payload;
  int id;
};

struct BitfieldAgg {
  int a : 3;
};

struct BoxPair {
  std::any value;
  int id;
};

struct NonConstCopyBase {
  NonConstCopyBase() = default;
  NonConstCopyBase(NonConstCopyBase&) = default;
  NonConstCopyBase(NonConstCopyBase&&) = default;
};

struct DerivedNonConstCopy : NonConstCopyBase {
  int x;
  int y;
};

struct PairNonStdInt {
  TrivNonStd n;
  int r;
};

struct TrivNonStdRvalRefAgg {
  TrivNonStd&& x;
};

struct MixedRvalRefAgg {
  TrivNonStd n;
  int&& r;
};

struct TwoRefAgg {
  int& a;
  int& b;
};

struct BigNonDefault260 {
  char buf[260];
  int& r;
};

struct OptBoolAgg {
  std::optional<bool> b;
};

struct Holder {
  OptBoolAgg a;
};

struct TwoArgExplicit {
  int x;
  int y;
  explicit TwoArgExplicit(const int _x, const int _y) : x(_x), y(_y) {}
};

struct PairExp {
  TwoArgExplicit a;
  int b;
};

template <class T>
void accept_copy_init(T);

struct RvalExplicitBool {
  explicit operator bool() && { return true; }
};

struct ConstRefOnlyBool {
  operator bool() const& { return false; }
  operator bool() const&& = delete;
};

struct ConstRvalExplicitBool {
  explicit operator bool() const&& { return true; }
};

struct DescBoolRec {
  rfl::Description<"d", bool> enabled;
};

struct RenameBoolRec {
  rfl::Rename<"f", bool> enabled;
};

struct DefaultValBoolRec {
  rfl::DefaultVal<bool> enabled;
};

struct OmOptFlag {
  rfl::Omittable<std::optional<bool>> enabled;
};

struct OmDescOptFlag {
  rfl::Omittable<rfl::Description<"d", std::optional<bool>>> enabled;
};

struct SimpleIntRec {
  int x;
};

struct RawPtrMemberRec {
  int* ptr;
  int val;
};

struct PtrHolder {
  int* p;
};

struct BoolPtrHolder {
  bool* p;
};

struct PtrTarget {
  int* raw;
  rfl::Omittable<int*> om_ptr;
  rfl::Present<int*> pr_ptr;
};

struct ExplicitBox {
  int v = 0;
  explicit ExplicitBox(const int _x = 0) : v(_x) {}
};

struct CopyOnlyAlias {
  std::string s;
  CopyOnlyAlias(const char* _p) : s(_p) {}
  CopyOnlyAlias(const CopyOnlyAlias&) = default;
  CopyOnlyAlias(CopyOnlyAlias&&) = delete;
  CopyOnlyAlias& operator=(const char*) = delete;
  CopyOnlyAlias& operator=(const CopyOnlyAlias&) = default;
  CopyOnlyAlias& operator=(CopyOnlyAlias&&) = delete;
};

struct CopyOnlyNoAssign {
  std::string s;
  CopyOnlyNoAssign(const char* _p) : s(_p) {}
  CopyOnlyNoAssign(const CopyOnlyNoAssign&) = default;
  CopyOnlyNoAssign(CopyOnlyNoAssign&&) = delete;
  CopyOnlyNoAssign& operator=(const char*) = delete;
  CopyOnlyNoAssign& operator=(const CopyOnlyNoAssign&) = delete;
  CopyOnlyNoAssign& operator=(CopyOnlyNoAssign&&) = delete;
};

struct Box {
  std::any value;
};

struct ConvAgg {
  int x;
  operator int() const { return 999; }
};

struct InnerRo {
  int x;
};

struct OuterRo {
  rfl::Readonly<InnerRo> sub;
};

struct Pt {
  int x;
  int y;
};

struct OuterPt {
  Pt pt;
  int z;
};

struct NestedAgg {
  Pt p;
  int z;
};

struct PairNestedAgg {
  int id;
  NestedAgg n;
};

struct PairMap {
  int id;
  std::map<std::string, int> m;
};

struct SingleMap {
  std::map<std::string, int> m;
};

struct PairMatrix {
  int id;
  std::vector<std::vector<int>> mat;
};

struct PairOptPt {
  int id;
  std::optional<Pt> p;
};

struct PairOmVec {
  int id;
  rfl::Omittable<std::vector<int>> v;
};

struct PairVec {
  std::string a;
  std::vector<int> b;
};

struct SingleVec {
  std::vector<int> v;
};

struct SinglePt {
  Pt p;
};

struct SingleArr {
  std::array<int, 3> a;
};

struct SinglePair {
  std::pair<int, std::string> p;
};

struct SingleCommented {
  rfl::Commented<int> c;
};

struct SingleOptPt {
  std::optional<Pt> p;
};

struct SingleOmVec {
  rfl::Omittable<std::vector<int>> v;
};

struct SingleAnyVec {
  std::vector<std::any> v;
};

struct SingleOptStr {
  std::optional<std::string> s;
};

struct ExplicitIlVec {
  using value_type = int;
  std::vector<int> data;
  explicit ExplicitIlVec(std::initializer_list<int> _il) : data(_il) {}
};

struct SingleExplicitIl {
  ExplicitIlVec x;
};

struct SingleExplicitTwoArg {
  TwoArgExplicit x;
};

struct TripleVec {
  int id;
  std::string name;
  std::vector<int> items;
};

struct TripleStrVec {
  std::string a;
  std::string b;
  std::vector<int> items;
};

struct TripleMap {
  std::string tag;
  std::string opt;
  std::map<std::string, int> m;
};

struct NonOrdVal {
  int v = 0;
  bool operator==(const NonOrdVal&) const = default;
};

struct MoveOnly {
  std::unique_ptr<int> ptr;

  explicit MoveOnly(const int _v = 0) : ptr(std::make_unique<int>(_v)) {}
  MoveOnly(const MoveOnly&) = delete;
  MoveOnly& operator=(const MoveOnly&) = delete;
  MoveOnly(MoveOnly&&) noexcept = default;
  MoveOnly& operator=(MoveOnly&&) noexcept = default;
};

struct MoveOnlyVecPair {
  std::vector<int> v;
  MoveOnly m;
};

struct PairMoveOnly {
  MoveOnly m;
  std::vector<int> v;
};

struct EmptyDto {};

struct Msg {
  std::string text;
};

struct HasBigArr {
  std::array<int, 300> arr;
};

struct OptBigArr {
  std::optional<std::array<int, 300>> arr;
};

struct DupRename {
  rfl::Rename<"dup", std::string> a;
  rfl::Rename<"dup", std::string> b;
};

struct HeteroDupRename {
  rfl::Rename<"dup", int> a;
  rfl::Rename<"dup", std::string> b;
};

struct SimplePair {
  int a;
  int b;
};

struct FlattenInner {
  int x;
  std::string s;
};

struct FlattenOuter {
  rfl::Flatten<FlattenInner*> inner;
  int own;
};

// ============================================================================
// Research P1-A: Unified bool-conversion rule in dto_utils.hpp
// ============================================================================

TEST(p52_r2_lane37, p1a_unified_bool_conversion_rule_and_validator_leaf) {
  using rfl::internal::has_bool_leaf_v;
  using rfl::internal::is_forbidden_bool_conv_v;

  // Bool leaf peeling across UnwrapField, optional, Omittable, Present, Validator.
  static_assert(has_bool_leaf_v<bool>);
  static_assert(has_bool_leaf_v<const bool>);
  static_assert(has_bool_leaf_v<std::optional<bool>>);
  static_assert(has_bool_leaf_v<rfl::Omittable<bool>>);
  static_assert(has_bool_leaf_v<rfl::Present<bool>>);
  static_assert(has_bool_leaf_v<rfl::Omittable<std::optional<bool>>>);
  static_assert(has_bool_leaf_v<rfl::Present<std::optional<bool>>>);
  static_assert(has_bool_leaf_v<rfl::Description<"flag", bool>>);
  static_assert(has_bool_leaf_v<rfl::Rename<"wire_f", rfl::Omittable<bool>>>);
  static_assert(has_bool_leaf_v<ValidatedBool>);
  static_assert(has_bool_leaf_v<rfl::Omittable<ValidatedBool>>);
  static_assert(has_bool_leaf_v<rfl::Present<ValidatedBool>>);
  static_assert(has_bool_leaf_v<ValidatedOptBool>);

  // Non-bool leaves (including pointer-valued fields and non-optional user
  // types with value_type = bool) stay unaffected.
  static_assert(!has_bool_leaf_v<bool*>);
  static_assert(!has_bool_leaf_v<const bool*>);
  static_assert(!has_bool_leaf_v<int*>);
  static_assert(!has_bool_leaf_v<void*>);
  static_assert(!has_bool_leaf_v<ValidatedBool*>);
  static_assert(!has_bool_leaf_v<rfl::Omittable<int*>>);
  static_assert(!has_bool_leaf_v<rfl::Present<int*>>);
  static_assert(!has_bool_leaf_v<rfl::Omittable<bool*>>);
  static_assert(!has_bool_leaf_v<std::optional<int*>>);
  static_assert(!has_bool_leaf_v<int>);
  static_assert(!has_bool_leaf_v<std::string>);
  static_assert(!has_bool_leaf_v<ExplicitBox>);
  static_assert(!has_bool_leaf_v<FlagRef>);
  static_assert(!has_bool_leaf_v<FlagParser>);

  // Raw pointers, member pointers, function pointers/designators, nullptr_t,
  // and decayed C-arrays targeting bool leaves.
  static_assert(is_forbidden_bool_conv_v<bool, void*&&>);
  static_assert(is_forbidden_bool_conv_v<bool, int*&&>);
  static_assert(is_forbidden_bool_conv_v<bool, const bool*&>);
  static_assert(is_forbidden_bool_conv_v<bool, BoolFlag*&&>);
  static_assert(is_forbidden_bool_conv_v<bool, int DummyMem::*&&>);
  static_assert(is_forbidden_bool_conv_v<bool, void (DummyMem::*&&)()>);
  static_assert(is_forbidden_bool_conv_v<bool, void (*&&)()>);
  static_assert(is_forbidden_bool_conv_v<bool, decltype((dummy_free_fn))>);
  static_assert(is_forbidden_bool_conv_v<bool, const char (&)[6]>);
  static_assert(is_forbidden_bool_conv_v<rfl::Omittable<bool>, void*&&>);
  static_assert(is_forbidden_bool_conv_v<std::optional<bool>, int*&&>);
  static_assert(is_forbidden_bool_conv_v<rfl::Present<bool>, const bool*&>);
  static_assert(is_forbidden_bool_conv_v<ValidatedBool, int*&&>);
  static_assert(is_forbidden_bool_conv_v<ValidatedOptBool, void*&&>);

  // Explicit-only presence/smart-ptr bool conversions remain blocked.
  static_assert(is_forbidden_bool_conv_v<bool, rfl::Omittable<bool>&&>);
  static_assert(is_forbidden_bool_conv_v<bool, std::optional<bool>&&>);
  static_assert(is_forbidden_bool_conv_v<bool, std::unique_ptr<int>&&>);
  static_assert(is_forbidden_bool_conv_v<bool, std::nullptr_t&&>);
  static_assert(
      is_forbidden_bool_conv_v<rfl::Omittable<bool>, std::optional<bool>&&>);
  static_assert(
      is_forbidden_bool_conv_v<rfl::Present<bool>, std::optional<bool>&&>);

  // Legitimate bool, presence-tag, pointer-field, and non-bool conversions.
  static_assert(!is_forbidden_bool_conv_v<bool, bool&&>);
  static_assert(!is_forbidden_bool_conv_v<rfl::Omittable<bool>, bool&&>);
  static_assert(
      !is_forbidden_bool_conv_v<rfl::Omittable<bool>, rfl::omitted_t&&>);
  static_assert(
      !is_forbidden_bool_conv_v<std::optional<bool>, std::nullopt_t&&>);
  static_assert(!is_forbidden_bool_conv_v<rfl::Omittable<std::optional<bool>>,
                                          std::nullopt_t&&>);
  static_assert(!is_forbidden_bool_conv_v<rfl::Omittable<std::optional<bool>>,
                                          std::optional<bool>&&>);
  static_assert(!is_forbidden_bool_conv_v<ValidatedBool, bool&&>);
  static_assert(!is_forbidden_bool_conv_v<int*, int*&&>);
  static_assert(!is_forbidden_bool_conv_v<rfl::Omittable<int*>, int*&&>);
  static_assert(
      !is_forbidden_bool_conv_v<rfl::Omittable<int*>, std::nullptr_t&&>);
  static_assert(!is_forbidden_bool_conv_v<rfl::Present<int*>, int*&&>);
  static_assert(!is_forbidden_bool_conv_v<ExplicitBox, int&&>);
  static_assert(!is_forbidden_bool_conv_v<std::string, std::string_view&&>);
  static_assert(!is_forbidden_bool_conv_v<FlagRef, bool*&&>);
  static_assert(!is_forbidden_bool_conv_v<FlagParser, const char (&)[4]>);

  // Runtime controls: legitimate pointer fields & Validator<bool> from bool.
  int x = 123;
  const auto pt = rfl::as<PtrTarget>(rfl::make_field<"raw">(&x),
                                     rfl::make_field<"om_ptr">(&x),
                                     rfl::make_field<"pr_ptr">(&x));
  EXPECT_EQ(pt.raw, &x);
  ASSERT_TRUE(pt.om_ptr.has_value());
  EXPECT_EQ(*pt.om_ptr, &x);
  EXPECT_EQ(pt.pr_ptr.value(), &x);

  const auto pt_rep =
      rfl::replace(pt, rfl::make_field<"om_ptr">(rfl::omitted));
  EXPECT_EQ(pt_rep.raw, &x);
  EXPECT_FALSE(pt_rep.om_ptr.has_value());

  const auto vf = rfl::as<ValFlag>(rfl::make_field<"enabled">(false));
  EXPECT_FALSE(vf.enabled.value());
}

// ============================================================================
// Research P1-B: Direct Readonly<BoolFlag>(&ptr) blocked via deleted ctor
// ============================================================================

TEST(p52_r2_lane37, p1b_readonly_forbids_ptr_and_explicit_bool_args) {
  static_assert(!std::is_constructible_v<rfl::Readonly<BoolFlag>, BoolFlag*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<BoolFlag>, BoolFlag**>);
  static_assert(!std::is_constructible_v<rfl::Readonly<BoolFlag>,
                                         rfl::Field<"enabled", bool>*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<BoolFlag>,
                                         rfl::Readonly<BoolFlag>*>);
  static_assert(
      !std::is_constructible_v<
          rfl::Readonly<BoolFlag>,
          rfl::NamedTuple<rfl::Field<"enabled", bool>>*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<BoolFlag>, void*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<BoolFlag>, int*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<BoolFlag>, bool*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<BoolFlag>, const bool*>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<BoolFlag>, bool BoolFlag::*>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<BoolFlag>, const char (&)[6]>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<BoolFlag>, std::nullptr_t>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<BoolFlag>, std::optional<bool>>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<BoolFlag>, rfl::Omittable<bool>>);

  static_assert(!std::is_constructible_v<rfl::Readonly<OmFlag>,
                                         rfl::Omittable<bool>*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<OmFlag>, int*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<OmFlag>, void*>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<OmFlag>, std::optional<bool>>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<OptFlag>, std::optional<bool>*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<OptFlag>, int*>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<OptFlag>, rfl::Omittable<bool>>);
  static_assert(!std::is_constructible_v<rfl::Readonly<PrFlag>, int*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<ValFlag>, int*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<TwoFlags>, int, bool*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<TwoFlags>, int, int*>);

  // Legitimate constructions remain valid.
  BoolFlag flag_false{false};
  const auto ro_peeled = rfl::readonly(&flag_false);
  EXPECT_FALSE(ro_peeled.get<"enabled">());

  const rfl::Readonly<BoolFlag> ro_val(false);
  EXPECT_FALSE(ro_val.get<"enabled">());

  const rfl::Readonly<OmFlag> ro_om_empty(rfl::omitted);
  EXPECT_FALSE(ro_om_empty.get<"enabled">().has_value());
  const rfl::Readonly<OmFlag> ro_om_false(false);
  ASSERT_TRUE(ro_om_false.get<"enabled">().has_value());
  EXPECT_FALSE(*ro_om_false.get<"enabled">());

  const rfl::Readonly<OptFlag> ro_opt_empty(std::nullopt);
  EXPECT_FALSE(ro_opt_empty.get<"enabled">().has_value());

  const rfl::Readonly<PrFlag> ro_pr(false);
  EXPECT_FALSE(ro_pr.get<"enabled">().value());

  const rfl::Readonly<ValFlag> ro_vf(false);
  EXPECT_FALSE(ro_vf.get<"enabled">().value());

  int x = 5;
  bool b = false;
  const rfl::Readonly<PtrHolder> ro_ptr(&x);
  EXPECT_EQ(ro_ptr.get<"p">(), &x);
  const rfl::Readonly<PtrHolder> ro_null(nullptr);
  EXPECT_EQ(ro_null.get<"p">(), nullptr);
  const rfl::Readonly<BoolPtrHolder> ro_bptr(&b);
  EXPECT_EQ(ro_bptr.get<"p">(), &b);
}

// ============================================================================
// Research P1-C & SIMP-287: Omittable/Present ptr-bool, explicit-assign, and
//                           copy-only self-aliasing safety under ASan
// ============================================================================

TEST(p52_r2_lane37, p1c_and_simp287_omittable_present_ptr_bool_and_copy_only_alias) {
  // Omittable<bool> / Present<bool> reject raw pointers, member pointers, and
  // decayed C-arrays in construction, assignment, ==, and <=>.
  static_assert(!std::is_constructible_v<rfl::Omittable<bool>, int*>);
  static_assert(!std::is_constructible_v<rfl::Omittable<bool>, void*>);
  static_assert(!std::is_constructible_v<rfl::Omittable<bool>, const bool*>);
  static_assert(!std::is_constructible_v<rfl::Omittable<bool>, int DummyMem::*>);
  static_assert(
      !std::is_constructible_v<rfl::Omittable<bool>, const char (&)[6]>);
  static_assert(!std::is_assignable_v<rfl::Omittable<bool>&, int*>);
  static_assert(!std::is_assignable_v<rfl::Omittable<bool>&, void*>);
  static_assert(
      !std::is_constructible_v<rfl::Omittable<std::optional<bool>>, int*>);
  static_assert(!std::is_constructible_v<rfl::Omittable<ValidatedBool>, int*>);

  static_assert(!std::is_constructible_v<rfl::Present<bool>, int*>);
  static_assert(!std::is_constructible_v<rfl::Present<bool>, void*>);
  static_assert(!std::is_constructible_v<rfl::Present<bool>, const bool*>);
  static_assert(!std::is_constructible_v<rfl::Present<bool>, int DummyMem::*>);
  static_assert(
      !std::is_constructible_v<rfl::Present<bool>, const char (&)[6]>);
  static_assert(!std::is_assignable_v<rfl::Present<bool>&, int*>);
  static_assert(
      !std::is_constructible_v<rfl::Present<std::optional<bool>>, int*>);
  static_assert(!std::is_constructible_v<rfl::Present<ValidatedBool>, int*>);

  // Comparisons against raw pointers are ill-formed for bool-leaf wrappers.
  static_assert(![]<class W, class P>() {
    return requires(W w, P p) { w == p; };
  }.template operator()<rfl::Omittable<bool>, int*>());
  static_assert(![]<class W, class P>() {
    return requires(W w, P p) { p == w; };
  }.template operator()<rfl::Omittable<bool>, int*>());
  static_assert(![]<class W, class P>() {
    return requires(W w, P p) { w < p; };
  }.template operator()<rfl::Omittable<bool>, int*>());
  static_assert(![]<class W, class P>() {
    return requires(W w, P p) { w == p; };
  }.template operator()<rfl::Present<bool>, int*>());
  static_assert(![]<class W, class P>() {
    return requires(W w, P p) { p == w; };
  }.template operator()<rfl::Present<bool>, int*>());
  static_assert(![]<class W, class P>() {
    return requires(W w, P p) { w < p; };
  }.template operator()<rfl::Present<bool>, int*>());
  static_assert(![]<class W, class P>() {
    return requires(W w, P p) { w == p; };
  }.template operator()<rfl::Omittable<ValidatedBool>, int*>());
  static_assert(![]<class W, class P>() {
    return requires(W w, P p) { w == p; };
  }.template operator()<rfl::Present<ValidatedBool>, int*>());

  // SIMP-287: Explicit-only assignments rejected on Omittable::operator=.
  static_assert(
      !std::is_assignable_v<rfl::Omittable<bool>&, std::optional<bool>>);
  static_assert(
      !std::is_assignable_v<rfl::Omittable<bool>&, const std::optional<bool>&>);
  static_assert(
      !std::is_assignable_v<rfl::Omittable<bool>&, std::unique_ptr<int>>);
  static_assert(!std::is_assignable_v<rfl::Omittable<bool>&, std::nullptr_t>);
  static_assert(!std::is_assignable_v<rfl::Omittable<std::vector<int>>&, int>);
  static_assert(
      !std::is_assignable_v<rfl::Present<bool>&, std::optional<bool>>);

  // Legitimate pointer-valued wrappers and bool/string_view assignments work.
  int x = 42;
  bool b = false;
  rfl::Omittable<int*> om_p = &x;
  ASSERT_TRUE(om_p.has_value());
  EXPECT_EQ(*om_p, &x);
  EXPECT_TRUE(om_p == &x);
  EXPECT_TRUE(&x == om_p);
  om_p = nullptr;
  EXPECT_TRUE(om_p == nullptr);

  rfl::Present<int*> pr_p = &x;
  EXPECT_EQ(pr_p.value(), &x);
  EXPECT_TRUE(pr_p == &x);
  pr_p = nullptr;
  EXPECT_TRUE(pr_p == nullptr);

  rfl::Omittable<bool*> om_bp = &b;
  EXPECT_TRUE(om_bp == &b);
  rfl::Present<bool*> pr_bp = &b;
  EXPECT_TRUE(pr_bp == &b);

  rfl::Omittable<bool> om_b = false;
  EXPECT_TRUE(om_b == false);
  om_b = true;
  EXPECT_TRUE(om_b == true);
  om_b = rfl::omitted;
  EXPECT_EQ(om_b, rfl::omitted);

  rfl::Omittable<std::string> om_sv;
  om_sv = std::string_view("assigned-from-sv");
  ASSERT_TRUE(om_sv.has_value());
  EXPECT_EQ(*om_sv, "assigned-from-sv");

  // SIMP-287: Copy-only self-aliasing (deleted move ctor) is ASan-clean.
  rfl::Omittable<CopyOnlyAlias> ca(
      std::in_place,
      "long-heap-allocated-copy-only-self-aliasing-string-0123456789abcdef");
  ca = ca->s.c_str() + 5;
  ASSERT_TRUE(ca.has_value());
  EXPECT_EQ(
      ca->s,
      "heap-allocated-copy-only-self-aliasing-string-0123456789abcdef");

  rfl::Omittable<CopyOnlyNoAssign> ca2(
      std::in_place,
      "long-heap-allocated-copy-only-no-assign-string-0123456789abcdef");
  ca2 = *ca2;
  ASSERT_TRUE(ca2.has_value());
  EXPECT_EQ(ca2->s,
            "long-heap-allocated-copy-only-no-assign-string-0123456789abcdef");
}

// ============================================================================
// SIMP-283, SIMP-284, SIMP-285, SIMP-286: ReadonlyNamedTuple ctors & positional
//                                         aggregate extraction
// ============================================================================

TEST(p52_r2_lane37, simp283_284_285_286_readonly_ctors_and_positional_extract) {
  // SIMP-283: Box{std::any} and ConvAgg resolve unambiguously to aggregate ctor
  // and reject implicit copy-initialization.
  static_assert(!std::is_convertible_v<Box, rfl::Readonly<Box>>);
  static_assert(std::is_constructible_v<rfl::Readonly<Box>, const Box&>);
  static_assert(std::is_constructible_v<rfl::Readonly<Box>, Box&&>);
  static_assert(!std::is_convertible_v<ConvAgg, rfl::Readonly<ConvAgg>>);

  Box b{std::any{42}};
  const auto ro_b1 = rfl::readonly(b);
  EXPECT_EQ(std::any_cast<int>(ro_b1.get<"value">()), 42);

  const rfl::Readonly<Box> ro_b2(b);
  EXPECT_EQ(std::any_cast<int>(ro_b2.get<"value">()), 42);

  const rfl::Readonly<Box> ro_b3(Box{std::any{77}});
  EXPECT_EQ(std::any_cast<int>(ro_b3.get<"value">()), 77);

  const rfl::Readonly<Box> ro_any_rval(std::any{99});
  EXPECT_EQ(std::any_cast<int>(ro_any_rval.get<"value">()), 99);

  const std::any ca{88};
  const rfl::Readonly<Box> ro_any_copy = ca;
  EXPECT_EQ(std::any_cast<int>(ro_any_copy.get<"value">()), 88);

  const rfl::Readonly<Box> ro_any_field(
      rfl::make_field<"value">(std::any{123}));
  EXPECT_EQ(std::any_cast<int>(ro_any_field.get<"value">()), 123);

  ConvAgg cagg{42};
  EXPECT_EQ(rfl::readonly(cagg).get<"x">(), 42);
  EXPECT_EQ(rfl::Readonly<ConvAgg>(cagg).get<"x">(), 42);

  // SIMP-284(a): Single-field Readonly<OuterRo> from Readonly<InnerRo>.
  const rfl::Readonly<OuterRo> r_nested_mv(rfl::readonly(InnerRo{7}));
  EXPECT_EQ(r_nested_mv.get<"sub">().get<"x">(), 7);
  const auto inner_ro = rfl::readonly(InnerRo{8});
  const rfl::Readonly<OuterRo> r_nested_cp(inner_ro);
  EXPECT_EQ(r_nested_cp.get<"sub">().get<"x">(), 8);
  const rfl::Readonly<OuterRo> r_nested_copy_init = inner_ro;
  EXPECT_EQ(r_nested_copy_init.get<"sub">().get<"x">(), 8);

  // SIMP-284(b): ReadonlyNamedTuple with Field-typed value field.
  using NestedFieldRo =
      rfl::internal::ReadonlyNamedTuple<rfl::Field<"x", rfl::Field<"y", int>>>;
  const NestedFieldRo nf_val(rfl::Field<"y", int>{11});
  EXPECT_EQ(nf_val.get<"x">().value(), 11);
  const NestedFieldRo nf_outer(
      rfl::Field<"x", rfl::Field<"y", int>>{rfl::Field<"y", int>{12}});
  EXPECT_EQ(nf_outer.get<"x">().value(), 12);

  // SIMP-284(c): Braced-init-list arguments, move-only pairs, and EmptyDto.
  const rfl::Readonly<PairVec> pv1("hi", {1, 2, 3});
  EXPECT_EQ(pv1.get<"a">(), "hi");
  EXPECT_EQ(pv1.get<"b">(), (std::vector<int>{1, 2, 3}));

  const rfl::Readonly<PairVec> pv2 = {"yo", {4, 5}};
  EXPECT_EQ(pv2.get<"a">(), "yo");
  EXPECT_EQ(pv2.get<"b">(), (std::vector<int>{4, 5}));

  const rfl::Readonly<PairVec> pv3("empty", {});
  EXPECT_EQ(pv3.get<"a">(), "empty");
  EXPECT_TRUE(pv3.get<"b">().empty());

  const rfl::Readonly<OuterPt> opt({1, 2}, 3);
  EXPECT_EQ(opt.get<"pt">().x, 1);
  EXPECT_EQ(opt.get<"pt">().y, 2);
  EXPECT_EQ(opt.get<"z">(), 3);

  const rfl::Readonly<SingleVec> sv({10, 20});
  EXPECT_EQ(sv.get<"v">(), (std::vector<int>{10, 20}));

  const rfl::Readonly<MoveOnlyVecPair> movp({7, 8}, MoveOnly(9));
  EXPECT_EQ(movp.get<"v">(), (std::vector<int>{7, 8}));
  EXPECT_EQ(*movp.get<"m">().ptr, 9);

  std::vector<int> lval_v{1, 2};
  const rfl::Readonly<MoveOnlyVecPair> movp_mix(lval_v, MoveOnly(12));
  EXPECT_EQ(movp_mix.get<"v">(), (std::vector<int>{1, 2}));
  EXPECT_EQ(*movp_mix.get<"m">().ptr, 12);

  const rfl::Readonly<EmptyDto> empty_def{};
  const rfl::Readonly<EmptyDto> empty_agg(EmptyDto{});
  EXPECT_EQ(empty_def, empty_agg);

  // SIMP-285: std::array<int, 300> never hard-errors in ReadonlyNamedTuple(S&&).
  static_assert(
      !std::is_constructible_v<rfl::Readonly<Msg>, std::array<int, 300>>);
  static_assert(
      std::is_constructible_v<rfl::Readonly<OptBigArr>, std::array<int, 300>>);
  std::array<int, 300> big{};
  big[0] = 17;
  big[299] = 299;
  const rfl::Readonly<OptBigArr> ro_opt_big(big);
  ASSERT_TRUE(ro_opt_big.get<"arr">().has_value());
  EXPECT_EQ((*ro_opt_big.get<"arr">())[0], 17);
  EXPECT_EQ((*ro_opt_big.get<"arr">())[299], 299);

  const rfl::Readonly<rfl::Partial<HasBigArr>> ro_part_big(big);
  ASSERT_TRUE(ro_part_big.get<"arr">().has_value());
  EXPECT_EQ((*ro_part_big.get<"arr">())[299], 299);

  // SIMP-286: Positional extraction preserves duplicate-name struct fields with
  // zero double-move or data loss.
  const std::string kFirst =
      "first-long-heap-allocated-string-value-0123456789abcdef";
  const std::string kSecond =
      "second-long-heap-allocated-string-value-0123456789abcdef";
  {
    const auto ro_dup_mv = rfl::readonly(DupRename{kFirst, kSecond});
    EXPECT_EQ(ro_dup_mv.get<0>().value(), kFirst);
    EXPECT_EQ(ro_dup_mv.get<1>().value(), kSecond);

    const DupRename dup_lval{kFirst, kSecond};
    const auto ro_dup_cp = rfl::readonly(dup_lval);
    EXPECT_EQ(ro_dup_cp.get<0>().value(), kFirst);
    EXPECT_EQ(ro_dup_cp.get<1>().value(), kSecond);
  }
  {
    const auto ro_hetero =
        rfl::readonly(HeteroDupRename{42, kSecond});
    EXPECT_EQ(ro_hetero.get<0>().value(), 42);
    EXPECT_EQ(ro_hetero.get<1>().value(), kSecond);
  }
}

// ============================================================================
// Research P1-D & P2-3: pick_view(&s), omit_view(&s), rvalue rejection, and
//                       deep-const to_readonly_view on Flatten<Inner*>
// ============================================================================

TEST(p52_r2_lane37, p1d_and_p2_3_ptr_views_and_deep_const_readonly_view) {
  SimplePair s{10, 20};
  const SimplePair cs{30, 40};
  SimplePair* sp = &s;

  const auto pv = rfl::pick_view<"a">(&s);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(pv.get<"a">())>, int*>);
  EXPECT_EQ(pv.get<"a">(), &s.a);
  EXPECT_EQ(*pv.get<"a">(), 10);

  const auto ov = rfl::omit_view<"b">(&s);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(ov.get<"a">())>, int*>);
  EXPECT_EQ(ov.get<"a">(), &s.a);
  EXPECT_EQ(*ov.get<"a">(), 10);

  const auto cpv = rfl::pick_view<"a">(&cs);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(cpv.get<"a">())>, const int*>);
  EXPECT_EQ(cpv.get<"a">(), &cs.a);

  const auto cov = rfl::omit_view<"b">(&cs);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(cov.get<"a">())>, const int*>);
  EXPECT_EQ(cov.get<"a">(), &cs.a);

  const auto dpv = rfl::pick_view<"a">(&sp);
  EXPECT_EQ(dpv.get<"a">(), &s.a);

  const auto dov = rfl::omit_view<"b">(&sp);
  EXPECT_EQ(dov.get<"a">(), &s.a);

  const auto ro_s = rfl::readonly(s);
  const auto rpv = rfl::pick_view<"a">(&ro_s);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(rpv.get<"a">())>, const int*>);
  EXPECT_EQ(*rpv.get<"a">(), 10);

  rfl::Field<"a", int> fa{55};
  const auto fpv = rfl::pick_view<"a">(&fa);
  EXPECT_EQ(fpv.get<"a">(), &fa.value_);

  // Non-pointer rvalues (mutable and const) stay deleted on pick_view/omit_view.
  static_assert(![]<class X>() {
    return requires(X&& x) { rfl::pick_view<"a">(std::move(x)); };
  }.template operator()<SimplePair>());
  static_assert(![]<class X>() {
    return requires(const X&& x) { rfl::pick_view<"a">(std::move(x)); };
  }.template operator()<SimplePair>());
  static_assert(![]<class X>() {
    return requires(X&& x) { rfl::omit_view<"b">(std::move(x)); };
  }.template operator()<SimplePair>());
  static_assert(![]<class X>() {
    return requires(const X&& x) { rfl::omit_view<"b">(std::move(x)); };
  }.template operator()<SimplePair>());

  // Research P2-3: to_readonly_view yields const pointers even through
  // non-const Flatten<FlattenInner*>.
  FlattenInner fi{7, "hello"};
  FlattenOuter fo{&fi, 99};
  const auto rov = rfl::to_readonly_view(fo);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(rov.get<"x">())>, const int*>);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(rov.get<"s">())>,
                     const std::string*>);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(rov.get<"own">())>,
                     const int*>);
  EXPECT_EQ(rov.get<"x">(), &fi.x);
  EXPECT_EQ(rov.get<"s">(), &fi.s);
  EXPECT_EQ(rov.get<"own">(), &fo.own);

  const auto rov_ptr = rfl::to_readonly_view(&fo);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(rov_ptr.get<"x">())>,
                     const int*>);
  EXPECT_EQ(rov_ptr.get<"x">(), &fi.x);

  // Lvalue pointer pick_view/omit_view and raw-pointer shallow constness.
  const SimplePair* csp = &cs;
  const auto lpv = rfl::pick_view<"a">(sp);
  const auto lov = rfl::omit_view<"b">(sp);
  const auto clpv = rfl::pick_view<"a">(csp);
  const auto clov = rfl::omit_view<"b">(csp);
  EXPECT_EQ(lpv.get<"a">(), &s.a);
  EXPECT_EQ(lov.get<"a">(), &s.a);
  EXPECT_EQ(clpv.get<"a">(), &cs.a);
  EXPECT_EQ(clov.get<"a">(), &cs.a);

  int raw_val = 42;
  RawPtrMemberRec raw_rec{&raw_val, 7};
  const auto raw_rov = rfl::to_readonly_view(raw_rec);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(raw_rov.get<"ptr">())>,
                     int* const*>);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(raw_rov.get<"val">())>,
                     const int*>);
  EXPECT_EQ(*raw_rov.get<"ptr">(), &raw_val);
  EXPECT_EQ(*raw_rov.get<"val">(), 7);
}

// ============================================================================
// SIMP-296: Unified bool_conv_guard across Omittable/Present ctors, value_or,
//           emplace/in_place, non-optional FlagRef/FlagParser, and immovable
//           Omittable::operator= removal
// ============================================================================

TEST(p52_r3_lane40, simp296_unified_bool_guard_and_immovable_assign_removal) {
  // Explicit-bool and nullptr_t construction rejected on Omittable & Present.
  static_assert(!std::is_constructible_v<rfl::Omittable<bool>,
                                         std::optional<bool>>);
  static_assert(!std::is_constructible_v<rfl::Omittable<bool>,
                                         const std::optional<bool>&>);
  static_assert(!std::is_constructible_v<rfl::Omittable<bool>, std::nullptr_t>);
  static_assert(
      !std::is_constructible_v<rfl::Present<bool>, std::optional<bool>>);
  static_assert(
      !std::is_constructible_v<rfl::Present<bool>, const std::optional<bool>&>);
  static_assert(!std::is_constructible_v<rfl::Present<bool>, std::nullptr_t>);
  static_assert(!std::is_constructible_v<rfl::Omittable<bool>, std::in_place_t,
                                         int*>);
  static_assert(!std::is_constructible_v<rfl::Omittable<bool>, std::in_place_t,
                                         std::optional<bool>>);

  // value_or & emplace reject raw pointers, nullptr_t, and explicit-bool types
  // on both lvalue and rvalue Omittable (SIMP-296, SIMP-308, SIMP-310).
  static_assert(![]<class W, class A>() {
    return requires(W w, A a) { w.value_or(a); };
  }.template operator()<rfl::Omittable<bool>, int*>());
  static_assert(![]<class W, class A>() {
    return requires(W&& w, A a) { std::move(w).value_or(a); };
  }.template operator()<rfl::Omittable<bool>, int*>());
  static_assert(![]<class W, class A>() {
    return requires(W w, A a) { w.value_or(a); };
  }.template operator()<rfl::Omittable<bool>, std::optional<bool>>());
  static_assert(![]<class W, class A>() {
    return requires(W&& w, A a) { std::move(w).value_or(a); };
  }.template operator()<rfl::Omittable<bool>, std::optional<bool>>());
  static_assert(![]<class W, class A>() {
    return requires(W w, A a) { w.value_or(a); };
  }.template operator()<rfl::Omittable<bool>, std::nullptr_t>());
  static_assert(![]<class W, class A>() {
    return requires(W&& w, A a) { std::move(w).value_or(a); };
  }.template operator()<rfl::Omittable<bool>, std::nullptr_t>());
  static_assert(![]<class W, class A>() {
    return requires(W w, A a) { w.value_or(a); };
  }.template operator()<rfl::Omittable<std::optional<bool>>, int*>());
  static_assert(![]<class W, class A>() {
    return requires(W w, A a) { w.value_or(a); };
  }.template operator()<rfl::Omittable<std::optional<bool>>,
                        std::optional<int*>>());
  static_assert(![]<class W, class A>() {
    return requires(W w, A a) { w.emplace(a); };
  }.template operator()<rfl::Omittable<bool>, int*>());
  static_assert(![]<class W, class A>() {
    return requires(W w, A a) { w.emplace(a); };
  }.template operator()<rfl::Omittable<bool>, std::optional<bool>>());

  // SIMP-308(1,2,3): std::optional<int*>, wrapped sources, nested std::in_place,
  // and operator== against optional<bool>/nullptr_t are all blocked cleanly.
  static_assert(!std::is_constructible_v<rfl::Omittable<std::optional<bool>>,
                                         std::optional<int*>>);
  static_assert(!std::is_constructible_v<rfl::Omittable<std::optional<bool>>,
                                         const std::optional<int*>&>);
  static_assert(!std::is_constructible_v<rfl::Present<std::optional<bool>>,
                                         std::optional<int*>>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<OptFlag>, std::optional<int*>>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<OmOptFlag>, std::optional<int*>>);
  static_assert(
      !std::is_constructible_v<rfl::Omittable<rfl::Description<"d", bool>>,
                               rfl::Description<"d", int*>>);
  static_assert(
      !std::is_constructible_v<rfl::Omittable<rfl::Description<"d", bool>>,
                               rfl::Description<"d", std::optional<bool>>>);
  static_assert(!std::is_constructible_v<rfl::Present<rfl::Rename<"f", bool>>,
                                         rfl::Rename<"f", int*>>);
  static_assert(
      !std::is_constructible_v<rfl::Omittable<rfl::DefaultVal<bool>>,
                               rfl::DefaultVal<int*>>);
  static_assert(
      !std::is_constructible_v<rfl::Omittable<rfl::DefaultVal<bool>>,
                               rfl::DefaultVal<std::optional<bool>>>);
  static_assert(!std::is_constructible_v<rfl::Readonly<DescBoolRec>,
                                         rfl::Description<"d", int*>>);
  static_assert(!std::is_constructible_v<rfl::Readonly<RenameBoolRec>,
                                         rfl::Rename<"f", int*>>);
  static_assert(!std::is_constructible_v<rfl::Readonly<DefaultValBoolRec>,
                                         rfl::DefaultVal<int*>>);
  static_assert(!std::is_constructible_v<rfl::Omittable<std::optional<bool>>,
                                         std::in_place_t, std::in_place_t,
                                         int*>);
  static_assert(![]<class W, class P>() {
    return requires(W& w, P p) { w.emplace(std::in_place, p); };
  }.template operator()<rfl::Omittable<std::optional<bool>>, int*>());
  static_assert(![]<class W, class O>() {
    return requires(W& w, O o) { w.emplace(std::in_place, o); };
  }.template operator()<rfl::Omittable<std::optional<bool>>,
                        std::optional<bool>>());
  static_assert(![]<class W, class O>() {
    return requires(W w, O o) { w == o; };
  }.template operator()<rfl::Omittable<bool>, std::optional<bool>>());
  static_assert(![]<class W, class N>() {
    return requires(W w, N n) { w == n; };
  }.template operator()<rfl::Omittable<bool>, std::nullptr_t>());
  static_assert(![]<class W, class O>() {
    return requires(W w, O o) { w == o; };
  }.template operator()<rfl::Present<bool>, std::optional<bool>>());
  static_assert(![]<class W, class N>() {
    return requires(W w, N n) { w == n; };
  }.template operator()<rfl::Present<bool>, std::nullptr_t>());

  // P2-3 / SIMP-318(4): Symmetric ==, !=, <, <=, >, >=, and <=> against
  // std::optional<bool> (and Omittable<optional<bool>> vs optional<int*>) are
  // all blocked in both operand orders on both Omittable and Present.
  auto check_all_cmp_blocked = []<class W, class O>() consteval {
    return !requires(W w, O o) { w == o; } && !requires(W w, O o) { o == w; } &&
           !requires(W w, O o) { w != o; } && !requires(W w, O o) { o != w; } &&
           !requires(W w, O o) { w < o; } && !requires(W w, O o) { o < w; } &&
           !requires(W w, O o) { w <= o; } && !requires(W w, O o) { o <= w; } &&
           !requires(W w, O o) { w > o; } && !requires(W w, O o) { o > w; } &&
           !requires(W w, O o) { w >= o; } && !requires(W w, O o) { o >= w; } &&
           !requires(W w, O o) { w <=> o; } && !requires(W w, O o) { o <=> w; };
  };
  static_assert(
      check_all_cmp_blocked
          .template operator()<rfl::Omittable<bool>, std::optional<bool>>());
  static_assert(
      check_all_cmp_blocked
          .template operator()<rfl::Present<bool>, std::optional<bool>>());
  static_assert(
      check_all_cmp_blocked
          .template operator()<rfl::Omittable<bool>, std::nullptr_t>());
  static_assert(
      check_all_cmp_blocked
          .template operator()<rfl::Present<bool>, std::nullptr_t>());
  static_assert(
      check_all_cmp_blocked.template operator()<rfl::Omittable<std::optional<bool>>,
                                                std::optional<int*>>());
  // Positive ordering/equality controls remain valid.
  EXPECT_TRUE(rfl::Omittable<bool>{false} < true);
  EXPECT_TRUE(true > rfl::Omittable<bool>{false});
  EXPECT_TRUE((rfl::Omittable<bool>{false} <=> rfl::Omittable<bool>{true}) < 0);
  EXPECT_TRUE(rfl::Present<bool>{false} < true);
  EXPECT_TRUE((rfl::Present<bool>{false} <=> rfl::Present<bool>{true}) < 0);
  EXPECT_TRUE(rfl::Omittable<std::optional<bool>>{std::nullopt} ==
              std::optional<bool>{});

  // Positive controls for nested in_place, valid wrapped optional<bool>, and
  // SIMP-308(4) explicit non-boolean value_or(string_view).
  rfl::Omittable<std::optional<bool>> om_inpl(std::in_place, std::in_place,
                                              false);
  ASSERT_TRUE(om_inpl.has_value());
  ASSERT_TRUE(om_inpl->has_value());
  EXPECT_FALSE(**om_inpl);
  om_inpl.emplace(std::in_place, true);
  EXPECT_TRUE(**om_inpl);

  const rfl::Description<"d", std::optional<bool>> valid_desc_opt(
      std::optional<bool>{false});
  const rfl::Omittable<rfl::Description<"d", std::optional<bool>>> om_desc_opt(
      valid_desc_opt);
  ASSERT_TRUE(om_desc_opt.has_value());
  ASSERT_TRUE(om_desc_opt->value().has_value());
  EXPECT_FALSE(*om_desc_opt->value());
  const rfl::Readonly<OmDescOptFlag> ro_desc_opt(valid_desc_opt);
  ASSERT_TRUE(ro_desc_opt.get<"enabled">().has_value());
  EXPECT_FALSE(*ro_desc_opt.get<"enabled">()->value());

  const rfl::Omittable<std::string> empty_str_om;
  EXPECT_EQ(empty_str_om.value_or(std::string_view{"fallback"}), "fallback");
  EXPECT_EQ(rfl::Omittable<std::string>{}.value_or(std::string_view{"rval"}),
            "rval");

  // Immovable non-assignable Omittable::operator= removed (prevents UAF).
  static_assert(!std::is_assignable_v<rfl::Omittable<ImmovableAlias>&, int*>);
  int seed = 7;
  rfl::Omittable<ImmovableAlias> imm(std::in_place, &seed);
  ASSERT_TRUE(imm.has_value());
  EXPECT_EQ(*imm->p, 7);
  int next = 19;
  imm.emplace(&next);
  EXPECT_EQ(*imm->p, 19);

  // Legitimate bool, optional<bool>, pointer, ExplicitBox, non-const copy,
  // FlagRef, and FlagParser constructions/value_or all work cleanly.
  rfl::Omittable<bool> om_false(false);
  rfl::Omittable<bool> om_copy(om_false);
  ASSERT_TRUE(om_copy.has_value());
  EXPECT_FALSE(*om_copy);
  EXPECT_FALSE(om_copy.value_or(true));

  rfl::Omittable<bool> om_empty;
  EXPECT_FALSE(om_empty.value_or(false));
  EXPECT_TRUE(om_empty.value_or(true));

  rfl::Present<bool> pr_false(false);
  rfl::Present<bool> pr_copy(pr_false);
  EXPECT_FALSE(pr_copy.value());

  rfl::Omittable<std::optional<bool>> om_opt_null(std::nullopt);
  ASSERT_TRUE(om_opt_null.has_value());
  EXPECT_FALSE(om_opt_null->has_value());
  EXPECT_FALSE(
      rfl::Omittable<std::optional<bool>>{}.value_or(std::nullopt).has_value());

  int x = 11;
  rfl::Omittable<int*> om_ip(&x);
  EXPECT_EQ(*om_ip, &x);
  rfl::Omittable<int*> om_inull(nullptr);
  EXPECT_EQ(*om_inull, nullptr);
  EXPECT_EQ(rfl::Omittable<int*>{}.value_or(nullptr), nullptr);

  rfl::Omittable<ExplicitBox> om_eb(ExplicitBox{5});
  EXPECT_EQ(om_eb->v, 5);
  rfl::Omittable<std::string> om_s("hi");
  EXPECT_EQ(*om_s, "hi");

  bool b = false;
  rfl::Omittable<FlagRef> om_fr(&b);
  ASSERT_TRUE(om_fr.has_value());
  EXPECT_EQ(om_fr->ptr, &b);
  rfl::Present<FlagRef> pr_fr(&b);
  EXPECT_EQ(pr_fr.value().ptr, &b);

  rfl::Omittable<FlagParser> om_fp("abc");
  ASSERT_TRUE(om_fp.has_value());
  EXPECT_EQ(om_fp->raw, "abc");
  rfl::Present<FlagParser> pr_fp("abc");
  EXPECT_EQ(pr_fp.value().raw, "abc");
}

// ============================================================================
// SIMP-295 & Research P1-1 / P1-2 / P2-1 / Astra P1-3: Readonly hardening
// ============================================================================

TEST(p52_r3_lane40, simp295_readonly_mixed_field_braced_bool_copy_only_replace) {
  // P1-1: Mixed Field + raw-ptr-to-bool and Field<Name, ptr> -> bool rejected.
  static_assert(!std::is_constructible_v<rfl::Readonly<TwoFlags>,
                                         rfl::Field<"id", int>, bool*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<TwoFlags>,
                                         rfl::Field<"id", int>, void*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<TwoOptFlags>,
                                         rfl::Field<"id", int>, bool*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<TwoValFlags>,
                                         rfl::Field<"id", int>, bool*>);
  static_assert(!std::is_constructible_v<rfl::Readonly<BoolFlag>,
                                         rfl::Field<"enabled", bool*>>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<BoolFlag>,
                               rfl::Field<"enabled", std::optional<bool>>>);
  static_assert(!std::is_constructible_v<rfl::Readonly<TwoFlags>,
                                         rfl::Field<"id", int>,
                                         rfl::Field<"enabled", bool*>>);
  static_assert(!std::is_constructible_v<rfl::Readonly<TwoFlags>, int,
                                         rfl::Field<"enabled", bool*>>);

  // Valid Field and mixed Field + value constructions keep working.
  const rfl::Readonly<TwoFlags> tf_fields(rfl::make_field<"id">(1),
                                          rfl::make_field<"enabled">(false));
  EXPECT_EQ(tf_fields.get<"id">(), 1);
  EXPECT_FALSE(tf_fields.get<"enabled">());
  const rfl::Readonly<TwoFlags> tf_mixed(rfl::make_field<"id">(2), false);
  EXPECT_EQ(tf_mixed.get<"id">(), 2);
  EXPECT_FALSE(tf_mixed.get<"enabled">());

  // SIMP-306(1): Single-field bool-leaf braced initialization compiles cleanly
  // while still blocking pointer and optional<int*> braced arguments.
  const rfl::Readonly<BoolFlag> bf_braced({false});
  EXPECT_FALSE(bf_braced.get<"enabled">());
  const rfl::Readonly<BoolFlag> bf_list{false};
  EXPECT_FALSE(bf_list.get<"enabled">());
  const rfl::Readonly<OptFlag> of_braced({std::optional<bool>{false}});
  ASSERT_TRUE(of_braced.get<"enabled">().has_value());
  EXPECT_FALSE(*of_braced.get<"enabled">());
  const rfl::Readonly<OmFlag> omf_braced({rfl::Omittable<bool>{false}});
  ASSERT_TRUE(omf_braced.get<"enabled">().has_value());
  EXPECT_FALSE(*omf_braced.get<"enabled">());
  const rfl::Readonly<PrFlag> prf_braced({rfl::Present<bool>{false}});
  EXPECT_FALSE(prf_braced.get<"enabled">().value());
  const rfl::Readonly<ValFlag> vf_braced({ValidatedBool{false}});
  EXPECT_FALSE(vf_braced.get<"enabled">().value());
  static_assert(![]<class Ro, class P>() {
    return requires(P p) { Ro({p}); };
  }.template operator()<rfl::Readonly<BoolFlag>, int*>());
  static_assert(![]<class Ro, class O>() {
    return requires(O o) { Ro({o}); };
  }.template operator()<rfl::Readonly<OptFlag>, std::optional<int*>>());

  // SIMP-306(3): Mixed Field + braced-arg & 1-field copy-initializations work
  // while rejecting mismatched Field names and forbidden bool conversions.
  const rfl::Readonly<TwoFlags> tf_mb1(rfl::make_field<"id">(11), {false});
  EXPECT_EQ(tf_mb1.get<"id">(), 11);
  EXPECT_FALSE(tf_mb1.get<"enabled">());
  const rfl::Readonly<TwoFlags> tf_mb2({12}, rfl::make_field<"enabled">(false));
  EXPECT_EQ(tf_mb2.get<"id">(), 12);
  EXPECT_FALSE(tf_mb2.get<"enabled">());
  const rfl::Readonly<TwoOptFlags> tof_mb(rfl::make_field<"id">(13),
                                          {std::nullopt});
  EXPECT_EQ(tof_mb.get<"id">(), 13);
  EXPECT_FALSE(tof_mb.get<"enabled">().has_value());
  static_assert(![]<class Ro>() {
    return requires { Ro(rfl::make_field<"wrong">(1), {false}); };
  }.template operator()<rfl::Readonly<TwoFlags>>());
  static_assert(![]<class Ro, class P>() {
    return requires(P p) { Ro(rfl::make_field<"id">(1), {p}); };
  }.template operator()<rfl::Readonly<TwoFlags>, bool*>());
  static_assert(![]<class Ro, class P>() {
    return requires(P p) { Ro({1}, rfl::make_field<"enabled">(p)); };
  }.template operator()<rfl::Readonly<TwoFlags>, bool*>());

  const rfl::Readonly<SingleStr> ci_str = "hi";
  EXPECT_EQ(ci_str.get<"s">(), "hi");
  const rfl::Readonly<OmFlag> ci_om = rfl::omitted;
  EXPECT_FALSE(ci_om.get<"enabled">().has_value());
  const rfl::Readonly<OptFlag> ci_opt = std::nullopt;
  EXPECT_FALSE(ci_opt.get<"enabled">().has_value());
  const rfl::Readonly<Msg> ci_def = rfl::default_value;
  EXPECT_TRUE(ci_def.get<"text">().empty());
  const rfl::Readonly<CopyOnlyDefaultHolder> ci_co_def = rfl::default_value;
  EXPECT_EQ(ci_co_def.get<"c">().s, "defaulted");

  // Non-vacuity proof: exact same braced requires syntax succeeds with bool.
  static_assert([]<class Ro>() {
    return requires { Ro({1, 2}, false); };
  }.template operator()<rfl::Readonly<PtFlag>>());
  static_assert([]<class Ro>() {
    return requires { Ro({}, false); };
  }.template operator()<rfl::Readonly<PtrAndFlag>>());
  static_assert([]<class Ro>() {
    return requires { Ro({std::make_unique<int>(1)}, false); };
  }.template operator()<rfl::Readonly<MoveOnlyFlag>>());

  // P1-2: Braced-init sibling + raw-ptr-to-bool rejected on all bool leaves.
  static_assert(![]<class Ro, class P>() {
    return requires(P p) { Ro({1, 2}, p); };
  }.template operator()<rfl::Readonly<PtFlag>, bool*>());
  static_assert(![]<class Ro, class P>() {
    return requires(P p) { Ro({1, 2}, p); };
  }.template operator()<rfl::Readonly<VecAndFlag>, int*>());
  static_assert(![]<class Ro, class P>() {
    return requires(P p) { Ro({1}, p); };
  }.template operator()<rfl::Readonly<TwoFlags>, int*>());
  static_assert(![]<class Ro, class P>() {
    return requires(P p) { Ro({}, p); };
  }.template operator()<rfl::Readonly<PtrAndFlag>, int*>());
  static_assert(![]<class Ro, class P>() {
    return requires(P p) { Ro({1, 2}, p); };
  }.template operator()<rfl::Readonly<PairOptFlag>, bool*>());
  static_assert(![]<class Ro, class P>() {
    return requires(P p) { Ro({1, 2}, p); };
  }.template operator()<rfl::Readonly<PairValFlag>, bool*>());
  static_assert(![]<class Ro, class P>() {
    return requires(P p) { Ro({std::make_unique<int>(1)}, p); };
  }.template operator()<rfl::Readonly<MoveOnlyFlag>, bool*>());
  static_assert(![]<class Ro, class O>() {
    return requires(O o) { Ro({1, 2}, o); };
  }.template operator()<rfl::Readonly<PtFlag>, std::optional<bool>>());

  // P1-2 valid braced-init controls.
  const rfl::Readonly<PtFlag> ptf1({1, 2}, false);
  EXPECT_EQ(ptf1.get<"pt">().x, 1);
  EXPECT_FALSE(ptf1.get<"enabled">());
  const rfl::Readonly<PtFlag> ptf2({3, 4}, {false});
  EXPECT_FALSE(ptf2.get<"enabled">());
  const rfl::Readonly<PtFlag> ptf3({5, 6}, {});
  EXPECT_FALSE(ptf3.get<"enabled">());
  const rfl::Readonly<PairOptFlag> pof1({1, 2}, {});
  EXPECT_FALSE(pof1.get<"enabled">().has_value());
  const rfl::Readonly<PairOptFlag> pof2({1, 2}, std::nullopt);
  EXPECT_FALSE(pof2.get<"enabled">().has_value());
  const rfl::Readonly<PairOptFlag> pof3({1, 2}, false);
  ASSERT_TRUE(pof3.get<"enabled">().has_value());
  EXPECT_FALSE(*pof3.get<"enabled">());
  const rfl::Readonly<PairValFlag> pvf1({1, 2}, false);
  EXPECT_FALSE(pvf1.get<"enabled">().value());
  const rfl::Readonly<MoveOnlyFlag> mof1({std::make_unique<int>(9)}, false);
  EXPECT_EQ(*mof1.get<"m">().p, 9);
  EXPECT_FALSE(mof1.get<"enabled">());
  const rfl::Readonly<PtrAndFlag> paf1({}, false);
  EXPECT_EQ(paf1.get<"ptr">(), nullptr);
  EXPECT_FALSE(paf1.get<"enabled">());
  std::vector<int> mixed_lv{1, 2};
  const rfl::Readonly<MixedVecAndPtr> mvp(mixed_lv, {});
  EXPECT_EQ(mvp.get<"v">(), (std::vector<int>{1, 2}));
  EXPECT_EQ(mvp.get<"p">(), nullptr);

  // SIMP-295(2): Single-element braced-init unambiguous (no C6 vs C9 clash).
  const rfl::Readonly<SingleStr> ss1({"hi"});
  EXPECT_EQ(ss1.get<"s">(), "hi");
  const rfl::Readonly<SingleOpt> so1({42});
  ASSERT_TRUE(so1.get<"x">().has_value());
  EXPECT_EQ(*so1.get<"x">(), 42);
  const rfl::Readonly<PairStr> ps1("hi", {"yo"});
  EXPECT_EQ(ps1.get<"a">(), "hi");
  EXPECT_EQ(ps1.get<"b">(), "yo");
  const rfl::Readonly<PairStrOpt> pso1("hi", {std::nullopt});
  EXPECT_EQ(pso1.get<"a">(), "hi");
  EXPECT_FALSE(pso1.get<"b">().has_value());

  // P2-1 / SIMP-295(3): Copy-only (deleted move) fields construct cleanly and
  // immovable-non-copyable fields report is_constructible_v == false.
  CopyOnlyVal c1("hi");
  CopyOnlyVal c2("there");
  const rfl::Readonly<CopyOnlyHolder> co1(c1);
  EXPECT_EQ(co1.get<"c">().s, "hi");
  const rfl::Readonly<CopyOnlyHolder> co2(std::as_const(c1));
  EXPECT_EQ(co2.get<"c">().s, "hi");
  const rfl::Readonly<CopyOnlyHolder> co3("direct");
  EXPECT_EQ(co3.get<"c">().s, "direct");
  const rfl::Readonly<CopyOnlyHolder> co4({"braced"});
  EXPECT_EQ(co4.get<"c">().s, "braced");
  const rfl::Readonly<CopyOnlyHolder> co5(CopyOnlyHolder{c1});
  EXPECT_EQ(co5.get<"c">().s, "hi");
  const rfl::Readonly<CopyOnlyPair> cop1(c1, c2);
  EXPECT_EQ(cop1.get<"a">().s, "hi");
  EXPECT_EQ(cop1.get<"b">().s, "there");
  const rfl::Readonly<CopyOnlyPair> cop2("left", "right");
  EXPECT_EQ(cop2.get<"a">().s, "left");
  EXPECT_EQ(cop2.get<"b">().s, "right");
  const rfl::Readonly<CopyOnlyPair> cop_mb(rfl::make_field<"a">(c1),
                                           {"braced"});
  EXPECT_EQ(cop_mb.get<"a">().s, "hi");
  EXPECT_EQ(cop_mb.get<"b">().s, "braced");

  // SIMP-306(2): Copy-only rvalue NamedTuple&& / Tuple&& and rfl::readonly(NT&&).
  using CopyOnlyNT = rfl::NamedTuple<rfl::Field<"c", CopyOnlyVal>>;
  using CopyOnlyTup = rfl::Tuple<rfl::Field<"c", CopyOnlyVal>>;
  static_assert(
      std::is_constructible_v<rfl::Readonly<CopyOnlyHolder>, CopyOnlyNT&&>);
  static_assert(
      std::is_constructible_v<rfl::Readonly<CopyOnlyHolder>, CopyOnlyTup&&>);
  const auto co_from_nt = rfl::readonly(CopyOnlyNT(c1));
  EXPECT_EQ(co_from_nt.get<"c">().s, "hi");
  const rfl::Field<"c", CopyOnlyVal> co_field(c1);
  CopyOnlyTup co_tup(co_field);
  const rfl::Readonly<CopyOnlyHolder> co_from_tup_cp(co_tup);
  EXPECT_EQ(co_from_tup_cp.get<"c">().s, "hi");
  const rfl::Readonly<CopyOnlyHolder> co_from_tup_mv(std::move(co_tup));
  EXPECT_EQ(co_from_tup_mv.get<"c">().s, "hi");

  // SIMP-306(4): Volatile sources, const-field rvalue NT, and lvalue replace
  // with ref-qualified `explicit operator bool() &&`.
  using SimpleIntNT = rfl::NamedTuple<rfl::Field<"x", int>>;
  using SimpleIntTup = rfl::Tuple<rfl::Field<"x", int>>;
  static_assert(
      !std::is_constructible_v<rfl::Readonly<SimpleIntRec>, volatile SimpleIntNT&>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<SimpleIntRec>, volatile SimpleIntTup&>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<SimpleIntRec>, volatile SimpleIntRec&>);
  using ConstRefBoolNT =
      rfl::NamedTuple<rfl::Field<"enabled", const ConstRefOnlyBool>>;
  // Rvalue ConstRefBoolNT disables the && overload (const&& is deleted) and
  // cleanly falls back to the const& overload (calling operator bool() const&).
  const rfl::Readonly<BoolFlag> ro_const_ref_bool(
      ConstRefBoolNT{ConstRefOnlyBool{}});
  EXPECT_FALSE(ro_const_ref_bool.get<"enabled">());
  using ConstRvalExplicitNT =
      rfl::NamedTuple<rfl::Field<"enabled", const ConstRvalExplicitBool>>;
  static_assert(
      !std::is_constructible_v<rfl::Readonly<BoolFlag>, ConstRvalExplicitNT&&>);

  static_assert(!std::is_constructible_v<rfl::Readonly<ImmovableHolder>, int>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<ImmovableHolder>, ImmovableHolder>);

  // SIMP-299 (Astra P1-3): Readonly(NamedTuple<Other...>) and Readonly::replace
  // enforce the same bool conversion guard.
  using OptBoolNT = rfl::NamedTuple<rfl::Field<"enabled", std::optional<bool>>>;
  using PtrBoolNT = rfl::NamedTuple<rfl::Field<"enabled", bool*>>;
  static_assert(!std::is_constructible_v<rfl::Readonly<BoolFlag>, OptBoolNT>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<BoolFlag>, const OptBoolNT&>);
  static_assert(!std::is_constructible_v<rfl::Readonly<BoolFlag>, PtrBoolNT>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<BoolFlag>, const PtrBoolNT&>);

  const rfl::Readonly<BoolFlag> ro_flag(false);
  static_assert(![]<class Ro, class P>() {
    return requires(const Ro& r, P p) {
      r.replace(rfl::make_field<"enabled">(p));
    };
  }.template operator()<rfl::Readonly<BoolFlag>, int*>());
  static_assert(![]<class Ro, class O>() {
    return requires(const Ro& r, O o) {
      r.replace(rfl::make_field<"enabled">(o));
    };
  }.template operator()<rfl::Readonly<BoolFlag>, std::optional<bool>>());
  static_assert(![]<class Ro, class P>() {
    return requires(const Ro& r, P p) {
      r.replace(rfl::make_named_tuple(rfl::make_field<"enabled">(p)));
    };
  }.template operator()<rfl::Readonly<BoolFlag>, int*>());
  static_assert(![]<class Ro, class P>() {
    return requires(const Ro& r, P p) {
      r.replace(rfl::make_tuple(rfl::make_field<"enabled">(p)));
    };
  }.template operator()<rfl::Readonly<BoolFlag>, int*>());
  static_assert(![]<class Ro, class F>() {
    return requires(const Ro& r, F& f) { r.replace(f); };
  }.template operator()<rfl::Readonly<BoolFlag>,
                        rfl::Field<"enabled", RvalExplicitBool>>());
  static_assert(![]<class Ro, class T>() {
    return requires(const Ro& r, T& t) { r.replace(t); };
  }.template operator()<rfl::Readonly<BoolFlag>,
                        rfl::Tuple<rfl::Field<"enabled", RvalExplicitBool>>>());
  static_assert(![]<class Ro, class NT>() {
    return requires(const Ro& r, NT& nt) { r.replace(nt); };
  }.template operator()<
      rfl::Readonly<BoolFlag>,
      rfl::NamedTuple<rfl::Field<"enabled", RvalExplicitBool>>>());
  static_assert(![]<class Ro, class O>() {
    return requires(const Ro& r, O o) {
      r.replace(rfl::make_field<"enabled">(o));
    };
  }.template operator()<rfl::Readonly<OptFlag>, std::optional<int*>>());

  const auto ro_flag_ok = ro_flag.replace(rfl::make_field<"enabled">(true));
  EXPECT_TRUE(ro_flag_ok.get<"enabled">());
  auto lval_id = rfl::make_field<"id">(77);
  auto lval_en = rfl::make_field<"enabled">(true);
  const auto ro_two_rep = tf_fields.replace(lval_id, lval_en);
  EXPECT_EQ(ro_two_rep.get<"id">(), 77);
  EXPECT_TRUE(ro_two_rep.get<"enabled">());
  const auto nt_proj = rfl::make_named_tuple(rfl::make_field<"enabled">(false),
                                             rfl::make_field<"extra">(99));
  const rfl::Readonly<BoolFlag> ro_from_nt(nt_proj);
  EXPECT_FALSE(ro_from_nt.get<"enabled">());
}

// ============================================================================
// SIMP-298: MoveOnlyAgg lvalue SFINAE honesty & non-reflectable aggregate guards
// ============================================================================

TEST(p52_r3_lane40, simp298_move_only_lvalue_sfinae_and_non_reflectable_aggs) {
  static_assert(
      !std::is_constructible_v<rfl::Readonly<MoveOnlyAgg>, const MoveOnlyAgg&>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<MoveOnlyAgg>, MoveOnlyAgg&>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<MoveOnlyAgg>, const MoveOnlyAgg&&>);
  static_assert(
      std::is_constructible_v<rfl::Readonly<MoveOnlyAgg>, MoveOnlyAgg&&>);
  static_assert(!std::is_copy_constructible_v<rfl::Readonly<MoveOnlyAgg>>);
  static_assert(std::is_move_constructible_v<rfl::Readonly<MoveOnlyAgg>>);
  static_assert(!std::is_constructible_v<
                rfl::Readonly<MoveOnlyAgg>,
                const rfl::NamedTuple<rfl::Field<"p", std::unique_ptr<int>>>&>);
  static_assert(!std::is_constructible_v<
                rfl::Readonly<MoveOnlyAgg>,
                const rfl::Tuple<rfl::Field<"p", std::unique_ptr<int>>>&>);

  const rfl::Readonly<MoveOnlyAgg> ro_mo(MoveOnlyAgg{std::make_unique<int>(33)});
  ASSERT_NE(ro_mo.get<"p">(), nullptr);
  EXPECT_EQ(*ro_mo.get<"p">(), 33);

  // Non-reflectable / >256-slot / inherited / reference aggregates cleanly
  // evaluate to false without hard errors inside dto_named_tuple_t<S>.
  static_assert(!std::is_constructible_v<rfl::Readonly<Msg>, BigCArray>);
  static_assert(!std::is_constructible_v<rfl::Readonly<FourIntsRec>, SmallCArray>);
  static_assert(!std::is_constructible_v<rfl::Readonly<Msg>, BigNonDefault>);
  static_assert(!std::is_constructible_v<rfl::Readonly<Msg>, RefMemberAgg>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<Msg>, ConstRefMemberAgg>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<Msg>, DefaultedConstRefAgg>);
  static_assert(!std::is_constructible_v<rfl::Readonly<Msg>, RvalRefMemberAgg>);
  static_assert(!std::is_constructible_v<rfl::Readonly<Msg>, StrRefMemberAgg>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<SimpleIntRec>, ConstRefMemberAgg>);
  static_assert(!std::is_constructible_v<rfl::Readonly<SimpleIntRec>,
                                         DefaultedConstRefAgg>);
  static_assert(!std::is_constructible_v<rfl::Readonly<TrivNonStdTarget>,
                                         TrivNonStdRefAgg>);
  static_assert(!std::is_constructible_v<rfl::Readonly<SimpleIntRec>,
                                         InheritDerived>);
  static_assert(!std::is_constructible_v<rfl::Readonly<TwoFlags>,
                                         InheritDerived>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<Msg>, rfl::internal::Array<int[300]>>);

  // Storing BigCArray, SmallCArray & inherited aggregates in std::any-backed
  // Readonly<Box> and flattening empty structs work cleanly.
  const rfl::Readonly<Box> ro_box_big(BigCArray{});
  EXPECT_NE(std::any_cast<BigCArray>(&ro_box_big.get<"value">()), nullptr);
  const rfl::Readonly<Box> ro_box_small_arr(SmallCArray{{1, 2, 3, 4}});
  ASSERT_NE(std::any_cast<SmallCArray>(&ro_box_small_arr.get<"value">()),
            nullptr);
  EXPECT_EQ(std::any_cast<SmallCArray>(ro_box_small_arr.get<"value">()).a[3], 4);
  const rfl::Readonly<OuterWithEmptyFlatten> ro_empty_flat(
      OuterWithEmptyFlatten{42, {}});
  EXPECT_EQ(ro_empty_flat.get<"x">(), 42);
  const rfl::Readonly<Box> ro_box_derived(InheritDerived{{1}, 2});
  ASSERT_NE(std::any_cast<InheritDerived>(&ro_box_derived.get<"value">()),
            nullptr);
  EXPECT_EQ(std::any_cast<InheritDerived>(ro_box_derived.get<"value">()).b, 2);
  const rfl::Readonly<Box> ro_box_empty_derived(DerivedFromEmpty{{}, 9});
  ASSERT_NE(std::any_cast<DerivedFromEmpty>(&ro_box_empty_derived.get<"value">()),
            nullptr);
  EXPECT_EQ(std::any_cast<DerivedFromEmpty>(
                ro_box_empty_derived.get<"value">())
                .x,
            9);

#if defined(REFLECT_CPP_C_ARRAYS_OR_INHERITANCE) || \
    defined(REFLECTCPP_C_ARRAYS_OR_INHERITANCE)
  // Research P2-1: valid reflectable inheritance aggregates (including
  // non-standard-layout non-default-constructible `DerivedWithConst`) work.
  static_assert(!std::is_standard_layout_v<DerivedWithConst>);
  static_assert(!std::is_default_constructible_v<DerivedWithConst>);
  const rfl::Readonly<DerivedFromEmpty> ro_dfe(DerivedFromEmpty{{}, 5});
  EXPECT_EQ(ro_dfe.get<"x">(), 5);
  const rfl::Readonly<DerivedWithConst> ro_dwc(DerivedWithConst{{}, {}, 7});
  EXPECT_EQ(ro_dwc.get<"id">(), 7);
  static_assert(!std::is_constructible_v<rfl::Readonly<SimpleIntRec>,
                                         DerivedWithRvalRef>);
#endif
}

// ============================================================================
// P5.2 R5 (Lane 51): P1-1 (AnyCtor), SIMP-316 (nested braced-init), SIMP-317
//                    (unbraced partial/ptr/explicit rejections), P2-1
//                    (BitfieldAgg), P2-2 (non-std-layout rval-ref / TwoRef /
//                    BigNonDefault260)
// ============================================================================

TEST(p52_r5_lane51, p1_1_simp316_simp317_p2_1_p2_2_readonly_repairs) {
  // Research P1-1 / SIMP-320: Zero-inheritance aggregates with forwarding-ref
  // template ctor first member unpack cleanly under default mode (and
  // single-field WrapperWithAnyCtor works in both modes). Under opt-in
  // REFLECT_CPP_C_ARRAYS_OR_INHERITANCE, core CountFieldsHelper::base_param_num
  // misclassifies multi-field forwarding-ctor/std::any leading members as bases,
  // so Readonly SFINAE-rejects them cleanly without hard compile errors.
  static_assert(!std::is_convertible_v<WrapperWithAnyCtor,
                                       rfl::Readonly<WrapperWithAnyCtor>>);

  const auto r_any2 = rfl::readonly(WrapperWithAnyCtor{AnyCtor{}});
  EXPECT_EQ(r_any2.get<"payload">().origin, 0);
  const rfl::Readonly<WrapperWithAnyCtor> r_any2_direct(
      WrapperWithAnyCtor{AnyCtor{}});
  EXPECT_EQ(r_any2_direct.get<"payload">().origin, 0);

#if !defined(REFLECT_CPP_C_ARRAYS_OR_INHERITANCE) && \
    !defined(REFLECTCPP_C_ARRAYS_OR_INHERITANCE)
  static_assert(std::is_constructible_v<rfl::Readonly<RecordWithAnyCtor>,
                                        RecordWithAnyCtor>);
  static_assert(std::is_constructible_v<rfl::Readonly<RecordWithOptAnyCtor>,
                                        RecordWithOptAnyCtor>);
  static_assert(std::is_constructible_v<rfl::Readonly<RecordWithOmAnyCtor>,
                                        RecordWithOmAnyCtor>);
  static_assert(std::is_constructible_v<rfl::Readonly<RecordWithPrAnyCtor>,
                                        RecordWithPrAnyCtor>);

  const auto r_any1 = rfl::readonly(RecordWithAnyCtor{AnyCtor{}, 7});
  EXPECT_EQ(r_any1.get<"payload">().origin, 0);
  EXPECT_EQ(r_any1.get<"id">(), 7);

  const auto r_any_opt = rfl::readonly(RecordWithOptAnyCtor{AnyCtor{}, 11});
  ASSERT_TRUE(r_any_opt.get<"payload">().has_value());
  EXPECT_EQ(r_any_opt.get<"payload">()->origin, 0);
  EXPECT_EQ(r_any_opt.get<"id">(), 11);

  const auto r_any_om =
      rfl::readonly(RecordWithOmAnyCtor{rfl::Omittable<AnyCtor>{AnyCtor{}}, 12});
  ASSERT_TRUE(r_any_om.get<"payload">().has_value());
  EXPECT_EQ(r_any_om.get<"payload">()->origin, 0);
  EXPECT_EQ(r_any_om.get<"id">(), 12);

  const auto r_any_pr =
      rfl::readonly(RecordWithPrAnyCtor{rfl::Present<AnyCtor>{AnyCtor{}}, 13});
  EXPECT_EQ(r_any_pr.get<"payload">().value().origin, 0);
  EXPECT_EQ(r_any_pr.get<"id">(), 13);

  static_assert(std::is_constructible_v<rfl::Readonly<BoxPair>, BoxPair>);
#else
  static_assert(!std::is_constructible_v<rfl::Readonly<Msg>, RecordWithAnyCtor>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<Msg>, RecordWithOptAnyCtor>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<Msg>, RecordWithOmAnyCtor>);
  static_assert(
      !std::is_constructible_v<rfl::Readonly<Msg>, RecordWithPrAnyCtor>);
  static_assert(!std::is_constructible_v<rfl::Readonly<Msg>, BoxPair>);
#endif

  // SIMP-316: Nested braced-init-lists work natively on non-bool-leaf fields.
  const rfl::Readonly<PairMap> pm1(1, {{"a", 1}, {"b", 2}});
  EXPECT_EQ(pm1.get<"id">(), 1);
  EXPECT_EQ(pm1.get<"m">().at("a"), 1);
  EXPECT_EQ(pm1.get<"m">().at("b"), 2);

  const rfl::Readonly<PairMap> pm2 = {2, {{"c", 3}}};
  EXPECT_EQ(pm2.get<"id">(), 2);
  EXPECT_EQ(pm2.get<"m">().at("c"), 3);

  const rfl::Readonly<PairMap> pm3(rfl::make_field<"id">(3), {{"d", 4}});
  EXPECT_EQ(pm3.get<"id">(), 3);
  EXPECT_EQ(pm3.get<"m">().at("d"), 4);

  const rfl::Readonly<SingleMap> sm1({{"a", 1}, {"b", 2}});
  EXPECT_EQ(sm1.get<"m">().at("a"), 1);
  EXPECT_EQ(sm1.get<"m">().at("b"), 2);

  const rfl::Readonly<SingleMap> sm2 = {{"a", 1}, {"b", 2}};
  EXPECT_EQ(sm2.get<"m">().at("a"), 1);
  EXPECT_EQ(sm2.get<"m">().at("b"), 2);

  const rfl::Readonly<PairMatrix> pmat(1, {{1, 2}, {3, 4}});
  EXPECT_EQ(pmat.get<"id">(), 1);
  ASSERT_EQ(pmat.get<"mat">().size(), 2u);
  EXPECT_EQ(pmat.get<"mat">()[1][1], 4);

  const rfl::Readonly<PairNestedAgg> pna(1, {{1, 2}, 3});
  EXPECT_EQ(pna.get<"id">(), 1);
  EXPECT_EQ(pna.get<"n">().p.x, 1);
  EXPECT_EQ(pna.get<"n">().p.y, 2);
  EXPECT_EQ(pna.get<"n">().z, 3);

  const rfl::Readonly<PairOptPt> pop(1, {{1, 2}});
  EXPECT_EQ(pop.get<"id">(), 1);
  ASSERT_TRUE(pop.get<"p">().has_value());
  EXPECT_EQ(pop.get<"p">()->x, 1);
  EXPECT_EQ(pop.get<"p">()->y, 2);

  const rfl::Readonly<PairOmVec> pomv(1, {{1, 2, 3}});
  EXPECT_EQ(pomv.get<"id">(), 1);
  ASSERT_TRUE(pomv.get<"v">().has_value());
  EXPECT_EQ(*pomv.get<"v">(), (std::vector<int>{1, 2, 3}));

  // Additional braced controls: TwoFlags, MoveOnly, CopyOnly.
  const rfl::Readonly<TwoFlags> tf_b1(1, {false});
  EXPECT_EQ(tf_b1.get<"id">(), 1);
  EXPECT_FALSE(tf_b1.get<"enabled">());
  const rfl::Readonly<TwoFlags> tf_b2{2, {true}};
  EXPECT_EQ(tf_b2.get<"id">(), 2);
  EXPECT_TRUE(tf_b2.get<"enabled">());

  const rfl::Readonly<MoveOnlyVecPair> mo_br({2}, MoveOnly(1));
  EXPECT_EQ(mo_br.get<"v">(), (std::vector<int>{2}));
  EXPECT_EQ(*mo_br.get<"m">().ptr, 1);

  const rfl::Readonly<PairMoveOnly> pmo_br(MoveOnly(1), {2});
  EXPECT_EQ(*pmo_br.get<"m">().ptr, 1);
  EXPECT_EQ(pmo_br.get<"v">(), (std::vector<int>{2}));
  static_assert(!std::is_constructible_v<rfl::Readonly<PairMoveOnly>, MoveOnly&,
                                         std::vector<int>>);

  CopyOnlyVal co_lval("left");
  const rfl::Readonly<CopyOnlyPair> co_br(co_lval, {"right"});
  EXPECT_EQ(co_br.get<"a">().s, "left");
  EXPECT_EQ(co_br.get<"b">().s, "right");

  const rfl::Readonly<PairStr> ps_br_f1(
      {"left"}, rfl::make_field<"b">(std::string("right")));
  EXPECT_EQ(ps_br_f1.get<"a">(), "left");
  EXPECT_EQ(ps_br_f1.get<"b">(), "right");
  const rfl::Readonly<PairStr> ps_br_f2(
      rfl::make_field<"a">(std::string("left2")), {"right2"});
  EXPECT_EQ(ps_br_f2.get<"a">(), "left2");
  EXPECT_EQ(ps_br_f2.get<"b">(), "right2");

  // SIMP-317: Unbraced partial aggregate init, unbraced ptr->optional<bool>
  // inside aggregates, and explicit multi-arg ctors in copy-list-init rejected.
  static_assert(!std::is_constructible_v<rfl::Readonly<OuterPt>, int, int>);
  static_assert(![]<class Ro>() {
    return requires { accept_copy_init<Ro>({1, 2}); };
  }.template operator()<rfl::Readonly<OuterPt>>());
  static_assert([]<class Ro>() {
    return requires { accept_copy_init<Ro>({{1, 2}, 3}); };
  }.template operator()<rfl::Readonly<OuterPt>>());
  static_assert(!std::is_constructible_v<rfl::Readonly<HasBigArr>, int>);
  static_assert(!std::is_constructible_v<rfl::Readonly<Holder>, int*>);
  static_assert(![]<class Ro>() {
    return requires { accept_copy_init<Ro>({{1, 2}, 3}); };
  }.template operator()<rfl::Readonly<PairExp>>());
  static_assert(![]<class Ro>() {
    return requires { Ro({1, 2}, 3); };
  }.template operator()<rfl::Readonly<PairExp>>());
  const rfl::Readonly<PairExp> pe_ok{TwoArgExplicit{1, 2}, 3};
  EXPECT_EQ(pe_ok.get<"a">().x, 1);
  EXPECT_EQ(pe_ok.get<"a">().y, 2);
  EXPECT_EQ(pe_ok.get<"b">(), 3);

  // Bit-field aggregates remain documented C++20 structured-binding boundaries
  // against unmodified bind_to_tuple.hpp (SIMP-304) and still store cleanly
  // in std::any via Box{std::any} when not probed against non-matching targets.
  const rfl::Readonly<Box> ro_box_bf(std::any{BitfieldAgg{1}});
  ASSERT_NE(std::any_cast<BitfieldAgg>(&ro_box_bf.get<"value">()), nullptr);
  EXPECT_EQ(std::any_cast<BitfieldAgg>(ro_box_bf.get<"value">()).a, 1);

  // Research P2-2 & SIMP-318(5): Non-standard-layout rvalue-reference
  // aggregates, DerivedWithRvalRef, TwoRefAgg, and BigNonDefault260 evaluate
  // cleanly to false.
  static_assert(!std::is_constructible_v<rfl::Readonly<TrivNonStdTarget>,
                                         TrivNonStdRvalRefAgg>);
  static_assert(!std::is_constructible_v<rfl::Readonly<PairNonStdInt>,
                                         MixedRvalRefAgg>);
  static_assert(!std::is_constructible_v<rfl::Readonly<SimpleIntRec>,
                                         DerivedWithRvalRef>);
  static_assert(!std::is_constructible_v<rfl::Readonly<Msg>, TwoRefAgg>);
  static_assert(!std::is_constructible_v<rfl::Readonly<Msg>, BigNonDefault260>);
}

// ============================================================================
// P5.2 R6 (Lane 52): SIMP-320 (C_ARRAYS_OR_INHERITANCE safety + P2-3),
//                    SIMP-321 (single-field braced-init & explicit il guard),
//                    SIMP-322 (arity-agnostic Field/default_value + braced),
//                    SIMP-323 (Omittable/Present<optional<T>> strict weak order)
// ============================================================================

TEST(p52_r6_lane52, simp320_324_c_arrays_single_mixed_braced_and_ordering) {
  // SIMP-320 / Research P2-3: non-const-copy empty base under C_ARRAYS_OR_INHERITANCE.
#if defined(REFLECT_CPP_C_ARRAYS_OR_INHERITANCE) || \
    defined(REFLECTCPP_C_ARRAYS_OR_INHERITANCE)
  const auto ro_ncc = rfl::readonly(DerivedNonConstCopy{{}, 1, 2});
  EXPECT_EQ(ro_ncc.get<"x">(), 1);
  EXPECT_EQ(ro_ncc.get<"y">(), 2);
#endif

  // SIMP-321: Single-field braced-init restored across aggregate, std::array,
  // std::pair, Commented, std::optional<Pt>, Omittable<vector>, and vector<any>,
  // while rejecting explicit initializer_list / multi-arg constructors.
  const rfl::Readonly<SinglePt> sp1({1, 2});
  EXPECT_EQ(sp1.get<"p">().x, 1);
  EXPECT_EQ(sp1.get<"p">().y, 2);
  const rfl::Readonly<SinglePt> sp2{{3, 4}};
  EXPECT_EQ(sp2.get<"p">().x, 3);
  EXPECT_EQ(sp2.get<"p">().y, 4);
  static_assert(![]<class Ro>() {
    return requires { accept_copy_init<Ro>({1, 2}); };
  }.template operator()<rfl::Readonly<SinglePt>>());

  const rfl::Readonly<SingleArr> sa1({10, 20, 30});
  EXPECT_EQ(sa1.get<"a">()[0], 10);
  EXPECT_EQ(sa1.get<"a">()[2], 30);
  const rfl::Readonly<SingleArr> sa2{{40, 50, 60}};
  EXPECT_EQ(sa2.get<"a">()[1], 50);

  const rfl::Readonly<SinglePair> spr1({7, "hi"});
  EXPECT_EQ(spr1.get<"p">().first, 7);
  EXPECT_EQ(spr1.get<"p">().second, "hi");
  const rfl::Readonly<SinglePair> spr2{{8, "yo"}};
  EXPECT_EQ(spr2.get<"p">().first, 8);
  EXPECT_EQ(spr2.get<"p">().second, "yo");

  const rfl::Readonly<SingleCommented> sc1({9, "note"});
  EXPECT_EQ(sc1.get<"c">().value(), 9);
  ASSERT_TRUE(sc1.get<"c">().comment().has_value());
  EXPECT_EQ(*sc1.get<"c">().comment(), "note");

  const rfl::Readonly<SingleOptPt> sop1({{5, 6}});
  ASSERT_TRUE(sop1.get<"p">().has_value());
  EXPECT_EQ(sop1.get<"p">()->x, 5);
  EXPECT_EQ(sop1.get<"p">()->y, 6);
  const rfl::Readonly<SingleOptPt> sop2({Pt{7, 8}});
  ASSERT_TRUE(sop2.get<"p">().has_value());
  EXPECT_EQ(sop2.get<"p">()->y, 8);
  const rfl::Readonly<SingleOptPt> sop3({std::nullopt});
  EXPECT_FALSE(sop3.get<"p">().has_value());

  const rfl::Readonly<SingleOmVec> somv1({{1, 2, 3}});
  ASSERT_TRUE(somv1.get<"v">().has_value());
  EXPECT_EQ(*somv1.get<"v">(), (std::vector<int>{1, 2, 3}));

  const rfl::Readonly<SingleAnyVec> sav1({std::any{1}, std::any{2}});
  ASSERT_EQ(sav1.get<"v">().size(), 2u);
  EXPECT_EQ(std::any_cast<int>(sav1.get<"v">()[0]), 1);
  EXPECT_EQ(std::any_cast<int>(sav1.get<"v">()[1]), 2);
  const rfl::Readonly<SingleAnyVec> sav2({3, 4});
  ASSERT_EQ(sav2.get<"v">().size(), 2u);
  EXPECT_EQ(std::any_cast<int>(sav2.get<"v">()[1]), 4);

  const rfl::Readonly<SingleOptStr> sos1({"hi"});
  ASSERT_TRUE(sos1.get<"s">().has_value());
  EXPECT_EQ(*sos1.get<"s">(), "hi");

  static_assert(![]<class Ro>() {
    return requires { accept_copy_init<Ro>({1, 2}); };
  }.template operator()<rfl::Readonly<SingleExplicitIl>>());
  static_assert(![]<class Ro>() {
    return requires { accept_copy_init<Ro>({{1, 2}}); };
  }.template operator()<rfl::Readonly<SingleExplicitIl>>());
  static_assert(![]<class Ro>() {
    return requires { Ro({1, 2}); };
  }.template operator()<rfl::Readonly<SingleExplicitIl>>());
  const rfl::Readonly<SingleExplicitIl> sei_ok(ExplicitIlVec{1, 2});
  EXPECT_EQ(sei_ok.get<"x">().data, (std::vector<int>{1, 2}));

  static_assert(![]<class Ro>() {
    return requires { accept_copy_init<Ro>({1, 2}); };
  }.template operator()<rfl::Readonly<SingleExplicitTwoArg>>());
  static_assert(![]<class Ro>() {
    return requires { Ro({1, 2}); };
  }.template operator()<rfl::Readonly<SingleExplicitTwoArg>>());
  const rfl::Readonly<SingleExplicitTwoArg> seta_ok(TwoArgExplicit{3, 4});
  EXPECT_EQ(seta_ok.get<"x">().x, 3);
  EXPECT_EQ(seta_ok.get<"x">().y, 4);

  // SIMP-322: Arity-agnostic mixed Field / rfl::default_value + braced-init.
  const rfl::Readonly<TripleVec> tv1(rfl::make_field<"id">(1), "ok", {1, 2});
  EXPECT_EQ(tv1.get<"id">(), 1);
  EXPECT_EQ(tv1.get<"name">(), "ok");
  EXPECT_EQ(tv1.get<"items">(), (std::vector<int>{1, 2}));

  const rfl::Readonly<TripleStrVec> tsv1(rfl::make_field<"a">(std::string("x")),
                                         "ok", {1, 2});
  EXPECT_EQ(tsv1.get<"a">(), "x");
  EXPECT_EQ(tsv1.get<"b">(), "ok");
  EXPECT_EQ(tsv1.get<"items">(), (std::vector<int>{1, 2}));

  const rfl::Readonly<TripleStrVec> tsv2(rfl::make_field<"a">(std::string("x")),
                                         rfl::default_value, {3, 4});
  EXPECT_EQ(tsv2.get<"a">(), "x");
  EXPECT_TRUE(tsv2.get<"b">().empty());
  EXPECT_EQ(tsv2.get<"items">(), (std::vector<int>{3, 4}));

  const rfl::Readonly<TripleMap> tm1(rfl::make_field<"tag">(std::string("t")),
                                     rfl::default_value, {{"k", 7}});
  EXPECT_EQ(tm1.get<"tag">(), "t");
  EXPECT_TRUE(tm1.get<"opt">().empty());
  EXPECT_EQ(tm1.get<"m">().at("k"), 7);

  const rfl::Readonly<PairVec> pv_def(rfl::default_value, {1, 2});
  EXPECT_TRUE(pv_def.get<"a">().empty());
  EXPECT_EQ(pv_def.get<"b">(), (std::vector<int>{1, 2}));

  const rfl::Readonly<PairMap> pm_def(rfl::default_value, {{"z", 9}});
  EXPECT_EQ(pm_def.get<"id">(), 0);
  EXPECT_EQ(pm_def.get<"m">().at("z"), 9);

  const rfl::Readonly<PairOptPt> pop_def(rfl::default_value, {{3, 4}});
  EXPECT_EQ(pop_def.get<"id">(), 0);
  ASSERT_TRUE(pop_def.get<"p">().has_value());
  EXPECT_EQ(pop_def.get<"p">()->x, 3);
  EXPECT_EQ(pop_def.get<"p">()->y, 4);

  const rfl::Readonly<PairOmVec> pom_def(rfl::default_value, {{5, 6}});
  EXPECT_EQ(pom_def.get<"id">(), 0);
  ASSERT_TRUE(pom_def.get<"v">().has_value());
  EXPECT_EQ(*pom_def.get<"v">(), (std::vector<int>{5, 6}));

  const rfl::Readonly<TwoFlags> tf_def(rfl::default_value, {false});
  EXPECT_EQ(tf_def.get<"id">(), 0);
  EXPECT_FALSE(tf_def.get<"enabled">());

  static_assert(![]<class Ro>() {
    return requires {
      Ro(rfl::make_field<"wrong">(std::string("x")), "ok", {1, 2});
    };
  }.template operator()<rfl::Readonly<TripleStrVec>>());

  // SIMP-323: Strict weak ordering on Omittable<std::optional<T>> and
  // Present<std::optional<T>> against std::optional<T> in both operand orders.
  {
    const rfl::Omittable<std::optional<bool>> om_null{std::nullopt};
    const rfl::Omittable<std::optional<bool>> om_false{
        std::optional<bool>{false}};
    const rfl::Omittable<std::optional<bool>> om_omit{rfl::omitted};
    const std::optional<bool> opt_null{};
    const std::optional<bool> opt_false{false};
    const std::optional<bool> opt_true{true};

    // Engaged nullopt == std::optional{} -> strict weak ordering equal.
    EXPECT_TRUE(om_null == opt_null);
    EXPECT_TRUE(opt_null == om_null);
    EXPECT_FALSE(om_null != opt_null);
    EXPECT_FALSE(opt_null != om_null);
    EXPECT_FALSE(om_null < opt_null);
    EXPECT_FALSE(opt_null < om_null);
    EXPECT_TRUE(om_null <= opt_null);
    EXPECT_TRUE(opt_null <= om_null);
    EXPECT_FALSE(om_null > opt_null);
    EXPECT_FALSE(opt_null > om_null);
    EXPECT_TRUE(om_null >= opt_null);
    EXPECT_TRUE(opt_null >= om_null);
    EXPECT_TRUE((om_null <=> opt_null) == std::strong_ordering::equal);
    EXPECT_TRUE((opt_null <=> om_null) == std::strong_ordering::equal);

    // Engaged nullopt < std::optional{false}.
    EXPECT_TRUE(om_null < opt_false);
    EXPECT_FALSE(opt_false < om_null);
    EXPECT_TRUE(om_null <= opt_false);
    EXPECT_FALSE(opt_false <= om_null);
    EXPECT_FALSE(om_null > opt_false);
    EXPECT_TRUE(opt_false > om_null);
    EXPECT_FALSE(om_null >= opt_false);
    EXPECT_TRUE(opt_false >= om_null);
    EXPECT_TRUE((om_null <=> opt_false) == std::strong_ordering::less);
    EXPECT_TRUE((opt_false <=> om_null) == std::strong_ordering::greater);

    // Engaged false < std::optional{true}.
    EXPECT_TRUE(om_false < opt_true);
    EXPECT_FALSE(opt_true < om_false);
    EXPECT_TRUE((om_false <=> opt_true) == std::strong_ordering::less);
    EXPECT_TRUE((opt_true <=> om_false) == std::strong_ordering::greater);

    // Disengaged omitted < any std::optional<bool> (including nullopt).
    EXPECT_FALSE(om_omit == opt_null);
    EXPECT_FALSE(opt_null == om_omit);
    EXPECT_TRUE(om_omit != opt_null);
    EXPECT_TRUE(opt_null != om_omit);
    EXPECT_TRUE(om_omit < opt_null);
    EXPECT_FALSE(opt_null < om_omit);
    EXPECT_TRUE(om_omit <= opt_null);
    EXPECT_FALSE(opt_null <= om_omit);
    EXPECT_FALSE(om_omit > opt_null);
    EXPECT_TRUE(opt_null > om_omit);
    EXPECT_FALSE(om_omit >= opt_null);
    EXPECT_TRUE(opt_null >= om_omit);
    EXPECT_TRUE((om_omit <=> opt_null) == std::strong_ordering::less);
    EXPECT_TRUE((opt_null <=> om_omit) == std::strong_ordering::greater);
  }
  {
    const rfl::Present<std::optional<int>> pr_null{std::nullopt};
    const rfl::Present<std::optional<int>> pr_five{std::optional<int>{5}};
    const std::optional<int> opt_null{};
    const std::optional<int> opt_five{5};

    EXPECT_TRUE(pr_null == opt_null);
    EXPECT_TRUE(opt_null == pr_null);
    EXPECT_FALSE(pr_null != opt_null);
    EXPECT_FALSE(opt_null != pr_null);
    EXPECT_FALSE(pr_null < opt_null);
    EXPECT_FALSE(opt_null < pr_null);
    EXPECT_TRUE(pr_null <= opt_null);
    EXPECT_TRUE(opt_null <= pr_null);
    EXPECT_FALSE(pr_null > opt_null);
    EXPECT_FALSE(opt_null > pr_null);
    EXPECT_TRUE(pr_null >= opt_null);
    EXPECT_TRUE(opt_null >= pr_null);
    EXPECT_TRUE((pr_null <=> opt_null) == std::strong_ordering::equal);
    EXPECT_TRUE((opt_null <=> pr_null) == std::strong_ordering::equal);

    EXPECT_TRUE(pr_null < opt_five);
    EXPECT_FALSE(opt_five < pr_null);
    EXPECT_TRUE((pr_null <=> opt_five) == std::strong_ordering::less);
    EXPECT_TRUE((opt_five <=> pr_null) == std::strong_ordering::greater);

    EXPECT_FALSE(pr_five < opt_null);
    EXPECT_TRUE(opt_null < pr_five);
    EXPECT_TRUE((pr_five <=> opt_null) == std::strong_ordering::greater);
    EXPECT_TRUE((opt_null <=> pr_five) == std::strong_ordering::less);
  }
  {
    // Unambiguous string & const char* ordering on both Omittable and Present.
    const rfl::Omittable<std::string> om_a{"a"};
    const rfl::Present<std::string> pr_a{"a"};
    const std::string str_b{"b"};
    EXPECT_TRUE(om_a < "b");
    EXPECT_TRUE("b" > om_a);
    EXPECT_TRUE((om_a <=> "b") == std::strong_ordering::less);
    EXPECT_TRUE(("b" <=> om_a) == std::strong_ordering::greater);
    EXPECT_TRUE(om_a < str_b);
    EXPECT_TRUE((om_a <=> str_b) == std::strong_ordering::less);
    EXPECT_TRUE(pr_a < "b");
    EXPECT_TRUE("b" > pr_a);
    EXPECT_TRUE((pr_a <=> "b") == std::strong_ordering::less);
    EXPECT_TRUE(("b" <=> pr_a) == std::strong_ordering::greater);
    EXPECT_TRUE(pr_a < str_b);
    EXPECT_TRUE((pr_a <=> str_b) == std::strong_ordering::less);

    // Non-ordered class instantiates cleanly without ordering operators.
    const rfl::Omittable<NonOrdVal> om_no{NonOrdVal{1}};
    const rfl::Present<NonOrdVal> pr_no{NonOrdVal{1}};
    EXPECT_TRUE(om_no == NonOrdVal{1});
    EXPECT_TRUE(pr_no == NonOrdVal{1});
    static_assert(![]<class W, class V>() {
      return requires(W a, V b) { a < b; };
    }.template operator()<rfl::Omittable<NonOrdVal>, NonOrdVal>());
    static_assert(![]<class W, class V>() {
      return requires(W a, V b) { a <=> b; };
    }.template operator()<rfl::Present<NonOrdVal>, NonOrdVal>());
    static_assert(
        !std::three_way_comparable_with<rfl::Present<NonOrdVal>, NonOrdVal>);
  }
}

// ============================================================================
// P5.2 R7 (SIMP-332 / Research P2-3): Cross-std::optional antisymmetry and
// equality/relational consistency on Omittable & Present, preserving exact-Type
// comparisons, NaN semantics, and forbidden bool conversions.
// ============================================================================

template <class A, class B>
static void expect_consistent_ordering(const A& a, const B& b) {
  const auto ab = (a <=> b);
  const auto ba = (b <=> a);
  const bool eq_ab = (a == b);
  const bool eq_ba = (b == a);
  EXPECT_EQ(eq_ab, eq_ba);
  EXPECT_EQ(a != b, !eq_ab);
  EXPECT_EQ(b != a, !eq_ba);
  EXPECT_EQ(ab == 0, ba == 0);
  EXPECT_EQ(ab < 0, ba > 0);
  EXPECT_EQ(ab > 0, ba < 0);
  EXPECT_EQ(a < b, ab < 0);
  EXPECT_EQ(b < a, ba < 0);
  EXPECT_EQ(a <= b, ab <= 0);
  EXPECT_EQ(b <= a, ba <= 0);
  EXPECT_EQ(a > b, ab > 0);
  EXPECT_EQ(b > a, ba > 0);
  EXPECT_EQ(a >= b, ab >= 0);
  EXPECT_EQ(b >= a, ba >= 0);
  if (eq_ab) {
    EXPECT_TRUE(ab == 0);
    EXPECT_FALSE(a < b);
    EXPECT_FALSE(b < a);
  }
}

TEST(p52_r7_simp332, cross_std_optional_antisymmetry_and_nan_parity) {
  // 1. Omittable<int> vs std::optional<int>
  {
    const rfl::Omittable<int> om_omit{rfl::omitted};
    const rfl::Omittable<int> om_five{5};
    const std::optional<int> opt_null{};
    const std::optional<int> opt_five{5};
    const std::optional<int> opt_ten{10};

    expect_consistent_ordering(om_omit, opt_null);
    expect_consistent_ordering(om_omit, opt_five);
    expect_consistent_ordering(om_five, opt_null);
    expect_consistent_ordering(om_five, opt_five);
    expect_consistent_ordering(om_five, opt_ten);
    EXPECT_TRUE(om_five == opt_five);
    EXPECT_TRUE(opt_five == om_five);
    EXPECT_TRUE(om_five < opt_ten);
    EXPECT_TRUE(opt_ten > om_five);
  }

  // 2. Present<std::optional<int>> & Omittable<std::optional<int>> vs
  //    std::optional<long>
  {
    const rfl::Present<std::optional<int>> pr_null{std::nullopt};
    const rfl::Present<std::optional<int>> pr_five{std::optional<int>{5}};
    const rfl::Omittable<std::optional<int>> om_null{std::nullopt};
    const rfl::Omittable<std::optional<int>> om_omit{rfl::omitted};
    const rfl::Omittable<std::optional<int>> om_five{std::optional<int>{5}};
    const std::optional<long> opt_l_null{};
    const std::optional<long> opt_l_five{5L};
    const std::optional<long> opt_l_ten{10L};

    expect_consistent_ordering(pr_null, opt_l_null);
    expect_consistent_ordering(pr_null, opt_l_five);
    expect_consistent_ordering(pr_five, opt_l_null);
    expect_consistent_ordering(pr_five, opt_l_five);
    expect_consistent_ordering(pr_five, opt_l_ten);

    expect_consistent_ordering(om_null, opt_l_null);
    expect_consistent_ordering(om_null, opt_l_five);
    expect_consistent_ordering(om_omit, opt_l_null);
    expect_consistent_ordering(om_omit, opt_l_five);
    expect_consistent_ordering(om_five, opt_l_null);
    expect_consistent_ordering(om_five, opt_l_five);
    expect_consistent_ordering(om_five, opt_l_ten);
  }

  // 3. Exact-Type comparisons preserved
  {
    const rfl::Omittable<std::optional<bool>> om_null{std::nullopt};
    const rfl::Omittable<std::optional<bool>> om_omit{rfl::omitted};
    const std::optional<bool> opt_null{};
    const std::optional<bool> opt_false{false};

    EXPECT_TRUE(om_null == opt_null);
    EXPECT_TRUE(opt_null == om_null);
    expect_consistent_ordering(om_null, opt_null);
    expect_consistent_ordering(om_null, opt_false);
    expect_consistent_ordering(om_omit, opt_null);
    EXPECT_TRUE(om_omit != opt_null);
    EXPECT_TRUE(om_omit < opt_null);
  }

  // 4. IEEE-754 NaN semantics preserved
  {
    const double qnan = std::numeric_limits<double>::quiet_NaN();
    const rfl::Omittable<std::optional<double>> om_nan{
        std::optional<double>{qnan}};
    const std::optional<double> opt_nan{qnan};
    const std::optional<double> opt_one{1.0};

    EXPECT_FALSE(om_nan == opt_nan);
    EXPECT_TRUE(om_nan != opt_nan);
    EXPECT_FALSE(opt_nan == om_nan);
    EXPECT_TRUE(opt_nan != om_nan);
    EXPECT_FALSE(om_nan < opt_one);
    EXPECT_FALSE(om_nan > opt_one);
    EXPECT_FALSE(om_nan <= opt_one);
    EXPECT_FALSE(om_nan >= opt_one);
    EXPECT_TRUE((om_nan <=> opt_nan) == std::partial_ordering::unordered);
    EXPECT_TRUE((opt_nan <=> om_nan) == std::partial_ordering::unordered);
  }

  // 5. Forbidden bool conversions remain blocked in both orders
  static_assert(![]<class A, class B>() {
    return requires(A a, B b) { a <=> b; };
  }.template operator()<rfl::Omittable<bool>, std::optional<bool>>());
  static_assert(![]<class A, class B>() {
    return requires(A a, B b) { b <=> a; };
  }.template operator()<rfl::Omittable<bool>, std::optional<bool>>());
  static_assert(![]<class A, class B>() {
    return requires(A a, B b) { a <=> b; };
  }.template operator()<rfl::Present<bool>, std::optional<bool>>());
  static_assert(![]<class A, class B>() {
    return requires(A a, B b) { b <=> a; };
  }.template operator()<rfl::Present<bool>, std::optional<bool>>());
  static_assert(![]<class A, class B>() {
    return requires(A a, B b) { a <=> b; };
  }.template operator()<rfl::Omittable<std::optional<bool>>,
                        std::optional<int*>>());
}

}  // namespace test_p52_r2_conv_readonly_views
