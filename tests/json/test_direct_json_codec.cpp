#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/AllowRawPtrs.hpp>
#include <rfl/DefaultIfMissing.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/Deprecated.hpp>
#include <rfl/Description.hpp>
#include <rfl/DurationsAsCount.hpp>
#include <rfl/FailFast.hpp>
#include <rfl/Generic.hpp>
#include <rfl/IntegerBounds.hpp>
#include <rfl/Literal.hpp>
#include <rfl/NoExtraFields.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Positional.hpp>
#include <rfl/Rename.hpp>
#include <rfl/Result.hpp>
#include <rfl/Short.hpp>
#include <rfl/Skip.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/Tuple.hpp>
#include <rfl/UnderlyingEnums.hpp>
#include <rfl/Variant.hpp>
#include <rfl/VariantsAsOneOf.hpp>
#include <rfl/json.hpp>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "test_json_dom.hpp"

namespace test_direct_json_codec {

// Compare with the tree reader and writer using strict JSON flags.
using test_json_dom::read_via_dom;

template <class... Ps, class T>
static std::string write_via_dom(const T& _obj) {
  auto w = rfl::json::Writer();
  rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                       std::remove_cvref_t<T>, rfl::Processors<Ps...>>::
      write(w, _obj, typename rfl::parsing::Parent<rfl::json::Writer>::Root{});
  return rfl::json::internal::write_doc_to_string(w.doc(), 0);
}

// ===========================================================================
// Shared fixtures
// ===========================================================================

struct NonEmptyOptDefaults {
  int a = 0;
  std::optional<int> b = 99;
  std::unique_ptr<int> c = std::make_unique<int>(77);
  std::shared_ptr<std::string> d = std::make_shared<std::string>("hello");
  rfl::Rename<"renamed_opt", std::optional<int>> e = std::optional<int>(55);
};

struct NonEmptyOptWithDefaultVal {
  int a = 0;
  std::optional<int> b = 99;
  std::unique_ptr<int> c = std::make_unique<int>(77);
  std::shared_ptr<std::string> d = std::make_shared<std::string>("hello");
  rfl::DefaultVal<std::optional<int>> kept = std::optional<int>(123);
};

static int throwing_default() { throw std::runtime_error("should not run!"); }
struct ThrowingDefaultStruct {
  int x = throwing_default();
  std::string y;
};

struct MapVal {
  int a = 0;
  std::optional<int> b;
};

struct CasedAltA {
  rfl::Literal<"alt_a"> myTag;
  int first_value = 0;
};
struct CasedAltB {
  using Tag = rfl::Literal<"alt_b">;
  int second_value = 0;
  rfl::ExtraFields<rfl::Generic> extra;
};
using CasedTU = rfl::TaggedUnion<"myTag", CasedAltA, CasedAltB>;

struct TuCircle {
  double my_radius = 0.0;
};
struct TuSquare {
  double side_len = 0.0;
};
using TuShape = rfl::TaggedUnion<"shape_type", TuCircle, TuSquare>;

struct TuEmptyAlt {};
struct TuValAlt {
  int v = 0;
};
using TuWithEmpty = rfl::TaggedUnion<"type", TuEmptyAlt, TuValAlt>;

struct WrappedSkip {
  rfl::Rename<"hidden", rfl::SkipSerialization<int>> x{42};
  int visible = 1;
};
struct DefaultValSkipHost {
  int a = 1;
  rfl::DefaultVal<rfl::Skip<int>> dvs = 7;
  rfl::Skip<rfl::DefaultVal<int>> sdv = 8;
};
struct SkipWithDefault {
  int a = 0;
  rfl::Skip<int> s = 42;
};

struct InnerConst {
  const int c = 5;
  int m = 6;
};
struct OuterWithConst {
  const InnerConst inner;
  int top = 7;
};
struct OuterWithDefaultValAndNestedConst {
  rfl::DefaultVal<int> d = 10;
  const InnerConst inner;
};
struct OuterNestedConstNoDefault {
  InnerConst inner;
  int top = 7;
};

struct EmptyAgg {};
struct NonEmptyB {
  int x = 0;
};
struct NestedEmptyAgg {
  int a = 0;
  EmptyAgg empty;
};

struct InnerDef {
  int a = 1;
  std::optional<int> b = 2;
};
struct OuterDefIfMissing {
  InnerDef inner{10, 20};
};

static rfl::ExtraFields<int> make_extra_kv(const char* _k, const int _v) {
  rfl::ExtraFields<int> e;
  e[_k] = _v;
  return e;
}
struct InnerExtra {
  int a = 1;
  rfl::ExtraFields<int> extra;
};
struct OuterExtra {
  InnerExtra in = {1, make_extra_kv("stale", 7)};
};
struct InnerDefaultExtra {
  int a = 1;
  rfl::ExtraFields<int> extra = make_extra_kv("from_inner_def", 7);
};
struct OuterDefaultExtra {
  InnerDefaultExtra in = {10, make_extra_kv("from_outer_override", 99)};
};

struct ReentrantBlob {
  std::string inner_payload;
};
struct OuterReentrant {
  std::string prefix;
  ReentrantBlob blob;
  std::string suffix;
};

struct MultiReq {
  int f1;
  std::string f2 = "default_literal";
  int f3;
  std::string f4;
};

struct StructX {
  int x = 0;
};

struct PositiveInt {
  int v = 0;
};
enum class CheckedColor { Red = 1, Blue = 2 };
struct CheckedFromRefl {
  using ReflectionType = int;
  int v;
  int reflection() const { return v; }
  static CheckedFromRefl from_reflection(const int _x) {
    if (_x < 0) throw std::runtime_error("negative not allowed");
    return CheckedFromRefl{_x};
  }
};
struct HolderA1 {
  PositiveInt p;
  CheckedColor c;
  CheckedFromRefl f;
};

struct RecExprBoxed {
  using ReflectionType = std::variant<int, rfl::Box<RecExprBoxed>>;
  ReflectionType value;
  const ReflectionType& reflection() const { return value; }
};
struct RecReflBoxed {
  int val = 0;
};
struct HolderA2 {
  std::variant<int, rfl::Box<RecExprBoxed>> expr{0};
  RecReflBoxed boxed;
};

struct RecAst;
struct RecLeaf {
  rfl::Literal<"Leaf"> nodeType{};
  std::string name;
};
struct RecCall {
  rfl::Literal<"Call"> nodeType{};
  std::vector<RecAst> args;
};
struct RecAst {
  using ReflectionType = rfl::TaggedUnion<"nodeType", RecLeaf, RecCall>;
  ReflectionType value;
  const ReflectionType& reflection() const { return value; }
};

struct FlatSub {
  int x = 0;
  std::string s;
};
struct PtrToFlatten {
  rfl::Flatten<FlatSub>* ptr = nullptr;
  int y = 0;
};
struct FlattenOfPtr {
  rfl::Flatten<FlatSub*> flat;
  int y = 0;
};
struct RawPtrNullableHost {
  std::optional<int>* p_opt = nullptr;
  std::shared_ptr<int>* p_shr = nullptr;
  std::unique_ptr<int>* p_unq = nullptr;
};
struct WithRawPtr {
  int* ptr = nullptr;
  int bad = 0;
};

struct AtomicStruct {
  std::atomic<int> count{0};
  std::string label;
};
struct AtomicHolder {
  std::unique_ptr<std::atomic<int>> u;
  std::shared_ptr<AtomicStruct> s;
  rfl::Box<std::atomic<int>> b;
  rfl::Ref<std::atomic<int>> r;
};
struct AtomicVecHolder {
  std::vector<std::unique_ptr<std::atomic<int>>> us;
  std::vector<std::shared_ptr<AtomicStruct>> ss;
  std::vector<rfl::Box<std::atomic<int>>> bs;
  std::vector<rfl::Ref<std::atomic<int>>> rs;
};
struct WithConst {
  const int id;
  std::string name;
};
struct VarConstHolder {
  std::variant<int, WithConst> sv{0};
  rfl::Variant<int, WithConst> rv{0};
};
struct WithVolatile {
  volatile int x;
  int y;
};
struct WithVolatilePtr {
  volatile int* ptr = nullptr;
  int y = 0;
};

struct FromConstCharRefl {
  std::string val;
};
struct MemberConstCharRefl {
  using ReflectionType = std::string;
  std::string val;
  MemberConstCharRefl() = default;
  explicit MemberConstCharRefl(std::string _v) : val(std::move(_v)) {}
  const char* reflection() const { return val.c_str(); }
};
struct OuterConstCharRefl {
  FromConstCharRefl a;
  MemberConstCharRefl b;
  std::vector<FromConstCharRefl> list;
};

enum class BoolEnum : bool { Off = false, On = true };
struct StructWithBoolEnum {
  BoolEnum flag = BoolEnum::Off;
  int count = 0;
};
struct FallbackTypeField {
  std::string type;
};

struct NestedOptWithDefault {
  int a = 1;
  std::optional<int> opt = 77;
};
struct OuterNestedDefA {
  NestedOptWithDefault inner;
  int tag_a = 0;
};
struct OuterNestedDefB {
  std::string name;
};
struct BailOnSecondDefault {
  static inline int count = 0;
  using ReflectionType = int;
  int v = 77;
  BailOnSecondDefault() {
    if (++count == 2) throw std::runtime_error("bail_nested_default");
  }
  explicit BailOnSecondDefault(int _v) : v(_v) {}
  const int& reflection() const { return v; }
};
struct NestedBailDefault {
  int a = 1;
  BailOnSecondDefault opt;
};
struct OuterBailOnNestedRestore {
  NestedBailDefault inner;
  int tag_a = 0;
};

struct CustomOptionalInt {
  using ReflectionType = std::optional<int>;
  std::optional<int> v;
  CustomOptionalInt() = default;
  explicit CustomOptionalInt(std::optional<int> _v) : v(_v) {}
  const ReflectionType& reflection() const { return v; }
};
struct InnerWithSkipAndCustomOpt {
  int a = 1;
  rfl::Skip<int> skipped = 99;
  CustomOptionalInt copt{99};
};
struct OuterDefaultValHoldingInner {
  rfl::DefaultVal<int> d = 10;
  InnerWithSkipAndCustomOpt inner{1, 99, CustomOptionalInt{99}};
};

struct ThrowOnDefault {
  int x = 0;
  ThrowOnDefault() { throw std::runtime_error("boom_default"); }
  explicit ThrowOnDefault(int _x) noexcept : x(_x) {}
};
struct RootWithThrowingSkip {
  int req = 0;
  rfl::Skip<ThrowOnDefault> sk{ThrowOnDefault(5)};
};

struct LeadUnderscore {
  int _foo = 1;
  int __bar_baz = 2;
  int normal_name = 3;
};
static int g_ctor_count = 0;
static int bump_ctor() noexcept {
  ++g_ctor_count;
  return 1;
}
struct CountedRoot {
  int a = bump_ctor();
  std::string s;
};
struct DescRenameStruct {
  rfl::Description<"desc_a", int> a = 0;
  rfl::Rename<"renamed_b", std::string> b;
  rfl::Deprecated<"old", "desc", std::optional<double>> c;
  rfl::Short<"d", int> d = 0;
  rfl::Positional<int> e = 0;
  rfl::DefaultVal<int> f = 42;
};
struct WithVariantAndGeneric {
  rfl::Variant<int, std::string> v;
  rfl::Generic g;
};
struct ConstPtrs {
  std::shared_ptr<const int> sp;
  std::unique_ptr<const std::string> up;
  std::optional<const int> op;
  rfl::Box<const int> bx = rfl::Box<const int>::make(0);
  rfl::Ref<const std::string> rf = rfl::Ref<const std::string>::make("");
};
struct SimpleTwo {
  std::string first_name;
  int age = 0;
};
struct CustomReflType {
  int v = 0;
};
struct ThrowingWriteRefl {
  int v = 0;
};
struct ThrowingReadRefl {
  int v = 0;
};

// Non-aggregate custom-parser class (upstream test_custom_class3 pattern) &
// custom processor / shared_ptr / Ref direct-path fixtures.
class NonAggCustomLeaf {
 public:
  explicit NonAggCustomLeaf(std::string _p) : payload_(std::move(_p)) {}
  const std::string& payload() const { return payload_; }

 private:
  std::string payload_;
};
static_assert(!std::is_aggregate_v<NonAggCustomLeaf>);

struct OuterWithNonAggCustom {
  int id = 0;
  NonAggCustomLeaf custom{""};
  std::string tail;
};
struct AltNonAggCustom {
  NonAggCustomLeaf custom{""};
};
struct AltPlain {
  int x = 0;
};
using TuWithNonAggCustom = rfl::TaggedUnion<"kind", AltNonAggCustom, AltPlain>;

struct PlainForInjectProc {
  int x = 0;
};
struct InjectDocFieldProc {
  template <class StructType>
  static auto process(auto&& _nt) {
    const auto& x_ref = rfl::get<"x">(_nt);
    if constexpr (std::is_pointer_v<std::remove_cvref_t<decltype(x_ref)>>) {
      static const NonAggCustomLeaf kLeaf{"from_proc"};
      return rfl::make_named_tuple(
          rfl::Field<"x", const int*>(x_ref),
          rfl::Field<"injected", const NonAggCustomLeaf*>(&kLeaf));
    } else {
      return rfl::make_named_tuple(rfl::Field<"x", int>(x_ref),
                                   rfl::Field<"injected", NonAggCustomLeaf>(
                                       NonAggCustomLeaf{"from_proc"}));
    }
  }
};

struct SharedPtrDirectHost {
  int id = 0;
  std::shared_ptr<int> sp;
};
struct RefDirectHost {
  int id = 0;
  rfl::Ref<std::string> label = rfl::make_ref<std::string>("");
};

enum class WriteOnlyReflEnum { Alpha, Beta };
struct StructWithWriteOnlyEnum {
  WriteOnlyReflEnum e = WriteOnlyReflEnum::Alpha;
};
enum class WriteOnlyReflEnumNoReflType { First, Second };
struct StructWithWriteOnlyEnumNoReflType {
  WriteOnlyReflEnumNoReflType e = WriteOnlyReflEnumNoReflType::First;
};

template <class T>
struct TagAlloc {
  using value_type = T;
  TagAlloc() noexcept = default;
  template <class U>
  TagAlloc(const TagAlloc<U>&) noexcept {}
  T* allocate(std::size_t _n) { return std::allocator<T>{}.allocate(_n); }
  void deallocate(T* _p, std::size_t _n) noexcept {
    std::allocator<T>{}.deallocate(_p, _n);
  }
  template <class U>
  bool operator==(const TagAlloc<U>&) const noexcept {
    return true;
  }
};
using ReflectedCustomVec = std::vector<int, TagAlloc<int>>;
struct OptTag {
  int v = 0;
};
struct TupTag {
  int v = 0;
};
struct VarTag {
  int v = 0;
};
using ReflectedTup = std::tuple<TupTag, int>;
using ReflectedVar = std::variant<VarTag, int>;
struct OuterReflectedStdTypes {
  ReflectedCustomVec vec;
  std::optional<OptTag> opt;
  ReflectedTup tup;
  ReflectedVar var;
};

// Waves 2-3 & NEW-1 regression fixture types.
struct IncompleteImFont;
struct ImGuiSkipCfg {
  std::string name;
  rfl::Skip<IncompleteImFont*> font = nullptr;
  rfl::Skip<std::shared_ptr<IncompleteImFont>> sp{};
  rfl::Skip<std::unordered_map<int, IncompleteImFont*>> cache{};
};

struct EmptyLeaf {};
struct NuaHolder {
#if __has_cpp_attribute(msvc::no_unique_address)
  [[msvc::no_unique_address]] EmptyLeaf e;
#else
  [[no_unique_address]] EmptyLeaf e;
#endif
};

struct EmptyDiscA {
  int x = 0;
  rfl::ExtraFields<int> extra;
};
struct EmptyDiscB {
  std::string y;
};
using EmptyDiscTU = rfl::TaggedUnion<"", EmptyDiscA, EmptyDiscB>;

struct SeededExtra {
  int x = 0;
  rfl::ExtraFields<int> extra = [] {
    rfl::ExtraFields<int> e;
    e["seed"] = 99;
    return e;
  }();
};

struct InnerWithExtra {
  int a = 0;
  rfl::ExtraFields<int> extra;
};
struct OuterWrappedExtra {
  rfl::DefaultVal<InnerWithExtra> def_inner;
  rfl::Rename<"ren_inner", InnerWithExtra> ren_inner;
  std::optional<InnerWithExtra> opt_inner;
};

using ReflectedLit = rfl::Literal<"harden_alpha", "harden_beta">;
struct ReflectedLitWrap {
  ReflectedLit lit;
};

// DoS, stateful allocator, move-observed, depth, width & large-write fixtures
struct BigNonTrivial {
  const std::string tag;
  std::array<int, 1024> pad{};
};
struct MoveObservedStr {
  static inline int moves = 0;
  std::string s;
  MoveObservedStr() = default;
  explicit MoveObservedStr(std::string _s) : s(std::move(_s)) {}
  MoveObservedStr(const MoveObservedStr&) = default;
  MoveObservedStr(MoveObservedStr&& _o) noexcept(false) : s(std::move(_o.s)) {
    ++moves;
  }
  MoveObservedStr& operator=(const MoveObservedStr&) = default;
  MoveObservedStr& operator=(MoveObservedStr&& _o) noexcept(false) {
    s = std::move(_o.s);
    ++moves;
    return *this;
  }
};
template <class T>
struct ThrowingDefaultAlloc {
  using value_type = T;
  int tag = 7;
  ThrowingDefaultAlloc() noexcept(false) : tag(7) {}
  template <class U>
  ThrowingDefaultAlloc(const ThrowingDefaultAlloc<U>& _o) noexcept
      : tag(_o.tag) {}
  T* allocate(std::size_t _n) { return std::allocator<T>{}.allocate(_n); }
  void deallocate(T* _p, std::size_t _n) noexcept {
    std::allocator<T>{}.deallocate(_p, _n);
  }
  template <class U>
  bool operator==(const ThrowingDefaultAlloc<U>& _o) const noexcept {
    return tag == _o.tag;
  }
};
using StatefulAllocMap =
    std::map<std::string, int, std::less<std::string>,
             ThrowingDefaultAlloc<std::pair<const std::string, int>>>;
using StatefulAllocSet =
    std::set<int, std::less<int>, ThrowingDefaultAlloc<int>>;
using StatefulAllocDeque = std::deque<int, ThrowingDefaultAlloc<int>>;
struct StructWithDequeAndStatefulContainers {
  std::deque<int> dq;
  StatefulAllocMap sm;
  StatefulAllocSet ss;
};

// Non-nothrow-move map element for Finding 1.6 depth-cap DoS check.
struct ThrowingMoveHash {
  ThrowingMoveHash() noexcept = default;
  ThrowingMoveHash(const ThrowingMoveHash&) noexcept = default;
  ThrowingMoveHash(ThrowingMoveHash&&) noexcept(false) {}
  std::size_t operator()(const std::string& _s) const noexcept {
    return std::hash<std::string>{}(_s);
  }
};
using ThrowingMoveUMap = std::unordered_map<std::string, int, ThrowingMoveHash>;

struct DepthNode {
  int level = 0;
  std::unique_ptr<DepthNode> next;
};
struct ReentrantLargeWrite {
  std::string s;
};
struct LargeDirectWriteObj {
  std::vector<std::string> items;
  double num = 1.5;
};
struct FlatBigStr {
  std::string a;
  std::string b;
};

#define RFL_C_F10(p) \
  int f##p##0 = 0;   \
  int f##p##1 = 0;   \
  int f##p##2 = 0;   \
  int f##p##3 = 0;   \
  int f##p##4 = 0;   \
  int f##p##5 = 0;   \
  int f##p##6 = 0;   \
  int f##p##7 = 0;   \
  int f##p##8 = 0;   \
  int f##p##9 = 0

struct Width18 {
  RFL_C_F10(0);
  int f10 = 0;
  int f11 = 0;
  int f12 = 0;
  int f13 = 0;
  int f14 = 0;
  int f15 = 0;
  int f16 = 0;
  int f17 = 0;
};
struct Width19 {
  RFL_C_F10(0);
  int f10 = 0;
  int f11 = 0;
  int f12 = 0;
  int f13 = 0;
  int f14 = 0;
  int f15 = 0;
  int f16 = 0;
  int f17 = 0;
  int f18 = 0;
};
struct Width64 {
  RFL_C_F10(0);
  RFL_C_F10(1);
  RFL_C_F10(2);
  RFL_C_F10(3);
  RFL_C_F10(4);
  RFL_C_F10(5);
  int f60 = 0;
  int f61 = 0;
  int f62 = 0;
  int f63 = 0;
};
struct Width65 {
  RFL_C_F10(0);
  RFL_C_F10(1);
  RFL_C_F10(2);
  RFL_C_F10(3);
  RFL_C_F10(4);
  RFL_C_F10(5);
  int f60 = 0;
  int f61 = 0;
  int f62 = 0;
  int f63 = 0;
  int f64 = 0;
};
struct Wide76 {
  RFL_C_F10(0);
  RFL_C_F10(1);
  RFL_C_F10(2);
  RFL_C_F10(3);
  RFL_C_F10(4);
  RFL_C_F10(5);
  RFL_C_F10(6);
  int f70 = 42;
  std::optional<int> opt71 = 777;
  std::optional<std::string> opt72 = "stale";
  int f73 = 0;
  int f74 = 0;
  int f75 = 99;
};
struct Width128 {
  RFL_C_F10(0);
  RFL_C_F10(1);
  RFL_C_F10(2);
  RFL_C_F10(3);
  RFL_C_F10(4);
  RFL_C_F10(5);
  RFL_C_F10(6);
  RFL_C_F10(7);
  RFL_C_F10(8);
  RFL_C_F10(9);
  RFL_C_F10(10);
  RFL_C_F10(11);
  int f120 = 0;
  int f121 = 0;
  int f122 = 0;
  int f123 = 0;
  int f124 = 0;
  int f125 = 0;
  int f126 = 0;
  int f127 = 0;
};
struct Width129 {
  RFL_C_F10(0);
  RFL_C_F10(1);
  RFL_C_F10(2);
  RFL_C_F10(3);
  RFL_C_F10(4);
  RFL_C_F10(5);
  RFL_C_F10(6);
  RFL_C_F10(7);
  RFL_C_F10(8);
  RFL_C_F10(9);
  RFL_C_F10(10);
  RFL_C_F10(11);
  int f120 = 0;
  int f121 = 0;
  int f122 = 0;
  int f123 = 0;
  int f124 = 0;
  int f125 = 0;
  int f126 = 0;
  int f127 = 0;
  int f128 = 0;
};
#undef RFL_C_F10

struct CandJCountingPort {
  int value = 0;
};
inline int g_cand_j_port_calls = 0;

struct CandJCountingPortQuery {
  CandJCountingPort port;
};

struct CandJShortThree {
  int a;
  std::string label;
  std::optional<int> opt;
};

struct CandJPlanFour {
  int k1;
  std::string k2;
  bool k3;
  std::optional<double> k4;
};

struct CandJPlanHash {
  int f0;
  int f1;
  int f2;
  int f3;
  int f4;
  int f5;
  int f6;
  int f7;
  std::string long_field_name_exceeding_16_bytes;
  std::optional<int> tail;
};

struct CandJBMinZeroEven : rfl::Minimum<0> {
  template <class T>
  static rfl::Result<T> validate(const T _v) {
    if (_v < 0 || (_v % 2) != 0) {
      return rfl::error("Must be nonnegative even");
    }
    return _v;
  }
};

struct CandJBNonEmptyNoSpace : rfl::Size<rfl::Minimum<1>> {
  static rfl::Result<std::string> validate(std::string _s) {
    if (_s.empty() || _s.find(' ') != std::string::npos) {
      return rfl::error("Must be non-empty without spaces");
    }
    return _s;
  }
};

struct CandJBValidatorsInPlace {
  rfl::Validator<std::int64_t, rfl::Minimum<0>> count;
  std::optional<rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>> name;
  std::optional<rfl::Validator<std::int64_t, rfl::Minimum<0>>> opt_count;
  rfl::Omittable<rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>> tag;
  rfl::Validator<std::int64_t, rfl::Minimum<0>, rfl::Maximum<10>> bounded;
};

struct CandJBValidatorsNonInPlace {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> req_name;
  std::optional<rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>>
      opt_name;
  rfl::Validator<std::int64_t, rfl::Minimum<0>> req_nonneg;
  std::optional<rfl::Validator<std::int64_t, rfl::Minimum<0>>> opt_nonneg;
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1UL>>> ul_name;
  rfl::Validator<std::int64_t, rfl::Minimum<0LL>> ll_nonneg;
};

struct CandJBDerivedValidators {
  rfl::Validator<std::int64_t, CandJBMinZeroEven> even_id;
  std::optional<rfl::Validator<std::string, CandJBNonEmptyNoSpace>> slug;
  int a = 0;
  int b = 0;
};

enum class CandKBounds { NONE = 0, STRETCH = 1, SCALE_INNER = 2 };
enum class CandKBlend : std::uint8_t { NORMAL = 0, ADDITIVE = 1, SUBTRACT = 2 };

struct CandKTransform {
  float sourceWidth = 0.0f;
  float sourceHeight = 0.0f;
  float width = 0.0f;
  float height = 0.0f;
  float positionX = 0.0f;
  float positionY = 0.0f;
  float rotation = 0.0f;
  float scaleX = 1.0f;
  float scaleY = 1.0f;
  float boundsWidth = 0.0f;
  float boundsHeight = 0.0f;
  std::uint32_t alignment = 0U;
  CandKBounds boundsType = CandKBounds::NONE;
  int cropLeft = 0;
  bool cropToBounds = false;
};

struct CandKSceneItemEntry {
  int sceneItemId = 0;
  std::string sourceName;
  CandKBlend blendMode = CandKBlend::NORMAL;
  std::optional<CandKBounds> optBounds;
  CandKTransform transform{};
  bool enabled = true;
};

struct CandKDiagGenericAndBytes {
  rfl::Bytestring blob;
  rfl::Generic payload;
  int seq = 0;
};

struct CandLSceneItemEntry {
  std::int64_t sceneItemId = 0;
  std::size_t sceneItemIndex = 0;
  bool sceneItemEnabled = true;
  CandKTransform sceneItemTransform{};
  CandKBlend sceneItemBlendMode = CandKBlend::NORMAL;
  std::string sourceName;
  rfl::Present<std::optional<std::string>> inputKind;
  rfl::Present<std::optional<bool>> isGroup;
};

using CandLSceneItemBasic =
    rfl::Pick<CandLSceneItemEntry, "sceneItemId", "sceneItemIndex">;

struct CandLSourceFilterEntry {
  bool filterEnabled = true;
  std::size_t filterIndex = 0;
  std::string filterKind;
  std::string filterName;
  rfl::json::Raw filterSettings = rfl::json::Raw::from_trusted_string("{}");
  std::string trailingNotes;
};

using CandLSourceFilterDetail =
    rfl::Omit<CandLSourceFilterEntry, "filterName">;

struct CandLStatsCore {
  double cpuUsage = 0.0;
  double memoryUsage = 0.0;
  double activeFps = 60.0;
  std::uint32_t renderSkippedFrames = 0;
  std::uint32_t renderTotalFrames = 100;
};

struct CandLStatsSession {
  rfl::Present<std::optional<std::uint64_t>> incomingMessages;
  rfl::Present<std::optional<std::uint64_t>> outgoingMessages;
};

using CandLStatsResponse = rfl::Extend<CandLStatsCore, CandLStatsSession>;

struct CandLOmittableRawDto {
  rfl::Omittable<int> code;
  rfl::Omittable<std::string> label;
  rfl::Omittable<rfl::json::Raw> payload;
  rfl::Present<std::optional<rfl::json::Raw>> alwaysRaw;
  std::optional<rfl::json::Raw> optRaw;
};

struct CandLThreeStateOmittable {
  rfl::Omittable<std::optional<int>> tri;
};

struct CandLSnakeInner {
  int inner_val = 7;
};

using CandLOutlinedNT =
    rfl::NamedTuple<rfl::Field<"snake_key", CandLSnakeInner>,
                    rfl::Field<"nums", std::vector<int>>,
                    rfl::Field<"opt", std::optional<std::string>>,
                    rfl::Field<"skipped", rfl::Skip<int>>>;

static_assert(
    rfl::json::internal::direct_max_serialized_bytes<
        CandLSceneItemBasic, rfl::Processors<>>() > 0U);
static_assert(
    rfl::json::internal::direct_struct_flat_str_fixed_v<
        CandLSceneItemEntry, rfl::Processors<>>() > 0U);
static_assert(
    rfl::json::internal::direct_struct_flat_str_fixed_v<
        CandLSourceFilterEntry, rfl::Processors<>>() > 0U);
static_assert(
    rfl::json::internal::direct_struct_flat_str_fixed_v<
        CandLSourceFilterDetail, rfl::Processors<>>() > 0U);
static_assert(
    rfl::json::internal::direct_struct_flat_str_fixed_v<
        CandLStatsResponse, rfl::Processors<>>() > 0U);
static_assert(
    rfl::json::internal::direct_struct_flat_str_fixed_v<
        CandLOmittableRawDto, rfl::Processors<>>() > 0U);
static_assert(
    rfl::json::internal::direct_struct_flat_str_fixed_v<
        CandLThreeStateOmittable, rfl::Processors<>>() == 0U);

}  // namespace test_direct_json_codec

// ===========================================================================
// Reflector & Parser specializations
// ===========================================================================
namespace rfl {

template <>
struct Reflector<test_direct_json_codec::CandJCountingPort> {
  using ReflType = int;
  static int from(const test_direct_json_codec::CandJCountingPort _p) {
    return _p.value;
  }
  static rfl::Result<test_direct_json_codec::CandJCountingPort> to(
      const int _value) {
    ++test_direct_json_codec::g_cand_j_port_calls;
    if (_value == 0) {
      return rfl::error(
          "Rejected " +
          std::to_string(test_direct_json_codec::g_cand_j_port_calls));
    }
    return test_direct_json_codec::CandJCountingPort{_value};
  }
};

template <>
struct Reflector<test_direct_json_codec::ReentrantBlob> {
  struct ReflType {
    std::string nested_json;
  };
  static ReflType from(const test_direct_json_codec::ReentrantBlob& _b) {
    return ReflType{rfl::json::write(_b.inner_payload)};
  }
  static test_direct_json_codec::ReentrantBlob to(const ReflType& _r) {
    return test_direct_json_codec::ReentrantBlob{
        rfl::json::read<std::string>(_r.nested_json).value()};
  }
};

template <>
struct Reflector<test_direct_json_codec::PositiveInt> {
  using ReflType = int;
  static int from(const test_direct_json_codec::PositiveInt& _p) {
    return _p.v;
  }
  static rfl::Result<test_direct_json_codec::PositiveInt> to(const int _v) {
    if (_v <= 0) return rfl::error("must be positive");
    return test_direct_json_codec::PositiveInt{_v};
  }
};

template <>
struct Reflector<test_direct_json_codec::CheckedColor> {
  using ReflType = std::string;
  static std::string from(const test_direct_json_codec::CheckedColor _c) {
    return _c == test_direct_json_codec::CheckedColor::Red ? "red" : "blue";
  }
  static rfl::Result<test_direct_json_codec::CheckedColor> to(
      const std::string& _s) {
    if (_s == "red") return test_direct_json_codec::CheckedColor::Red;
    if (_s == "blue") return test_direct_json_codec::CheckedColor::Blue;
    return rfl::error("invalid color");
  }
};

template <>
struct Reflector<test_direct_json_codec::RecReflBoxed> {
  struct ReflType {
    std::variant<int, rfl::Box<test_direct_json_codec::RecReflBoxed>> inner{0};
  };
  static ReflType from(const test_direct_json_codec::RecReflBoxed& _x) {
    return ReflType{_x.val};
  }
  static test_direct_json_codec::RecReflBoxed to(const ReflType& _r) {
    if (std::holds_alternative<int>(_r.inner)) {
      return test_direct_json_codec::RecReflBoxed{std::get<int>(_r.inner)};
    }
    return *std::get<rfl::Box<test_direct_json_codec::RecReflBoxed>>(_r.inner);
  }
};

template <>
struct Reflector<test_direct_json_codec::ReentrantLargeWrite> {
  using ReflType = std::string;
  static test_direct_json_codec::ReentrantLargeWrite to(const std::string& _s) {
    return {_s};
  }
  static std::string from(
      const test_direct_json_codec::ReentrantLargeWrite& _v) {
    std::string nested_payload(8192, 'Z');
    auto j = rfl::json::write(std::vector<std::string>{nested_payload});
    return _v.s + ":" + std::to_string(j.size());
  }
};

template <>
struct Reflector<test_direct_json_codec::ReflectedLit> {
  using ReflType = int;
  static int from(const test_direct_json_codec::ReflectedLit& _l) {
    return static_cast<int>(_l.value());
  }
  static rfl::Result<test_direct_json_codec::ReflectedLit> to(const int _v) {
    return test_direct_json_codec::ReflectedLit::from_value(
        static_cast<test_direct_json_codec::ReflectedLit::ValueType>(_v));
  }
};

template <>
struct Reflector<test_direct_json_codec::CustomReflType> {
  using ReflType = int;
  static test_direct_json_codec::CustomReflType to(
      const ReflType& _r) noexcept {
    return {_r * 2};
  }
  static ReflType from(const test_direct_json_codec::CustomReflType& _x) {
    return _x.v / 2;
  }
};

template <>
struct Reflector<test_direct_json_codec::ThrowingWriteRefl> {
  using ReflType = int;
  static ReflType from(const test_direct_json_codec::ThrowingWriteRefl&) {
    throw std::runtime_error("reflector_write_boom");
  }
  static test_direct_json_codec::ThrowingWriteRefl to(const ReflType& _x) {
    return {_x};
  }
};

template <>
struct Reflector<test_direct_json_codec::ThrowingReadRefl> {
  using ReflType = int;
  static ReflType from(const test_direct_json_codec::ThrowingReadRefl& _x) {
    return _x.v;
  }
  static test_direct_json_codec::ThrowingReadRefl to(const ReflType&) {
    rfl::json::internal::direct_reader_bailout_flag() = true;
    throw std::runtime_error("reflector_read_boom");
  }
};

template <>
struct Reflector<test_direct_json_codec::FromConstCharRefl> {
  using ReflType = std::string;
  static const char* from(const test_direct_json_codec::FromConstCharRefl& _v) {
    return _v.val.c_str();
  }
  static test_direct_json_codec::FromConstCharRefl to(const ReflType& _v) {
    return {_v};
  }
};

template <>
struct Reflector<test_direct_json_codec::WriteOnlyReflEnum> {
  using ReflType = std::string;
  static ReflType from(const test_direct_json_codec::WriteOnlyReflEnum _e) {
    return _e == test_direct_json_codec::WriteOnlyReflEnum::Alpha ? "A_WO"
                                                                  : "B_WO";
  }
};

template <>
struct Reflector<test_direct_json_codec::WriteOnlyReflEnumNoReflType> {
  static std::string from(
      const test_direct_json_codec::WriteOnlyReflEnumNoReflType _e) {
    return _e == test_direct_json_codec::WriteOnlyReflEnumNoReflType::First
               ? "FIRST_WO"
               : "SECOND_WO";
  }
};

template <>
struct Reflector<test_direct_json_codec::ReflectedCustomVec> {
  using ReflType = std::string;
  static ReflType from(const test_direct_json_codec::ReflectedCustomVec& _v) {
    std::string s = "cv:";
    for (std::size_t i = 0; i < _v.size(); ++i) {
      if (i > 0) s.push_back(',');
      s += std::to_string(_v[i]);
    }
    return s;
  }
  static test_direct_json_codec::ReflectedCustomVec to(const ReflType& _s) {
    test_direct_json_codec::ReflectedCustomVec out;
    if (_s == "cv:1,2,3") {
      out.push_back(1);
      out.push_back(2);
      out.push_back(3);
    }
    return out;
  }
};

template <>
struct Reflector<std::optional<test_direct_json_codec::OptTag>> {
  using ReflType = int;
  static ReflType from(
      const std::optional<test_direct_json_codec::OptTag>& _v) {
    return _v.has_value() ? _v->v : -1;
  }
  static std::optional<test_direct_json_codec::OptTag> to(const ReflType& _v) {
    return _v < 0 ? std::nullopt
                  : std::optional<test_direct_json_codec::OptTag>(
                        test_direct_json_codec::OptTag{_v});
  }
};

template <>
struct Reflector<test_direct_json_codec::ReflectedTup> {
  using ReflType = std::string;
  static ReflType from(const test_direct_json_codec::ReflectedTup& _v) {
    return "tup:" + std::to_string(std::get<0>(_v).v) + ":" +
           std::to_string(std::get<1>(_v));
  }
  static test_direct_json_codec::ReflectedTup to(const ReflType& _s) {
    if (_s == "tup:5:6") return {test_direct_json_codec::TupTag{5}, 6};
    return {test_direct_json_codec::TupTag{0}, 0};
  }
};

template <>
struct Reflector<test_direct_json_codec::ReflectedVar> {
  using ReflType = std::string;
  static ReflType from(const test_direct_json_codec::ReflectedVar& _v) {
    if (std::holds_alternative<test_direct_json_codec::VarTag>(_v)) {
      return "var_tag:" +
             std::to_string(std::get<test_direct_json_codec::VarTag>(_v).v);
    }
    return "var_int:" + std::to_string(std::get<int>(_v));
  }
  static test_direct_json_codec::ReflectedVar to(const ReflType& _s) {
    if (_s == "var_tag:9") return test_direct_json_codec::VarTag{9};
    return 0;
  }
};

namespace parsing {

template <class ProcessorsType>
struct Parser<json::Reader, json::Writer,
              test_direct_json_codec::NonAggCustomLeaf, ProcessorsType> {
  using InputVarType = typename json::Reader::InputVarType;
  static Result<test_direct_json_codec::NonAggCustomLeaf> read(
      const json::Reader& _r, const InputVarType& _var) {
    return _r.template to_basic_type<std::string>(_var).transform(
        [](std::string _s) {
          return test_direct_json_codec::NonAggCustomLeaf{std::move(_s)};
        });
  }
  template <class P>
  static void write(const json::Writer& _w,
                    const test_direct_json_codec::NonAggCustomLeaf& _v,
                    const P& _parent) {
    EXPECT_NE(_w.doc(), nullptr);
    Parent<json::Writer>::add_value(_w, "doc:" + _v.payload(), _parent);
  }
};

}  // namespace parsing
}  // namespace rfl

namespace test_direct_json_codec {

// ===========================================================================
// 1. Defaults, Maps, Skip, Const, ExtraFields & TaggedUnion
// ===========================================================================
TEST(json, direct_codec_defaults_maps_and_tagged_union) {
  auto r1 = rfl::json::read<NonEmptyOptDefaults>(R"({"a":1})");
  ASSERT_TRUE(r1.has_value());
  EXPECT_EQ(r1->a, 1);
  EXPECT_FALSE(r1->b.has_value());
  EXPECT_EQ(r1->c, nullptr);
  EXPECT_EQ(r1->d, nullptr);
  EXPECT_FALSE(r1->e.value().has_value());

  auto r1_dv = rfl::json::read<NonEmptyOptWithDefaultVal>(R"({"a":1})");
  ASSERT_TRUE(r1_dv.has_value());
  EXPECT_EQ(*r1_dv->b, 99);
  EXPECT_EQ(*r1_dv->c, 77);
  EXPECT_EQ(*r1_dv->d, "hello");
  EXPECT_EQ(*r1_dv->kept.value(), 123);

  auto r2 =
      rfl::json::read<NonEmptyOptDefaults, rfl::DefaultIfMissing>(R"({"a":2})");
  ASSERT_TRUE(r2.has_value());
  EXPECT_EQ(*r2->b, 99);
  EXPECT_EQ(*r2->c, 77);
  EXPECT_EQ(*r2->d, "hello");
  EXPECT_EQ(*r2->e.value(), 55);

  auto r_th = rfl::json::read<ThrowingDefaultStruct>(R"({"x":42,"y":"ok"})");
  ASSERT_TRUE(r_th.has_value());
  EXPECT_EQ(r_th->x, 42);
  auto r_th2 = rfl::json::read<ThrowingDefaultStruct>(R"({"y":"ok"})");
  ASSERT_FALSE(r_th2.has_value());
  EXPECT_EQ(r_th2.error().what(), "Field named 'x' not found.");

  // First-key-wins duplicate map keys (and type-checked duplicate rejection).
  const std::string dup_map = R"({"k":{"a":1,"b":10},"k":{"a":2}})";
  auto rm = rfl::json::read<std::map<std::string, MapVal>>(dup_map);
  auto rum = rfl::json::read<std::unordered_map<std::string, MapVal>>(dup_map);
  ASSERT_TRUE(rm.has_value() && rum.has_value());
  EXPECT_EQ(rm->at("k").a, 1);
  EXPECT_EQ(*rm->at("k").b, 10);
  EXPECT_EQ(rum->at("k").a, 1);
  EXPECT_EQ(*rum->at("k").b, 10);
  EXPECT_FALSE(
      (rfl::json::read<std::map<std::string, int>>(R"({"a":1,"a":"bad"})")
           .has_value()));

  // TaggedUnion casing, duplicate discriminator & empty alt + NoExtraFields.
  CasedTU tu_a = CasedAltA{.myTag = rfl::Literal<"alt_a">(), .first_value = 7};
  const std::string wire = rfl::json::write<rfl::SnakeCaseToCamelCase>(tu_a);
  EXPECT_EQ(wire, write_via_dom<rfl::SnakeCaseToCamelCase>(tu_a));
  auto back_a = rfl::json::read<CasedTU, rfl::SnakeCaseToCamelCase>(wire);
  ASSERT_TRUE(back_a.has_value());
  EXPECT_EQ(rfl::get<CasedAltA>(back_a->variant()).first_value, 7);

  auto back_b = rfl::json::read<CasedTU, rfl::SnakeCaseToCamelCase>(
      R"({"myTag":"alt_b","secondValue":9,"myTag":"alt_b","other":123})");
  ASSERT_TRUE(back_b.has_value());
  const auto& pb = rfl::get<CasedAltB>(back_b->variant());
  EXPECT_EQ(pb.second_value, 9);
  EXPECT_EQ(pb.extra.count("myTag"), 1u);
  EXPECT_EQ(pb.extra.count("other"), 1u);

  const TuShape shape = TuCircle{3.5};
  const auto shape_js = rfl::json::write<rfl::SnakeCaseToCamelCase>(shape);
  EXPECT_EQ(shape_js, write_via_dom<rfl::SnakeCaseToCamelCase>(shape));
  EXPECT_DOUBLE_EQ(
      rfl::get<TuCircle>(
          rfl::json::read<TuShape, rfl::SnakeCaseToCamelCase>(shape_js)
              .value()
              .variant())
          .my_radius,
      3.5);
  EXPECT_FALSE(
      rfl::json::read<TuShape>(R"({"shape_type":"TuCircle",})").has_value());

  for (const std::string& js :
       {std::string(R"({"type":"TuEmptyAlt"})"),
        std::string(R"({"type" : "TuEmptyAlt"})"),
        std::string(R"({"type":"\u0054uEmptyAlt"})"),
        std::string(R"({"type" : "TuEmptyAlt", "extra": 1})")}) {
    auto d = rfl::json::read<TuWithEmpty, rfl::NoExtraFields>(js);
    auto y = read_via_dom<TuWithEmpty, rfl::NoExtraFields>(js);
    ASSERT_EQ(d.has_value(), y.has_value()) << js;
    using VTu = std::variant<TuWithEmpty, FallbackTypeField, rfl::Generic>;
    auto dv = rfl::json::read<VTu, rfl::NoExtraFields>(js);
    auto yv = read_via_dom<VTu, rfl::NoExtraFields>(js);
    ASSERT_EQ(dv.has_value(), yv.has_value()) << js;
    if (dv) {
      EXPECT_EQ(dv->index(), yv->index()) << js;
    }
  }

  // Wrapped Skip, DefaultVal<Skip> / Skip<DefaultVal> parity (B6), nested
  // const.
  EXPECT_EQ(rfl::json::write(WrappedSkip{}), R"({"visible":1})");
  EXPECT_EQ(rfl::json::read<WrappedSkip>(R"({"hidden":99,"visible":2})")
                ->x.value()
                .value(),
            99);
  const DefaultValSkipHost dvsh{};
  EXPECT_EQ(rfl::json::write(dvsh), write_via_dom(dvsh));
  auto dvsh_r = rfl::json::read<DefaultValSkipHost>(R"({"a":5,"dvs":99})");
  auto dvsh_y = read_via_dom<DefaultValSkipHost>(R"({"a":5,"dvs":99})");
  ASSERT_TRUE(dvsh_r.has_value() && dvsh_y.has_value());
  EXPECT_EQ(dvsh_r->dvs.value().value(), dvsh_y->dvs.value().value());
  EXPECT_EQ(dvsh_r->sdv.value().value(), dvsh_y->sdv.value().value());

  EXPECT_EQ(rfl::json::read<SkipWithDefault>(R"({"a":5})")->s.value(), 0);
  EXPECT_EQ(
      (rfl::json::read<SkipWithDefault, rfl::DefaultIfMissing>(R"({"a":5})")
           ->s.value()),
      42);

  auto oc =
      rfl::json::read<OuterWithConst, rfl::DefaultIfMissing>(R"({"top":11})");
  ASSERT_TRUE(oc.has_value());
  EXPECT_EQ(oc->inner.c, 5);
  auto od = rfl::json::read<OuterWithDefaultValAndNestedConst>(
      R"({"inner":{"c":42,"m":99}})");
  ASSERT_TRUE(od.has_value());
  EXPECT_EQ(od->inner.c, 42);
  auto onc = rfl::json::read<OuterNestedConstNoDefault>(
      R"({"inner":{"c":42,"m":99},"top":17})");
  ASSERT_TRUE(onc.has_value());
  EXPECT_EQ(onc->top, 17);

  EXPECT_EQ(rfl::json::write(EmptyAgg{}), "{}");
  EXPECT_TRUE(rfl::json::read<EmptyAgg>("{}").has_value());
  EXPECT_EQ(rfl::json::read<NestedEmptyAgg>(R"({"a":9,"empty":{}})")->a, 9);

  auto odim_p = rfl::json::read<OuterDefIfMissing, rfl::DefaultIfMissing>(
      R"({"inner":{"a":5}})");
  ASSERT_TRUE(odim_p.has_value());
  EXPECT_EQ(odim_p->inner.a, 5);
  EXPECT_EQ(odim_p->inner.b, 2);
  auto odim_m = rfl::json::read<OuterDefIfMissing, rfl::DefaultIfMissing>("{}");
  ASSERT_TRUE(odim_m.has_value());
  EXPECT_EQ(odim_m->inner.a, 10);
  EXPECT_EQ(odim_m->inner.b, 20);

  // Nested ExtraFields reset & non-empty in-class default preservation (B5).
  auto ex_empty =
      rfl::json::read<OuterExtra, rfl::DefaultIfMissing>(R"({"in":{"a":2}})");
  ASSERT_TRUE(ex_empty.has_value());
  EXPECT_TRUE(ex_empty->in.extra.empty());

  const std::string nested_ex_js = R"({"in":{"a":2,"added":9}})";
  auto ex_def_d =
      rfl::json::read<OuterDefaultExtra, rfl::DefaultIfMissing>(nested_ex_js);
  auto ex_def_y =
      read_via_dom<OuterDefaultExtra, rfl::DefaultIfMissing>(nested_ex_js);
  ASSERT_TRUE(ex_def_d.has_value() && ex_def_y.has_value());
  EXPECT_EQ(rfl::json::write(*ex_def_d), write_via_dom(*ex_def_y));
  EXPECT_EQ(ex_def_d->in.extra.count("from_inner_def"), 1u);
  EXPECT_EQ(ex_def_d->in.extra.count("from_outer_override"), 0u);
  EXPECT_EQ(ex_def_d->in.extra.count("added"), 1u);
}

// ===========================================================================
// 2. Compile, Reflection, Variant Bailout & Semantic Parity Regressions
// ===========================================================================
TEST(json, direct_compile_and_semantic_regressions) {
  auto ok1 = rfl::json::read<HolderA1>(R"({"p":5,"c":"blue","f":10})");
  ASSERT_TRUE(ok1.has_value());
  EXPECT_EQ(ok1->p.v, 5);
  EXPECT_EQ(ok1->c, CheckedColor::Blue);
  EXPECT_EQ(ok1->f.v, 10);
  EXPECT_FALSE(
      rfl::json::read<HolderA1>(R"({"p":0,"c":"blue","f":10})").has_value());
  EXPECT_FALSE(
      rfl::json::read<HolderA1>(R"({"p":5,"c":"green","f":10})").has_value());
  EXPECT_FALSE(
      rfl::json::read<HolderA1>(R"({"p":5,"c":"blue","f":-1})").has_value());

  auto r2 = rfl::json::read<HolderA2>(
      R"({"expr":99,"boxed":{"inner":{"inner":13}}})");
  ASSERT_TRUE(r2.has_value());
  EXPECT_EQ(std::get<int>(r2->expr), 99);
  EXPECT_EQ(r2->boxed.val, 13);

  FlatSub sub{42, "hi"};
  rfl::Flatten<FlatSub> fsub{sub};
  EXPECT_EQ(rfl::json::write<rfl::AllowRawPtrs>(PtrToFlatten{&fsub, 9}),
            write_via_dom<rfl::AllowRawPtrs>(PtrToFlatten{&fsub, 9}));
  EXPECT_EQ(rfl::json::write<rfl::AllowRawPtrs>(FlattenOfPtr{&sub, 11}),
            write_via_dom<rfl::AllowRawPtrs>(FlattenOfPtr{&sub, 11}));

  std::optional<int> empty_opt;
  std::optional<int> full_opt = 7;
  std::shared_ptr<int> empty_shr;
  std::unique_ptr<int> empty_unq;
  const RawPtrNullableHost rpn_null{nullptr, nullptr, nullptr};
  const RawPtrNullableHost rpn_empty{&empty_opt, &empty_shr, &empty_unq};
  const RawPtrNullableHost rpn_full{&full_opt, nullptr, nullptr};
  EXPECT_EQ(rfl::json::write<rfl::AllowRawPtrs>(rpn_null),
            R"({"p_opt":null,"p_shr":null,"p_unq":null})");
  EXPECT_EQ(rfl::json::write<rfl::AllowRawPtrs>(rpn_empty),
            write_via_dom<rfl::AllowRawPtrs>(rpn_empty));
  EXPECT_EQ(rfl::json::write<rfl::AllowRawPtrs>(rpn_full),
            R"({"p_opt":7,"p_shr":null,"p_unq":null})");

  auto r4 = rfl::json::read<AtomicHolder>(
      R"({"u":5,"s":{"count":7,"label":"ok"},"b":9,"r":11})");
  ASSERT_TRUE(r4.has_value());
  EXPECT_EQ(r4->u->load(), 5);
  EXPECT_EQ(r4->s->count.load(), 7);
  EXPECT_EQ(r4->b->load(), 9);
  EXPECT_EQ(r4->r->load(), 11);
  EXPECT_EQ(rfl::json::write(*r4), write_via_dom(*r4));

  auto r4v = rfl::json::read<AtomicVecHolder>(
      R"({"us":[1,null,2],"ss":[{"count":3,"label":"a"}],"bs":[4,5],"rs":[6]})");
  ASSERT_TRUE(r4v.has_value());
  ASSERT_EQ(r4v->us.size(), 3u);
  EXPECT_EQ(r4v->us[0]->load(), 1);
  EXPECT_EQ(r4v->us[1], nullptr);
  EXPECT_EQ(r4v->us[2]->load(), 2);
  ASSERT_EQ(r4v->ss.size(), 1u);
  EXPECT_EQ(r4v->ss[0]->count.load(), 3);
  EXPECT_EQ(r4v->bs[1]->load(), 5);
  EXPECT_EQ(r4v->rs[0]->load(), 6);
  EXPECT_EQ(rfl::json::write(*r4v), write_via_dom(*r4v));

  auto r5 = rfl::json::read<VarConstHolder>(
      R"({"sv":{"id":1,"name":"a"},"rv":{"id":2,"name":"b"}})");
  ASSERT_TRUE(r5.has_value());
  EXPECT_EQ(std::get<WithConst>(r5->sv).id, 1);
  EXPECT_EQ(rfl::get<WithConst>(r5->rv).id, 2);

  static_assert(rfl::field_names_t<WithVolatilePtr>::size() == 2);
#if defined(__clang__) && !defined(_MSC_VER)
  static_assert(!rfl::internal::direct::is_default_init_safe<WithVolatile>());
  static_assert(!rfl::json::internal::is_direct_struct_v<WithVolatile,
                                                         rfl::Processors<>>);
#endif

  // const char* reflector/reflection lifetime
  const OuterConstCharRefl outer_cc{
      {"nested_a"}, MemberConstCharRefl{"nested_b"}, {{"v1"}, {"v2"}}};
  const std::string cc_js = rfl::json::write(outer_cc);
  EXPECT_EQ(cc_js, write_via_dom(outer_cc));
  auto cc_rt = rfl::json::read<OuterConstCharRefl>(cc_js);
  ASSERT_TRUE(cc_rt.has_value());
  EXPECT_EQ(cc_rt->b.val, "nested_b");

  // Variant bailouts: empty agg, tuple/pair omitted optional, Skip, BoolEnum,
  // non-move-assignable nested default.
  using VEmpty = std::variant<EmptyAgg, NonEmptyB>;
  for (const char* js : {"{}", R"({"x":42})", R"({"extra":1})"}) {
    auto d = rfl::json::read<VEmpty>(js);
    auto y = read_via_dom<VEmpty>(js);
    ASSERT_EQ(d.has_value(), y.has_value()) << js;
    if (d) {
      EXPECT_EQ(d->index(), y->index()) << js;
    }
  }
  using VTupleOpt =
      std::variant<std::tuple<int, std::optional<int>>, std::vector<int>>;
  using VRflTupleOpt =
      std::variant<rfl::Tuple<int, std::optional<int>>, std::vector<int>>;
  using VPairOpt = std::variant<std::pair<int, std::optional<std::string>>,
                                std::vector<int>>;
  EXPECT_EQ(rfl::json::read<VTupleOpt>("[1]").value().index(),
            read_via_dom<VTupleOpt>("[1]").value().index());
  EXPECT_EQ(rfl::json::read<VRflTupleOpt>("[1]").value().index(),
            read_via_dom<VRflTupleOpt>("[1]").value().index());
  EXPECT_EQ(rfl::json::read<VPairOpt>("[7]").value().index(),
            read_via_dom<VPairOpt>("[7]").value().index());

  using VSkipStd = std::variant<rfl::Skip<int>, std::string>;
  using VSkipRfl = rfl::Variant<rfl::Skip<int>, std::string>;
  EXPECT_EQ(rfl::json::read<VSkipStd>(R"("hello")").value().index(), 0u);
  EXPECT_EQ(rfl::json::read<VSkipRfl>(R"("hello")").value().index(), 0);

  EXPECT_EQ(
      rfl::json::write<rfl::UnderlyingEnums>(
          StructWithBoolEnum{BoolEnum::On, 3}),
      write_via_dom<rfl::UnderlyingEnums>(StructWithBoolEnum{BoolEnum::On, 3}));
  for (const char* js : {"true", "false", "0", "1", "2"}) {
    auto d = rfl::json::read<BoolEnum, rfl::UnderlyingEnums>(js);
    auto y = read_via_dom<BoolEnum, rfl::UnderlyingEnums>(js);
    ASSERT_EQ(d.has_value(), y.has_value()) << js;
    using VBool = std::variant<BoolEnum, int>;
    auto dv = rfl::json::read<VBool, rfl::UnderlyingEnums>(js);
    auto yv = read_via_dom<VBool, rfl::UnderlyingEnums>(js);
    ASSERT_EQ(dv.has_value(), yv.has_value()) << js;
    if (dv) {
      EXPECT_EQ(dv->index(), yv->index()) << js;
    }
  }

  // Move-assignable restore_nested_defaults_cold inside std::variant
  // (both with and without DefaultIfMissing).
  {
    using VNested = std::variant<OuterNestedDefA, OuterNestedDefB>;
    const std::string js = R"({"inner":{"a":5},"tag_a":9})";
    auto d = rfl::json::read<VNested>(js);
    auto y = read_via_dom<VNested>(js);
    ASSERT_TRUE(d.has_value() && y.has_value());
    EXPECT_EQ(d->index(), y->index());
    EXPECT_EQ(std::get<0>(*d).inner.opt, std::get<0>(*y).inner.opt);
    EXPECT_FALSE(std::get<0>(*d).inner.opt.has_value());

    auto dd = rfl::json::read<VNested, rfl::DefaultIfMissing>(js);
    auto yd = read_via_dom<VNested, rfl::DefaultIfMissing>(js);
    ASSERT_TRUE(dd.has_value() && yd.has_value());
    EXPECT_EQ(dd->index(), yd->index());
    EXPECT_EQ(std::get<0>(*dd).inner.opt, std::get<0>(*yd).inner.opt);
    EXPECT_EQ(std::get<0>(*dd).inner.opt, 77);
  }

  // A throwing default selects the Generic alternative on the native reader.
  // The earlier reader retries through the DOM after the throw.
  {
    using VBail = std::variant<OuterBailOnNestedRestore, rfl::Generic>;
#ifdef RFL_JSON_FLAGS_HPP_
    BailOnSecondDefault::count = 0;
    auto th_d = rfl::json::read<VBail, rfl::DefaultIfMissing>(
        R"({"inner":{"a":5},"tag_a":9})");
    BailOnSecondDefault::count = 0;
    auto th_y = read_via_dom<VBail, rfl::DefaultIfMissing>(
        R"({"inner":{"a":5},"tag_a":9})");
    ASSERT_TRUE(th_d.has_value() && th_y.has_value());
    EXPECT_EQ(th_d->index(), 1u);
    EXPECT_EQ(th_d->index(), th_y->index());

    BailOnSecondDefault::count = 100;
#else
    BailOnSecondDefault::count = 0;
#endif
    auto na_d = rfl::json::read<VBail, rfl::DefaultIfMissing>(
        R"({"inner":{"a":5},"tag_a":9})");
    BailOnSecondDefault::count = 100;
    auto na_y = read_via_dom<VBail, rfl::DefaultIfMissing>(
        R"({"inner":{"a":5},"tag_a":9})");
    ASSERT_TRUE(na_d.has_value() && na_y.has_value());
    EXPECT_EQ(na_d->index(), 0u);
    EXPECT_EQ(na_d->index(), na_y->index());
    EXPECT_EQ(std::get<0>(*na_d).inner.opt.v, 77);
  }

  // Nested Skip/custom-optional inside DefaultVal outer struct (#85.4).
  auto odvi_d =
      rfl::json::read<OuterDefaultValHoldingInner>(R"({"inner":{"a":2}})");
  auto odvi_y =
      read_via_dom<OuterDefaultValHoldingInner>(R"({"inner":{"a":2}})");
  ASSERT_TRUE(odvi_d.has_value() && odvi_y.has_value());
  EXPECT_EQ(odvi_d->inner.skipped.value(), 0);
  EXPECT_FALSE(odvi_d->inner.copt.v.has_value());
  EXPECT_EQ(odvi_d->inner.copt.v, odvi_y->inner.copt.v);

  // Throwing Skip (#85.8).
  EXPECT_EQ(rfl::json::read<RootWithThrowingSkip>("{}").error().what(),
            read_via_dom<RootWithThrowingSkip>("{}").error().what());

  // Leading underscore casing, no ctor before '{', ConstPtrs, escaped keys,
  // vector<bool>, vector<string>, GeoJSON rings, recursive TaggedUnion AST.
  const LeadUnderscore lu{1, 2, 3};
  EXPECT_EQ(rfl::json::write<rfl::SnakeCaseToCamelCase>(lu),
            write_via_dom<rfl::SnakeCaseToCamelCase>(lu));
  EXPECT_EQ(rfl::json::write<rfl::SnakeCaseToPascalCase>(lu),
            write_via_dom<rfl::SnakeCaseToPascalCase>(lu));
  g_ctor_count = 0;
  EXPECT_FALSE(rfl::json::read<CountedRoot>(R"("not_obj")").has_value());
  EXPECT_EQ(g_ctor_count, 0);

  static_assert(std::is_nothrow_default_constructible_v<DescRenameStruct>);
  static_assert(std::is_nothrow_default_constructible_v<WithVariantAndGeneric>);
  static_assert(
      rfl::internal::direct::is_default_init_safe<DescRenameStruct>());
  static_assert(
      rfl::internal::direct::is_default_init_safe<WithVariantAndGeneric>());
  static_assert(rfl::json::internal::is_direct_json_root_v<CustomReflType,
                                                           rfl::Processors<>>);

  // Comments and trailing commas are opt-in.
  {
    const std::string with_comments =
        "/* header */ {\"first_name\": \"Ada\", \"age\": 36, } // tail";
    auto rc_flag = rfl::json::read<SimpleTwo>(
        with_comments, test_json_dom::comments_and_trailing_commas);
    ASSERT_TRUE(rc_flag.has_value());
    EXPECT_EQ(rc_flag->first_name, "Ada");
    EXPECT_EQ(rc_flag->age, 36);
    EXPECT_FALSE(rfl::json::read<SimpleTwo>(with_comments).has_value());
  }
  EXPECT_EQ(rfl::json::read<CustomReflType>("21").value().v, 42);
  EXPECT_EQ(rfl::json::write(CustomReflType{42}), "21");

  const std::string cj = R"({"sp":7,"up":"hi","op":9,"bx":11,"rf":"there"})";
  auto cp = rfl::json::read<ConstPtrs>(cj);
  ASSERT_TRUE(cp.has_value());
  EXPECT_EQ(rfl::json::write(*cp), cj);

  auto es = rfl::json::read<SimpleTwo>(
      R"({"first\u005fname":"Homer","a\u0067e":45})");
  ASSERT_TRUE(es.has_value());
  EXPECT_EQ(es->first_name, "Homer");
  EXPECT_EQ(es->age, 45);

  std::vector<bool> bits(300, false);
  for (std::size_t i = 0; i < bits.size(); i += 3) bits[i] = true;
  EXPECT_EQ(rfl::json::write(bits), write_via_dom(bits));
  EXPECT_EQ(rfl::json::read<std::vector<bool>>(rfl::json::write(bits)).value(),
            bits);

  std::vector<std::string> strs;
  for (int i = 0; i < 60; ++i) {
    strs.push_back(i % 7 == 0 ? "q\"s\\n\n\t" : "item_" + std::to_string(i));
  }
  EXPECT_EQ(rfl::json::write(strs), write_via_dom(strs));
  EXPECT_EQ(
      rfl::json::read<std::vector<std::string>>(rfl::json::write(strs)).value(),
      strs);

  using Ring = std::vector<std::array<double, 2>>;
  Ring ring = {{-117.5, -30.0}, {12.3456789012345, 0.0}, {1e-7, -1e12}};
  EXPECT_EQ(rfl::json::read<Ring>(rfl::json::write(ring)).value(), ring);
  EXPECT_FALSE(rfl::json::read<Ring>("[[1.0]]").has_value());

  RecCall root{};
  root.args.push_back(RecAst{RecLeaf{{}, "a"}});
  RecCall sub_call{};
  sub_call.args.push_back(RecAst{RecLeaf{{}, "b"}});
  root.args.push_back(RecAst{std::move(sub_call)});
  const std::string ast_j = rfl::json::write(root);
  EXPECT_EQ(rfl::json::write(rfl::json::read<RecCall>(ast_j).value()), ast_j);
}

// ===========================================================================
// 3. Reflector / Processor Precedence, Non-Aggregate Parser & Direct Ptr Path
// ===========================================================================
TEST(json, direct_reflector_and_processor_precedence) {
  // Custom processor injecting a non-aggregate custom-parser field.
  EXPECT_EQ(rfl::json::write<InjectDocFieldProc>(PlainForInjectProc{99}),
            R"({"x":99,"injected":"doc:from_proc"})");

  // Non-aggregate custom-parser class (test_custom_class3 pattern) works at
  // root AND nested inside direct aggregates, vectors, and TaggedUnion.
  EXPECT_EQ(rfl::json::write(NonAggCustomLeaf{"hello"}), R"("doc:hello")");
  EXPECT_EQ(rfl::json::read<NonAggCustomLeaf>(R"("hello")")->payload(),
            "hello");
  const OuterWithNonAggCustom nested_na{7, NonAggCustomLeaf{"world"}, "end"};
  EXPECT_EQ(rfl::json::write(nested_na),
            R"({"id":7,"custom":"doc:world","tail":"end"})");
  auto nested_na_r = rfl::json::read<OuterWithNonAggCustom>(
      R"({"id":7,"custom":"world","tail":"end"})");
  ASSERT_TRUE(nested_na_r.has_value());
  EXPECT_EQ(nested_na_r->id, 7);
  EXPECT_EQ(nested_na_r->custom.payload(), "world");
  EXPECT_EQ(nested_na_r->tail, "end");
  const std::vector<NonAggCustomLeaf> vec_na{NonAggCustomLeaf{"a"},
                                             NonAggCustomLeaf{"b"}};
  EXPECT_EQ(rfl::json::write(vec_na), R"(["doc:a","doc:b"])");
  auto vec_na_r =
      rfl::json::read<std::vector<NonAggCustomLeaf>>(R"(["a","b"])");
  ASSERT_TRUE(vec_na_r.has_value());
  ASSERT_EQ(vec_na_r->size(), 2u);
  EXPECT_EQ((*vec_na_r)[1].payload(), "b");
  EXPECT_EQ(rfl::json::write(TuWithNonAggCustom{
                AltNonAggCustom{NonAggCustomLeaf{"tu_val"}}}),
            R"({"kind":"AltNonAggCustom","custom":"doc:tu_val"})");
  auto tu_na_r = rfl::json::read<TuWithNonAggCustom>(
      R"({"kind":"AltNonAggCustom","custom":"tu_val"})");
  ASSERT_TRUE(tu_na_r.has_value());
  EXPECT_EQ(rfl::get<AltNonAggCustom>(tu_na_r->variant()).custom.payload(),
            "tu_val");

  // Positive retention: aggregates holding std::shared_ptr or rfl::Ref stay on
  // the direct zero-DOM path (no DOM fallback cliff).
  static_assert(
      rfl::json::internal::is_direct_json_read_root_v<SharedPtrDirectHost,
                                                      rfl::Processors<>>);
  static_assert(
      rfl::json::internal::is_direct_json_write_root_v<SharedPtrDirectHost,
                                                       rfl::Processors<>>);
#ifndef RFL_JSON_INTERNAL_DIRECTJSONLEGACYHOOKS_HPP_
  static_assert(
      !rfl::json::internal::DirectJsonLegacyHooks<>::template has_read_hook_v<
          SharedPtrDirectHost, rfl::Processors<>>);
#endif
  static_assert(
      rfl::json::internal::is_direct_json_read_root_v<RefDirectHost,
                                                      rfl::Processors<>>);
  static_assert(
      rfl::json::internal::is_direct_json_write_root_v<RefDirectHost,
                                                       rfl::Processors<>>);
  {
    std::optional<SharedPtrDirectHost> sp_direct;
    std::optional<rfl::Error> sp_err;
    rfl::json::internal::direct_reader_bailout_flag() = false;
    EXPECT_TRUE(
        rfl::json::internal::DirectJsonReader<rfl::Processors<>>::try_read_str(
            R"({"id":11,"sp":42})", sp_direct, sp_err));
    EXPECT_FALSE(rfl::json::internal::direct_reader_bailout_flag());
    EXPECT_FALSE(sp_err.has_value());
    ASSERT_TRUE(sp_direct.has_value());
    EXPECT_EQ(sp_direct->id, 11);
    ASSERT_NE(sp_direct->sp, nullptr);
    EXPECT_EQ(*sp_direct->sp, 42);
    EXPECT_EQ(rfl::json::write(*sp_direct), write_via_dom(*sp_direct));

    std::optional<RefDirectHost> ref_direct;
    std::optional<rfl::Error> ref_err;
    rfl::json::internal::direct_reader_bailout_flag() = false;
    EXPECT_TRUE(
        rfl::json::internal::DirectJsonReader<rfl::Processors<>>::try_read_str(
            R"({"id":12,"label":"fast"})", ref_direct, ref_err));
    EXPECT_FALSE(rfl::json::internal::direct_reader_bailout_flag());
    EXPECT_FALSE(ref_err.has_value());
    ASSERT_TRUE(ref_direct.has_value());
    EXPECT_EQ(ref_direct->id, 12);
    EXPECT_EQ(*ref_direct->label, "fast");
    EXPECT_EQ(rfl::json::write(*ref_direct), write_via_dom(*ref_direct));
  }

  // Write-only enum reflectors & built-in vs Reflector precedence.
  EXPECT_EQ(rfl::json::write(WriteOnlyReflEnum::Beta), R"("B_WO")");
  EXPECT_EQ(rfl::json::read<StructWithWriteOnlyEnum>(R"({"e":"Beta"})")->e,
            WriteOnlyReflEnum::Beta);
  EXPECT_EQ(rfl::json::write(WriteOnlyReflEnumNoReflType::Second),
            R"("SECOND_WO")");
  EXPECT_EQ(
      rfl::json::read<StructWithWriteOnlyEnumNoReflType>(R"({"e":"Second"})")
          ->e,
      WriteOnlyReflEnumNoReflType::Second);

  ReflectedCustomVec cv;
  cv.push_back(1);
  cv.push_back(2);
  cv.push_back(3);
  const OuterReflectedStdTypes ors{cv, OptTag{42},
                                   std::make_tuple(TupTag{5}, 6), VarTag{9}};
  const std::string ors_js = rfl::json::write(ors);
  EXPECT_EQ(ors_js, write_via_dom(ors));
  EXPECT_EQ(
      ors_js,
      R"({"vec":"cv:1,2,3","opt":{"v":42},"tup":[{"v":5},6],"var":{"v":9}})");
  auto ors_r = rfl::json::read<OuterReflectedStdTypes>(ors_js);
  auto ors_y = read_via_dom<OuterReflectedStdTypes>(ors_js);
  ASSERT_TRUE(ors_r.has_value() && ors_y.has_value());
  ASSERT_EQ(ors_r->vec.size(), 3u);
  EXPECT_EQ(ors_r->vec[2], 3);
  ASSERT_TRUE(ors_r->opt.has_value());
  EXPECT_EQ(ors_r->opt->v, 42);
  EXPECT_EQ(std::get<0>(ors_r->tup).v, 5);
  EXPECT_EQ(std::get<1>(ors_r->tup), 6);
  EXPECT_EQ(std::get<VarTag>(ors_r->var).v, 9);

  EXPECT_EQ(
      rfl::json::write(ReflectedLitWrap{ReflectedLit::from_value(1).value()}),
      R"({"lit":1})");

  // direct_json_token_mask must not recurse into skip_deserialization Skip<T>
  // holding an incomplete pointee (Audit A 1.2).
  {
    using SkipIncompleteVar =
        std::variant<int, rfl::Skip<std::shared_ptr<IncompleteImFont>>>;
    static_assert(rfl::json::internal::direct_json_token_mask<
                      rfl::Skip<std::shared_ptr<IncompleteImFont>>,
                      rfl::Processors<>>() == rfl::json::internal::kTokAny);
    static_assert(
        rfl::json::internal::direct_json_token_mask<SkipIncompleteVar,
                                                    rfl::Processors<>>() ==
        rfl::json::internal::kTokAny);
    auto vr = rfl::json::read<SkipIncompleteVar>("42");
    ASSERT_TRUE(vr.has_value());
    EXPECT_EQ(vr->index(), 0u);
    EXPECT_EQ(std::get<0>(*vr), 42);
  }
}

// ===========================================================================
// 4. Safety, DoS (Finding 1.6), B7, Depth, Widths, UTF-8, Errors & Buffers
// ===========================================================================
TEST(json, direct_safety_dos_widths_and_utf8) {
  // Variant escaped & duplicate keys; AllowRawPtrs zero-leak.
  using V1 = std::variant<StructX, rfl::Generic>;
  EXPECT_EQ(std::get<0>(rfl::json::read<V1>(R"({"\u0078":42})").value()).x, 42);
  EXPECT_EQ(std::get<0>(rfl::json::read<V1>(R"({"x":1,"x":2})").value()).x,
            std::get<0>(read_via_dom<V1>(R"({"x":1,"x":2})").value()).x);

  auto raw_ok = rfl::json::read<WithRawPtr, rfl::AllowRawPtrs>(
      R"({"ptr":123,"\u0062ad":456})");
  ASSERT_TRUE(raw_ok.has_value());
  EXPECT_EQ(*raw_ok->ptr, 123);
  delete raw_ok->ptr;

  // Exercise input lengths on both sides of the 16 KiB scratch-buffer boundary.
  for (int count : {400, 1000}) {
    std::string dense = "[";
    for (int i = 0; i < count; ++i) {
      if (i > 0) dense.push_back(',');
      dense.push_back('0');
    }
    dense.push_back(']');
    auto fb = read_via_dom<std::vector<int>>(dense);
    ASSERT_TRUE(fb.has_value());
    EXPECT_EQ(fb->size(), static_cast<std::size_t>(count));
  }

  // OOM DoS rejection + Finding 1.6 depth-cap sentinel guard on
  // non-nothrow-move map.
  EXPECT_FALSE(rfl::json::read<std::vector<BigNonTrivial>>(
                   "[" + std::string(200000, ',') + "]")
                   .has_value());
  {
    std::string depth129 = "[";
    depth129.append(129, '{');
    depth129.append(129, '}');
    depth129.push_back(']');
    EXPECT_FALSE(
        rfl::json::read<std::vector<ThrowingMoveUMap>>(depth129).has_value());
  }

  // Stateful containers & MoveObservedStr trailing backslash + B7a/B7b.
  static_assert(
      !rfl::internal::direct::is_default_init_safe<StatefulAllocDeque>());
  static_assert(
      !rfl::internal::direct::is_default_init_safe<StatefulAllocMap>());
  static_assert(
      !rfl::internal::direct::is_default_init_safe<StatefulAllocSet>());
  {
    const std::string js = R"({"dq":[1,2,3],"sm":{"a":4,"b":5},"ss":[6,7]})";
    auto r = rfl::json::read<StructWithDequeAndStatefulContainers>(js);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(rfl::json::write(*r), js);
  }
  MoveObservedStr::moves = 0;
  EXPECT_FALSE(
      rfl::json::read<std::vector<MoveObservedStr>>("[\"\\").has_value());
  EXPECT_EQ(MoveObservedStr::moves, 0);
  {
    const std::string_view ctrl_arr(
        "\x01"
        "1]",
        3);
    EXPECT_EQ(rfl::json::internal::count_json_array_elements(
                  ctrl_arr.data(), ctrl_arr.data() + ctrl_arr.size(), 16U,
                  rfl::json::internal::kTokInt),
              0U);
  }
  {
    using VCtrl = std::variant<int, std::string>;
    const std::string bad_ctrl = std::string("1") + '\x01';
    EXPECT_FALSE(rfl::json::read<VCtrl>(bad_ctrl).has_value());
    EXPECT_FALSE(read_via_dom<VCtrl>(bad_ctrl).has_value());
  }
  {
    // B7b: throwing inside Reflector::to during direct variant probing never
    // leaves TLS bailout flag poisoned after try_read_str exits.
    using VThrow = std::variant<ThrowingReadRefl, int>;
    std::optional<VThrow> out_v;
    std::optional<rfl::Error> fast_err;
    EXPECT_FALSE(
        rfl::json::internal::DirectJsonReader<rfl::Processors<>>::try_read_str(
            "42", out_v, fast_err));
    EXPECT_FALSE(rfl::json::internal::direct_reader_bailout_flag());
  }

  // Depth boundaries (127/128/129) & 300-deep skipped unknown field.
  for (int depth : {127, 128, 129}) {
    std::string js;
    for (int i = 0; i < depth; ++i)
      js += R"({"level":)" + std::to_string(i) + R"(,"next":)";
    js += "null";
    js.append(static_cast<std::size_t>(depth), '}');
    auto r = rfl::json::read<DepthNode>(js);
    ASSERT_TRUE(r.has_value()) << "depth=" << depth;
    int count = 0;
    for (const DepthNode* cur = &*r; cur; cur = cur->next.get()) ++count;
    EXPECT_EQ(count, depth);
  }
  {
    std::string deep_skip = R"({"x":7,"ign":)";
    deep_skip.append(300, '[');
    deep_skip.push_back('1');
    deep_skip.append(300, ']');
    deep_skip.push_back('}');
    EXPECT_EQ(rfl::json::read<StructX>(deep_skip)->x, 7);
  }

  // Struct width boundaries (18, 19, 64, 65, Wide76, 128, 129) & missing-field
  // parity.
  static_assert(
      rfl::json::internal::is_direct_struct_v<Width18, rfl::Processors<>>);
  static_assert(
      rfl::json::internal::is_direct_struct_v<Width19, rfl::Processors<>>);
  static_assert(
      rfl::json::internal::is_direct_struct_v<Width64, rfl::Processors<>>);
  static_assert(
      rfl::json::internal::is_direct_struct_v<Width65, rfl::Processors<>>);
  static_assert(
      rfl::json::internal::is_direct_struct_v<Width128, rfl::Processors<>>);
  static_assert(
      !rfl::json::internal::is_direct_struct_v<Width129, rfl::Processors<>>);

  auto check_width = []<class W>(int _n) {
    W obj{};
    obj.f00 = 101;
    const std::string j = rfl::json::write(obj);
    EXPECT_EQ(j, write_via_dom(obj));
    EXPECT_EQ(rfl::json::read<W>(j).value().f00, 101);
    std::string rev = "{";
    for (int i = _n - 1; i >= 0; --i) {
      if (i < _n - 1) rev.push_back(',');
      rev += "\"f";
      if (i < 10) rev.push_back('0');
      rev += std::to_string(i) + "\":" + std::to_string(i + 1);
    }
    rev.push_back('}');
    EXPECT_EQ(rfl::json::read<W>(rev).value().f00, 1);
  };
  check_width.template operator()<Width18>(18);
  check_width.template operator()<Width19>(19);
  check_width.template operator()<Width64>(64);
  check_width.template operator()<Width65>(65);
  check_width.template operator()<Width128>(128);
  check_width.template operator()<Width129>(129);

  // Width65 / Width128 hi-word (index >= 64) missing-field error parity.
  {
    const std::string full65 = rfl::json::write(Width65{});
    const std::size_t pos65 = full65.find(R"(,"f64":0)");
    ASSERT_NE(pos65, std::string::npos);
    std::string miss65 = full65;
    miss65.erase(pos65, std::string(R"(,"f64":0)").size());
    auto d65 = rfl::json::read<Width65>(miss65);
    auto y65 = read_via_dom<Width65>(miss65);
    ASSERT_FALSE(d65.has_value());
    ASSERT_FALSE(y65.has_value());
    EXPECT_EQ(d65.error().what(), y65.error().what());

    const std::string full128 = rfl::json::write(Width128{});
    const std::size_t pos128 = full128.find(R"(,"f127":0)");
    ASSERT_NE(pos128, std::string::npos);
    std::string miss128 = full128;
    miss128.erase(pos128, std::string(R"(,"f127":0)").size());
    auto d128 = rfl::json::read<Width128>(miss128);
    auto y128 = read_via_dom<Width128>(miss128);
    ASSERT_FALSE(d128.has_value());
    ASSERT_FALSE(y128.has_value());
    EXPECT_EQ(d128.error().what(), y128.error().what());
  }

  {
    Wide76 orig{};
    orig.f00 = 11;
    orig.f70 = 700;
    orig.opt71 = std::nullopt;
    orig.opt72 = std::nullopt;
    const std::string j_full = rfl::json::write(orig);
    auto r_full = rfl::json::read<Wide76>(j_full);
    ASSERT_TRUE(r_full.has_value());
    EXPECT_FALSE(r_full->opt71.has_value());
    std::string j_dup = j_full;
    j_dup.pop_back();
    j_dup += R"(,"f00":111,"f70":777,"opt71":888,"opt71":999})";
    auto r_dup = rfl::json::read<Wide76>(j_dup);
    auto r_dup_yy = read_via_dom<Wide76>(j_dup);
    ASSERT_TRUE(r_dup.has_value() && r_dup_yy.has_value());
    EXPECT_EQ(r_dup->f00, 11);
    EXPECT_EQ(r_dup->f70, 700);
    EXPECT_EQ(r_dup->opt71, r_dup_yy->opt71);
  }

  // Missing-field error parity (single, multi, trailing garbage).
  auto e1 = rfl::json::read<MultiReq>(R"({"f1":1,"f2":"a","f4":"b"})");
  ASSERT_FALSE(e1.has_value());
  EXPECT_EQ(e1.error().what(), "Field named 'f3' not found.");
  auto e2 = rfl::json::read<MultiReq>(R"({"extra_str":"hello","f3":5})");
  ASSERT_FALSE(e2.has_value());
  EXPECT_EQ(
      e2.error().what(),
      read_via_dom<MultiReq>(R"({"extra_str":"hello","f3":5})").error().what());
  EXPECT_NE(rfl::json::read<MultiReq>(R"({"f3":5} GARBAGE)")
                .error()
                .what()
                .find("Could not parse document"),
            std::string::npos);

  // UTF-8, surrogates, invalid write UTF-8, float/int boundaries & skipped
  // overflow.
  const std::string utf8_in = "\"caf\\u00E9 \\uD83D\\uDE00 \\u4E2D\\u6587\"";
  auto u_dir = rfl::json::read<std::string>(utf8_in);
  ASSERT_TRUE(u_dir.has_value());
  EXPECT_EQ(*u_dir, read_via_dom<std::string>(utf8_in).value());
  EXPECT_EQ(rfl::json::write(*u_dir), write_via_dom(*u_dir));
  for (const std::string& bad :
       {std::string(R"("\uD800")"), std::string(R"("\uDC00")"),
        std::string("\"\xC0\xAF\""), std::string("\"\xED\xA0\x80\""),
        std::string("\"\xF4\x90\x80\x80\""), std::string("\"\x80\"")}) {
    EXPECT_FALSE(rfl::json::read<std::string>(bad).has_value());
    EXPECT_FALSE(read_via_dom<std::string>(bad).has_value());
  }
  EXPECT_THROW((void)rfl::json::write(std::string("\xFF\xFE")),
               std::runtime_error);
  EXPECT_EQ(rfl::json::read<std::uint64_t>("18446744073709551615").value(),
            std::numeric_limits<std::uint64_t>::max());
  EXPECT_FALSE(
      rfl::json::read<std::uint64_t>("18446744073709551616").has_value());
  EXPECT_EQ(rfl::json::read<std::int64_t>("-9223372036854775808").value(),
            std::numeric_limits<std::int64_t>::min());
  EXPECT_FALSE(
      rfl::json::read<std::int64_t>("-9223372036854775809").has_value());
  EXPECT_FALSE(
      rfl::json::read<StructX>(R"({"x":1,"ignored":1e309})").has_value());
  EXPECT_TRUE(
      rfl::json::read<StructX>(R"({"x":1,"ignored":1e308})").has_value());

  std::string huge = "1";
  huge.append(100050, '0');
  huge.append("e-100050");
  EXPECT_LT(std::abs(rfl::json::read<double>(huge).value() - 1.0), 1e-12);

  // RFC 8259 rejects \v (0x0B) and \f (0x0C) as whitespace everywhere.
  for (const std::string& bad_ws :
       {std::string("\x0B{\"x\":1}"), std::string("\x0C{\"x\":1}"),
        std::string("{\"x\":\x0B"
                    "1}"),
        std::string("{\"x\":1}\x0C"), std::string("[1\x0B,2]"),
        std::string("[1\x0C,2]")}) {
    EXPECT_FALSE(rfl::json::read<StructX>(bad_ws).has_value());
    EXPECT_FALSE(read_via_dom<StructX>(bad_ws).has_value());
  }
  {
    using VIntStr = std::variant<int, std::string>;
    EXPECT_FALSE(rfl::json::read<VIntStr>(std::string("1\x0B")).has_value());
    EXPECT_FALSE(rfl::json::read<VIntStr>(std::string("1\x0C")).has_value());
    EXPECT_FALSE(read_via_dom<VIntStr>(std::string("1\x0B")).has_value());
    EXPECT_FALSE(read_via_dom<VIntStr>(std::string("1\x0C")).has_value());
  }

  // Re-entrant DirectJsonBuf, spikes, thread migration & post-TLS teardown.
  OuterReentrant ore{std::string(6000, 'a'),
                     ReentrantBlob{std::string(7000, 'b')},
                     std::string(6000, 'c')};
  EXPECT_EQ(rfl::json::read<OuterReentrant>(rfl::json::write(ore))
                ->blob.inner_payload,
            ore.blob.inner_payload);
  EXPECT_GT(rfl::json::write(
                std::vector<ReentrantLargeWrite>(3, {std::string(5000, 'A')}))
                .size(),
            15000u);
  EXPECT_EQ(rfl::json::write(std::string(5u << 20, 'S')).size(),
            (5u << 20) + 2u);

  std::unique_ptr<rfl::json::internal::DirectJsonBuf> migrated;
  std::thread prod([&]() {
    migrated = std::make_unique<rfl::json::internal::DirectJsonBuf>();
    std::string big(10000, 'M');
    migrated->append(big.data(), big.size());
  });
  prod.join();
  std::string extra(70000, 'N');
  migrated->append(extra.data(), extra.size());
  EXPECT_EQ(migrated->size(), 80000u);
  migrated.reset();

  std::string post_tls_out;
  std::thread t_tls([&] {
    struct PostTlsWriter {
      std::string* out_ptr;
      ~PostTlsWriter() {
        LargeDirectWriteObj obj;
        obj.items.assign(200, std::string(40, 'z'));
        *out_ptr = rfl::json::write(obj);
      }
    };
    static thread_local PostTlsWriter pw{&post_tls_out};
    (void)pw;
    LargeDirectWriteObj warm;
    warm.items.assign(200, std::string(40, 'a'));
    (void)rfl::json::write(warm);
  });
  t_tls.join();
  EXPECT_GT(post_tls_out.size(), 8000u);
}

// ===========================================================================
// 5. write(obj, std::string&) Reuse, Non-Bloat (1.2), Multi-Grow (1.1),
//    Aliasing (1.3) & Exception Safety (1.8)
// ===========================================================================
TEST(json, direct_write_into_reuse_aliasing_and_exceptions) {
  // Steady-state reuse, shrink, grow within cap, and multi-grow (5 KiB -> 200
  // KiB).
  LargeDirectWriteObj big;
  big.items.assign(250, std::string(60, 'x'));
  const std::string expected_big = rfl::json::write(big);
  ASSERT_GT(expected_big.size(), 15000u);

  std::string buf;
  rfl::json::write(big, buf);
  EXPECT_EQ(buf, expected_big);
  buf.reserve(expected_big.size() + 8192u);
  const char* ptr_keep = buf.data();
  const std::size_t cap_keep = buf.capacity();
  for (int i = 0; i < 3; ++i) {
    rfl::json::write(big, buf);
    EXPECT_EQ(buf, expected_big);
    EXPECT_EQ(buf.data(), ptr_keep);
    EXPECT_EQ(buf.capacity(), cap_keep);
  }
  LargeDirectWriteObj med;
  med.items.assign(100, std::string(50, 'm'));
  rfl::json::write(med, buf);
  EXPECT_EQ(buf.data(), ptr_keep);
  EXPECT_EQ(buf.capacity(), cap_keep);

  // Finding 1.1: direct-bound multi-grow (5 KiB -> 200 KiB) under C++20 &
  // C++23.
  {
    std::string mg(5000, 'q');
    LargeDirectWriteObj huge;
    huge.items.assign(3000, std::string(64, 'H'));
    const std::string expected_huge = rfl::json::write(huge);
    ASSERT_GT(expected_huge.size(), 190000u);
    rfl::json::write(huge, mg);
    EXPECT_EQ(mg, expected_huge);
  }

  // Finding 1.2: zero 6x-8x capacity bloat on reused-buffer vector<int64_t> &
  // 50 KiB sparsely-escaped string.
  {
    std::vector<std::int64_t> zeros(100000, 0);
    const std::string expected_z = rfl::json::write(zeros);
    std::string zbuf;
    rfl::json::write(zeros, zbuf);
    rfl::json::write(zeros, zbuf);
    EXPECT_EQ(zbuf, expected_z);
    EXPECT_LT(zbuf.capacity(), expected_z.size() * 2U);
  }
  {
    std::string esc50k(50000, 'a');
    esc50k[0] = '"';
    const std::string expected_e = rfl::json::write(esc50k);
    std::string ebuf;
    rfl::json::write(esc50k, ebuf);
    rfl::json::write(esc50k, ebuf);
    EXPECT_EQ(ebuf, expected_e);
    EXPECT_LT(ebuf.capacity(), expected_e.size() * 2U);
  }
  {
    std::string big_a(70000, 'a');
    big_a[100] = '"';
    big_a[50000] = '\n';
    std::string big_b(70000, 'b');
    big_b[200] = '\\';
    const FlatBigStr fbs{std::move(big_a), std::move(big_b)};
    const std::string js = rfl::json::write(fbs);
    EXPECT_EQ(js, write_via_dom(fbs));
    EXPECT_EQ(rfl::json::read<FlatBigStr>(js)->b, fbs.b);
  }

  // Finding 1.3: aliasing safety at BOTH small (<4 KiB) and large (>=4 KiB).
  for (std::size_t sz : {std::size_t{64}, std::size_t{5000}}) {
    std::string self_s(sz, 's');
    self_s[10] = '"';
    const std::string exp_self = rfl::json::write(self_s);
    rfl::json::write(self_s, self_s);
    EXPECT_EQ(self_s, exp_self);

    FlatBigStr sub{std::string(sz, 'a'), std::string(sz, 'b')};
    const std::string exp_sub = rfl::json::write(sub);
    rfl::json::write(sub, sub.a);
    EXPECT_EQ(sub.a, exp_sub);

    std::string sv_buf(sz, 'v');
    const std::string exp_sv = rfl::json::write(std::string_view(sv_buf));
    rfl::json::write(std::string_view(sv_buf), sv_buf);
    EXPECT_EQ(sv_buf, exp_sv);

    std::string ref_buf(sz, 'r');
    const std::string exp_ref = rfl::json::write(std::cref(ref_buf));
    rfl::json::write(std::cref(ref_buf), ref_buf);
    EXPECT_EQ(ref_buf, exp_ref);

    std::string sp_buf(sz, 'c');
    const std::string exp_sp =
        rfl::json::write(std::span<const char>(sp_buf.data(), sp_buf.size()));
    rfl::json::write(std::span<const char>(sp_buf.data(), sp_buf.size()),
                     sp_buf);
    EXPECT_EQ(sp_buf, exp_sp);

    std::string sp_str(sz, 'S');
    const std::string exp_sps =
        rfl::json::write(std::span<const std::string>(&sp_str, 1));
    rfl::json::write(std::span<const std::string>(&sp_str, 1), sp_str);
    EXPECT_EQ(sp_str, exp_sps);

    std::string opt_buf(sz, 'o');
    const std::optional<std::string_view> osv(opt_buf);
    const std::string exp_osv = rfl::json::write(osv);
    rfl::json::write(osv, opt_buf);
    EXPECT_EQ(opt_buf, exp_osv);

    std::string ren_buf(sz, 'w');
    const rfl::Rename<"k", std::string_view> rsv(ren_buf);
    const std::string exp_rsv = rfl::json::write(rsv);
    rfl::json::write(rsv, ren_buf);
    EXPECT_EQ(ren_buf, exp_rsv);

    std::string ptr_buf(sz, 'p');
    const std::string* raw_p = &ptr_buf;
    const std::string exp_raw = rfl::json::write<rfl::AllowRawPtrs>(raw_p);
    rfl::json::write<rfl::AllowRawPtrs>(raw_p, ptr_buf);
    EXPECT_EQ(ptr_buf, exp_raw);

    auto sh_p = std::make_shared<std::string>(sz, 'h');
    const std::string exp_sh = rfl::json::write(sh_p);
    rfl::json::write(sh_p, *sh_p);
    EXPECT_EQ(*sh_p, exp_sh);

    auto bx = rfl::Box<std::string>::make(sz, 'b');
    const std::string exp_bx = rfl::json::write(bx);
    rfl::json::write(bx, *bx);
    EXPECT_EQ(*bx, exp_bx);
  }

  // Finding 1.8: Exception safety across direct-bound, small, pretty, DOM &
  // Reflector.
  {
    LargeDirectWriteObj nan_obj = big;
    nan_obj.num = std::numeric_limits<double>::quiet_NaN();
    std::string ex_buf = expected_big;
    const std::size_t ex_cap = ex_buf.capacity();
    EXPECT_THROW(rfl::json::write(nan_obj, ex_buf), std::runtime_error);
    EXPECT_TRUE(ex_buf.empty());
    EXPECT_GE(ex_buf.capacity(), ex_cap);

    std::string small_buf = "prior_small";
    EXPECT_THROW(rfl::json::write(nan_obj, small_buf), std::runtime_error);
    EXPECT_EQ(small_buf, "prior_small");

    std::string pretty_buf = expected_big;
    EXPECT_THROW(rfl::json::write(nan_obj, pretty_buf, rfl::json::pretty),
                 std::runtime_error);
    EXPECT_EQ(pretty_buf, expected_big);

    std::string refl_buf = expected_big;
    EXPECT_THROW(rfl::json::write(ThrowingWriteRefl{1}, refl_buf),
                 std::runtime_error);
    EXPECT_TRUE(refl_buf.empty() || refl_buf == expected_big);
  }

  // Round 5 Audit A reuse-mode regression guards (A2, A3, A4, A7).
  {
    // A3: 1 MiB pre-reserved slack string grows in bounded steps without
    // reallocating or zero-filling the entire slack capacity.
    std::string slack;
    slack.reserve(std::size_t{1U} << 20);
    slack.assign(4096U, 'x');
    const char* const ptr_slack = slack.data();
    const std::size_t cap_slack = slack.capacity();
    const std::string pay(5000U, 'p');
    rfl::json::write(pay, slack);
    EXPECT_EQ(slack, rfl::json::write(pay));
    EXPECT_EQ(slack.data(), ptr_slack);
    EXPECT_EQ(slack.capacity(), cap_slack);

    // A4: escape on the very last byte of a 50 KiB string in exact-fit buffer
    // stays in-place with zero capacity bloat / spill.
    std::string tail_esc(50000U, 'a');
    tail_esc.back() = '"';
    const std::string exp_tail = rfl::json::write(tail_esc);
    std::string tbuf(exp_tail.size(), ' ');
    const char* const tptr = tbuf.data();
    const std::size_t tcap = tbuf.capacity();
    rfl::json::write(tail_esc, tbuf);
    EXPECT_EQ(tbuf, exp_tail);
    EXPECT_EQ(tbuf.data(), tptr);
    EXPECT_EQ(tbuf.capacity(), tcap);

    // A2: standalone vector<bool>, vector<string>, vector<int64_t> exact-fit
    // reuse preserves buffer pointer & capacity without spilling.
    std::vector<bool> vb(20000U, false);
    for (std::size_t i = 0; i < vb.size(); i += 2) vb[i] = true;
    const std::string exp_vb = rfl::json::write(vb);
    std::string vbbuf(exp_vb.size(), ' ');
    const char* const vbptr = vbbuf.data();
    const std::size_t vbcap = vbbuf.capacity();
    rfl::json::write(vb, vbbuf);
    EXPECT_EQ(vbbuf, exp_vb);
    EXPECT_EQ(vbbuf.data(), vbptr);
    EXPECT_EQ(vbbuf.capacity(), vbcap);

    const std::vector<std::string> vs{std::string(5000U, 's')};
    const std::string exp_vs = rfl::json::write(vs);
    std::string vsbuf(exp_vs.size(), ' ');
    const char* const vsptr = vsbuf.data();
    const std::size_t vscap = vsbuf.capacity();
    rfl::json::write(vs, vsbuf);
    EXPECT_EQ(vsbuf, exp_vs);
    EXPECT_EQ(vsbuf.data(), vsptr);
    EXPECT_EQ(vsbuf.capacity(), vscap);

    const std::vector<std::int64_t> vi(50000U, 0);
    const std::string exp_vi = rfl::json::write(vi);
    std::string vibuf(exp_vi.size(), ' ');
    const char* const viptr = vibuf.data();
    const std::size_t vicap = vibuf.capacity();
    rfl::json::write(vi, vibuf);
    EXPECT_EQ(vibuf, exp_vi);
    EXPECT_EQ(vibuf.data(), viptr);
    EXPECT_EQ(vibuf.capacity(), vicap);

    // A7: DirectJsonBuf::write_{u64,i64,double}_slow exact-fit tail (<24/<48B).
    std::vector<double> vd(2000U, 1.5);
    const std::string exp_vd = rfl::json::write(vd);
    std::string vdbuf(exp_vd.size(), ' ');
    const char* const vdptr = vdbuf.data();
    rfl::json::write(vd, vdbuf);
    EXPECT_EQ(vdbuf, exp_vd);
    EXPECT_EQ(vdbuf.data(), vdptr);

    // Validator & incomplete-pointer aliasing hygiene.
    std::string val_s(5000U, 'v');
    const rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> val_wrap(
        val_s);
    EXPECT_FALSE(
        rfl::internal::direct::direct_output_may_alias(val_wrap, val_s));
    const rfl::Validator<std::string_view, rfl::Size<rfl::Minimum<1>>>
        val_sv_wrap{std::string_view(val_s)};
    EXPECT_TRUE(
        rfl::internal::direct::direct_output_may_alias(val_sv_wrap, val_s));
    const IncompleteImFont* inc_ptr = nullptr;
    EXPECT_FALSE(
        rfl::internal::direct::direct_output_may_alias(inc_ptr, val_s));
  }
}

// ===========================================================================
// 6. Waves 2-3 & Conformance Suite Regression Guards
//    (LR-1, W2-R1, R1, W2-R2, W2-R3, W3-A1, NEW-1)
// ===========================================================================
TEST(json, direct_waves23_and_conformance_regressions) {
  // LR-1: Incomplete/forward-declared types inside rfl::Skip<...> compile &
  // roundtrip cleanly on both compact and pretty paths.
  {
    const ImGuiSkipCfg cfg{"dock"};
    EXPECT_EQ(rfl::json::write(cfg), R"({"name":"dock"})");
    EXPECT_EQ(rfl::json::write(cfg), write_via_dom(cfg));
    EXPECT_NE(rfl::json::write(cfg, rfl::json::pretty).find('\n'),
              std::string::npos);
    auto r = rfl::json::read<ImGuiSkipCfg>(R"({"name":"viewport"})");
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->name, "viewport");
    EXPECT_EQ(r->font.value(), nullptr);
    auto rv = rfl::json::read<std::vector<ImGuiSkipCfg>>(
        R"([{"name":"a"},{"name":"b"}])");
    ASSERT_TRUE(rv.has_value());
    ASSERT_EQ(rv->size(), 2u);
    EXPECT_EQ((*rv)[1].name, "b");
  }

  // W2-R1: [[no_unique_address]] non-zero-field aggregate is NOT misclassified
  // as a 0-field struct.
  {
    static_assert(std::is_empty_v<NuaHolder>);
    static_assert(rfl::num_fields<NuaHolder> == 1);
    static_assert(!rfl::internal::direct::is_direct_empty_struct_v<NuaHolder>);
    EXPECT_EQ(rfl::json::write(NuaHolder{}), R"({"e":{}})");
    EXPECT_EQ(rfl::json::write(NuaHolder{}), write_via_dom(NuaHolder{}));
    EXPECT_FALSE(rfl::json::read<NuaHolder>("{}").has_value());
    EXPECT_FALSE(read_via_dom<NuaHolder>("{}").has_value());
    EXPECT_TRUE(rfl::json::read<NuaHolder>(R"({"e":{}})").has_value());

    using NuaTU = rfl::TaggedUnion<"k", NuaHolder, EmptyLeaf>;
    EXPECT_EQ(rfl::json::write(NuaTU{NuaHolder{}}),
              R"({"k":"NuaHolder","e":{}})");
    EXPECT_EQ(rfl::json::write(NuaTU{EmptyLeaf{}}), R"({"k":"EmptyLeaf"})");
    EXPECT_TRUE(
        rfl::json::read<NuaTU>(R"({"k":"NuaHolder","e":{}})").has_value());
    EXPECT_FALSE(rfl::json::read<NuaTU>(R"({"k":"NuaHolder"})").has_value());
  }

  // W2-R2: Empty-string TaggedUnion<"", ...> discriminator (first, non-first,
  // whitespace before ':', duplicate key into ExtraFields, and NoExtraFields).
  {
    for (const std::string& js :
         {std::string(R"({"":"EmptyDiscA","x":42})"),
          std::string(R"({"x":42,"":"EmptyDiscA"})"),
          std::string(R"({"" : "EmptyDiscA","x":42})"),
          std::string(R"({"x":42,"":"EmptyDiscA","":7})"),
          std::string(R"({"y":"hi","":"EmptyDiscB"})")}) {
      auto d = rfl::json::read<EmptyDiscTU>(js);
      auto y = read_via_dom<EmptyDiscTU>(js);
      ASSERT_EQ(d.has_value(), y.has_value()) << js;
      ASSERT_TRUE(d.has_value());
      EXPECT_EQ(rfl::json::write(*d), rfl::json::write(*y)) << js;
    }
    using VEmptyDisc = std::variant<EmptyDiscTU, rfl::Generic>;
    const std::string js_nf = R"({"x":42,"":"EmptyDiscA"})";
    auto dv = rfl::json::read<VEmptyDisc, rfl::NoExtraFields>(js_nf);
    auto yv = read_via_dom<VEmptyDisc, rfl::NoExtraFields>(js_nf);
    ASSERT_TRUE(dv.has_value() && yv.has_value());
    EXPECT_EQ(dv->index(), 0u);
    EXPECT_EQ(dv->index(), yv->index());
  }

  // W2-R3: Default-seeded ExtraFields MUST be cleared when DefaultIfMissing
  // is NOT active, and preserved when DefaultIfMissing IS active.
  {
    auto d = rfl::json::read<SeededExtra>(R"({"x":1})");
    auto y = read_via_dom<SeededExtra>(R"({"x":1})");
    ASSERT_TRUE(d.has_value() && y.has_value());
    EXPECT_TRUE(d->extra.empty());
    EXPECT_EQ(d->extra.size(), y->extra.size());

    auto dd = rfl::json::read<SeededExtra, rfl::DefaultIfMissing>(R"({"x":1})");
    auto yd = read_via_dom<SeededExtra, rfl::DefaultIfMissing>(R"({"x":1})");
    ASSERT_TRUE(dd.has_value() && yd.has_value());
    ASSERT_EQ(dd->extra.size(), 1u);
    EXPECT_EQ(dd->extra.get("seed").value(), 99);
    EXPECT_EQ(dd->extra.size(), yd->extra.size());
  }

  // W3-A1: const-qualified map values & variant alternatives (copyable +
  // move-only).
  {
    auto m1 =
        rfl::json::read<std::map<std::string, const std::unique_ptr<int>>>(
            R"({"a":1,"b":null,"c":3})");
    ASSERT_TRUE(m1.has_value());
    ASSERT_EQ(m1->size(), 3u);
    EXPECT_EQ(*m1->at("a"), 1);
    EXPECT_EQ(m1->at("b"), nullptr);
    EXPECT_EQ(*m1->at("c"), 3);

    auto m2 =
        rfl::json::read<std::unordered_map<std::string, const rfl::Box<int>>>(
            R"({"k":42})");
    ASSERT_TRUE(m2.has_value());
    EXPECT_EQ(*m2->at("k"), 42);

    auto m3 = rfl::json::read<std::map<std::string, const int>>(R"({"x":7})");
    ASSERT_TRUE(m3.has_value());
    EXPECT_EQ(m3->at("x"), 7);

    using VConstInt = std::variant<const int, std::string>;
    auto v1 = rfl::json::read<VConstInt>("19");
    auto v1_y = read_via_dom<VConstInt>("19");
    ASSERT_TRUE(v1.has_value() && v1_y.has_value());
    ASSERT_EQ(v1->index(), 0u);
    EXPECT_EQ(std::get<0>(*v1), 19);

    using RVConstStr = rfl::Variant<const std::string, int>;
    auto v2 = rfl::json::read<RVConstStr>(R"("const_alt")");
    auto v2_y = read_via_dom<RVConstStr>(R"("const_alt")");
    ASSERT_TRUE(v2.has_value() && v2_y.has_value());
    EXPECT_EQ(rfl::get<0>(*v2), "const_alt");
  }

  // NEW-1: DefaultVal<InnerWithExtra> / Rename<InnerWithExtra> /
  // optional<InnerWithExtra> compile & parity (fixed upstream in
  // is_atomic.hpp).
  {
    static_assert(!rfl::atomic::is_atomic_v<InnerWithExtra>);
    static_assert(!rfl::atomic::is_atomic_v<rfl::ExtraFields<int>>);
    const std::string js =
        R"({"def_inner":{"a":1,"k":2},"ren_inner":{"a":3,"m":4},"opt_inner":{"a":5,"n":6}})";
    auto d = rfl::json::read<OuterWrappedExtra>(js);
    auto y = read_via_dom<OuterWrappedExtra>(js);
    ASSERT_TRUE(d.has_value() && y.has_value());
    EXPECT_EQ(d->def_inner.value().a, 1);
    EXPECT_EQ(d->def_inner.value().extra.get("k").value(), 2);
    EXPECT_EQ(d->ren_inner.value().a, 3);
    EXPECT_EQ(d->ren_inner.value().extra.get("m").value(), 4);
    ASSERT_TRUE(d->opt_inner.has_value());
    EXPECT_EQ(d->opt_inner->a, 5);
    EXPECT_EQ(d->opt_inner->extra.get("n").value(), 6);
    EXPECT_EQ(rfl::json::write(*d), write_via_dom(*y));
  }
}

struct FloatUnderflowA {
  double x = 0.0;
};
struct FloatUnderflowB {};

struct StatefulRejectRefl {
  int v = 0;
  inline static int calls = 0;
};

struct StatefulThrowRefl {
  int v = 0;
  inline static int calls = 0;
};

struct StatefulIntCmp {
  bool reverse = false;
  bool operator()(const int _a, const int _b) const noexcept {
    return reverse ? (_a > _b) : (_a < _b);
  }
};

struct StatefulStrCmp {
  bool reverse = false;
  bool operator()(const std::string& _a, const std::string& _b) const noexcept {
    return reverse ? (_a > _b) : (_a < _b);
  }
};

struct DefaultIfMissingStatefulContainers {
  std::set<int, StatefulIntCmp> s =
      std::set<int, StatefulIntCmp>({9, 8}, StatefulIntCmp{/*reverse=*/true});
  std::map<std::string, int, StatefulStrCmp> m =
      std::map<std::string, int, StatefulStrCmp>(
          {{"z", 1}}, StatefulStrCmp{/*reverse=*/true});
};

}  // namespace test_direct_json_codec

namespace rfl {

template <>
struct Reflector<test_direct_json_codec::StatefulRejectRefl> {
  using ReflType = int;
  static Result<test_direct_json_codec::StatefulRejectRefl> to(const int _v) {
    ++test_direct_json_codec::StatefulRejectRefl::calls;
    if (test_direct_json_codec::StatefulRejectRefl::calls == 1) {
      return error("rejected_first_call");
    }
    return test_direct_json_codec::StatefulRejectRefl{_v};
  }
};

template <>
struct Reflector<test_direct_json_codec::StatefulThrowRefl> {
  using ReflType = int;
  static test_direct_json_codec::StatefulThrowRefl to(const int _v) {
    ++test_direct_json_codec::StatefulThrowRefl::calls;
    if (test_direct_json_codec::StatefulThrowRefl::calls == 1) {
      throw std::runtime_error("threw_first_call");
    }
    return test_direct_json_codec::StatefulThrowRefl{_v};
  }
};

}  // namespace rfl

namespace test_direct_json_codec {

TEST(json, direct_round2_base_stack_regressions) {
  // 1. GCC 13 argument evaluation order in scan_f64_{fast,hot}: underflowing
  // decimal with 330 fractional zeros must match yyjson variant selection.
  {
    using V = std::variant<FloatUnderflowA, FloatUnderflowB>;
    const std::string underflow_js =
        std::string(R"({"x":0.)") + std::string(330, '0') + "1}";
    const auto d = rfl::json::read<V>(underflow_js);
    const auto y = read_via_dom<V>(underflow_js);
    ASSERT_EQ(d.has_value(), y.has_value());
    if (d.has_value()) {
      EXPECT_EQ(d->index(), y->index());
    }
  }

  // 2. Failed stateful Reflector::to must run exactly once (never retried via
  // DOM fallback to turn rejection into success).
  {
    StatefulRejectRefl::calls = 0;
    const auto r_root = rfl::json::read<StatefulRejectRefl>("7");
    EXPECT_FALSE(r_root.has_value());
    EXPECT_EQ(StatefulRejectRefl::calls, 1);
    if (!r_root.has_value()) {
      EXPECT_NE(r_root.error().what().find("rejected_first_call"),
                std::string::npos);
    }

    struct Holder {
      StatefulRejectRefl item;
    };
    StatefulRejectRefl::calls = 0;
    const auto r_struct = rfl::json::read<Holder>(R"({"item":7})");
    EXPECT_FALSE(r_struct.has_value());
    EXPECT_EQ(StatefulRejectRefl::calls, 1);
    if (!r_struct.has_value()) {
      EXPECT_NE(r_struct.error().what().find("rejected_first_call"),
                std::string::npos);
    }

    struct ThrowHolder {
      StatefulThrowRefl item;
    };
    StatefulThrowRefl::calls = 0;
    const auto r_throw = rfl::json::read<ThrowHolder>(R"({"item":7})");
    EXPECT_FALSE(r_throw.has_value());
    EXPECT_EQ(StatefulThrowRefl::calls, 1);
    if (!r_throw.has_value()) {
      EXPECT_NE(r_throw.error().what().find("threw_first_call"),
                std::string::npos);
    }
  }

  // 3. DefaultIfMissing resets stateful comparators on supplied containers.
  {
    const std::string js = R"({"s":[3,1,2],"m":{"b":2,"a":1}})";
    const auto d = rfl::json::read<DefaultIfMissingStatefulContainers,
                                   rfl::DefaultIfMissing>(js);
    const auto y =
        read_via_dom<DefaultIfMissingStatefulContainers, rfl::DefaultIfMissing>(
            js);
    ASSERT_TRUE(d.has_value() && y.has_value());
    EXPECT_FALSE(d->s.key_comp().reverse);
    EXPECT_FALSE(y->s.key_comp().reverse);
    EXPECT_EQ(std::vector<int>(d->s.begin(), d->s.end()),
              std::vector<int>({1, 2, 3}));
    EXPECT_FALSE(d->m.key_comp().reverse);
    EXPECT_FALSE(y->m.key_comp().reverse);
    ASSERT_EQ(d->m.size(), 2u);
    EXPECT_EQ(d->m.begin()->first, "a");
  }
}

#ifdef RFL_JSON_FLAGS_HPP_
struct StrictNestedInfRefl {
  bool inner_strict_rejected = false;
  double v = 0.0;
};

struct NonDefaultCtorItem {
  int x;
  explicit NonDefaultCtorItem(int _x) : x(_x) {}
};

struct TagReflPayload {
  int x = 0;
};

struct TagReflInner {
  using ReflectionType = TagReflPayload;
  int x = 0;
  TagReflInner() = default;
  explicit TagReflInner(const ReflectionType& _r) : x(_r.x) {}
  ReflectionType reflection() const { return ReflectionType{x}; }
};

struct TagPlainOther {
  int y = 0;
};

}  // namespace test_direct_json_codec

namespace rfl {
template <>
struct Reflector<test_direct_json_codec::StrictNestedInfRefl> {
  using ReflType = double;
  static test_direct_json_codec::StrictNestedInfRefl to(const double _v) {
    const auto inner = rfl::json::read<double>("NaN");
    return test_direct_json_codec::StrictNestedInfRefl{!inner.has_value(), _v};
  }
};
}  // namespace rfl

namespace test_direct_json_codec {

namespace {
template <std::size_t... _is>
auto make_tuple_130_type(std::index_sequence<_is...>)
    -> std::tuple<decltype((void)_is, int{})...>;
using Tuple130 = decltype(make_tuple_130_type(std::make_index_sequence<130>{}));
}  // namespace

TEST(json, native_dom_regressions) {
  // 1. P0: ExtraFields as value in optional/vector never dereferences null diag
  // fn ptr.
  {
    const auto r1 = rfl::json::read<std::optional<rfl::ExtraFields<int>>>("0");
    EXPECT_FALSE(r1.has_value());
    const auto r2 = rfl::json::read<std::vector<rfl::ExtraFields<int>>>("[0]");
    EXPECT_FALSE(r2.has_value());
  }

  // 2. P0: GCC 13 -fsanitize=undefined consteval struct with rfl::Skip<int> +
  // DefaultIfMissing.
  {
    struct S2 {
      rfl::Skip<int> s = 1;
      int x = 0;
    };
    const auto r = rfl::json::read<S2, rfl::DefaultIfMissing>(R"({"x":1})");
    ASSERT_TRUE(r.has_value()) << r.error().what();
    EXPECT_EQ(r->x, 1);
    EXPECT_EQ(r->s.value(), 1);
  }

  // 3. P0/P1: Depth bounds — 520-deep valid RecursivePtr succeeds; 1200-deep
  // valid RecursivePtr and 25,000-deep RecursiveVec bomb return clean depth
  // error with zero stack overflow.
  {
    struct RecursivePtr {
      int val = 0;
      std::unique_ptr<RecursivePtr> next;
    };
    auto make_ptr_json = [](int _depth) {
      std::string s;
      s.reserve(static_cast<std::size_t>(_depth) * 18U + 8U);
      for (int i = 0; i < _depth; ++i) s += R"({"val":1,"next":)";
      s += "null";
      s.append(static_cast<std::size_t>(_depth), '}');
      return s;
    };
    const auto ok520 = rfl::json::read<RecursivePtr>(make_ptr_json(520));
    ASSERT_TRUE(ok520.has_value()) << ok520.error().what();

    const auto deep1200 = rfl::json::read<RecursivePtr>(make_ptr_json(1200));
    ASSERT_FALSE(deep1200.has_value());
    EXPECT_NE(deep1200.error().what().find("depth"), std::string::npos);

    struct RecursiveVec {
      std::vector<RecursiveVec> children;
    };
    std::string bomb;
    bomb.reserve(25000U * 15U + 8U);
    for (int i = 0; i < 25000; ++i) bomb += R"({"children":[)";
    bomb += "123";
    for (int i = 0; i < 25000; ++i) bomb += "]}";
    const auto bombed = rfl::json::read<RecursiveVec>(bomb);
    ASSERT_FALSE(bombed.has_value());
    EXPECT_NE(bombed.error().what().find("depth"), std::string::npos);
  }

  // 4. P1: 10,000-deep Generic parse & iterative teardown without stack
  // overflow.
  {
    std::string deep;
    deep.reserve(10000U * 6U + 4U);
    for (int i = 0; i < 10000; ++i) deep += R"({"a":[)";
    deep += "1";
    for (int i = 0; i < 10000; ++i) deep += "]}";
    const auto g = rfl::json::read<rfl::Generic>(deep);
    ASSERT_TRUE(g.has_value()) << g.error().what();
  }

  // 5. P1: std::array<const int, 1> succeeds.
  {
    const auto a = rfl::json::read<std::array<const int, 1>>("[7]");
    ASSERT_TRUE(a.has_value()) << a.error().what();
    EXPECT_EQ((*a)[0], 7);
  }

  // 6. P1: Tuple > 128 elements compiles and diagnoses cleanly.
  {
    const auto bad = rfl::json::read<Tuple130>("[1,2]");
    EXPECT_FALSE(bad.has_value());
  }

  // 7. P1/P2: Tuple Box<NonDefault>, NoOptionals missing elem, and first-error
  // parity.
  {
    using BoxTup = std::tuple<rfl::Box<NonDefaultCtorItem>>;
    const auto bt = rfl::json::read<BoxTup>(R"([{"x":9}])");
    ASSERT_TRUE(bt.has_value()) << bt.error().what();
    EXPECT_EQ(std::get<0>(*bt)->x, 9);

    using OptTup = std::tuple<std::optional<int>>;
    const auto no_opt_d = rfl::json::read<OptTup, rfl::NoOptionals>("[]");
    const auto no_opt_dom = read_via_dom<OptTup, rfl::NoOptionals>("[]");
    ASSERT_FALSE(no_opt_d.has_value());
    ASSERT_FALSE(no_opt_dom.has_value());
    EXPECT_EQ(no_opt_d.error().what(), no_opt_dom.error().what());

    using TwoIntTup = std::tuple<int, int>;
    const auto first_d = rfl::json::read<TwoIntTup>(R"(["a","b"])");
    const auto first_dom = read_via_dom<TwoIntTup>(R"(["a","b"])");
    ASSERT_FALSE(first_d.has_value());
    ASSERT_FALSE(first_dom.has_value());
    EXPECT_EQ(first_d.error().what(), first_dom.error().what());
  }

  // 8. P1: allow_inf_and_nan read parity across variants, vectors, Generic,
  // and skipped fields.
  {
    using V = std::variant<double, std::string>;
    for (const char* lit :
         {"NaN", "Infinity", "+Infinity", "-Infinity", "nan"}) {
      const auto r = rfl::json::read<V>(lit, rfl::json::allow_inf_and_nan);
      ASSERT_TRUE(r.has_value())
          << "lit=" << lit << " err=" << r.error().what();
      EXPECT_EQ(r->index(), 0u) << "lit=" << lit;
    }
    const auto vvec = rfl::json::read<std::vector<double>>(
        "[NaN, Infinity, -Infinity, +Infinity, nan]",
        rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(vvec.has_value()) << vvec.error().what();
    ASSERT_EQ(vvec->size(), 5u);
    EXPECT_TRUE(std::isnan((*vvec)[0]));
    EXPECT_TRUE(std::isinf((*vvec)[1]) && (*vvec)[1] > 0);
    EXPECT_TRUE(std::isinf((*vvec)[2]) && (*vvec)[2] < 0);
    EXPECT_TRUE(std::isinf((*vvec)[3]) && (*vvec)[3] > 0);
    EXPECT_TRUE(std::isnan((*vvec)[4]));

    const auto gnan =
        rfl::json::read<rfl::Generic>("nan", rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(gnan.has_value()) << gnan.error().what();
    EXPECT_TRUE(std::isnan(gnan->to_double().value()));

    struct Simple {
      int a = 0;
      std::string b;
    };
    const auto sk1 = rfl::json::read<Simple>(
        R"({"a":1,"b":"ok","u":-Infinity,"v":nan,"w":+Infinity})",
        rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(sk1.has_value()) << sk1.error().what();
    EXPECT_EQ(sk1->a, 1);
    EXPECT_EQ(sk1->b, "ok");
  }

  // 9. P1: allow_inf_and_nan write parity across bounded vectors, flat
  // structs, pairs, NamedTuple, and TaggedUnion.
  {
    const double qnan = std::numeric_limits<double>::quiet_NaN();
    const double pinf = std::numeric_limits<double>::infinity();
    EXPECT_EQ(rfl::json::write(std::vector<double>{qnan, pinf, -pinf},
                               rfl::json::allow_inf_and_nan),
              "[NaN,Infinity,-Infinity]");
    struct FlatDouble {
      double x;
      double y;
    };
    EXPECT_EQ(
        rfl::json::write(FlatDouble{qnan, -pinf}, rfl::json::allow_inf_and_nan),
        R"({"x":NaN,"y":-Infinity})");
    struct FlatStrDouble {
      std::string s;
      double x;
    };
    EXPECT_EQ(rfl::json::write(FlatStrDouble{"hi", pinf},
                               rfl::json::allow_inf_and_nan),
              R"({"s":"hi","x":Infinity})");
    EXPECT_EQ(rfl::json::write(std::pair<double, double>{qnan, pinf},
                               rfl::json::allow_inf_and_nan),
              "[NaN,Infinity]");
    const auto nt = rfl::make_named_tuple(rfl::make_field<"v">(qnan));
    EXPECT_EQ(rfl::json::write(nt, rfl::json::allow_inf_and_nan),
              R"({"v":NaN})");
  }

  // 10. P2: Strict nested read does not inherit outer allow_inf_and_nan.
  {
    const auto r = rfl::json::read<StrictNestedInfRefl>(
        "NaN", rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(r.has_value()) << r.error().what();
    EXPECT_TRUE(r->inner_strict_rejected);
    EXPECT_TRUE(std::isnan(r->v));
  }

  // 11. P2: Flagged NoExtraFields + FailFast validates syntax before returning
  // unused key error.
  {
    struct Small {
      int a = 0;
    };
    const auto r = rfl::json::read<Small, rfl::NoExtraFields, rfl::FailFast>(
        R"({"extra":1,BROKEN)", rfl::json::allow_comments);
    ASSERT_FALSE(r.has_value());
    EXPECT_NE(r.error().what().find("Could not parse document"),
              std::string::npos);
  }

  // 12. P2: Unterminated block comments on exact 2-byte buffers (no pointer
  // UB).
  {
    const auto r1 =
        rfl::json::read<int>(std::string("/*"), rfl::json::allow_comments);
    EXPECT_FALSE(r1.has_value());
    const auto r2 = rfl::json::read<std::vector<int>>(
        std::string("[1,/*"), test_json_dom::comments_and_trailing_commas);
    EXPECT_FALSE(r2.has_value());
  }

  // 13. P2: TaggedUnion non-direct alt under NoExtraFields emits no spurious
  // unused discriminator error.
  {
    using TU = rfl::TaggedUnion<"kind", TagReflInner, TagPlainOther>;
    const std::string bad = R"({"kind":"TagReflInner","x":"not_int"})";
    const auto d = rfl::json::read<TU, rfl::NoExtraFields>(bad);
    const auto dom = read_via_dom<TU, rfl::NoExtraFields>(bad);
    ASSERT_FALSE(d.has_value());
    ASSERT_FALSE(dom.has_value());
    EXPECT_EQ(d.error().what().find("Value named 'kind' not used"),
              std::string::npos);
    EXPECT_EQ(d.error().what(), dom.error().what());
  }

  // 14. P2: Oversized integer > UINT64_MAX returns cast error matching DOM.
  {
    const auto u_d = rfl::json::read<std::uint64_t>("18446744073709551616");
    const auto u_dom = read_via_dom<std::uint64_t>("18446744073709551616");
    ASSERT_FALSE(u_d.has_value() || u_dom.has_value());
    EXPECT_EQ(u_d.error().what(), u_dom.error().what());

    const auto i_d = rfl::json::read<std::int64_t>("18446744073709551616");
    const auto i_dom = read_via_dom<std::int64_t>("18446744073709551616");
    ASSERT_FALSE(i_d.has_value() || i_dom.has_value());
    EXPECT_EQ(i_d.error().what(), i_dom.error().what());
  }
}

namespace enum_canon_test {
enum class Mode { Alpha = 1, Beta = 2 };

struct PlainSub {
  std::optional<rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>> name;
  rfl::Omittable<rfl::json::Raw> payload;
};

struct PlainOuter {
  rfl::Flatten<PlainSub> sub;
  rfl::Validator<double, rfl::Minimum<0.0>, rfl::Maximum<1.0>> gain = 0.5;
  rfl::Skip<std::shared_ptr<IncompleteImFont>> font;
};

struct EnumSub {
  Mode mode = Mode::Alpha;
};

struct EnumOuter {
  rfl::Flatten<EnumSub> sub;
  int id = 0;
};

struct CyclicWithEnum {
  std::vector<CyclicWithEnum> children;
  Mode mode = Mode::Alpha;
};

struct Wide20 {
  int f00 = 0, f01 = 0, f02 = 0, f03 = 0, f04 = 0;
  int f05 = 0, f06 = 0, f07 = 0, f08 = 0, f09 = 0;
  int f10 = 0, f11 = 0, f12 = 0, f13 = 0, f14 = 0;
  int f15 = 0, f16 = 0, f17 = 0, f18 = 0, f19 = 0;
};
}  // namespace enum_canon_test

TEST(json, direct_enum_processor_canonicalization_and_wide_struct) {
  using namespace enum_canon_test;
  using PlainNT = rfl::NamedTuple<rfl::Field<"a", int>,
                                  rfl::Field<"b", std::string>>;
  using EnumNT =
      rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"m", Mode>>;

  // Enum-free DTOs collapse Processors<EnumNamesOnly> -> Processors<>.
  static_assert(
      std::is_same_v<rfl::json::internal::direct_json_reader_processors_t<
                         PlainOuter, rfl::EnumNamesOnly>,
                     rfl::Processors<>>);
  static_assert(
      std::is_same_v<rfl::json::internal::direct_json_reader_processors_t<
                         PlainNT, rfl::EnumNamesOnly>,
                     rfl::Processors<>>);
  static_assert(
      std::is_same_v<rfl::json::internal::direct_json_reader_processors_t<
                         rfl::Object<int>, rfl::EnumNamesOnly>,
                     rfl::Processors<>>);

  // Enum-bearing DTOs preserve EnumNamesOnly across every wrapper/container.
  static_assert(
      std::is_same_v<rfl::json::internal::direct_json_reader_processors_t<
                         EnumOuter, rfl::EnumNamesOnly>,
                     rfl::Processors<rfl::EnumNamesOnly>>);
  static_assert(
      std::is_same_v<rfl::json::internal::direct_json_reader_processors_t<
                         EnumNT, rfl::EnumNamesOnly>,
                     rfl::Processors<rfl::EnumNamesOnly>>);
  static_assert(
      std::is_same_v<rfl::json::internal::direct_json_reader_processors_t<
                         rfl::Object<Mode>, rfl::EnumNamesOnly>,
                     rfl::Processors<rfl::EnumNamesOnly>>);
  static_assert(
      std::is_same_v<rfl::json::internal::direct_json_reader_processors_t<
                         CyclicWithEnum, rfl::EnumNamesOnly>,
                     rfl::Processors<rfl::EnumNamesOnly>>);

  // Runtime check: EnumNamesOnly still rejects numeric enum values on
  // flattened enum DTOs while accepting valid names and enum-free DTOs.
  const auto ok_plain = rfl::json::read<PlainOuter, rfl::EnumNamesOnly>(
      R"({"name":"mic","payload":{"k":1},"gain":0.75})");
  ASSERT_TRUE(ok_plain.has_value());
  EXPECT_EQ(ok_plain->sub.value().name->value(), "mic");
  EXPECT_EQ(ok_plain->gain.value(), 0.75);

  const auto bad_enum = rfl::json::read<EnumOuter, rfl::EnumNamesOnly>(
      R"({"mode":"1","id":7})");
  EXPECT_FALSE(bad_enum.has_value());
  const auto ok_enum = rfl::json::read<EnumOuter, rfl::EnumNamesOnly>(
      R"({"mode":"Beta","id":7})");
  ASSERT_TRUE(ok_enum.has_value());
  EXPECT_EQ(ok_enum->sub.value().mode, Mode::Beta);
  EXPECT_EQ(ok_enum->id, 7);

  // Wide >16 field struct exercises WideFieldDispatcher in-order,
  // out-of-order, and diagnostic paths.
  const std::string wide_json =
      R"({"f19":19,"f00":0,"f18":18,"f01":1,"f17":17,"f02":2,"f16":16,"f03":3,"f15":15,"f04":4,"f14":14,"f05":5,"f13":13,"f06":6,"f12":12,"f07":7,"f11":11,"f08":8,"f10":10,"f09":9})";
  const auto wide_ok = rfl::json::read<Wide20>(wide_json);
  ASSERT_TRUE(wide_ok.has_value());
  EXPECT_EQ(wide_ok->f00, 0);
  EXPECT_EQ(wide_ok->f16, 16);
  EXPECT_EQ(wide_ok->f19, 19);

  const auto wide_bad = rfl::json::read<Wide20>(
      R"({"f00":0,"f01":1,"f02":2,"f03":3,"f04":4,"f05":5,"f06":6,"f07":7,"f08":8,"f09":9,"f10":10,"f11":11,"f12":12,"f13":13,"f14":14,"f15":15,"f16":16,"f17":"oops","f18":18,"f19":19})");
  const auto wide_dom = read_via_dom<Wide20>(
      R"({"f00":0,"f01":1,"f02":2,"f03":3,"f04":4,"f05":5,"f06":6,"f07":7,"f08":8,"f09":9,"f10":10,"f11":11,"f12":12,"f13":13,"f14":14,"f15":15,"f16":16,"f17":"oops","f18":18,"f19":19})");
  ASSERT_FALSE(wide_bad.has_value() || wide_dom.has_value());
  EXPECT_EQ(wide_bad.error().what(), wide_dom.error().what());
}

namespace root_driver_test {
using NonEmptyStr = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;

struct NonDefaultSlotsDto {
  std::optional<NonEmptyStr> opt_a;
  std::optional<NonEmptyStr> opt_b;
  rfl::Omittable<NonEmptyStr> omit_c;
  NonEmptyStr req_d;
};

struct NonDefaultWithThrowDto {
  std::optional<NonEmptyStr> opt_a;
  NonEmptyStr req_b;
  StatefulThrowRefl boom;
};

struct OutlinedFiveFieldDto {
  std::string f1;
  std::string f2;
  std::string f3;
  std::string f4;
  std::string f5;
};
}  // namespace root_driver_test

TEST(json, direct_root_driver_and_nondefault_optional_slots) {
  using namespace root_driver_test;

  // Omitted optional fields, explicit null, Omittable<Validator>, and heap
  // strings (>15 chars) exercising read_optional_nondefault_slot +
  // DirectFlatSlotsImpl::~DirectFlatSlotsImpl + RawSlotAdoptGuard.
  const std::string long_a(48, 'a');
  const std::string long_d(48, 'd');
  const std::string valid_js =
      R"({"opt_b":null,"omit_c":")" + long_a + R"(","req_d":")" + long_d +
      R"("})";
  const auto ok = rfl::json::read<NonDefaultSlotsDto>(valid_js);
  ASSERT_TRUE(ok.has_value()) << ok.error().what();
  EXPECT_FALSE(ok->opt_a.has_value());
  EXPECT_FALSE(ok->opt_b.has_value());
  ASSERT_TRUE(ok->omit_c.has_value());
  EXPECT_EQ(ok->omit_c->value(), long_a);
  EXPECT_EQ(ok->req_d.value(), long_d);

  // Explicit null for Omittable<NonEmptyStr> must still be rejected.
  const auto bad_omit_null = rfl::json::read<NonDefaultSlotsDto>(
      R"({"omit_c":null,"req_d":"hello_world_long_string"})");
  EXPECT_FALSE(bad_omit_null.has_value());

  // Trailing garbage after a valid non-default-constructible root struct must
  // destroy the already-constructed object cleanly (ASan leak check) and match
  // DOM error behavior.
  const std::string trailing_js = valid_js + " GARBAGE";
  const auto trailing = rfl::json::read<NonDefaultSlotsDto>(trailing_js);
  EXPECT_FALSE(trailing.has_value());
  const auto trailing_ne =
      rfl::json::read<NonDefaultSlotsDto, rfl::NoExtraFields>(trailing_js);
  EXPECT_FALSE(trailing_ne.has_value());

  // NoExtraFields rejects extra keys while preserving clean teardown of
  // already-populated heap-allocated optional slots.
  const auto extra = rfl::json::read<NonDefaultSlotsDto, rfl::NoExtraFields>(
      R"({"opt_a":")" + long_a + R"(","unknown_extra":1,"req_d":")" + long_d +
      R"("})");
  ASSERT_FALSE(extra.has_value());
  EXPECT_NE(extra.error().what().find("unknown_extra"), std::string::npos);

  // Flagged root struct driver (`allow_comments`).
  const auto commented = rfl::json::read<NonDefaultSlotsDto>(
      "/* lead */ " + valid_js + " // tail\n", rfl::json::allow_comments);
  ASSERT_TRUE(commented.has_value()) << commented.error().what();
  EXPECT_EQ(commented->req_d.value(), long_d);

  // Throwing field mid-parse after populating heap slots unwinds
  // DirectFlatSlotsImpl without leaking.
  StatefulThrowRefl::calls = 0;
  const auto threw = rfl::json::read<NonDefaultWithThrowDto>(
      R"({"opt_a":")" + long_a + R"(","req_b":")" + long_d +
      R"(","boom":42})");
  EXPECT_FALSE(threw.has_value());
  EXPECT_EQ(StatefulThrowRefl::calls, 1);

  // Outlined >4-field flat-str writer driver roundtrip.
  const OutlinedFiveFieldDto five{"one_111111111111111111", "two", "three",
                                  "four", "five_55555555555555555"};
  const std::string five_js = rfl::json::write(five);
  EXPECT_EQ(five_js, write_via_dom(five));
  const auto five_rt = rfl::json::read<OutlinedFiveFieldDto>(five_js);
  ASSERT_TRUE(five_rt.has_value()) << five_rt.error().what();
  EXPECT_EQ(five_rt->f1, five.f1);
  EXPECT_EQ(five_rt->f5, five.f5);

  // Bounded <=512B stack-only write_str path (finite + non-finite rejection).
  struct BoundedSmallDto {
    bool ok = true;
    std::int64_t i = -42;
    std::uint64_t u = 18446744073709551615ULL;
    double d = 1.5;
  };
  const BoundedSmallDto bs{};
  EXPECT_EQ(rfl::json::write(bs), write_via_dom(bs));
  const BoundedSmallDto bs_nan{true, 0, 0,
                               std::numeric_limits<double>::quiet_NaN()};
  EXPECT_THROW((void)rfl::json::write(bs_nan), std::runtime_error);

  // Flat-string struct escaped-char slow path + exact-fit out_str_ spill via
  // write_direct_via_tmp_cold and write_flat_str_escape_slow_cold.
  const OutlinedFiveFieldDto five_esc{"a\"b\\c\nd", "clean_short",
                                      "x\ty\rz_longer_string_12345", "plain",
                                      "end\x01"};
  const std::string five_esc_js = rfl::json::write(five_esc);
  EXPECT_EQ(five_esc_js, write_via_dom(five_esc));
  std::string tight_buf(five_esc_js.size(), ' ');
  rfl::json::write(five_esc, tight_buf);
  EXPECT_EQ(tight_buf, five_esc_js);
  std::string tiny_buf = "x";
  rfl::json::write(five_esc, tiny_buf);
  EXPECT_EQ(tiny_buf, five_esc_js);
  const auto five_esc_rt = rfl::json::read<OutlinedFiveFieldDto>(five_esc_js);
  ASSERT_TRUE(five_esc_rt.has_value()) << five_esc_rt.error().what();
  EXPECT_EQ(five_esc_rt->f1, five_esc.f1);
  EXPECT_EQ(five_esc_rt->f3, five_esc.f3);
  EXPECT_EQ(five_esc_rt->f5, five_esc.f5);

  // EnumNamesOnly cold diagnostic path parity (valid enum + other field error,
  // unknown enum name, and non-string enum value).
  {
    using enum_canon_test::EnumOuter;
    const auto e_bad_name = rfl::json::read<EnumOuter, rfl::EnumNamesOnly>(
        R"({"mode":"NoSuchMode","id":7})");
    const auto e_bad_name_dom =
        read_via_dom<EnumOuter, rfl::EnumNamesOnly>(
            R"({"mode":"NoSuchMode","id":7})");
    ASSERT_FALSE(e_bad_name.has_value() || e_bad_name_dom.has_value());
    EXPECT_EQ(e_bad_name.error().what(), e_bad_name_dom.error().what());

    const auto e_bad_type = rfl::json::read<EnumOuter, rfl::EnumNamesOnly>(
        R"({"mode":123,"id":7})");
    const auto e_bad_type_dom =
        read_via_dom<EnumOuter, rfl::EnumNamesOnly>(R"({"mode":123,"id":7})");
    ASSERT_FALSE(e_bad_type.has_value() || e_bad_type_dom.has_value());
    EXPECT_EQ(e_bad_type.error().what(), e_bad_type_dom.error().what());

    const auto e_other_err = rfl::json::read<EnumOuter, rfl::EnumNamesOnly>(
        R"({"mode":"Beta","id":"oops"})");
    const auto e_other_err_dom =
        read_via_dom<EnumOuter, rfl::EnumNamesOnly>(
            R"({"mode":"Beta","id":"oops"})");
    ASSERT_FALSE(e_other_err.has_value() || e_other_err_dom.has_value());
    EXPECT_EQ(e_other_err.error().what(), e_other_err_dom.error().what());
  }
}

namespace table_reader_test {

using NonEmptyStr = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;

struct AllInplacePrimitivesDto {
  bool b = false;
  std::int8_t i8 = 0;
  std::int16_t i16 = 0;
  std::int32_t i32 = 0;
  std::int64_t i64 = 0;
  std::uint8_t u8 = 0;
  std::uint16_t u16 = 0;
  std::uint32_t u32 = 0;
  std::uint64_t u64 = 0;
  long long aliased_ll = 0;
  unsigned long long aliased_ull = 0;
  float f32 = 0.0f;
  double f64 = 0.0;
  std::string s;
  rfl::Description<"wrapped str", std::string> desc_s;
  rfl::Rename<"renamed_twenty_byte_key_ok", std::optional<std::string>>
      long_opt_s;
  std::optional<bool> opt_b;
  std::optional<std::int32_t> opt_i32;
  std::optional<double> opt_f64;
  rfl::Omittable<std::int64_t> omit_i64;
  rfl::Omittable<std::string> omit_s;
  rfl::Omittable<rfl::json::Raw> omit_raw;
  std::optional<rfl::json::Raw> opt_raw;
  std::string
      super_long_key_exceeding_thirty_two_bytes_for_memcmp_fallback_path;
};

struct SlotPrimitivesDto {
  NonEmptyStr tag;
  bool b;
  std::int8_t i8;
  std::int16_t i16;
  std::int32_t i32;
  std::int64_t i64;
  std::uint8_t u8;
  std::uint16_t u16;
  std::uint32_t u32;
  std::uint64_t u64;
  float f32;
  double f64;
  std::string s;
  rfl::json::Raw raw;
  std::optional<bool> opt_b;
  std::optional<std::int64_t> opt_i64;
  std::optional<std::string> opt_s;
  std::optional<rfl::json::Raw> opt_raw;
};

struct AllRequiredSlotDto {
  NonEmptyStr name;
  std::int32_t count;
  bool active;
  rfl::json::Raw payload;
};

struct NonSimpleKeyDto {
  rfl::Rename<"a\"b", std::int32_t> quoted_key = 0;
  std::optional<std::string> note;
  bool active = true;
};

struct LeafResumeDto {
  std::int64_t a = 0;
  std::int64_t b = 0;
  std::string c;
  bool d = false;
};

struct OptDoubleOnlyDto {
  std::optional<double> v;
  std::optional<std::int64_t> n;
  bool flag = false;
};

}  // namespace table_reader_test

TEST(json, direct_table_driven_struct_reader) {
  using namespace table_reader_test;

  // 1. In-place primitives, aliased long long/ull, wrappers, optional,
  // Omittable (including Omittable<Raw> accepting null vs Omittable<string>
  // rejecting null), 17..32B and >32B keys.
  {
    const std::string js =
        R"({"b":true,"i8":-128,"i16":-32768,"i32":-2147483648,"i64":-9223372036854775808,)"
        R"("u8":255,"u16":65535,"u32":4294967295,"u64":18446744073709551615,)"
        R"("aliased_ll":-1234567890123,"aliased_ull":9876543210987,)"
        R"("f32":1.5,"f64":-2.25,"s":"hello","desc_s":"peeled",)"
        R"("renamed_twenty_byte_key_ok":"longkey_val","opt_b":null,"opt_i32":42,)"
        R"("opt_f64":3.5,"omit_i64":99,"omit_s":"present_str","omit_raw":null,)"
        R"("opt_raw":{"k":[1,2]},"super_long_key_exceeding_thirty_two_bytes_for_memcmp_fallback_path":"tail"})";
    const auto r = rfl::json::read<AllInplacePrimitivesDto>(js);
    ASSERT_TRUE(r.has_value()) << r.error().what();
    EXPECT_TRUE(r->b);
    EXPECT_EQ(r->i8, -128);
    EXPECT_EQ(r->i16, -32768);
    EXPECT_EQ(r->i32, -2147483647 - 1);
    EXPECT_EQ(r->i64, std::numeric_limits<std::int64_t>::min());
    EXPECT_EQ(r->u8, 255U);
    EXPECT_EQ(r->u16, 65535U);
    EXPECT_EQ(r->u32, 4294967295U);
    EXPECT_EQ(r->u64, std::numeric_limits<std::uint64_t>::max());
    EXPECT_EQ(r->aliased_ll, -1234567890123LL);
    EXPECT_EQ(r->aliased_ull, 9876543210987ULL);
    EXPECT_FLOAT_EQ(r->f32, 1.5f);
    EXPECT_DOUBLE_EQ(r->f64, -2.25);
    EXPECT_EQ(r->s, "hello");
    EXPECT_EQ(r->desc_s.value(), "peeled");
    ASSERT_TRUE(r->long_opt_s.value().has_value());
    EXPECT_EQ(*r->long_opt_s.value(), "longkey_val");
    EXPECT_FALSE(r->opt_b.has_value());
    ASSERT_TRUE(r->opt_i32.has_value());
    EXPECT_EQ(*r->opt_i32, 42);
    ASSERT_TRUE(r->opt_f64.has_value());
    EXPECT_DOUBLE_EQ(*r->opt_f64, 3.5);
    ASSERT_TRUE(r->omit_i64.has_value());
    EXPECT_EQ(*r->omit_i64, 99);
    ASSERT_TRUE(r->omit_s.has_value());
    EXPECT_EQ(*r->omit_s, "present_str");
    ASSERT_TRUE(r->omit_raw.has_value());
    EXPECT_EQ(r->omit_raw->str(), "null");
    ASSERT_TRUE(r->opt_raw.has_value());
    EXPECT_EQ(r->opt_raw->str(), R"({"k":[1,2]})");
    EXPECT_EQ(
        r->super_long_key_exceeding_thirty_two_bytes_for_memcmp_fallback_path,
        "tail");

    // Omittable<std::string> must reject explicit null.
    const std::string bad_omit =
        R"({"b":true,"i8":0,"i16":0,"i32":0,"i64":0,"u8":0,"u16":0,"u32":0,"u64":0,)"
        R"("aliased_ll":0,"aliased_ull":0,"f32":0,"f64":0,"s":"a","desc_s":"b",)"
        R"("omit_s":null,"super_long_key_exceeding_thirty_two_bytes_for_memcmp_fallback_path":"c"})";
    EXPECT_FALSE(rfl::json::read<AllInplacePrimitivesDto>(bad_omit).has_value());

    // Out-of-range integer checks on in-place table path.
    const std::string bad_i8 =
        R"({"b":true,"i8":128,"i16":0,"i32":0,"i64":0,"u8":0,"u16":0,"u32":0,"u64":0,)"
        R"("aliased_ll":0,"aliased_ull":0,"f32":0,"f64":0,"s":"a","desc_s":"b",)"
        R"("super_long_key_exceeding_thirty_two_bytes_for_memcmp_fallback_path":"c"})";
    EXPECT_FALSE(rfl::json::read<AllInplacePrimitivesDto>(bad_i8).has_value());
    const std::string bad_u8 =
        R"({"b":true,"i8":0,"i16":0,"i32":0,"i64":0,"u8":256,"u16":0,"u32":0,"u64":0,)"
        R"("aliased_ll":0,"aliased_ull":0,"f32":0,"f64":0,"s":"a","desc_s":"b",)"
        R"("super_long_key_exceeding_thirty_two_bytes_for_memcmp_fallback_path":"c"})";
    EXPECT_FALSE(rfl::json::read<AllInplacePrimitivesDto>(bad_u8).has_value());
    const std::string bad_u32 =
        R"({"b":true,"i8":0,"i16":0,"i32":0,"i64":0,"u8":0,"u16":0,"u32":-1,"u64":0,)"
        R"("aliased_ll":0,"aliased_ull":0,"f32":0,"f64":0,"s":"a","desc_s":"b",)"
        R"("super_long_key_exceeding_thirty_two_bytes_for_memcmp_fallback_path":"c"})";
    EXPECT_FALSE(rfl::json::read<AllInplacePrimitivesDto>(bad_u32).has_value());
  }

  // 2. Slot-mode (`_inplace == false`) primitives + SlotOpt (present, null,
  // omitted) + Raw + optional<Raw> + out-of-range rejection.
  {
    const std::string js =
        R"({"tag":"ok","b":false,"i8":127,"i16":32767,"i32":2147483647,"i64":42,)"
        R"("u8":7,"u16":8,"u32":9,"u64":10,"f32":0.25,"f64":9.75,"s":"slot_str",)"
        R"("raw":[1,true,null],"opt_b":null,"opt_i64":-77,"opt_raw":null})";
    const auto r = rfl::json::read<SlotPrimitivesDto>(js);
    ASSERT_TRUE(r.has_value()) << r.error().what();
    EXPECT_EQ(r->tag.value(), "ok");
    EXPECT_FALSE(r->b);
    EXPECT_EQ(r->i8, 127);
    EXPECT_EQ(r->i16, 32767);
    EXPECT_EQ(r->i32, 2147483647);
    EXPECT_EQ(r->i64, 42);
    EXPECT_EQ(r->u8, 7U);
    EXPECT_EQ(r->u16, 8U);
    EXPECT_EQ(r->u32, 9U);
    EXPECT_EQ(r->u64, 10U);
    EXPECT_FLOAT_EQ(r->f32, 0.25f);
    EXPECT_DOUBLE_EQ(r->f64, 9.75);
    EXPECT_EQ(r->s, "slot_str");
    EXPECT_EQ(r->raw.str(), "[1,true,null]");
    EXPECT_FALSE(r->opt_b.has_value());
    ASSERT_TRUE(r->opt_i64.has_value());
    EXPECT_EQ(*r->opt_i64, -77);
    EXPECT_FALSE(r->opt_s.has_value());
    EXPECT_FALSE(r->opt_raw.has_value());

    // Required SlotBool / SlotString must reject explicit null.
    const std::string bad_null_req =
        R"({"tag":"ok","b":null,"i8":1,"i16":1,"i32":1,"i64":1,)"
        R"("u8":1,"u16":1,"u32":1,"u64":1,"f32":1,"f64":1,"s":"x","raw":1})";
    EXPECT_FALSE(rfl::json::read<SlotPrimitivesDto>(bad_null_req).has_value());

    // All-required non-inplace struct (zero unseen-slot fill helper needed).
    const auto ar = rfl::json::read<AllRequiredSlotDto>(
        R"({"name":"alpha","count":-5,"active":true,"payload":{"x":1}})");
    ASSERT_TRUE(ar.has_value()) << ar.error().what();
    EXPECT_EQ(ar->name.value(), "alpha");
    EXPECT_EQ(ar->count, -5);
    EXPECT_TRUE(ar->active);
    EXPECT_EQ(ar->payload.str(), R"({"x":1})");
    EXPECT_FALSE(
        rfl::json::read<AllRequiredSlotDto>(R"({"name":"alpha","count":-5})")
            .has_value());
  }

  // 3. Non-simple key (`use_cursor == false`) + NoExtraFields + FailFast.
  {
    const auto r = rfl::json::read<NonSimpleKeyDto>(
        R"({"a\"b":123,"note":"escaped_key_ok","active":false})");
    ASSERT_TRUE(r.has_value()) << r.error().what();
    EXPECT_EQ(r->quoted_key.value(), 123);
    ASSERT_TRUE(r->note.has_value());
    EXPECT_EQ(*r->note, "escaped_key_ok");
    EXPECT_FALSE(r->active);

    const auto ne = rfl::json::read<NonSimpleKeyDto, rfl::NoExtraFields,
                                    rfl::FailFast>(
        R"({"a\"b":123,"active":true,"extra":9})");
    ASSERT_FALSE(ne.has_value());
    EXPECT_NE(ne.error().what().find("extra"), std::string::npos);
  }

  // 4. kLeafStraightLine fall-through resume (out-of-order, empty {}, extra
  // key, and missing required field with NoExtraFields).
  {
    const auto ooo = rfl::json::read<LeafResumeDto>(
        R"({"d":true,"c":"rev","b":2,"a":1})");
    ASSERT_TRUE(ooo.has_value()) << ooo.error().what();
    EXPECT_EQ(ooo->a, 1);
    EXPECT_EQ(ooo->b, 2);
    EXPECT_EQ(ooo->c, "rev");
    EXPECT_TRUE(ooo->d);

    const auto with_extra = rfl::json::read<LeafResumeDto>(
        R"({"a":1,"b":2,"c":"ok","d":false,"ignored":[1,2]})");
    ASSERT_TRUE(with_extra.has_value()) << with_extra.error().what();
    EXPECT_EQ(with_extra->c, "ok");

    const auto reject_extra =
        rfl::json::read<LeafResumeDto, rfl::NoExtraFields>(
            R"({"a":1,"b":2,"c":"ok","d":false,"extra":9})");
    ASSERT_FALSE(reject_extra.has_value());
    EXPECT_NE(reject_extra.error().what().find("extra"), std::string::npos);

    const auto empty_err = rfl::json::read<LeafResumeDto>("{}");
    ASSERT_FALSE(empty_err.has_value());
    EXPECT_EQ(empty_err.error().what(),
              read_via_dom<LeafResumeDto>("{}").error().what());
  }

  // 5. allow_inf_and_nan lowercase `nan` on std::optional<double> must not be
  // rejected by the `'n'` null fast check.
  {
    const auto r_nan = rfl::json::read<OptDoubleOnlyDto>(
        R"({"v":nan,"flag":true})", rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(r_nan.has_value()) << r_nan.error().what();
    ASSERT_TRUE(r_nan->v.has_value());
    EXPECT_TRUE(std::isnan(*r_nan->v));
    EXPECT_TRUE(r_nan->flag);

    const auto r_null = rfl::json::read<OptDoubleOnlyDto>(
        R"({"v":null,"flag":false})", rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(r_null.has_value()) << r_null.error().what();
    EXPECT_FALSE(r_null->v.has_value());
    EXPECT_FALSE(r_null->flag);
  }
}

struct CustomEvenValidator {
  static rfl::Result<int> validate(const int _v) noexcept {
    if ((_v % 2) != 0) {
      return rfl::error("Expected even integer.");
    }
    return _v;
  }
};

struct CandIValidatorDto {
  rfl::Validator<double, rfl::AllOf<rfl::Minimum<-90001.0>, rfl::Maximum<90001.0>>>
      pos;
  std::optional<rfl::Validator<double, rfl::ExclusiveMinimum<0.0>,
                               rfl::ExclusiveMaximum<100.0>>>
      opt_pct;
  rfl::Validator<int, rfl::AnyOf<rfl::EqualTo<1>, rfl::EqualTo<3>>> one_or_three;
  rfl::Validator<int, rfl::OneOf<rfl::Minimum<0>, rfl::Maximum<10>>> outside_0_10;
  rfl::Validator<int, rfl::NotEqualTo<0>> nonzero;
  rfl::Validator<std::string, rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<5>>>>
      short_str;
  std::optional<rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>> opt_ne;
  rfl::Validator<int, CustomEvenValidator> even_num;
};

struct CandINanValidatorDto {
  std::optional<rfl::Validator<double, rfl::Minimum<0.0>>> min_v;
  std::optional<rfl::Validator<double, rfl::EqualTo<0.0>>> eq_v;
  std::optional<rfl::Validator<double, rfl::NotEqualTo<0.0>>> neq_v;
};

struct CandIFreshEmptyDto {
  rfl::Omittable<rfl::json::Raw> op;
  rfl::Omittable<rfl::json::Raw> d;
  rfl::Omittable<std::string> extra;
  std::optional<rfl::Validator<double, rfl::AllOf<rfl::Minimum<-10.0>,
                                                  rfl::Maximum<10.0>>>>
      opt_val;
};

struct CandIFreshNonEmptyDto {
  int req = 0;
  std::optional<int> preset_opt = 5;
  rfl::Omittable<std::string> preset_omit = std::string("abc");
  std::optional<int> empty_opt;
};

struct CandISingleLitInplaceDto {
  rfl::Literal<"YulIdentifier"> nodeType{};
  std::string src;
  std::optional<std::string> nativeSrc;
  rfl::Literal<""> emptyLit{};
};

struct CandISingleLitSlotDto {
  rfl::Literal<"SlotTag"> tag{};
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> name;
  std::optional<rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>> alias;
  rfl::Validator<std::int64_t, rfl::Minimum<0>> id;
};

struct CandISlotWithSkipDto {
  rfl::Validator<std::int64_t, rfl::Minimum<0>> id;
  std::optional<rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>> opt_a;
  rfl::Skip<int> skipped{77};
};

TEST(json, direct_candidate_i_fast_paths) {
  // 1. Validator::emplace_validated_fast parity (comparisons, Size, AllOf,
  // AnyOf, OneOf, custom non-check_fast fallback, optional<Validator> null /
  // omitted / present).
  {
    const std::string ok_js =
        R"({"pos":42.5,"opt_pct":50.0,"one_or_three":3,"outside_0_10":15,)"
        R"("nonzero":-1,"short_str":"hello","opt_ne":"ok","even_num":8})";
    const auto d = rfl::json::read<CandIValidatorDto>(ok_js);
    const auto y = read_via_dom<CandIValidatorDto>(ok_js);
    ASSERT_TRUE(d.has_value()) << d.error().what();
    ASSERT_TRUE(y.has_value());
    EXPECT_DOUBLE_EQ(d->pos.value(), 42.5);
    ASSERT_TRUE(d->opt_pct.has_value());
    EXPECT_DOUBLE_EQ(d->opt_pct->value(), 50.0);
    EXPECT_EQ(d->one_or_three.value(), 3);
    EXPECT_EQ(d->outside_0_10.value(), 15);
    EXPECT_EQ(d->nonzero.value(), -1);
    EXPECT_EQ(d->short_str.value(), "hello");
    ASSERT_TRUE(d->opt_ne.has_value());
    EXPECT_EQ(d->opt_ne->value(), "ok");
    EXPECT_EQ(d->even_num.value(), 8);

    // Explicit null & omitted optionals on non-inplace Validator struct.
    const std::string null_omit_js =
        R"({"pos":-90001.0,"opt_pct":null,"one_or_three":1,"outside_0_10":-3,)"
        R"("nonzero":1,"short_str":"a","even_num":0})";
    const auto d2 = rfl::json::read<CandIValidatorDto>(null_omit_js);
    ASSERT_TRUE(d2.has_value()) << d2.error().what();
    EXPECT_FALSE(d2->opt_pct.has_value());
    EXPECT_FALSE(d2->opt_ne.has_value());

    // Rejections across every validator kind must match DOM error parity.
    const std::vector<std::string> bad_cases = {
        R"({"pos":90002.0,"one_or_three":1,"outside_0_10":-1,"nonzero":1,"short_str":"a","even_num":2})",
        R"({"pos":0.0,"opt_pct":0.0,"one_or_three":1,"outside_0_10":-1,"nonzero":1,"short_str":"a","even_num":2})",
        R"({"pos":0.0,"opt_pct":100.0,"one_or_three":1,"outside_0_10":-1,"nonzero":1,"short_str":"a","even_num":2})",
        R"({"pos":0.0,"one_or_three":2,"outside_0_10":-1,"nonzero":1,"short_str":"a","even_num":2})",
        R"({"pos":0.0,"one_or_three":1,"outside_0_10":5,"nonzero":1,"short_str":"a","even_num":2})",
        R"({"pos":0.0,"one_or_three":1,"outside_0_10":-1,"nonzero":0,"short_str":"a","even_num":2})",
        R"({"pos":0.0,"one_or_three":1,"outside_0_10":-1,"nonzero":1,"short_str":"","even_num":2})",
        R"({"pos":0.0,"one_or_three":1,"outside_0_10":-1,"nonzero":1,"short_str":"toolong","even_num":2})",
        R"({"pos":0.0,"one_or_three":1,"outside_0_10":-1,"nonzero":1,"short_str":"a","opt_ne":"","even_num":2})",
        R"({"pos":0.0,"one_or_three":1,"outside_0_10":-1,"nonzero":1,"short_str":"a","even_num":3})",
    };
    for (const auto& js : bad_cases) {
      const auto dr = rfl::json::read<CandIValidatorDto>(js);
      const auto yr = read_via_dom<CandIValidatorDto>(js);
      EXPECT_FALSE(dr.has_value()) << js;
      EXPECT_FALSE(yr.has_value()) << js;
    }
  }

  // 2. NaN edge-case parity for comparison check_fast under allow_inf_and_nan.
  {
    const auto r_min = rfl::json::read<CandINanValidatorDto>(
        R"({"min_v":NaN})", rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(r_min.has_value()) << r_min.error().what();
    ASSERT_TRUE(r_min->min_v.has_value());
    EXPECT_TRUE(std::isnan(r_min->min_v->value()));

    const auto r_eq = rfl::json::read<CandINanValidatorDto>(
        R"({"eq_v":NaN})", rfl::json::allow_inf_and_nan);
    EXPECT_FALSE(r_eq.has_value());

    const auto r_neq = rfl::json::read<CandINanValidatorDto>(
        R"({"neq_v":NaN})", rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(r_neq.has_value()) << r_neq.error().what();
    ASSERT_TRUE(r_neq->neq_v.has_value());
    EXPECT_TRUE(std::isnan(r_neq->neq_v->value()));
  }

  // 3. Observed runtime emptiness & non-empty default reset behavior (including
  // std::is_constant_evaluated()-dependent runtime initializers).
  {
    const CandIFreshEmptyDto empty_def{};
    EXPECT_FALSE(
        rfl::internal::direct::any_resettable_field_nonempty(empty_def));
    const CandISingleLitInplaceDto lit_def{};
    EXPECT_FALSE(rfl::internal::direct::any_resettable_field_nonempty(lit_def));
    const CandIFreshNonEmptyDto nonempty_def{};
    EXPECT_TRUE(
        rfl::internal::direct::any_resettable_field_nonempty(nonempty_def));

    const auto empty_r = rfl::json::read<CandIFreshEmptyDto>(R"({"op":6})");
    ASSERT_TRUE(empty_r.has_value()) << empty_r.error().what();
    ASSERT_TRUE(empty_r->op.has_value());
    EXPECT_EQ(empty_r->op->str(), "6");
    EXPECT_FALSE(empty_r->d.has_value());
    EXPECT_FALSE(empty_r->extra.has_value());
    EXPECT_FALSE(empty_r->opt_val.has_value());

    // Non-empty default member initializers MUST still be reset without
    // DefaultIfMissing, and preserved with DefaultIfMissing.
    const auto reset_r = rfl::json::read<CandIFreshNonEmptyDto>(R"({"req":7})");
    ASSERT_TRUE(reset_r.has_value()) << reset_r.error().what();
    EXPECT_EQ(reset_r->req, 7);
    EXPECT_FALSE(reset_r->preset_opt.has_value());
    EXPECT_FALSE(reset_r->preset_omit.has_value());

    const auto keep_r =
        rfl::json::read<CandIFreshNonEmptyDto, rfl::DefaultIfMissing>(
            R"({"req":7})");
    ASSERT_TRUE(keep_r.has_value()) << keep_r.error().what();
    ASSERT_TRUE(keep_r->preset_opt.has_value());
    EXPECT_EQ(*keep_r->preset_opt, 5);
    ASSERT_TRUE(keep_r->preset_omit.has_value());
    EXPECT_EQ(*keep_r->preset_omit, "abc");
  }

  // 4. SingleLiteral table fast path (in-place + escaped + empty literal +
  // mismatch + slot-mode).
  {
    const auto ok = rfl::json::read<CandISingleLitInplaceDto>(
        R"({"nodeType":"YulIdentifier","src":"1:2:0","emptyLit":""})");
    ASSERT_TRUE(ok.has_value()) << ok.error().what();
    EXPECT_EQ(ok->nodeType.str(), "YulIdentifier");
    EXPECT_EQ(ok->src, "1:2:0");
    EXPECT_FALSE(ok->nativeSrc.has_value());
    EXPECT_EQ(ok->emptyLit.str(), "");

    const auto esc = rfl::json::read<CandISingleLitInplaceDto>(
        R"({"nodeType":"Yul\u0049dentifier","src":"2:3:0","emptyLit":""})");
    ASSERT_TRUE(esc.has_value()) << esc.error().what();
    EXPECT_EQ(esc->nodeType.str(), "YulIdentifier");

    EXPECT_FALSE(
        rfl::json::read<CandISingleLitInplaceDto>(
            R"({"nodeType":"YulIdentifier2","src":"1","emptyLit":""})")
            .has_value());
    EXPECT_FALSE(
        rfl::json::read<CandISingleLitInplaceDto>(
            R"({"nodeType":123,"src":"1","emptyLit":""})")
            .has_value());
    EXPECT_FALSE(
        rfl::json::read<CandISingleLitInplaceDto>(
            R"({"nodeType":"YulIdentifier","src":"1","emptyLit":"x"})")
            .has_value());

    const auto slot_ok = rfl::json::read<CandISingleLitSlotDto>(
        R"({"tag":"SlotTag","name":"main","id":42})");
    ASSERT_TRUE(slot_ok.has_value()) << slot_ok.error().what();
    EXPECT_EQ(slot_ok->tag.str(), "SlotTag");
    EXPECT_EQ(slot_ok->name.value(), "main");
    EXPECT_FALSE(slot_ok->alias.has_value());
    EXPECT_EQ(slot_ok->id.value(), 42);

    const auto slot_esc = rfl::json::read<CandISingleLitSlotDto>(
        R"({"tag":"Slot\u0054ag","name":"main","alias":"sub","id":0})");
    ASSERT_TRUE(slot_esc.has_value()) << slot_esc.error().what();
    EXPECT_EQ(slot_esc->tag.str(), "SlotTag");
    ASSERT_TRUE(slot_esc->alias.has_value());
    EXPECT_EQ(slot_esc->alias->value(), "sub");

    EXPECT_FALSE(rfl::json::read<CandISingleLitSlotDto>(
                     R"({"tag":"WrongTag","name":"main","id":1})")
                     .has_value());

    // Non-inplace struct with non-optional Skip field still populates skipped.
    const auto skip_r = rfl::json::read<CandISlotWithSkipDto>(R"({"id":9})");
    ASSERT_TRUE(skip_r.has_value()) << skip_r.error().what();
    EXPECT_EQ(skip_r->id.value(), 9);
    EXPECT_FALSE(skip_r->opt_a.has_value());
    EXPECT_EQ(skip_r->skipped.value(), 0);
  }

  // 5. Out-of-line write_string_vector (empty, clean, escaped, large > 16,
  // write_into reuse).
  {
    const std::vector<std::string> empty_v;
    EXPECT_EQ(rfl::json::write(empty_v), "[]");

    const std::vector<std::string> esc_v = {
        "plain", "quote\"here", "line1\nline2", "tab\t\\slash", "utf8-\xC3\xA9"};
    EXPECT_EQ(rfl::json::write(esc_v), write_via_dom(esc_v));

    std::vector<std::string> big_v;
    for (int i = 0; i < 40; ++i) {
      big_v.push_back("item_" + std::to_string(i));
    }
    const std::string expected_big = write_via_dom(big_v);
    EXPECT_EQ(rfl::json::write(big_v), expected_big);
    std::string reused;
    rfl::json::write(big_v, reused);
    EXPECT_EQ(reused, expected_big);
  }
}

struct DerivedEvenConstraint : rfl::Minimum<0> {
  template <class T>
  static rfl::Result<T> validate(const T _v) noexcept {
    if (_v < static_cast<T>(0) || (_v % 2) != 0) {
      return rfl::error("Expected nonnegative even integer.");
    }
    return _v;
  }
};

struct DerivedIncrementConstraint : rfl::Minimum<0> {
  static rfl::Result<int> validate(const int _v) noexcept {
    if (_v < 0) return rfl::error("negative");
    return _v + 1;
  }
};

struct DerivedAllOfConstraint
    : rfl::AllOf<rfl::Minimum<0>, rfl::Maximum<10>> {
  static rfl::Result<int> validate(const int _v) noexcept {
    if (_v < 0 || _v > 10 || (_v % 2) != 0) {
      return rfl::error("expected even in [0,10]");
    }
    return _v;
  }
};

struct DerivedSizeConstraint : rfl::Size<rfl::Minimum<1>> {
  static rfl::Result<std::string> validate(std::string _s) {
    if (_s.empty()) return rfl::error("empty");
    _s += "!";
    return _s;
  }
};

struct UserWithCoincidentalCheckFast {
  static bool check_fast(const int) noexcept { return true; }
  static rfl::Result<int> validate(const int _v) noexcept {
    if (_v < 0) return rfl::error("negative");
    return _v * 2;
  }
};

template <class V>
struct CandISingleFieldWrap {
  V val;
};

template <class V>
struct CandITableFieldWrap {
  int a = 0;
  int b = 0;
  int c = 0;
  std::optional<V> opt_val;
};

constexpr std::optional<int> cand_i_runtime_only_default() noexcept {
  if (std::is_constant_evaluated()) {
    return std::nullopt;
  }
  return 42;
}

struct CandIRuntimeDefaultSmall {
  int id = 0;
  std::optional<int> sample = cand_i_runtime_only_default();
};

struct CandIRuntimeDefaultWide {
  int id = 0;
  std::optional<int> sample = cand_i_runtime_only_default();
  std::optional<int> a;
  std::optional<int> b;
};

struct CandIThrowingSizeSeq {
  int count = 0;
  std::size_t size() const {
    if (count < 0) {
      throw std::invalid_argument("negative count in size()");
    }
    return static_cast<std::size_t>(count);
  }
};

struct CandICustomCmp {
  int v = 0;
  constexpr CandICustomCmp() noexcept = default;
  constexpr explicit CandICustomCmp(const int _v) noexcept : v(_v) {}
  constexpr bool operator<(const CandICustomCmp& _o) const noexcept {
    return v < _o.v;
  }
};

template <class Constraint, class T>
concept can_fast_builtin_check = requires(const T& _v) {
  rfl::internal::FastBuiltinValidator<Constraint>::check(_v);
};

template <class ValidatorT, class InnerT>
concept can_emplace_validated_fast =
    requires(std::optional<ValidatorT>& _slot, InnerT&& _val) {
      ValidatorT::emplace_validated_fast(_slot, std::move(_val));
    };

TEST(json, direct_candidate_i_closed_builtin_validator_trait) {
  // Exact built-ins opt into FastBuiltinValidator; derived, normalizing,
  // composite-with-derived, and coincidental-check_fast user types MUST NOT.
  static_assert(rfl::internal::FastBuiltinValidator<rfl::Minimum<0>>::kSupported);
  static_assert(
      rfl::internal::FastBuiltinValidator<
          rfl::AllOf<rfl::Minimum<-90001.0>, rfl::Maximum<90001.0>>>::kSupported);
  static_assert(
      rfl::internal::FastBuiltinValidator<rfl::Size<rfl::Minimum<1>>>::kSupported);
  static_assert(
      !rfl::internal::FastBuiltinValidator<DerivedEvenConstraint>::kSupported);
  static_assert(!rfl::internal::FastBuiltinValidator<
                DerivedIncrementConstraint>::kSupported);
  static_assert(
      !rfl::internal::FastBuiltinValidator<DerivedAllOfConstraint>::kSupported);
  static_assert(
      !rfl::internal::FastBuiltinValidator<DerivedSizeConstraint>::kSupported);
  static_assert(!rfl::internal::FastBuiltinValidator<
                UserWithCoincidentalCheckFast>::kSupported);
  static_assert(
      !rfl::internal::FastBuiltinValidator<
          rfl::AllOf<rfl::Minimum<0>, DerivedEvenConstraint>>::kSupported);
  static_assert(
      !rfl::internal::FastBuiltinValidator<
          rfl::AnyOf<DerivedEvenConstraint, rfl::EqualTo<6>>>::kSupported);
  static_assert(
      !rfl::internal::FastBuiltinValidator<
          rfl::OneOf<DerivedEvenConstraint, rfl::EqualTo<6>>>::kSupported);
  static_assert(!rfl::internal::FastBuiltinValidator<
                rfl::Size<DerivedEvenConstraint>>::kSupported);

  auto verify_parity = []<class V>(const typename V::ReflectionType& _in) {
    const auto manual = V::from_value(_in);
    const std::string val_js = rfl::json::write(_in);
    const auto root = rfl::json::read<V>(val_js);
    const auto single =
        rfl::json::read<CandISingleFieldWrap<V>>(R"({"val":)" + val_js + "}");
    const auto tbl = rfl::json::read<CandITableFieldWrap<V>>(
        R"({"a":1,"b":2,"c":3,"opt_val":)" + val_js + "}");
    ASSERT_EQ(root.has_value(), manual.has_value()) << val_js;
    ASSERT_EQ(single.has_value(), manual.has_value()) << val_js;
    ASSERT_EQ(tbl.has_value(), manual.has_value()) << val_js;
    if (manual.has_value()) {
      EXPECT_EQ(root->value(), manual->value()) << val_js;
      EXPECT_EQ(single->val.value(), manual->value()) << val_js;
      ASSERT_TRUE(tbl->opt_val.has_value()) << val_js;
      EXPECT_EQ(tbl->opt_val->value(), manual->value()) << val_js;
    }
  };

  for (const int n : {-1, 0, 1, 2, 6, 11}) {
    verify_parity.template operator()<rfl::Validator<int, DerivedEvenConstraint>>(
        n);
    verify_parity.template operator()<
        rfl::Validator<int, DerivedEvenConstraint, rfl::Maximum<9>>>(n);
    verify_parity.template operator()<
        rfl::Validator<int, rfl::AnyOf<DerivedEvenConstraint, rfl::EqualTo<6>>>>(
        n);
    verify_parity.template operator()<
        rfl::Validator<int, rfl::OneOf<DerivedEvenConstraint, rfl::EqualTo<6>>>>(
        n);
    verify_parity.template operator()<rfl::Validator<
        int, rfl::AllOf<rfl::Minimum<0>,
                        rfl::AnyOf<DerivedEvenConstraint, rfl::EqualTo<6>>>>>(n);
    verify_parity
        .template operator()<rfl::Validator<int, DerivedIncrementConstraint>>(n);
    verify_parity
        .template operator()<rfl::Validator<int, DerivedAllOfConstraint>>(n);
    verify_parity.template operator()<
        rfl::Validator<int, UserWithCoincidentalCheckFast>>(n);
    verify_parity
        .template operator()<rfl::Validator<int, rfl::Minimum<2>, rfl::Maximum<9>>>(
            n);
  }
  for (const std::string& s : {std::string(""), std::string("a"),
                               std::string("ab"), std::string("abc")}) {
    verify_parity.template operator()<
        rfl::Validator<std::string, rfl::Size<DerivedEvenConstraint>>>(s);
    verify_parity
        .template operator()<rfl::Validator<std::string, DerivedSizeConstraint>>(
            s);
  }

  // Runtime-only (std::is_constant_evaluated()-divergent) default member
  // initializers must be cleared under ordinary read (root & vector, 2-field
  // and 4-field table paths) and preserved only under DefaultIfMissing.
  {
    const auto s_root =
        rfl::json::read<CandIRuntimeDefaultSmall>(R"({"id":7})");
    ASSERT_TRUE(s_root.has_value()) << s_root.error().what();
    EXPECT_FALSE(s_root->sample.has_value());

    const auto s_vec =
        rfl::json::read<std::vector<CandIRuntimeDefaultSmall>>(R"([{"id":7}])");
    ASSERT_TRUE(s_vec.has_value()) << s_vec.error().what();
    ASSERT_EQ(s_vec->size(), 1u);
    EXPECT_FALSE((*s_vec)[0].sample.has_value());

    const auto s_kept =
        rfl::json::read<CandIRuntimeDefaultSmall, rfl::DefaultIfMissing>(
            R"({"id":7})");
    ASSERT_TRUE(s_kept.has_value()) << s_kept.error().what();
    ASSERT_TRUE(s_kept->sample.has_value());
    EXPECT_EQ(*s_kept->sample, 42);

    const auto w_root = rfl::json::read<CandIRuntimeDefaultWide>(R"({"id":7})");
    ASSERT_TRUE(w_root.has_value()) << w_root.error().what();
    EXPECT_FALSE(w_root->sample.has_value());

    const auto w_vec =
        rfl::json::read<std::vector<CandIRuntimeDefaultWide>>(R"([{"id":7}])");
    ASSERT_TRUE(w_vec.has_value()) << w_vec.error().what();
    ASSERT_EQ(w_vec->size(), 1u);
    EXPECT_FALSE((*w_vec)[0].sample.has_value());

    const auto w_kept =
        rfl::json::read<CandIRuntimeDefaultWide, rfl::DefaultIfMissing>(
            R"({"id":7})");
    ASSERT_TRUE(w_kept.has_value()) << w_kept.error().what();
    ASSERT_TRUE(w_kept->sample.has_value());
    EXPECT_EQ(*w_kept->sample, 42);
  }

  // User types with throwing size() or operator< must stay off the noexcept
  // fast path and return a normal rfl::Error instead of calling std::terminate.
#if RFL_HAS_EXCEPTIONS
  {
    using SeqVal =
        rfl::Validator<CandIThrowingSizeSeq, rfl::Size<rfl::Minimum<1>>>;
    const auto ok_seq = rfl::json::read<SeqVal>(R"({"count":2})");
    ASSERT_TRUE(ok_seq.has_value()) << ok_seq.error().what();
    EXPECT_EQ(ok_seq->value().count, 2);

    const auto bad_seq = rfl::json::read<SeqVal>(R"({"count":-1})");
    ASSERT_FALSE(bad_seq.has_value());
    EXPECT_NE(bad_seq.error().what().find("negative count"), std::string::npos);

    const auto bad_seq_field =
        rfl::json::read<CandITableFieldWrap<SeqVal>>(
            R"({"a":1,"b":2,"c":3,"opt_val":{"count":-1}})");
    ASSERT_FALSE(bad_seq_field.has_value());

    // Non-arithmetic custom comparable and custom-size types stay off
    // FastBuiltinValidator and Validator::emplace_validated_fast.
    static_assert(can_fast_builtin_check<rfl::Minimum<0>, int>);
    static_assert(
        can_fast_builtin_check<rfl::Size<rfl::Minimum<1>>, std::string>);
    static_assert(!can_fast_builtin_check<rfl::Minimum<0>, CandICustomCmp>);
    static_assert(!can_fast_builtin_check<rfl::Size<rfl::Minimum<1>>,
                                          CandIThrowingSizeSeq>);
    static_assert(!can_emplace_validated_fast<SeqVal, CandIThrowingSizeSeq>);
    static_assert(
        !can_emplace_validated_fast<rfl::Validator<CandICustomCmp, rfl::Minimum<0>>,
                                    CandICustomCmp>);
  }
#endif
}

enum class CandJColor : std::int16_t { Red = -2, Green = 0, Blue = 7 };

struct CandJFlatSub {
  std::optional<std::string> sub_name;
  int sub_id = 0;
};

struct CandJKitchenSink {
  bool flag = false;
  std::int8_t i8 = -7;
  std::int16_t i16 = -300;
  std::int32_t i32 = -100000;
  std::int64_t i64 = -9000000000000LL;
  long long ll = -42LL;
  std::uint8_t u8 = 200;
  std::uint16_t u16 = 60000;
  std::uint32_t u32 = 3000000000U;
  std::uint64_t u64 = 18000000000000000000ULL;
  char ch = 'A';
  float f32 = 1.5f;
  double f64 = -12.25;
  std::string text;
  rfl::json::Raw raw;
  rfl::Literal<"SingleTag"> single_lit{};
  rfl::Literal<""> empty_lit{};
  rfl::Literal<"OptA", "OptB"> multi_lit =
      rfl::Literal<"OptA", "OptB">::template make<"OptB">();
  CandJColor color = CandJColor::Blue;
  std::optional<double> opt_d;
  std::optional<std::string> opt_s;
  std::optional<rfl::Literal<"OptLit">> opt_lit;
  std::optional<rfl::json::Raw> opt_raw;
  std::optional<std::optional<int>> nested_opt;
  rfl::Omittable<int> omit_i;
  std::unique_ptr<std::string> uptr_s;
  std::shared_ptr<int> sptr_i;
  rfl::Box<std::optional<int>> box_opt =
      rfl::Box<std::optional<int>>::make();
  rfl::Present<std::optional<int>> pres_opt;
  rfl::SkipSerialization<int> skip_ser = 999;
  std::optional<rfl::SkipSerialization<int>> opt_skip_ser;
  rfl::SkipDeserialization<std::optional<int>> skip_deser_opt;
  rfl::Description<"doc", std::optional<double>> desc_opt_d;
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> non_empty{"ok"};
  rfl::Flatten<CandJFlatSub> flat;
  rfl::Generic dyn;
};

struct CandJAllOpt {
  std::optional<int> a;
  std::optional<std::string> b;
  std::optional<double> c;
  std::optional<bool> d;
  rfl::Omittable<int> e;
  std::optional<std::uint64_t> f;
};

struct CandJTreeNode {
  int a = 0;
  int b = 0;
  int c = 0;
  int d = 0;
  std::string label;
  std::unique_ptr<CandJTreeNode> next;
};

struct CandJEnumBox {
  CandJColor color = CandJColor::Red;
  std::string name;
};

struct CandJEmpty {};

TEST(json, direct_candidate_j_cold_errors_and_packed_tables) {
  // 1. PackedFieldNames + zero-relocation ReadPlan slow-key / hash / escaped /
  // definitive-error / NoExtraFields / DirectJsonDiag coverage.
  {
    using Names = rfl::internal::DirectFieldNames<CandJKitchenSink,
                                                  rfl::internal::DirectCasePipeline<>>;
    const auto& packed = rfl::internal::DirectPackedFieldNames<Names>::kData;
    for (std::size_t i = 0U; i < Names::names_.size(); ++i) {
      EXPECT_EQ(rfl::internal::packed_field_name(packed.raw(), i),
                Names::names_[i]);
      EXPECT_EQ(packed.at(i), Names::names_[i]);
    }

    auto e_packed = rfl::Error::make_lazy_missing_fields_packed(
        packed.raw(), Names::names_.size(),
        (std::uint64_t{1} << 0) | (std::uint64_t{1} << 13));
    EXPECT_NE(e_packed.what().find("Field named 'flag' not found."),
              std::string::npos);
    EXPECT_NE(e_packed.what().find("Field named 'text' not found."),
              std::string::npos);
    EXPECT_EQ(e_packed.details().size(), 2u);

    // Out-of-order + escaped keys + NoExtraFields + cold diag on >=5-field
    // struct (exercises embedded ReadPlan hash table & key_blob names).
    const auto ooo = rfl::json::read<CandJAllOpt>(
        R"({"f":99,"\u0063":2.5,"e":7,"a":1,"d":true,"b":"hi"})");
    ASSERT_TRUE(ooo.has_value()) << ooo.error().what();
    EXPECT_EQ(ooo->a, 1);
    EXPECT_EQ(ooo->b, "hi");
    EXPECT_EQ(ooo->c, 2.5);
    EXPECT_EQ(ooo->d, true);
    EXPECT_EQ(ooo->e.value(), 7);
    EXPECT_EQ(ooo->f, 99u);

    const auto bad_extra = rfl::json::read<CandJAllOpt, rfl::NoExtraFields>(
        R"({"a":1,"bogus_extra":true})");
    ASSERT_FALSE(bad_extra.has_value());
    EXPECT_NE(bad_extra.error().what().find("bogus_extra"), std::string::npos);

    // Cold DirectJsonDiag on all-builtin struct (0 custom fns) & mixed struct.
    const auto bad_type = rfl::json::read<CandJAllOpt>(
        R"({"a":"not_an_int","f":-5,"d":123})");
    ASSERT_FALSE(bad_type.has_value());
    EXPECT_EQ(bad_type.error().details().size(), 3u);

    const auto bad_mixed = rfl::json::read<CandJTreeNode>(
        R"({"a":1,"b":"oops","c":3,"d":4,"label":999})");
    ASSERT_FALSE(bad_mixed.has_value());
    EXPECT_NE(bad_mixed.error().what().find("field 'b'"), std::string::npos);
    EXPECT_NE(bad_mixed.error().what().find("field 'label'"), std::string::npos);

    // Zero-reloc lookup_enum_single_wire_name (negative values + gaps + OOB).
    EXPECT_EQ(rfl::internal::direct::lookup_enum_single_wire_name(CandJColor::Red),
              std::optional<std::string_view>("Red"));
    EXPECT_EQ(rfl::internal::direct::lookup_enum_single_wire_name(CandJColor::Green),
              std::optional<std::string_view>("Green"));
    EXPECT_EQ(rfl::internal::direct::lookup_enum_single_wire_name(CandJColor::Blue),
              std::optional<std::string_view>("Blue"));
    EXPECT_FALSE(
        rfl::internal::direct::lookup_enum_single_wire_name(
            static_cast<CandJColor>(3))
            .has_value());
    EXPECT_FALSE(
        rfl::internal::direct::lookup_enum_single_wire_name(
            static_cast<CandJColor>(999))
            .has_value());

    // Zero-reloc EnumNamesOnly cold diagnostic (PackedEnumNamesHolder).
    const auto bad_enum = rfl::json::read<CandJEnumBox, rfl::EnumNamesOnly>(
        R"({"color":"Purple","name":"ok"})");
    ASSERT_FALSE(bad_enum.has_value());
    EXPECT_NE(bad_enum.error().what().find("Invalid enum value: 'Purple'."),
              std::string::npos);
    EXPECT_NE(bad_enum.error().what().find("Red"), std::string::npos);
    EXPECT_NE(bad_enum.error().what().find("Green"), std::string::npos);
    EXPECT_NE(bad_enum.error().what().find("Blue"), std::string::npos);

    // Empty struct root read + NoExtraFields diagnostic (kEmptyStructDiagBlob).
    const auto ok_empty = rfl::json::read<CandJEmpty, rfl::NoExtraFields>("{}");
    ASSERT_TRUE(ok_empty.has_value()) << ok_empty.error().what();
    const auto bad_empty_extra =
        rfl::json::read<CandJEmpty, rfl::NoExtraFields>(R"({"extra":1})");
    ASSERT_FALSE(bad_empty_extra.has_value());
    EXPECT_NE(bad_empty_extra.error().what().find("extra"), std::string::npos);
    const auto bad_empty_type = rfl::json::read<CandJEmpty>("42");
    ASSERT_FALSE(bad_empty_type.has_value());
  }

  // 2. String-vector direct JSON writer parity (empty, small, escaped, large).
  {
    const std::vector<std::string> sv_small = {"a", "b\"c\\d", "\n\t", "ok"};
    EXPECT_EQ(rfl::json::write(sv_small), write_via_dom(sv_small));
    std::vector<std::string> sv_large;
    for (int i = 0; i < 64; ++i) {
      sv_large.push_back("item_" + std::to_string(i) + (i == 33 ? "\"q" : ""));
    }
    EXPECT_EQ(rfl::json::write(sv_large), write_via_dom(sv_large));
    std::string reused(64, 'x');
    rfl::json::write(sv_large, reused);
    EXPECT_EQ(reused, write_via_dom(sv_large));
  }

  // 3. Header-only Error packed missing-fields & validation formatting parity.
  {
    static constexpr std::array<std::string_view, 12> kNames = {
        "f0", "f1", "f2", "f3", "f4", "f5",
        "f6", "f7", "f8", "f9", "f10", "f11"};
    auto e1 = rfl::Error::make_lazy_missing_fields(kNames.data(), kNames.size(),
                                                   std::uint64_t{1} << 3);
    EXPECT_EQ(e1.what(), "Field named 'f3' not found.");
    const auto d1 = e1.details();
    ASSERT_EQ(d1.size(), 1u);
    EXPECT_EQ(d1[0].message, "Field named 'f3' not found.");

    auto e12 = rfl::Error::make_lazy_missing_fields(
        kNames.data(), kNames.size(), (std::uint64_t{1} << 12) - 1ULL);
    EXPECT_NE(e12.what().find("Found 12 errors:"), std::string::npos);
    EXPECT_NE(e12.what().find("More than 10 errors occurred"),
              std::string::npos);
    const auto e12_copy = e12;
    EXPECT_EQ(e12_copy.what(), e12.what());
    const auto d12 = std::move(e12).details();
    EXPECT_EQ(d12.size(), 12u);

    auto short_nf = rfl::Error::make_lazy_key_not_found("short_key");
    EXPECT_EQ(short_nf.what(), "Key named 'short_key' not found.");
    auto long_nf = rfl::Error::make_lazy_key_not_found(
        "a_very_long_key_name_exceeding_twenty_four_bytes");
    EXPECT_EQ(
        long_nf.what(),
        "Key named 'a_very_long_key_name_exceeding_twenty_four_bytes' not found.");

    auto long_unused = rfl::Error::make_lazy_unused_field(
        "an_unexpected_long_field_name_exceeding_twenty_four_bytes");
    EXPECT_EQ(long_unused.what(),
              "Value named "
              "'an_unexpected_long_field_name_exceeding_twenty_four_bytes' not "
              "used.");
    EXPECT_EQ(long_unused.details().size(), 1u);

    const auto bad_i = rfl::Validator<std::int64_t, rfl::Minimum<10>>::from_value(-5);
    ASSERT_FALSE(bad_i.has_value());
    EXPECT_EQ(bad_i.error().what(),
              "Value expected to be greater than or equal to 10, but got -5.");

    const auto bad_u =
        rfl::Validator<std::uint64_t, rfl::Maximum<100U>>::from_value(250U);
    ASSERT_FALSE(bad_u.has_value());
    EXPECT_EQ(bad_u.error().what(),
              "Value expected to be less than or equal to 100, but got 250.");

    const auto bad_d =
        rfl::Validator<double, rfl::Minimum<1.5>>::from_value(0.25);
    ASSERT_FALSE(bad_d.has_value());
    EXPECT_EQ(bad_d.error().what(),
              "Value expected to be greater than or equal to 1.5, but got 0.25.");

    const auto bad_sz =
        rfl::Validator<std::string, rfl::Size<rfl::Minimum<2>>>::from_value("x");
    ASSERT_FALSE(bad_sz.has_value());
    EXPECT_NE(bad_sz.error().what().find("Size validation failed:"),
              std::string::npos);

    // 4. DirectRootStateGuard stays live across error finalization so failing
    // Reflector::to callbacks execute strictly once (strict/comments x
    // default/NoExtraFields).
    auto check_single_callback = [&]<class... Ps>(const bool _with_flags) {
      g_cand_j_port_calls = 0;
      const auto r =
          _with_flags
              ? rfl::json::read<CandJCountingPortQuery, Ps...>(
                    R"(/*c*/{"port":0})", rfl::json::allow_comments)
              : rfl::json::read<CandJCountingPortQuery, Ps...>(
                    R"({"port":0})");
      ASSERT_FALSE(r.has_value());
      EXPECT_EQ(g_cand_j_port_calls, 1);
      EXPECT_NE(r.error().what().find("Rejected 1"), std::string::npos);
    };
    check_single_callback.template operator()<>(false);
    check_single_callback.template operator()<>(true);
    check_single_callback.template operator()<rfl::NoExtraFields>(false);
    check_single_callback.template operator()<rfl::NoExtraFields>(true);

    // 5. Out-of-order / reversed key paths (short struct packed names, 4-field
    // linear ReadPlan, and hash-table ReadPlan) + cold fallback (unknown,
    // duplicate, escaped, NoExtraFields).
    {
      const auto r = rfl::json::read<CandJShortThree>(
          R"({"opt":9,"unknown_skip":[1,2],"label":"hi","label":"dup","a":7})");
      ASSERT_TRUE(r.has_value()) << r.error().what();
      EXPECT_EQ(r->a, 7);
      EXPECT_EQ(r->label, "hi");
      ASSERT_TRUE(r->opt.has_value());
      EXPECT_EQ(*r->opt, 9);

      const auto r_esc = rfl::json::read<CandJShortThree, rfl::NoExtraFields>(
          R"({"opt":3,"lab\u0065l":"esc","a":5})");
      ASSERT_TRUE(r_esc.has_value()) << r_esc.error().what();
      EXPECT_EQ(r_esc->label, "esc");

      const auto r_bad = rfl::json::read<CandJShortThree, rfl::NoExtraFields>(
          R"({"opt":3,"extra_k":1,"label":"ok","a":5})");
      ASSERT_FALSE(r_bad.has_value());
      EXPECT_NE(r_bad.error().what().find("extra_k"), std::string::npos);
    }
    {
      const auto r = rfl::json::read<CandJPlanFour>(
          R"({"k4":2.5,"skip_me":{"x":1},"k3":true,"k2":"v","k2":"dup","k1":42})");
      ASSERT_TRUE(r.has_value()) << r.error().what();
      EXPECT_EQ(r->k1, 42);
      EXPECT_EQ(r->k2, "v");
      EXPECT_TRUE(r->k3);
      ASSERT_TRUE(r->k4.has_value());
      EXPECT_DOUBLE_EQ(*r->k4, 2.5);

      const auto r_bad = rfl::json::read<CandJPlanFour, rfl::NoExtraFields>(
          R"({"k4":1.0,"bogus":true,"k3":false,"k2":"a","k1":1})");
      ASSERT_FALSE(r_bad.has_value());
      EXPECT_NE(r_bad.error().what().find("bogus"), std::string::npos);
    }
    {
      const auto r = rfl::json::read<CandJPlanHash>(
          R"({"tail":99,"long_field_name_exceeding_16_bytes":"ok","f7":7,"f6":6,"extra":0,"f5":5,"f4":4,"f3":3,"f2":2,"f1":1,"f0":0})");
      ASSERT_TRUE(r.has_value()) << r.error().what();
      EXPECT_EQ(r->f0, 0);
      EXPECT_EQ(r->f7, 7);
      EXPECT_EQ(r->long_field_name_exceeding_16_bytes, "ok");
      ASSERT_TRUE(r->tail.has_value());
      EXPECT_EQ(*r->tail, 99);

      const auto r_esc = rfl::json::read<CandJPlanHash, rfl::NoExtraFields>(
          R"({"tail":8,"long_field_name_exceeding_16_byt\u0065s":"yes","f7":7,"f6":6,"f5":5,"f4":4,"f3":3,"f2":2,"f1":1,"f0":0})");
      ASSERT_TRUE(r_esc.has_value()) << r_esc.error().what();
      EXPECT_EQ(r_esc->long_field_name_exceeding_16_bytes, "yes");

      const auto r_bad = rfl::json::read<CandJPlanHash, rfl::NoExtraFields>(
          R"({"tail":8,"long_field_name_exceeding_16_bytes":"yes","f7":7,"f6":6,"f5":5,"f4":4,"f3":3,"f2":2,"f1":1,"f0":0,"nope":1})");
      ASSERT_FALSE(r_bad.has_value());
      EXPECT_NE(r_bad.error().what().find("nope"), std::string::npos);
    }
  }
}

TEST(json, direct_candidate_jb_root_driver_and_known_validators) {
  using NonEmptyStr = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;
  using NonNegI64 = rfl::Validator<std::int64_t, rfl::Minimum<0>>;

  // 1. InPlace table struct: ModeInPlace, ModeOpt, ModeSlot (Omittable), plus
  // multi-validator pack exclusion (Maximum<10> still enforced).
  {
    const auto ok = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"count":7,"name":"obs","opt_count":0,"tag":"v1","bounded":10})");
    ASSERT_TRUE(ok.has_value()) << ok.error().what();
    EXPECT_EQ(ok->count.value(), 7);
    ASSERT_TRUE(ok->name.has_value());
    EXPECT_EQ(ok->name->value(), "obs");
    ASSERT_TRUE(ok->opt_count.has_value());
    EXPECT_EQ(ok->opt_count->value(), 0);
    ASSERT_TRUE(ok->tag.has_value());
    EXPECT_EQ(ok->tag.value().value(), "v1");
    EXPECT_EQ(ok->bounded.value(), 10);

    // Reversed key order + explicit nulls on optional validators.
    const auto ok_rev = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"bounded":0,"opt_count":null,"name":null,"count":12})");
    ASSERT_TRUE(ok_rev.has_value()) << ok_rev.error().what();
    EXPECT_EQ(ok_rev->count.value(), 12);
    EXPECT_FALSE(ok_rev->name.has_value());
    EXPECT_FALSE(ok_rev->opt_count.has_value());
    EXPECT_FALSE(ok_rev->tag.has_value());

    // Empty string rejected with exact from_value error message.
    const auto expected_empty_err = NonEmptyStr::from_value("").error().what();
    const auto bad_empty = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"count":1,"name":"","bounded":1})");
    ASSERT_FALSE(bad_empty.has_value());
    EXPECT_NE(bad_empty.error().what().find(expected_empty_err),
              std::string::npos);

    // Negative int64 rejected with exact from_value error message.
    const auto expected_neg_err = NonNegI64::from_value(-5).error().what();
    const auto bad_neg = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"count":-5,"bounded":1})");
    ASSERT_FALSE(bad_neg.has_value());
    EXPECT_NE(bad_neg.error().what().find(expected_neg_err), std::string::npos);

    // Omittable<NonEmptyStr> rejects explicit null; multi-validator rejects 11.
    const auto bad_omit_null = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"count":1,"tag":null,"bounded":1})");
    ASSERT_FALSE(bad_omit_null.has_value());
    const auto bad_bounded = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"count":1,"bounded":11})");
    ASSERT_FALSE(bad_bounded.has_value());

    // Wrong JSON type, float, overflow, and -0 edge cases for NonEmptyStr and
    // NonNegI64.
    const auto bad_type_s = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"count":1,"name":123,"bounded":1})");
    ASSERT_FALSE(bad_type_s.has_value());
    EXPECT_NE(bad_type_s.error().what().find("Could not cast to string."),
              std::string::npos);
    const auto bad_type_i = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"count":"not_an_int","bounded":1})");
    ASSERT_FALSE(bad_type_i.has_value());
    EXPECT_NE(bad_type_i.error().what().find("Could not cast to int."),
              std::string::npos);
    const auto bad_float_i = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"count":1.5,"bounded":1})");
    ASSERT_FALSE(bad_float_i.has_value());
    EXPECT_NE(bad_float_i.error().what().find("Could not cast to int."),
              std::string::npos);
    const auto bad_neg_float_i = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"count":-1.5,"bounded":1})");
    ASSERT_FALSE(bad_neg_float_i.has_value());
    EXPECT_NE(bad_neg_float_i.error().what().find("Could not cast to int."),
              std::string::npos);
    const auto bad_overflow_i = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"count":9223372036854775808,"bounded":1})");
    ASSERT_FALSE(bad_overflow_i.has_value());
    EXPECT_NE(bad_overflow_i.error().what().find(
                  "Integer is out of range for the target type."),
              std::string::npos);
    const auto bad_huge_i = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"count":999999999999999999999,"bounded":1})");
    ASSERT_FALSE(bad_huge_i.has_value());
    EXPECT_NE(bad_huge_i.error().what().find("Could not cast to int."),
              std::string::npos);
    const auto ok_neg_zero = rfl::json::read<CandJBValidatorsInPlace>(
        R"({"count":-0,"bounded":0})");
    ASSERT_TRUE(ok_neg_zero.has_value()) << ok_neg_zero.error().what();
    EXPECT_EQ(ok_neg_zero->count.value(), 0);
  }

  // 2. Non-inplace table struct: ModeSlot + ModeSlotOpt + non-int NTTP
  // thresholds (1UL, 0LL) + NoExtraFields + allow_comments root drivers.
  {
    const auto ok = rfl::json::read<CandJBValidatorsNonInPlace,
                                    rfl::NoExtraFields>(
        R"({"req_name":"hello","opt_name":null,"req_nonneg":0,"opt_nonneg":42,"ul_name":"u","ll_nonneg":9})");
    ASSERT_TRUE(ok.has_value()) << ok.error().what();
    EXPECT_EQ(ok->req_name.value(), "hello");
    EXPECT_FALSE(ok->opt_name.has_value());
    EXPECT_EQ(ok->req_nonneg.value(), 0);
    ASSERT_TRUE(ok->opt_nonneg.has_value());
    EXPECT_EQ(ok->opt_nonneg->value(), 42);
    EXPECT_EQ(ok->ul_name.value(), "u");
    EXPECT_EQ(ok->ll_nonneg.value(), 9);

    const auto ok_comments = rfl::json::read<CandJBValidatorsNonInPlace,
                                             rfl::NoExtraFields>(
        R"(/*c*/{"ll_nonneg":1,"ul_name":"x","opt_nonneg":null,"req_nonneg":3,"opt_name":"y","req_name":"z"})",
        rfl::json::allow_comments);
    ASSERT_TRUE(ok_comments.has_value()) << ok_comments.error().what();
    EXPECT_EQ(ok_comments->req_name.value(), "z");
    ASSERT_TRUE(ok_comments->opt_name.has_value());
    EXPECT_EQ(ok_comments->opt_name->value(), "y");
    EXPECT_FALSE(ok_comments->opt_nonneg.has_value());

    const auto bad_ul = rfl::json::read<CandJBValidatorsNonInPlace>(
        R"({"req_name":"a","req_nonneg":0,"ul_name":"","ll_nonneg":0})");
    ASSERT_FALSE(bad_ul.has_value());
    EXPECT_NE(bad_ul.error().what().find("Size validation failed:"),
              std::string::npos);

    const auto bad_ll = rfl::json::read<CandJBValidatorsNonInPlace>(
        R"({"req_name":"a","req_nonneg":0,"ul_name":"b","ll_nonneg":-1})");
    ASSERT_FALSE(bad_ll.has_value());
    EXPECT_NE(bad_ll.error().what().find("-1"), std::string::npos);

    const auto bad_extra = rfl::json::read<CandJBValidatorsNonInPlace,
                                           rfl::NoExtraFields>(
        R"({"req_name":"a","req_nonneg":0,"ul_name":"b","ll_nonneg":0,"extra":1})");
    ASSERT_FALSE(bad_extra.has_value());
    EXPECT_NE(bad_extra.error().what().find("extra"), std::string::npos);
  }

  // 3. Derived validators inheriting Minimum<0> / Size<Minimum<1>> MUST NOT
  // match built-in fast table/diag kinds.
  {
    const auto ok = rfl::json::read<CandJBDerivedValidators>(
        R"({"even_id":4,"slug":"ok_slug","a":1,"b":2})");
    ASSERT_TRUE(ok.has_value()) << ok.error().what();
    const auto bad_odd = rfl::json::read<CandJBDerivedValidators>(
        R"({"even_id":3,"slug":"ok","a":1,"b":2})");
    ASSERT_FALSE(bad_odd.has_value());
    EXPECT_NE(bad_odd.error().what().find("Must be nonnegative even"),
              std::string::npos);
    const auto bad_space = rfl::json::read<CandJBDerivedValidators>(
        R"({"even_id":2,"slug":"has space","a":1,"b":2})");
    ASSERT_FALSE(bad_space.has_value());
    EXPECT_NE(bad_space.error().what().find("without spaces"),
              std::string::npos);
  }
}

TEST(json, direct_candidate_k_enum_fast_writer_and_diag_gc) {
  // 1. Bounded struct with >=6 fields including floats + non-flag string enum
  // (exercises write_bounded_struct_outlined + enum fast writer, both in-range
  // and out-of-range enum values).
  {
    CandKTransform tr{};
    tr.sourceWidth = 1920.0f;
    tr.sourceHeight = 1080.0f;
    tr.positionX = 12.5f;
    tr.rotation = -45.25f;
    tr.alignment = 5U;
    tr.boundsType = CandKBounds::SCALE_INNER;
    tr.cropLeft = -3;
    tr.cropToBounds = true;

    const std::string direct_js = rfl::json::write(tr);
    EXPECT_EQ(direct_js, write_via_dom(tr));
    const auto back = rfl::json::read<CandKTransform>(direct_js);
    ASSERT_TRUE(back.has_value()) << back.error().what();
    EXPECT_EQ(back->boundsType, CandKBounds::SCALE_INNER);
    EXPECT_EQ(back->cropLeft, -3);
    EXPECT_TRUE(back->cropToBounds);

    // Out-of-range enum value must serialize as quoted integer identically to
    // DOM writer.
    tr.boundsType = static_cast<CandKBounds>(99);
    EXPECT_EQ(rfl::json::write(tr), write_via_dom(tr));

    // UnderlyingEnums processor still writes bare integer.
    tr.boundsType = CandKBounds::STRETCH;
    EXPECT_EQ(rfl::json::write<rfl::UnderlyingEnums>(tr),
              write_via_dom<rfl::UnderlyingEnums>(tr));

    // Non-finite float handling via write_non_finite_double_raw.
    CandKTransform nan_tr = tr;
    nan_tr.positionX = std::numeric_limits<float>::quiet_NaN();
    const std::string nan_allowed =
        rfl::json::write(nan_tr, rfl::json::allow_inf_and_nan);
    EXPECT_NE(nan_allowed.find("NaN"), std::string::npos);
#if RFL_HAS_EXCEPTIONS
    EXPECT_THROW((void)rfl::json::write(nan_tr), std::runtime_error);
#endif
  }

  // 2. Flat-string parent struct + vector of entries embedding outlined bounded
  // transform + optional enum (engaged and nullopt, default and NoOptionals),
  // including out-of-range unsigned-underlying enum fallback.
  {
    std::vector<CandKSceneItemEntry> items;
    for (int i = 0; i < 4; ++i) {
      CandKSceneItemEntry e{};
      e.sceneItemId = i + 1;
      e.sourceName = (i == 2) ? "Cam \"A\"\n1" : ("Source_" + std::to_string(i));
      e.blendMode = (i == 3)
                        ? static_cast<CandKBlend>(200)
                        : ((i % 2 == 0) ? CandKBlend::NORMAL
                                        : CandKBlend::ADDITIVE);
      if (i % 2 == 1) e.optBounds = CandKBounds::STRETCH;
      e.transform.sourceWidth = 1280.0f;
      e.transform.boundsType =
          (i == 3) ? static_cast<CandKBounds>(-7) : CandKBounds::NONE;
      e.enabled = (i != 1);
      items.push_back(std::move(e));
    }
    EXPECT_EQ(rfl::json::write(items), write_via_dom(items));
    EXPECT_EQ(rfl::json::write<rfl::NoOptionals>(items),
              write_via_dom<rfl::NoOptionals>(items));

    // Reused output string write_into spill + shrink exercise.
    std::string out(5000, 'x');
    rfl::json::write(items, out);
    EXPECT_EQ(out, write_via_dom(items));
  }

  // 3. Bytestring & Generic diagnostics still report exact field errors via
  // CustomBase (after removing them from resolve_diag_field_fn's hard switch).
  {
    const auto bad_b64 = rfl::json::read<CandKDiagGenericAndBytes>(
        R"({"blob":123,"payload":{"ok":true},"seq":1})");
    ASSERT_FALSE(bad_b64.has_value());
    EXPECT_NE(bad_b64.error().what().find("blob"), std::string::npos);
    EXPECT_NE(bad_b64.error().what().find("Base64"), std::string::npos);

    const auto bad_b64_chars = rfl::json::read<CandKDiagGenericAndBytes>(
        R"({"blob":"not valid base64!!!","payload":1,"seq":2})");
    ASSERT_FALSE(bad_b64_chars.has_value());
    EXPECT_NE(bad_b64_chars.error().what().find("blob"), std::string::npos);

    const auto missing_generic = rfl::json::read<CandKDiagGenericAndBytes>(
        R"({"blob":"aGVsbG8=","seq":3})");
    ASSERT_FALSE(missing_generic.has_value());
    EXPECT_NE(missing_generic.error().what().find("payload"),
              std::string::npos);

    const auto ok_gb = rfl::json::read<CandKDiagGenericAndBytes>(
        R"({"blob":"aGVsbG8=","payload":{"k":[1,2]},"seq":3})");
    ASSERT_TRUE(ok_gb.has_value()) << ok_gb.error().what();
    EXPECT_EQ(ok_gb->seq, 3);
  }
}

TEST(json, direct_candidate_l_named_tuple_present_raw_fast_writers) {
  // 1. rfl::Present<std::optional<...>> inside flat-string struct & vector,
  // plus rfl::Pick bounded NamedTuple and std::vector<NamedTuple>.
  {
    std::vector<CandLSceneItemEntry> items;
    std::vector<CandLSceneItemBasic> basics;
    for (int i = 0; i < 4; ++i) {
      CandLSceneItemEntry e{};
      e.sceneItemId = 100 + i;
      e.sceneItemIndex = static_cast<std::size_t>(i);
      e.sceneItemEnabled = (i % 2 == 0);
      e.sceneItemTransform.sourceWidth = 1920.0f;
      e.sceneItemTransform.boundsType =
          (i == 3) ? CandKBounds::SCALE_INNER : CandKBounds::NONE;
      e.sceneItemBlendMode =
          (i == 2) ? CandKBlend::ADDITIVE : CandKBlend::NORMAL;
      e.sourceName =
          (i == 1) ? "Line \"1\"\nTab\t2" : ("Src_" + std::to_string(i));
      if (i % 2 == 0) {
        e.inputKind = (i == 2) ? std::string("obs\"kind") : std::string("ffmpeg");
        e.isGroup = (i == 2);
      }
      basics.emplace_back(e.sceneItemId, e.sceneItemIndex);
      items.push_back(std::move(e));
    }
    EXPECT_EQ(rfl::json::write(items), write_via_dom(items));
    EXPECT_EQ(rfl::json::write<rfl::NoOptionals>(items),
              write_via_dom<rfl::NoOptionals>(items));
    EXPECT_EQ(rfl::json::write(basics), write_via_dom(basics));
    EXPECT_EQ(rfl::json::write(basics[0]), write_via_dom(basics[0]));
    EXPECT_EQ(rfl::json::write<rfl::NoFieldNames>(basics[0]),
              write_via_dom<rfl::NoFieldNames>(basics[0]));

    std::string out(5000, 'x');
    rfl::json::write(items, out);
    EXPECT_EQ(out, write_via_dom(items));
    std::string small_out(16, 'z');
    rfl::json::write(basics, small_out);
    EXPECT_EQ(small_out, write_via_dom(basics));
  }

  // 2. rfl::Merge flat-str NamedTuple with Present<optional<uint64_t>>.
  {
    const CandLStatsResponse s1(12.5, 512.25, 59.94, 3U, 9999U,
                                std::optional<std::uint64_t>{42ULL},
                                std::optional<std::uint64_t>{std::nullopt});
    EXPECT_EQ(rfl::json::write(s1), write_via_dom(s1));
    EXPECT_EQ(rfl::json::write<rfl::NoOptionals>(s1),
              write_via_dom<rfl::NoOptionals>(s1));
    std::string out(64, 'a');
    rfl::json::write(s1, out);
    EXPECT_EQ(out, write_via_dom(s1));
  }

  // 3. rfl::json::Raw inside flat-str struct & rfl::Omit NamedTuple,
  // exercising string escape before & after Raw (_dyn_rem tracking) and
  // pretty-printing.
  {
    CandLSourceFilterEntry f{};
    f.filterEnabled = true;
    f.filterIndex = 2;
    f.filterKind = "color_\"escape\"\nfilter";
    f.filterName = "MyFilter";
    f.filterSettings =
        rfl::json::Raw::from_trusted_string(R"({"gamma":1.5,"arr":[1,2,3]})");
    f.trailingNotes = "after \"raw\"\tline";
    EXPECT_EQ(rfl::json::write(f), write_via_dom(f));
    EXPECT_EQ(rfl::json::write(f, rfl::json::pretty),
              rfl::json::write(rfl::json::read<rfl::Generic>(write_via_dom(f)).value(),
                               rfl::json::pretty));

    const CandLSourceFilterDetail detail(f.filterEnabled, f.filterIndex,
                                         f.filterKind, f.filterSettings,
                                         f.trailingNotes);
    EXPECT_EQ(rfl::json::write(detail), write_via_dom(detail));

    // Default-constructed Raw ("null") and Omittable / Present<optional<Raw>>.
    CandLOmittableRawDto empty_dto{};
    EXPECT_EQ(rfl::json::write(empty_dto), write_via_dom(empty_dto));
    EXPECT_EQ(rfl::json::write<rfl::NoOptionals>(empty_dto),
              write_via_dom<rfl::NoOptionals>(empty_dto));

    CandLOmittableRawDto full_dto{};
    full_dto.code = 7;
    full_dto.label = "esc\"str";
    full_dto.payload = rfl::json::Raw::from_trusted_string(R"({"a":1})");
    full_dto.alwaysRaw = rfl::json::Raw::from_trusted_string("[true]");
    full_dto.optRaw = rfl::json::Raw{};  // "null"
    EXPECT_EQ(rfl::json::write(full_dto), write_via_dom(full_dto));
    EXPECT_EQ(rfl::json::write<rfl::NoOptionals>(full_dto),
              write_via_dom<rfl::NoOptionals>(full_dto));

    // 3-state Omittable<optional<int>> must preserve omitted vs null vs value.
    CandLThreeStateOmittable t_omit{};
    CandLThreeStateOmittable t_null{std::optional<int>{std::nullopt}};
    CandLThreeStateOmittable t_val{std::optional<int>{9}};
    EXPECT_EQ(rfl::json::write(t_omit), "{}");
    EXPECT_EQ(rfl::json::write(t_null), R"({"tri":null})");
    EXPECT_EQ(rfl::json::write(t_val), R"({"tri":9})");
  }

  // 4. Outlined NamedTuple (vector + optional + Skip), empty NamedTuple<>,
  // and SnakeCaseToCamelCase on nested struct inside NamedTuple.
  {
    const CandLOutlinedNT nt1(CandLSnakeInner{11}, std::vector<int>{1, 2, 3},
                              std::optional<std::string>{std::nullopt},
                              rfl::Skip<int>{99});
    EXPECT_EQ(rfl::json::write(nt1), write_via_dom(nt1));
    EXPECT_EQ(rfl::json::write<rfl::NoOptionals>(nt1),
              write_via_dom<rfl::NoOptionals>(nt1));
    EXPECT_EQ(rfl::json::write<rfl::SnakeCaseToCamelCase>(nt1),
              write_via_dom<rfl::SnakeCaseToCamelCase>(nt1));

    const CandLOutlinedNT nt2(CandLSnakeInner{22}, std::vector<int>{},
                              std::optional<std::string>{"hi"},
                              rfl::Skip<int>{5});
    EXPECT_EQ(rfl::json::write(nt2), write_via_dom(nt2));

    const rfl::NamedTuple<> empty_nt{};
    EXPECT_EQ(rfl::json::write(empty_nt), "{}");
    EXPECT_EQ(rfl::json::write(empty_nt), write_via_dom(empty_nt));
  }
}

#endif  // RFL_JSON_FLAGS_HPP_

}  // namespace test_direct_json_codec
