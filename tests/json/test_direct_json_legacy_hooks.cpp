#if __has_include(<rfl/json/internal/DirectJsonLegacyHooks.hpp>)

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_direct_json_legacy_hooks {

template <class T, class... Ps>
rfl::Result<T> read_via_yyjson(const std::string& _json) {
  return rfl::json::internal::read_yyjson_fallback<T, Ps...>(_json, 0);
}

template <class... Ps, class T>
std::string write_via_yyjson(const T& _obj) {
  using ParentType = rfl::parsing::Parent<rfl::json::Writer>;
  auto w = rfl::json::Writer();
  rfl::json::Parser<T, rfl::Processors<Ps...>>::write(
      w, _obj, typename ParentType::Root{});
  return rfl::json::internal::write_doc_to_string(w.doc(), 0);
}

// Custom DOM Parser & hook fixtures (aggregates & built-ins).
struct CountedCustomParser {
  static inline int read_calls = 0;
  int val = 0;
};
struct OuterWithCountedParser {
  CountedCustomParser a;
  int b = 0;
};
struct DocUsingCustom {
  std::string payload;
};
struct OuterWithDocCustom {
  int id = 0;
  DocUsingCustom custom;
  std::string tail;
};
struct AltDoc {
  DocUsingCustom custom;
};
struct AltPlain {
  int x = 0;
};
using TuWithDoc = rfl::TaggedUnion<"kind", AltDoc, AltPlain>;

struct ReadOnlyReflHost {
  int id = 0;
  DocUsingCustom leaf;
};

struct NuaHookedLeaf {
  static inline int custom_writes = 0;
};
struct NuaHookedHolder {
  [[no_unique_address]] NuaHookedLeaf e;
};

struct NonAggTracked {
  static inline int dtors = 0;
  int a = 1;
  int b = 2;
  NonAggTracked(int _a, int _b) : a(_a), b(_b) {}
  ~NonAggTracked() { ++dtors; }
};
struct OuterNonAgg {
  NonAggTracked child{1, 2};
  int tail = 0;
};

struct ParentCheckLeaf {
  std::string v;
  static inline int saw_root = 0;
  static inline int saw_object = 0;
  static inline int saw_array = 0;
};
struct ParentCheckHost {
  ParentCheckLeaf in_obj;
  std::vector<ParentCheckLeaf> in_arr;
};

struct CustomParsedStr {
  std::string raw;
};
struct FlatStrCustomWrapper {
  rfl::Rename<"val", CustomParsedStr> field;
  std::string plain;
};

struct CustomDurRep {
  std::int64_t ticks = 0;
  constexpr CustomDurRep() = default;
  constexpr CustomDurRep(std::int64_t _t) : ticks(_t) {}
  constexpr explicit operator std::int64_t() const { return ticks; }
};
struct HostWithDelegatingBuiltins {
  std::chrono::duration<CustomDurRep> dur{CustomDurRep{42}};
};
struct HostWithStringDelegatingBuiltins {
  std::string_view sv = "sv_val";
  std::filesystem::path fp = "dir/file";
  rfl::Generic gen = rfl::Generic(std::string("gen_val"));
  rfl::Literal<"lit_val"> lit = rfl::Literal<"lit_val">("lit_val");
};
struct ExactProcSpecType {
  int x = 0;
};
struct TuHookAltA {
  int x = 0;
};
struct TuHookAltB {
  int y = 0;
};
using TuHookUnion = rfl::TaggedUnion<"kind", TuHookAltA, TuHookAltB>;

// User-destructor fixtures.
struct TrackedPrimAgg {
  static inline int dtors = 0;
  int x = 0;
  ~TrackedPrimAgg() { ++dtors; }
};
struct TrackedAggWithString {
  static inline int dtors = 0;
  int x = 0;
  std::string label;
  ~TrackedAggWithString() { ++dtors; }
};
struct UserDtorSharedPtr {
  static inline int dtors = 0;
  std::shared_ptr<int> sp;
  ~UserDtorSharedPtr() { ++dtors; }
};
struct UserDtorReflType {
  static inline int dtors = 0;
  using ReflectionType = std::string;
  std::string v;
  UserDtorReflType() = default;
  explicit UserDtorReflType(std::string _s) : v(std::move(_s)) {}
  const ReflectionType& reflection() const { return v; }
  ~UserDtorReflType() { ++dtors; }
};
struct TrackedRuleOf5Refl {
  static inline int dtors = 0;
  using ReflectionType = std::string;
  std::string v;
  TrackedRuleOf5Refl() = default;
  explicit TrackedRuleOf5Refl(std::string _s) : v(std::move(_s)) {}
  TrackedRuleOf5Refl(TrackedRuleOf5Refl&&) noexcept = default;
  TrackedRuleOf5Refl& operator=(TrackedRuleOf5Refl&&) noexcept = default;
  ~TrackedRuleOf5Refl() { ++dtors; }
  const ReflectionType& reflection() const { return v; }
};
struct UserDtorConstAndStr {
  static inline int dtors = 0;
  const int k = 1;
  std::string s;
  ~UserDtorConstAndStr() { ++dtors; }
};
struct PlainDequeAgg {
  std::deque<int> dq;
};
struct TrackedDequeAgg {
  static inline int dtors = 0;
  std::deque<int> dq;
  ~TrackedDequeAgg() { ++dtors; }
};
template <class T>
struct OuterTracked {
  T u;
  int tail = 0;
};

struct MoveCountedNested {
  static inline int moves = 0;
  std::string s;
  MoveCountedNested() = default;
  explicit MoveCountedNested(std::string _s) : s(std::move(_s)) {}
  MoveCountedNested(MoveCountedNested&& _o) noexcept : s(std::move(_o.s)) {
    ++moves;
  }
  MoveCountedNested& operator=(MoveCountedNested&& _o) noexcept {
    s = std::move(_o.s);
    ++moves;
    return *this;
  }
  using ReflectionType = std::string;
  const ReflectionType& reflection() const { return s; }
};
struct OuterMoveObserved {
  MoveCountedNested item;
};

}  // namespace test_direct_json_legacy_hooks

namespace rfl {

template <>
struct Reflector<test_direct_json_legacy_hooks::ReadOnlyReflHost> {
  struct ReflType {
    int id = 0;
    std::string msg;
  };
  static test_direct_json_legacy_hooks::ReadOnlyReflHost to(
      const ReflType& _v) {
    return {_v.id, {_v.msg}};
  }
};

namespace parsing {

template <class ProcessorsType>
struct Parser<json::Reader, json::Writer,
              test_direct_json_legacy_hooks::NuaHookedLeaf, ProcessorsType> {
  using InputVarType = typename json::Reader::InputVarType;
  static Result<test_direct_json_legacy_hooks::NuaHookedLeaf> read(
      const json::Reader& _r, const InputVarType& _var) {
    return _r.template to_basic_type<std::string>(_var).and_then(
        [](const std::string& _s)
            -> Result<test_direct_json_legacy_hooks::NuaHookedLeaf> {
          if (_s == "nua_hook") {
            return test_direct_json_legacy_hooks::NuaHookedLeaf{};
          }
          return rfl::error("bad nua_hook");
        });
  }
  template <class P>
  static void write(const json::Writer& _w,
                    const test_direct_json_legacy_hooks::NuaHookedLeaf&,
                    const P& _parent) {
    ++test_direct_json_legacy_hooks::NuaHookedLeaf::custom_writes;
    Parent<json::Writer>::add_value(_w, std::string("nua_hook"), _parent);
  }
};

template <class ProcessorsType>
struct Parser<json::Reader, json::Writer,
              test_direct_json_legacy_hooks::CountedCustomParser,
              ProcessorsType> {
  using InputVarType = typename json::Reader::InputVarType;
  static Result<test_direct_json_legacy_hooks::CountedCustomParser> read(
      const json::Reader& _r, const InputVarType& _var) {
    ++test_direct_json_legacy_hooks::CountedCustomParser::read_calls;
    return _r.template to_basic_type<int>(_var).transform([](int _v) {
      return test_direct_json_legacy_hooks::CountedCustomParser{_v};
    });
  }
  template <class P>
  static void write(
      const json::Writer& _w,
      const test_direct_json_legacy_hooks::CountedCustomParser& _v,
      const P& _parent) {
    Parent<json::Writer>::add_value(_w, _v.val, _parent);
  }
};

template <class ProcessorsType>
struct Parser<json::Reader, json::Writer,
              test_direct_json_legacy_hooks::DocUsingCustom, ProcessorsType> {
  using InputVarType = typename json::Reader::InputVarType;
  static Result<test_direct_json_legacy_hooks::DocUsingCustom> read(
      const json::Reader& _r, const InputVarType& _var) {
    return _r.template to_basic_type<std::string>(_var).transform(
        [](std::string _s) {
          return test_direct_json_legacy_hooks::DocUsingCustom{std::move(_s)};
        });
  }
  template <class P>
  static void write(const json::Writer& _w,
                    const test_direct_json_legacy_hooks::DocUsingCustom& _v,
                    const P& _parent) {
    EXPECT_NE(_w.doc(), nullptr);
    Parent<json::Writer>::add_value(_w, "doc:" + _v.payload, _parent);
  }
};

template <class ProcessorsType>
struct Parser<json::Reader, json::Writer,
              test_direct_json_legacy_hooks::CustomParsedStr, ProcessorsType> {
  using InputVarType = typename json::Reader::InputVarType;
  static Result<test_direct_json_legacy_hooks::CustomParsedStr> read(
      const json::Reader& _r, const InputVarType& _var) noexcept {
    return _r.template to_basic_type<std::string>(_var).transform(
        [](std::string _s) {
          return test_direct_json_legacy_hooks::CustomParsedStr{"custom:" + _s};
        });
  }
  template <class P>
  static void write(const json::Writer& _w,
                    const test_direct_json_legacy_hooks::CustomParsedStr& _v,
                    const P& _parent) noexcept {
    Parent<json::Writer>::add_value(_w, "W:" + _v.raw, _parent);
  }
};

template <class ProcessorsType>
struct Parser<json::Reader, json::Writer,
              test_direct_json_legacy_hooks::CustomDurRep, ProcessorsType> {
  using InputVarType = typename json::Reader::InputVarType;
  static Result<test_direct_json_legacy_hooks::CustomDurRep> read(
      const json::Reader& _r, const InputVarType& _var) noexcept {
    return _r.template to_basic_type<std::int64_t>(_var).transform(
        [](std::int64_t _v) {
          return test_direct_json_legacy_hooks::CustomDurRep{_v};
        });
  }
  template <class P>
  static void write(const json::Writer& _w,
                    const test_direct_json_legacy_hooks::CustomDurRep& _v,
                    const P& _parent) noexcept {
    EXPECT_NE(_w.doc(), nullptr);
    Parent<json::Writer>::add_value(_w, _v.ticks * 10, _parent);
  }
};

template <>
struct Parser<json::Reader, json::Writer, std::string,
              rfl::Processors<rfl::IntegerBounds, rfl::VariantsAsOneOf>> {
  using InputVarType = typename json::Reader::InputVarType;
  static Result<std::string> read(const json::Reader& _r,
                                  const InputVarType& _var) noexcept {
    return _r.template to_basic_type<std::string>(_var).transform(
        [](std::string _s) { return "strread:" + _s; });
  }
  template <class P>
  static void write(const json::Writer& _w, const std::string& _v,
                    const P& _parent) noexcept {
    EXPECT_NE(_w.doc(), nullptr);
    Parent<json::Writer>::add_value(_w, "strdoc:" + _v, _parent);
  }
};

template <>
struct Parser<json::Reader, json::Writer,
              test_direct_json_legacy_hooks::ExactProcSpecType,
              rfl::Processors<>> {
  using InputVarType = typename json::Reader::InputVarType;
  static Result<test_direct_json_legacy_hooks::ExactProcSpecType> read(
      const json::Reader&, const InputVarType&) noexcept {
    return test_direct_json_legacy_hooks::ExactProcSpecType{999};
  }
  template <class P>
  static void write(const json::Writer& _w,
                    const test_direct_json_legacy_hooks::ExactProcSpecType&,
                    const P& _parent) noexcept {
    EXPECT_NE(_w.doc(), nullptr);
    Parent<json::Writer>::add_value(_w, std::string("exact_empty_pack"),
                                    _parent);
  }
};

template <class ProcessorsType>
struct Parser<json::Reader, json::Writer,
              test_direct_json_legacy_hooks::ParentCheckLeaf, ProcessorsType> {
  using InputVarType = typename json::Reader::InputVarType;
  static Result<test_direct_json_legacy_hooks::ParentCheckLeaf> read(
      const json::Reader& _r, const InputVarType& _var) noexcept {
    return _r.template to_basic_type<std::string>(_var).transform(
        [](std::string _s) {
          return test_direct_json_legacy_hooks::ParentCheckLeaf{std::move(_s)};
        });
  }
  template <class P>
  static void write(const json::Writer& _w,
                    const test_direct_json_legacy_hooks::ParentCheckLeaf& _v,
                    const P& _parent) noexcept {
    EXPECT_NE(_w.doc(), nullptr);
    if constexpr (std::is_same_v<P, typename Parent<json::Writer>::Root>) {
      ++test_direct_json_legacy_hooks::ParentCheckLeaf::saw_root;
    } else if constexpr (std::is_same_v<
                             P, typename Parent<json::Writer>::Object>) {
      ++test_direct_json_legacy_hooks::ParentCheckLeaf::saw_object;
    } else if constexpr (std::is_same_v<P,
                                        typename Parent<json::Writer>::Array>) {
      ++test_direct_json_legacy_hooks::ParentCheckLeaf::saw_array;
    }
    Parent<json::Writer>::add_value(_w, _v.v, _parent);
  }
};

}  // namespace parsing
}  // namespace rfl

namespace test_direct_json_legacy_hooks {

TEST(json, direct_legacy_dom_parser_hooks_and_user_dtors_parity) {
  // Exact Processors<> specialization isolation.
  EXPECT_EQ(rfl::json::write(ExactProcSpecType{5}), R"("exact_empty_pack")");
  EXPECT_EQ(rfl::json::write<rfl::NoExtraFields>(ExactProcSpecType{5}),
            R"({"x":5})");
  EXPECT_EQ(rfl::json::read<ExactProcSpecType>(R"({"x":5})")->x, 999);
  EXPECT_EQ(
      (rfl::json::read<ExactProcSpecType, rfl::IntegerBounds>(R"({"x":5})")->x),
      5);

  // Aggregate custom Parser invocation & no double-read on failure.
  CountedCustomParser::read_calls = 0;
  EXPECT_FALSE(rfl::json::read<OuterWithCountedParser>(R"({"a":5,"b":"nope"})")
                   .has_value());
  EXPECT_EQ(CountedCustomParser::read_calls, 1);

  EXPECT_EQ(rfl::json::write(DocUsingCustom{"hello"}), R"("doc:hello")");
  EXPECT_EQ(
      rfl::json::write(OuterWithDocCustom{7, DocUsingCustom{"world"}, "end"}),
      R"({"id":7,"custom":"doc:world","tail":"end"})");
  EXPECT_EQ(rfl::json::write(TuWithDoc{AltDoc{DocUsingCustom{"tu_val"}}}),
            R"({"kind":"AltDoc","custom":"doc:tu_val"})");

  const ReadOnlyReflHost ro{12, DocUsingCustom{"hi"}};
  EXPECT_EQ(rfl::json::write(ro), R"({"id":12,"leaf":"doc:hi"})");
  EXPECT_EQ(rfl::json::read<ReadOnlyReflHost>(R"({"id":34,"msg":"ok"})")
                ->leaf.payload,
            "ok");

  // Parent<Writer> Root/Object/Array tag parity.
  ParentCheckLeaf::saw_root = ParentCheckLeaf::saw_object =
      ParentCheckLeaf::saw_array = 0;
  EXPECT_EQ(rfl::json::write(ParentCheckHost{{"obj_v"}, {{"a1"}, {"a2"}}}),
            R"({"in_obj":"obj_v","in_arr":["a1","a2"]})");
  EXPECT_EQ(ParentCheckLeaf::saw_root, 0);
  EXPECT_EQ(ParentCheckLeaf::saw_object, 1);
  EXPECT_EQ(ParentCheckLeaf::saw_array, 2);

  EXPECT_EQ(
      rfl::json::write(FlatStrCustomWrapper{CustomParsedStr{"abc"}, "d"}),
      write_via_yyjson(FlatStrCustomWrapper{CustomParsedStr{"abc"}, "d"}));

  // [[no_unique_address]] hooked empty leaf.
  NuaHookedLeaf::custom_writes = 0;
  EXPECT_EQ(rfl::json::write(NuaHookedHolder{}), R"({"e":"nua_hook"})");
  EXPECT_EQ(NuaHookedLeaf::custom_writes, 1);
  EXPECT_TRUE(
      rfl::json::read<NuaHookedHolder>(R"({"e":"nua_hook"})").has_value());
  EXPECT_FALSE(rfl::json::read<NuaHookedHolder>("{}").has_value());

  // Delegating built-ins (std::string, duration, Result, TaggedUnion, Literal).
  using StrHookProcs =
      rfl::Processors<rfl::IntegerBounds, rfl::VariantsAsOneOf>;
  static_assert(rfl::json::internal::has_custom_json_parser_v<rfl::Result<int>,
                                                              StrHookProcs>);
  static_assert(
      rfl::json::internal::has_custom_json_parser_v<TuHookUnion, StrHookProcs>);
  static_assert(rfl::json::internal::has_custom_json_parser_v<std::string_view,
                                                              StrHookProcs>);
  static_assert(
      rfl::json::internal::has_custom_json_parser_v<rfl::Literal<"lit_val">,
                                                    StrHookProcs>);
  static_assert(rfl::json::internal::has_custom_json_parser_v<
                std::chrono::system_clock::time_point, StrHookProcs>);

  EXPECT_EQ(
      rfl::json::write<rfl::DurationsAsCount>(HostWithDelegatingBuiltins{}),
      R"({"dur":420})");
  EXPECT_EQ((rfl::json::write<rfl::IntegerBounds, rfl::VariantsAsOneOf>(
                HostWithStringDelegatingBuiltins{})),
            (write_via_yyjson<rfl::IntegerBounds, rfl::VariantsAsOneOf>(
                HostWithStringDelegatingBuiltins{})));

  const rfl::Result<int> err_res = rfl::error("boom");
  EXPECT_EQ(
      (rfl::json::write<rfl::IntegerBounds, rfl::VariantsAsOneOf>(err_res)),
      (write_via_yyjson<rfl::IntegerBounds, rfl::VariantsAsOneOf>(err_res)));
  const TuHookUnion tu_hook = TuHookAltA{42};
  EXPECT_EQ(
      (rfl::json::write<rfl::IntegerBounds, rfl::VariantsAsOneOf>(tu_hook)),
      (write_via_yyjson<rfl::IntegerBounds, rfl::VariantsAsOneOf>(tu_hook)));
  EXPECT_NE(
      (rfl::json::write<rfl::IntegerBounds, rfl::VariantsAsOneOf>(tu_hook))
          .find("strdoc:TuHookAltA"),
      std::string::npos);

  // User-destructor parity (aggregates, Rule-of-5 ReflectionType,
  // non-aggregate).
  static_assert(rfl::json::internal::direct_read_has_side_effect_hooks_v<
                TrackedPrimAgg, rfl::Processors<>>);
  static_assert(rfl::json::internal::direct_read_has_side_effect_hooks_v<
                TrackedAggWithString, rfl::Processors<>>);
  static_assert(rfl::json::internal::direct_read_has_side_effect_hooks_v<
                UserDtorSharedPtr, rfl::Processors<>>);
  static_assert(rfl::json::internal::direct_read_has_side_effect_hooks_v<
                UserDtorReflType, rfl::Processors<>>);
  static_assert(rfl::json::internal::direct_read_has_side_effect_hooks_v<
                TrackedRuleOf5Refl, rfl::Processors<>>);
  static_assert(rfl::json::internal::direct_read_has_side_effect_hooks_v<
                UserDtorConstAndStr, rfl::Processors<>>);
  static_assert(!rfl::json::internal::direct_read_has_side_effect_hooks_v<
                PlainDequeAgg, rfl::Processors<>>);
  static_assert(rfl::json::internal::direct_read_has_side_effect_hooks_v<
                TrackedDequeAgg, rfl::Processors<>>);
  static_assert(
      rfl::json::internal::has_custom_json_parser_v<OuterNonAgg,
                                                    rfl::Processors<>>);
  static_assert(rfl::json::internal::direct_read_has_side_effect_hooks_v<
                OuterNonAgg, rfl::Processors<>>);

  auto check_dtors = []<class T>(const char* _js) {
    T::dtors = 0;
    EXPECT_FALSE(rfl::json::read<OuterTracked<T>>(_js).has_value());
    const int d_cnt = T::dtors;
    T::dtors = 0;
    EXPECT_FALSE(read_via_yyjson<OuterTracked<T>>(_js).has_value());
    EXPECT_EQ(d_cnt, T::dtors);
  };
  check_dtors.template operator()<TrackedPrimAgg>(
      R"({"u":{"x":1},"tail":"bad"})");
  check_dtors.template operator()<TrackedAggWithString>(
      R"({"u":{"x":2,"label":"ok"},"tail":"bad"})");
  check_dtors.template operator()<UserDtorSharedPtr>(
      R"({"u":{"sp":5},"tail":"bad"})");
  check_dtors.template operator()<UserDtorReflType>(
      R"({"u":"abc","tail":"bad"})");
  check_dtors.template operator()<TrackedRuleOf5Refl>(
      R"({"u":"abc","tail":"bad"})");
  check_dtors.template operator()<UserDtorConstAndStr>(
      R"({"u":{"k":1,"s":"hi"},"tail":"bad"})");
  check_dtors.template operator()<TrackedDequeAgg>(
      R"({"u":{"dq":[1,2]},"tail":"bad"})");

  {
    const std::string bad = R"({"child":{"a":3,"b":4},"tail":"not_an_int"})";
    NonAggTracked::dtors = 0;
    EXPECT_FALSE(rfl::json::read<OuterNonAgg>(bad).has_value());
    const int d_dtors = NonAggTracked::dtors;
    NonAggTracked::dtors = 0;
    EXPECT_FALSE(read_via_yyjson<OuterNonAgg>(bad).has_value());
    EXPECT_EQ(d_dtors, NonAggTracked::dtors);
  }

  // Recursive move-observation hook (`may_observe_moves_v`) exact pre-reserve.
  static_assert(
      rfl::json::internal::DirectJsonLegacyHooks<>::
          template may_observe_moves_v<OuterMoveObserved, rfl::Processors<>>);
  {
    std::string arr = "[";
    for (int i = 0; i < 65; ++i) {
      if (i > 0) arr.push_back(',');
      arr += R"({"item":"v"})";
    }
    arr.push_back(']');
    MoveCountedNested::moves = 0;
    auto rd = rfl::json::read<std::vector<OuterMoveObserved>>(arr);
    ASSERT_TRUE(rd.has_value());
    const int d_moves = MoveCountedNested::moves;
    MoveCountedNested::moves = 0;
    auto ry = read_via_yyjson<std::vector<OuterMoveObserved>>(arr);
    ASSERT_TRUE(ry.has_value());
    EXPECT_LE(d_moves, MoveCountedNested::moves);
  }
}

struct DerivedFromIntJsonLeaf {
  int v = 0;
};

struct HolderWithDerivedJsonLeaf {
  DerivedFromIntJsonLeaf leaf;
};

}  // namespace test_direct_json_legacy_hooks

namespace rfl::parsing {

template <class ProcessorsType>
struct Parser<rfl::json::Reader, rfl::json::Writer,
              test_direct_json_legacy_hooks::DerivedFromIntJsonLeaf,
              ProcessorsType>
    : Parser<rfl::json::Reader, rfl::json::Writer, int, ProcessorsType> {
  static Result<test_direct_json_legacy_hooks::DerivedFromIntJsonLeaf> read(
      const rfl::json::Reader& _r,
      const rfl::json::Reader::InputVarType& _var) noexcept {
    return _r.template to_basic_type<int>(_var).transform([](const int _x) {
      return test_direct_json_legacy_hooks::DerivedFromIntJsonLeaf{_x + 50};
    });
  }

  template <class P>
  static void write(
      const rfl::json::Writer& _w,
      const test_direct_json_legacy_hooks::DerivedFromIntJsonLeaf& _var,
      const P& _parent) noexcept {
    Parent<rfl::json::Writer>::add_value(_w, _var.v + 500, _parent);
  }
};

}  // namespace rfl::parsing

namespace test_direct_json_legacy_hooks {

TEST(json, legacy_hooks_detect_custom_parser_derived_from_primary) {
  static_assert(
      !rfl::json::internal::has_primary_json_parser_v<DerivedFromIntJsonLeaf,
                                                      rfl::Processors<>>);
  static_assert(
      rfl::json::internal::DirectJsonLegacyHooks<>::template has_read_hook_v<
          HolderWithDerivedJsonLeaf, rfl::Processors<>>);
  static_assert(
      rfl::json::internal::DirectJsonLegacyHooks<>::template has_write_hook_v<
          HolderWithDerivedJsonLeaf, rfl::Processors<>>);

  const auto r = rfl::json::read<HolderWithDerivedJsonLeaf>(R"({"leaf":7})");
  ASSERT_TRUE(r.has_value()) << r.error().what();
  EXPECT_EQ(r->leaf.v, 57);
  EXPECT_EQ(rfl::json::write(*r), R"({"leaf":557})");
}

}  // namespace test_direct_json_legacy_hooks

#endif
