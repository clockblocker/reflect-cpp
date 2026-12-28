#include <gtest/gtest.h>
// Adversarial regression & BEFORE->AFTER reproducer test suite for Stage 1
// V14r7 (includes all 15 V14r6 checks PLUS all V14R6-P1-1/P1-2/SIMP-394/
// SIMP-390/SIMP-404/V14R6-P2-1..6 checks!).
// Uses exact-size non-NUL-terminated heap allocations (`std::malloc(n)` via
// `HeapSlice`) so ASan deterministically catches even 1-byte over-reads!

#include <rfl/Attribute.hpp>
#include <rfl/Box.hpp>
#include <rfl/Bytestring.hpp>
#include <rfl/Commented.hpp>
#include <rfl/DefaultIfMissing.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/Deprecated.hpp>
#include <rfl/Description.hpp>
#include <rfl/ExtraFields.hpp>
#include <rfl/MaxDepth.hpp>
#include <rfl/NoDuplicateKeys.hpp>
#include <rfl/NoExtraFields.hpp>
#include <rfl/NoOptionals.hpp>
#include <rfl/Positional.hpp>
#include <rfl/Ref.hpp>
#include <rfl/Rename.hpp>
#include <rfl/Short.hpp>
#include <rfl/Skip.hpp>
#include <rfl/Vectorstring.hpp>
#include <rfl/json.hpp>

#include <array>
#define V14R6_CHECK(cond)                                                    \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "V14R6_CHECK FAILED at line %d: %s\n", __LINE__, \
                   #cond);                                                   \
      std::abort();                                                          \
    }                                                                        \
  } while (0)
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <forward_list>
#include <span>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <new>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace v14r7_test {

// Exact-size non-NUL-terminated heap slice so ASan catches 1-byte OOB reads!
struct HeapSlice {
  char* ptr = nullptr;
  std::size_t len = 0;
  explicit HeapSlice(std::string_view sv) : len(sv.size()) {
    ptr = static_cast<char*>(std::malloc(len > 0 ? len : 1));
    V14R6_CHECK(ptr != nullptr);
    if (len > 0) std::memcpy(ptr, sv.data(), len);
  }
  ~HeapSlice() { std::free(ptr); }
  HeapSlice(const HeapSlice&) = delete;
  HeapSlice& operator=(const HeapSlice&) = delete;
  std::string_view view() const noexcept { return {ptr, len}; }
};

struct Point {
  int x;
  int y;
  auto operator<=>(const Point&) const = default;
};

struct PointHash {
  std::size_t operator()(const Point& p) const noexcept {
    return static_cast<std::size_t>(p.x) * 1315423911ULL ^
           static_cast<std::size_t>(p.y);
  }
};

struct SmallRec {
  int a;
};

// SIMP-391: Invalid UTF-8 key byte in Rename
struct BadUtf8KeyRec {
  rfl::Rename<"\xFF", int> x;
};

// V14R5-P0-3: Aggregate with class-specific operator new/delete
static int g_custom_new_calls = 0;
static int g_custom_del_calls = 0;
struct CustomAllocAgg {
  int x;
  static void* operator new(std::size_t n) {
    ++g_custom_new_calls;
    return ::operator new(n);
  }
  static void operator delete(void* p) noexcept {
    ++g_custom_del_calls;
    ::operator delete(p);
  }
};
struct HolderCustomAlloc {
  std::unique_ptr<CustomAllocAgg> p;
};

// SIMP-393 / V14R5-P0-6: Empty Bytestring & Vectorstring inside vector<FlatAgg>
struct WithBytes {
  int id;
  rfl::Bytestring b;
  rfl::Vectorstring v;
};

// SIMP-394 / V14R5-P1-1 / V14R6-P1-1 / V14R6-P1-2: Custom Parser::write
// omitting field 0 + specializing on Parent<W>::Object, BOTH direct AND
// wrapped inside Rename/Description/DefaultVal/Commented/optional/Box/Ref/variant/ReflectionType!
struct OmittingTag {
  bool emit_it = false;
};
struct StrictObjParserTag {
  int v = 0;
};
struct OmitFirstRec {
  OmittingTag first;
  int second;
  rfl::ExtraFields<int> extras;
};
struct WrappedOmitRenameRec {
  rfl::Rename<"first", OmittingTag> first;
  int second;
  rfl::ExtraFields<int> extras;
};
struct WrappedOmitDescRec {
  rfl::Description<"d", rfl::DefaultVal<OmittingTag>> first;
  int second;
  rfl::ExtraFields<int> extras;
};
struct WrappedOmitCommentRec {
  rfl::Commented<OmittingTag> first;
  int second;
};
struct WrappedOmitOptRec {
  std::optional<OmittingTag> first;
  int second;
  rfl::ExtraFields<int> extras;
};
struct WrappedOmitBoxRec {
  rfl::Box<OmittingTag> first = rfl::make_box<OmittingTag>();
  int second = 2;
};
struct WrappedOmitVarRec {
  std::variant<OmittingTag, int> first = OmittingTag{false};
  int second = 2;
};
struct StrictObjRec {
  StrictObjParserTag a;
  int b;
};
struct StrictObjBoxRec {
  rfl::Box<StrictObjParserTag> a = rfl::make_box<StrictObjParserTag>(StrictObjParserTag{9});
  int b = 10;
};
struct StrictObjRefRec {
  rfl::Ref<StrictObjParserTag> a = rfl::make_ref<StrictObjParserTag>(StrictObjParserTag{9});
  int b = 10;
};
struct StrictObjOptRec {
  std::optional<StrictObjParserTag> a = StrictObjParserTag{9};
  int b = 10;
};
struct StrictObjVarRec {
  std::variant<int, StrictObjParserTag> a = StrictObjParserTag{9};
  int b = 10;
};
struct StrictObjRenRec {
  rfl::Rename<"a", StrictObjParserTag> x = StrictObjParserTag{9};
  int b = 10;
};
struct StrictObjReflWrap {
  using ReflectionType = StrictObjParserTag;
  StrictObjParserTag inner{9};
  const StrictObjParserTag& reflection() const { return inner; }
};
struct StrictObjReflRec {
  StrictObjReflWrap a;
  int b = 10;
};

// SIMP-395 / V14R5-P1-2: Custom Parser on rfl::SkipSerialization<int>
struct CustomSkipTag {
  int v = 0;
};
struct SkipRec {
  int id;
  rfl::SkipSerialization<CustomSkipTag> sk;
};

// V14R6-P2-1: volatile field inside flat struct vector (GCC 13 constexpr
// structured bindings disallow volatile aggregate reflection; tested on Clang)
#ifdef __clang__
struct VolatileFlatRec {
  volatile int x;
  int y;
};
#endif

// V14R6-P2-6: CompactRecordArrayWriter rollback (non-empty vector on elem 1) & single process()
struct RollbackAreaRec {
  int id;
  std::vector<int> items;
};

static int g_count_proc_calls = 0;
struct CountingProc {
  static constexpr bool all_required_ = false;
  static constexpr bool no_field_names_ = false;
  static constexpr bool preserves_bindings = true;
  static constexpr std::size_t added_prefix_fields = 0;
  template <class StructType, class NamedTupleType>
  static auto process(NamedTupleType&& _nt) {
    ++g_count_proc_calls;
    return std::forward<NamedTupleType>(_nt);
  }
};
static_assert(rfl::Processors<CountingProc>::preserves_bindings);
static_assert(rfl::Processors<CountingProc>::added_prefix_fields == 0U);
static_assert(
    rfl::parsing::detail::CompactRecordArrayWriter<
        rfl::json::Reader, rfl::json::Writer, std::vector<RollbackAreaRec>,
        rfl::Processors<CountingProc>>::enabled);

struct ReadonlyNtLike {
  using RflReadonlyTag = void;
  int x = 1;
  auto named_tuple() const { return rfl::make_named_tuple(rfl::Field<"x", int>{x}); }
};
struct DummySink {
  template <class>
  static consteval bool is_custom_writer() noexcept {
    return false;
  }
};

// V14R5-P1-4: Sibling non-constexpr-default-constructible field + side-effecting noexcept NSDMI
static int g_p14_nsdmi_runs = 0;
static int bump_p14() noexcept {
  ++g_p14_nsdmi_runs;
  return 7;
}
struct SiblingPtrNsdmi {
  std::unique_ptr<int> ptr;
  int x = bump_p14();
};
struct SiblingMapNsdmi {
  std::map<std::string, int> m;
  int x = bump_p14();
};
struct SiblingRenameNsdmi {
  rfl::Rename<"k", bool> flag;
  int x = bump_p14();
};

// Stage 2 slang-server P1 + SIMP-404 (Skip): Nested structs with NSDMIs wrapped in all 9 wrappers!
struct SlangLikeConfig {
  struct HoverConfig {
    enum class DocCommentFormat { plaintext, markdown, raw };
    rfl::Description<"desc", DocCommentFormat> docCommentFormat =
        DocCommentFormat::markdown;
  };
  struct InlayHints {
    rfl::Description<"a", bool> portTypes = false;
    rfl::Description<"b", int> funcArgNames = 2;
  };
  rfl::Description<"hovers", HoverConfig> hovers = HoverConfig{};
  rfl::Description<"hints", InlayHints> inlayHints = InlayHints{};
  rfl::Deprecated<"old", "dep", HoverConfig> depHovers = HoverConfig{};
  rfl::Rename<"ren_hints", InlayHints> renHints = InlayHints{};
  rfl::Short<"s", InlayHints> shortHints = InlayHints{};
  rfl::Positional<InlayHints> posHints = InlayHints{};
  rfl::Attribute<InlayHints> attrHints = InlayHints{};
  rfl::DefaultVal<InlayHints> defHints = InlayHints{};
  rfl::Commented<InlayHints> comHints = InlayHints{};
  rfl::SkipDeserialization<InlayHints> skipDeserHints = InlayHints{};
  rfl::SkipSerialization<HoverConfig> skipSerHovers = HoverConfig{};
};

// SIMP-400: Custom Parser on std::tuple<TagA, TagB> with std::pair<TagA, TagB>
struct TagA {
  int v = 0;
};
struct TagB {
  int v = 0;
};
static int g_custom_tuple_reads = 0;

// SIMP-402: Throwing hook for write_into strong exception safety
struct ThrowOnWriteHook {
  int v = 0;
};
struct AliasWriteDto {
  std::string_view borrowed;
  std::string pad;
  ThrowOnWriteHook hook;
};

}  // namespace v14r7_test

namespace rfl::parsing {

template <class R, class W, class P>
struct Parser<R, W, v14r7_test::OmittingTag, P> {
  static Result<v14r7_test::OmittingTag> read(const R&, const typename R::InputVarType&) {
    return v14r7_test::OmittingTag{};
  }
  template <class ParentType>
  static void write(const W& _w, const v14r7_test::OmittingTag& _v,
                    const ParentType& _parent) {
    if (_v.emit_it) {
      Parent<W>::add_value(_w, 1, _parent);
    }
  }
};

// Explicitly takes Parent<W>::Object and reads _parent.name_ (P2-4 / V14R6-P1-2)!
template <class R, class W, class P>
struct Parser<R, W, v14r7_test::StrictObjParserTag, P> {
  static Result<v14r7_test::StrictObjParserTag> read(const R&,
                                         const typename R::InputVarType&) {
    return v14r7_test::StrictObjParserTag{1};
  }
  static void write(const W& _w, const v14r7_test::StrictObjParserTag& _v,
                    const typename Parent<W>::Object& _parent) {
    V14R6_CHECK(_parent.name_ == "a");
    Parent<W>::add_value(_w, _v.v, _parent);
  }
};

template <class R, class W, class P>
struct Parser<R, W, rfl::SkipSerialization<v14r7_test::CustomSkipTag>, P> {
  static Result<rfl::SkipSerialization<v14r7_test::CustomSkipTag>> read(
      const R&, const typename R::InputVarType&) {
    return rfl::SkipSerialization<v14r7_test::CustomSkipTag>{};
  }
  template <class ParentType>
  static void write(const W& _w,
                    const rfl::SkipSerialization<v14r7_test::CustomSkipTag>& _v,
                    const ParentType& _parent) {
    Parent<W>::add_value(_w, _v.value().v + 100, _parent);
  }
};

template <class R, class W, class P>
struct Parser<R, W, std::tuple<v14r7_test::TagA, v14r7_test::TagB>, P> {
  static Result<std::tuple<v14r7_test::TagA, v14r7_test::TagB>> read(const R&,
                                             const typename R::InputVarType&) {
    ++v14r7_test::g_custom_tuple_reads;
    return std::make_tuple(v14r7_test::TagA{11}, v14r7_test::TagB{22});
  }
  template <class ParentType>
  static void write(const W& _w, const std::tuple<v14r7_test::TagA, v14r7_test::TagB>&,
                    const ParentType& _parent) {
    Parent<W>::add_value(_w, 0, _parent);
  }
};

template <class R, class W, class P>
struct Parser<R, W, v14r7_test::ThrowOnWriteHook, P> {
  static Result<v14r7_test::ThrowOnWriteHook> read(const R&,
                                       const typename R::InputVarType&) {
    return v14r7_test::ThrowOnWriteHook{};
  }
  template <class ParentType>
  static void write(const W& _w, const v14r7_test::ThrowOnWriteHook& _v,
                    const ParentType& _parent) {
    if (_v.v < 0) throw std::runtime_error("boom");
    Parent<W>::add_value(_w, _v.v, _parent);
  }
};

}  // namespace rfl::parsing

namespace test_v14r8_blockers {
TEST(json, test_v14r8_blockers) {
  using namespace v14r7_test;
  // 1. SIMP-388 / V14R5-P0-1 + V14r7 hoisted slack invariant: Exact-size non-NUL heap slices
  {
    const std::string s1 = "[[" + std::string(80, ' ') + "1.5,2.5]]";
    HeapSlice h1(s1);
    auto r1 = rfl::json::read<std::vector<std::array<double, 2>>>(h1.view());
    V14R6_CHECK(r1 && r1->size() == 1 && (*r1)[0][0] == 1.5 && (*r1)[0][1] == 2.5);

    const std::string s2 = "[[1.0," + std::string(80, ' ') + "2.0]]";
    HeapSlice h2(s2);
    auto r2 = rfl::json::read<std::vector<std::array<double, 2>>>(h2.view());
    V14R6_CHECK(r2 && r2->size() == 1 && (*r2)[0][0] == 1.0 && (*r2)[0][1] == 2.0);

    const std::string s3 = "[[1." + std::string(80, '0') + ",2.0]]";
    HeapSlice h3(s3);
    auto r3 = rfl::json::read<std::vector<std::array<double, 2>>>(h3.view());
    V14R6_CHECK(r3 && r3->size() == 1 && (*r3)[0][0] == 1.0 && (*r3)[0][1] == 2.0);

    const std::string s4 = "[[" + std::string(50, ' ') + "1.5]]";
    HeapSlice h4(s4);
    auto r4 = rfl::json::read<std::vector<std::array<double, 1>>>(h4.view());
    V14R6_CHECK(r4 && r4->size() == 1 && (*r4)[0][0] == 1.5);

    const std::string s5 = "[[1.0," + std::string(80, ' ') + "2.0";
    HeapSlice h5(s5);
    auto r5 = rfl::json::read<std::vector<std::array<double, 2>>>(h5.view());
    V14R6_CHECK(!r5);

    // K=3 & K=4 mid-tuple slack exhaustion -> bounded tail transition!
    const std::string s6 = "[[1.5," + std::string(120, ' ') + "2.5,3.5],[4.5,5.5,6.5]]";
    HeapSlice h6(s6);
    auto r6 = rfl::json::read<std::vector<std::array<double, 3>>>(h6.view());
    V14R6_CHECK(r6 && r6->size() == 2 && (*r6)[0][2] == 3.5 && (*r6)[1][2] == 6.5);

    const std::string s7 = "[[1." + std::string(150, '0') + ",2.5,3.5,4.5]]";
    HeapSlice h7(s7);
    auto r7 = rfl::json::read<std::vector<std::array<double, 4>>>(h7.view());
    V14R6_CHECK(r7 && r7->size() == 1 && (*r7)[0][0] == 1.0 && (*r7)[0][3] == 4.5);

    // Slack buffer (>= 140 bytes >> kSlack = 84) float parsing (exercises hoisted
    // parse_strict_fp_slack_fast_f64 + sep4 AND FORCE_STRTOD_FALLBACK!)
    const std::string s8 =
        "[[1.2345678901234567,-2.3456789012345678],[3.4567890123456789,-4.567890123456789],"
        "[5.6789012345678901,-6.7890123456789012],[7.8901234567890123,-8.9012345678901234]]";
    V14R6_CHECK(s8.size() >= 140U);
    HeapSlice h8(s8);
    auto r8 = rfl::json::read<std::vector<std::array<double, 2>>>(h8.view());
    V14R6_CHECK(r8 && r8->size() == 4 && (*r8)[0][0] == 1.2345678901234567 &&
                (*r8)[3][1] == -8.9012345678901234);
  }
  std::puts("PASS_SIMP388_TUPLE_VEC_EXACT_HEAP_SLICE");

  // 2. SIMP-389 / V14R5-P0-2 + overflow "1e400"/"-1e400"
  {
    const std::string d1 = "0." + std::string(40, '0') + "1";
    HeapSlice h1(d1);
    auto r1 = rfl::json::read<double>(h1.view());
    V14R6_CHECK(r1 && std::abs(*r1 - 1e-41) < 1e-50);

    const std::string d2 = "1." + std::string(40, '0');
    HeapSlice h2(d2);
    auto r2 = rfl::json::read<double>(h2.view());
    V14R6_CHECK(r2 && *r2 == 1.0);

    HeapSlice ho1("1e400");
    HeapSlice ho2("-1e400");
    V14R6_CHECK(!rfl::json::read<double>(ho1.view()));
    V14R6_CHECK(!rfl::json::read<double>(ho2.view()));
  }
  std::puts("PASS_SIMP389_FP_EXACT_HEAP_SLICE");

  // 3. SIMP-391: Invalid UTF-8 key rejected identically to 2-pass
  {
    const std::string bad_k = std::string("{\"") + '\xFF' + "\":1}";
    HeapSlice hk(bad_k);
    auto r_fast = rfl::json::read<BadUtf8KeyRec>(hk.view());
    auto r_norm = rfl::json::read<BadUtf8KeyRec>(hk.view(), rfl::json::allow_comments);
    V14R6_CHECK(!r_fast && !r_norm);
  }
  std::puts("PASS_SIMP391_INVALID_UTF8_KEY_REJECTED");

  // 4. V14R5-P0-3: Class-specific operator new/delete on unique_ptr<T>
  {
    g_custom_new_calls = 0;
    g_custom_del_calls = 0;
    {
      HeapSlice h(R"({"p":{"x":42}})");
      auto r = rfl::json::read<HolderCustomAlloc>(h.view());
      V14R6_CHECK(r && r->p && r->p->x == 42);
    }
    V14R6_CHECK(g_custom_new_calls == 1 && g_custom_del_calls == 1);
  }
  std::puts("PASS_P0_3_CLASS_OPERATOR_NEW_DELETE");

  // 5. SIMP-392 / V14R5-P0-5: Non-random-access containers of flat aggregates
  {
    std::list<Point> lst{{1, 2}, {3, 4}};
    V14R6_CHECK(rfl::json::write(lst) == R"([{"x":1,"y":2},{"x":3,"y":4}])");
    std::forward_list<Point> flst{{5, 6}};
    V14R6_CHECK(rfl::json::write(flst) == R"([{"x":5,"y":6}])");
    std::set<Point> st{{1, 2}, {3, 4}};
    V14R6_CHECK(rfl::json::write(st) == R"([{"x":1,"y":2},{"x":3,"y":4}])");
    std::unordered_set<Point, PointHash> ust{{7, 8}};
    V14R6_CHECK(rfl::json::write(ust) == R"([{"x":7,"y":8}])");
  }
  std::puts("PASS_SIMP392_NON_RANDOM_ACCESS_CONTAINERS");

  // 6. SIMP-393 / V14R5-P0-6: Empty Bytestring & Vectorstring in vector<FlatAgg>
  {
    std::vector<WithBytes> v{{1, rfl::Bytestring{}, rfl::Vectorstring{}}};
    const auto js = rfl::json::write(v);
    V14R6_CHECK(js == R"([{"id":1,"b":"","v":""}])");
    auto back = rfl::json::read<std::vector<WithBytes>>(js);
    V14R6_CHECK(back && back->size() == 1 && (*back)[0].id == 1 &&
           (*back)[0].b.empty() && (*back)[0].v.empty());
  }
  std::puts("PASS_SIMP393_BYTESTRING_VECTORSTRING_EMPTY");

  // 7. SIMP-394 / V14R5-P1-1 / V14R6-P1-1 / V14R6-P1-2: Direct AND Wrapped
  //    OmittingTag + StrictObjParserTag (Rename/Description/DefaultVal/Commented/
  //    optional/NoOptionals/Box/Ref/variant/ReflectionType)!
  {
    OmitFirstRec rec;
    rec.first.emit_it = false;
    rec.second = 2;
    rec.extras["c"] = 3;
    V14R6_CHECK(rfl::json::write(rec) == R"({"second":2,"c":3})");

    WrappedOmitRenameRec wr;
    wr.first = OmittingTag{false};
    wr.second = 2;
    wr.extras["c"] = 3;
    V14R6_CHECK(rfl::json::write(wr) == R"({"second":2,"c":3})");

    WrappedOmitDescRec wd;
    wd.first = OmittingTag{false};
    wd.second = 2;
    wd.extras["c"] = 3;
    V14R6_CHECK(rfl::json::write(wd) == R"({"second":2,"c":3})");

    WrappedOmitCommentRec wc;
    wc.first = OmittingTag{false};
    wc.second = 2;
    V14R6_CHECK(rfl::json::write(wc) == R"({"second":2})");

    WrappedOmitOptRec wo;
    wo.first = OmittingTag{false};
    wo.second = 2;
    wo.extras["c"] = 3;
    V14R6_CHECK(rfl::json::write(wo) == R"({"second":2,"c":3})");
    V14R6_CHECK(rfl::json::write<rfl::NoOptionals>(wo) == R"({"second":2,"c":3})");

    WrappedOmitBoxRec wb;
    V14R6_CHECK(rfl::json::write(wb) == R"({"second":2})");

    WrappedOmitVarRec wv;
    V14R6_CHECK(rfl::json::write(wv) == R"({"second":2})");

    StrictObjRec srec{{9}, 10};
    V14R6_CHECK(rfl::json::write(srec) == R"({"a":9,"b":10})");

    StrictObjBoxRec sbox;
    V14R6_CHECK(rfl::json::write(sbox) == R"({"a":9,"b":10})");

    StrictObjRefRec sref;
    V14R6_CHECK(rfl::json::write(sref) == R"({"a":9,"b":10})");

    StrictObjOptRec sopt;
    V14R6_CHECK(rfl::json::write(sopt) == R"({"a":9,"b":10})");
    V14R6_CHECK(rfl::json::write<rfl::NoOptionals>(sopt) == R"({"a":9,"b":10})");

    StrictObjVarRec svar;
    V14R6_CHECK(rfl::json::write(svar) == R"({"a":9,"b":10})");

    StrictObjRenRec sren;
    V14R6_CHECK(rfl::json::write(sren) == R"({"a":9,"b":10})");

    StrictObjReflRec srefl;
    V14R6_CHECK(rfl::json::write(srefl) == R"({"a":9,"b":10})");
  }
  std::puts("PASS_SIMP394_OMITTING_AND_WRAPPED_STATIC_OBJ");

  // 8. SIMP-395 / V14R5-P1-2 + V14R6-P2-1 (volatile) + V14R6-P2-6 (rollback + single process())
  {
    std::vector<SkipRec> v{{1, rfl::SkipSerialization<CustomSkipTag>(CustomSkipTag{5})}};
    V14R6_CHECK(rfl::json::write(v) == R"([{"id":1,"sk":105}])");

#ifdef __clang__
    std::vector<VolatileFlatRec> vv;
    vv.push_back(VolatileFlatRec{3, 4});
    V14R6_CHECK(rfl::json::write(vv) == R"([{"x":3,"y":4}])");
#endif

    // CompactRecordArrayWriter rollback when elem 1 has non-empty items + elem 2 empty again
    std::vector<RollbackAreaRec> ra{{1, {}}, {2, {10, 20}}, {3, {}}};
    V14R6_CHECK(rfl::json::write(ra) ==
                R"([{"id":1,"items":[]},{"id":2,"items":[10,20]},{"id":3,"items":[]}])");
    // Single ProcessorsType::process() call per element on rollback!
    g_count_proc_calls = 0;
    const auto ra_cnt = rfl::json::write<CountingProc>(ra);
    V14R6_CHECK(ra_cnt ==
                R"([{"id":1,"items":[]},{"id":2,"items":[10,20]},{"id":3,"items":[]}])");
    V14R6_CHECK(g_count_proc_calls == 3);
  }
  std::puts("PASS_SIMP395_COMPACT_WRITER_GUARDS_AND_ROLLBACK");

  // 9. SIMP-398: rfl::json::read<const T>
  {
    HeapSlice h(R"({"x":10,"y":20})");
    auto r = rfl::json::read<const Point>(h.view());
    V14R6_CHECK(r && r->x == 10 && r->y == 20);
  }
  std::puts("PASS_SIMP398_READ_CONST_T");

  // 10. SIMP-399: Exact-size non-NUL-terminated truncated array of small records
  {
    HeapSlice h(R"([{"a":1})");
    auto r = rfl::json::read<std::vector<SmallRec>>(h.view());
    V14R6_CHECK(!r);
  }
  std::puts("PASS_SIMP399_TRUNCATED_SMALL_REC_ARRAY");

  // 11. SIMP-400: Custom Parser on std::tuple<TagA, TagB> honored for std::pair<TagA, TagB>
  {
    g_custom_tuple_reads = 0;
    HeapSlice h(R"([1,2])");
    auto r = rfl::json::read<std::pair<TagA, TagB>>(h.view());
    V14R6_CHECK(r && r->first.v == 11 && r->second.v == 22 && g_custom_tuple_reads == 1);
  }
  std::puts("PASS_SIMP400_PAIR_CUSTOM_TUPLE_PARSER");

  // 12. SIMP-401 + MaxDepth<2> enforcement
  {
    std::string deep = "{\"a\":1,\"unk\":";
    for (int i = 0; i < 600; ++i) deep.push_back('[');
    deep.push_back('0');
    for (int i = 0; i < 600; ++i) deep.push_back(']');
    deep.push_back('}');
    HeapSlice h(deep);
    auto r = rfl::json::read<SmallRec, rfl::MaxDepth<2048>>(h.view());
    V14R6_CHECK(r && r->a == 1);

    HeapSlice h_md2(R"({"a":1,"unk":[[1]]})");
    auto r_md2 = rfl::json::read<SmallRec, rfl::MaxDepth<2>>(h_md2.view());
    V14R6_CHECK(!r_md2);
  }
  std::puts("PASS_SIMP401_DEEP_SKIP_AND_MAXDEPTH");

  // 13. V14R5-P1-4: Exact NSDMI count parity vs 2-pass on sibling unique_ptr / map / Rename
  {
    const std::string jptr = R"({"ptr":1,"x":5})";
    g_p14_nsdmi_runs = 0;
    auto r_fast = rfl::json::read<SiblingPtrNsdmi>(jptr);
    const int fast_runs = g_p14_nsdmi_runs;
    g_p14_nsdmi_runs = 0;
    auto r_norm = rfl::json::read<SiblingPtrNsdmi>(jptr, rfl::json::allow_comments);
    const int norm_runs = g_p14_nsdmi_runs;
    V14R6_CHECK(r_fast && r_norm && fast_runs == norm_runs);

    const std::string jmap = R"({"m":{"a":1},"x":5})";
    g_p14_nsdmi_runs = 0;
    auto rm_fast = rfl::json::read<SiblingMapNsdmi>(jmap);
    const int fm_runs = g_p14_nsdmi_runs;
    g_p14_nsdmi_runs = 0;
    auto rm_norm = rfl::json::read<SiblingMapNsdmi>(jmap, rfl::json::allow_comments);
    const int nm_runs = g_p14_nsdmi_runs;
    V14R6_CHECK(rm_fast && rm_norm && fm_runs == nm_runs);

    const std::string jren = R"({"k":true,"x":5})";
    g_p14_nsdmi_runs = 0;
    auto rr_fast = rfl::json::read<SiblingRenameNsdmi>(jren);
    const int fr_runs = g_p14_nsdmi_runs;
    g_p14_nsdmi_runs = 0;
    auto rr_norm = rfl::json::read<SiblingRenameNsdmi>(jren, rfl::json::allow_comments);
    const int nr_runs = g_p14_nsdmi_runs;
    V14R6_CHECK(rr_fast && rr_norm && fr_runs == nr_runs);
  }
  std::puts("PASS_P1_4_NSDMI_PARITY_WITH_2PASS");

  // 14. Stage 2 slang-server P1 + SIMP-404: Nested NSDMI structs in all 9 wrappers + DefaultIfMissing
  {
    static_assert(std::is_default_constructible_v<SlangLikeConfig::HoverConfig>);
    static_assert(std::is_default_constructible_v<SlangLikeConfig::InlayHints>);
    static_assert(std::is_default_constructible_v<SlangLikeConfig>);
    const std::string js = R"({"inlayHints":{"portTypes":true}})";
    auto r = rfl::json::read<SlangLikeConfig, rfl::DefaultIfMissing>(js);
    V14R6_CHECK(r && r->inlayHints.value().portTypes.value() == true &&
           r->inlayHints.value().funcArgNames.value() == 2 &&
           r->hovers.value().docCommentFormat.value() ==
               SlangLikeConfig::HoverConfig::DocCommentFormat::markdown);
  }
  std::puts("PASS_SLANG_NESTED_NSDMI_ALL_9_WRAPPERS");

  // 15. SIMP-402: Writer boundaries (u64 fwd digits 3..10, INT64_MIN, UINT64_MAX,
  //     write_into self-aliasing + throwing strong exception safety, multi-chunk f64 pairs non-finite,
  //     allow_inf_and_nan isnan/isinf/signbit)
  {
    struct IntBounds {
      std::int64_t a;
      std::uint64_t b;
      int c;
      int d;
      int e;
      int f;
    };
    const IntBounds ib{std::numeric_limits<std::int64_t>::min(),
                       std::numeric_limits<std::uint64_t>::max(),
                       999, 1000, 999999999, 1000000000};
    const auto ijs = rfl::json::write(ib);
    V14R6_CHECK(ijs ==
           R"({"a":-9223372036854775808,"b":18446744073709551615,"c":999,"d":1000,"e":999999999,"f":1000000000})");
    auto iback = rfl::json::read<IntBounds>(ijs);
    V14R6_CHECK(iback && iback->a == ib.a && iback->b == ib.b && iback->c == ib.c &&
           iback->d == ib.d && iback->e == ib.e && iback->f == ib.f);

    // write_into self-aliasing + strong exception safety
    std::string dest;
    dest.reserve(8192);
    dest = "aliased-self-value";
    AliasWriteDto ok_dto{dest, std::string(5000, 'p'), ThrowOnWriteHook{7}};
    rfl::json::write_into(ok_dto, dest);
    V14R6_CHECK(dest.find(R"("borrowed":"aliased-self-value")") != std::string::npos);
    const std::string saved = dest;
    AliasWriteDto bad_dto{dest, std::string(5000, 'q'), ThrowOnWriteHook{-1}};
    bool threw = false;
    try {
      rfl::json::write_into(bad_dto, dest);
    } catch (const std::runtime_error&) {
      threw = true;
    }
    V14R6_CHECK(threw && dest == saved);

    // Multi-chunk f64 pairs (>64 pairs) with NaN in chunk 1 (index 70)
    std::vector<std::array<double, 2>> pairs(80, {1.25, -2.5});
    pairs[70][1] = std::numeric_limits<double>::quiet_NaN();
    bool nf_threw = false;
    try {
      (void)rfl::json::write(pairs);
    } catch (const std::runtime_error&) {
      nf_threw = true;
    }
    V14R6_CHECK(nf_threw);
    const auto pairs_null = rfl::json::write(pairs, rfl::json::inf_and_nan_as_null);
    V14R6_CHECK(pairs_null.find("[1.25,null]") != std::string::npos);

    // allow_inf_and_nan signbit / isnan / isinf
    auto r_nan = rfl::json::read<double>("NaN", rfl::json::allow_inf_and_nan);
    auto r_pinf = rfl::json::read<double>("Infinity", rfl::json::allow_inf_and_nan);
    auto r_ninf = rfl::json::read<double>("-Infinity", rfl::json::allow_inf_and_nan);
    V14R6_CHECK(r_nan && std::isnan(*r_nan));
    V14R6_CHECK(r_pinf && std::isinf(*r_pinf) && !std::signbit(*r_pinf));
    V14R6_CHECK(r_ninf && std::isinf(*r_ninf) && std::signbit(*r_ninf));
  }
  std::puts("PASS_SIMP402_WRITER_AND_NUMERIC_EDGES");
  // 16. SIMP-405 / V14R7-P2-1: span, filesystem::path, HasReadonlyNamedTuple excluded from StaticObject fast allowlist
  {
    static_assert(!rfl::internal::is_static_object_safe_builtin<std::span<const std::byte>, DummySink>());
    static_assert(!rfl::internal::is_static_object_safe_builtin<std::span<const char>, DummySink>());
    static_assert(!rfl::internal::is_static_object_safe_builtin<std::filesystem::path, DummySink>());
    static_assert(!rfl::internal::is_static_object_safe_builtin<ReadonlyNtLike, DummySink>());
    // Non-forwarding standard containers and plain aggregates remain allowlisted:
    static_assert(rfl::internal::is_static_object_safe_builtin<std::vector<int>, DummySink>());
    static_assert(rfl::internal::is_static_object_safe_builtin<Point, DummySink>());
  }
  std::puts("PASS_SIMP405_SPAN_PATH_READONLY_ALLOWLIST");
  std::puts("ALL_V14R8_BLOCKER_REGRESSIONS_PASS=1");
}
}  // namespace test_v14r8_blockers
