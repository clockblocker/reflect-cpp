#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include <rfl/AddStructName.hpp>
#include <rfl/AllowRawPtrs.hpp>
#include <rfl/DefaultIfMissing.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/Description.hpp>
#include <rfl/ExtraFields.hpp>
#include <rfl/FailFast.hpp>
#include <rfl/Field.hpp>
#include <rfl/Flatten.hpp>
#include <rfl/NamedTuple.hpp>
#include <rfl/NoDuplicateKeys.hpp>
#include <rfl/NoExtraFields.hpp>
#include <rfl/NoFieldNames.hpp>
#include <rfl/NoOptionals.hpp>
#include <rfl/Processors.hpp>
#include <rfl/Rename.hpp>
#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/from_generic.hpp>
#include <rfl/get.hpp>
#include <rfl/json/to_schema.hpp>
#include <rfl/to_generic.hpp>
#include <rfl/json/read.hpp>
#include <rfl/json/write.hpp>
#include <rfl/parsing/RecordSlots.hpp>
#include <rfl/wire.hpp>

namespace test_core_c3b_recordslots_parity {

struct EmptyRec {};

struct LiveIndexed10 {
  int f0 = 0;
  int f1 = 0;
  int f2 = 0;
  int f3 = 0;
  int f4 = 0;
  int f5 = 0;
  int f6 = 0;
  int f7 = 0;
  std::string f8;
  std::optional<int> f9;
};

struct RenamedDescribedRec {
  int id = 0;
  rfl::Rename<"wire_name", std::string> name;
  rfl::Description<"desc", std::optional<int>> opt;
};

struct Wide65 {
  int v0 = 0, v1 = 1, v2 = 2, v3 = 3, v4 = 4, v5 = 5, v6 = 6, v7 = 7;
  int v8 = 8, v9 = 9, v10 = 10, v11 = 11, v12 = 12, v13 = 13, v14 = 14,
      v15 = 15;
  int v16 = 16, v17 = 17, v18 = 18, v19 = 19, v20 = 20, v21 = 21, v22 = 22,
      v23 = 23;
  int v24 = 24, v25 = 25, v26 = 26, v27 = 27, v28 = 28, v29 = 29, v30 = 30,
      v31 = 31;
  int v32 = 32, v33 = 33, v34 = 34, v35 = 35, v36 = 36, v37 = 37, v38 = 38,
      v39 = 39;
  int v40 = 40, v41 = 41, v42 = 42, v43 = 43, v44 = 44, v45 = 45, v46 = 46,
      v47 = 47;
  int v48 = 48, v49 = 49, v50 = 50, v51 = 51, v52 = 52, v53 = 53, v54 = 54,
      v55 = 55;
  int v56 = 56, v57 = 57, v58 = 58, v59 = 59, v60 = 60, v61 = 61, v62 = 62,
      v63 = 63;
  int v64 = 64;
};

inline int g_tracked_live = 0;

struct TrackedStr {
  std::string val;
  bool alive = false;
  TrackedStr() : alive(true) { ++g_tracked_live; }
  explicit TrackedStr(std::string s) : val(std::move(s)), alive(true) {
    ++g_tracked_live;
  }
  TrackedStr(const TrackedStr& o) : val(o.val), alive(true) {
    ++g_tracked_live;
  }
  TrackedStr(TrackedStr&& o) noexcept : val(std::move(o.val)), alive(true) {
    ++g_tracked_live;
  }
  TrackedStr& operator=(const TrackedStr&) = default;
  TrackedStr& operator=(TrackedStr&&) noexcept = default;
  ~TrackedStr() {
    if (alive) {
      --g_tracked_live;
      alive = false;
    }
  }
};

struct RawSmallNonTrivial {
  const int fixed = 1;
  TrackedStr s0;
  TrackedStr s1;
  int tail = 0;
};

struct RawManyNonTrivial {
  const int fixed = 2;
  TrackedStr s0;
  TrackedStr s1;
  TrackedStr s2;
  TrackedStr s3;
  TrackedStr s4;
  TrackedStr s5;
  int tail = 0;
};

struct SeededExtrasRec {
  int id = 10;
  const int pinned = 20;
  rfl::ExtraFields<int> extras = [] {
    rfl::ExtraFields<int> e;
    e.emplace(std::string("preset_keep"), 100);
    e.emplace(std::string("preset_over"), 200);
    return e;
  }();
};

struct FlatLeaf {
  int hidden = 77;
  int shown = 0;
};

struct FlatContainer {
  rfl::Flatten<FlatLeaf> inner;
  std::string label = "def";
};

}  // namespace test_core_c3b_recordslots_parity

template <>
struct rfl::Reflector<test_core_c3b_recordslots_parity::TrackedStr> {
  using ReflType = std::string;
  static test_core_c3b_recordslots_parity::TrackedStr to(std::string s) {
    return test_core_c3b_recordslots_parity::TrackedStr(std::move(s));
  }
  static std::string from(
      const test_core_c3b_recordslots_parity::TrackedStr& t) {
    return t.val;
  }
};

template <>
inline constexpr bool
    rfl::wire::skip_input<test_core_c3b_recordslots_parity::FlatLeaf,
                          "hidden"> = true;

namespace test_core_c3b_recordslots_parity {

// Backward-compatible RecordSlots facade & RecordCore short-mangled engine.
using LiveSlots = rfl::parsing::RecordSlots<LiveIndexed10, rfl::Processors<>>;
using LiveSlotsFor =
    rfl::parsing::RecordSlotsFor<LiveIndexed10, rfl::Processors<>>;
static_assert(std::is_base_of_v<LiveSlotsFor, LiveSlots>);
static_assert(LiveSlots::supported);
static_assert(
    LiveSlots::template can_read_live<rfl::json::Reader, rfl::json::Writer>());

using ExplicitNtSlots = rfl::parsing::RecordSlots<
    LiveIndexed10, rfl::Processors<>,
    rfl::internal::processed_t<LiveIndexed10, rfl::Processors<>>, false, false,
    false>;
static_assert(std::is_base_of_v<LiveSlotsFor, ExplicitNtSlots>);
static_assert(ExplicitNtSlots::supported);

using RawSmallSlots =
    rfl::parsing::RecordSlotsFor<RawSmallNonTrivial, rfl::Processors<>>;
static_assert(RawSmallSlots::supported);
static_assert(!RawSmallSlots::template can_read_live<rfl::json::Reader,
                                                     rfl::json::Writer>());

using RawManySlots =
    rfl::parsing::RecordSlotsFor<RawManyNonTrivial, rfl::Processors<>>;
static_assert(RawManySlots::supported);
static_assert(!RawManySlots::template can_read_live<rfl::json::Reader,
                                                    rfl::json::Writer>());

using EmptyPrefixedSlots = rfl::parsing::RecordSlotsFor<
    EmptyRec, rfl::Processors<rfl::AddStructName<"kind">>>;
static_assert(EmptyPrefixedSlots::supported);
static_assert(!EmptyPrefixedSlots::template can_read_live<rfl::json::Reader,
                                                          rfl::json::Writer>());

TEST(core_c3b_recordslots_parity, live_indexed_and_wide65_multiword_bitmask) {
  const auto res10 = rfl::json::read<LiveIndexed10>(
      R"({"f0":0,"f1":1,"f2":2,"f3":3,"f4":4,"f5":5,"f6":6,"f7":7,"f8":"eight","f9":9})");
  ASSERT_TRUE(res10) << res10.error().what();
  EXPECT_EQ(res10->f7, 7);
  EXPECT_EQ(res10->f8, "eight");
  ASSERT_TRUE(res10->f9.has_value());
  EXPECT_EQ(*res10->f9, 9);

  const auto wrapped = rfl::json::read<RenamedDescribedRec>(
      R"({"id":3,"wire_name":"renamed","opt":12})");
  ASSERT_TRUE(wrapped) << wrapped.error().what();
  EXPECT_EQ(wrapped->id, 3);
  EXPECT_EQ(wrapped->name.value(), "renamed");
  ASSERT_TRUE(wrapped->opt.value().has_value());
  EXPECT_EQ(*wrapped->opt.value(), 12);

  // Live 65-field struct (2 bitmask words) with DefaultIfMissing on field 64.
  const auto partial65 =
      rfl::json::read<Wide65, rfl::DefaultIfMissing>(R"({"v0":999,"v63":630})");
  ASSERT_TRUE(partial65) << partial65.error().what();
  EXPECT_EQ(partial65->v0, 999);
  EXPECT_EQ(partial65->v1, 1);
  EXPECT_EQ(partial65->v63, 630);
  EXPECT_EQ(partial65->v64, 64);

  const auto pos_empty = rfl::json::read<EmptyRec, rfl::NoFieldNames>("[]");
  ASSERT_TRUE(pos_empty) << pos_empty.error().what();

  const auto prefixed_empty =
      rfl::json::read<EmptyRec, rfl::AddStructName<"kind">>(
          R"({"kind":"EmptyRec"})");
  ASSERT_TRUE(prefixed_empty) << prefixed_empty.error().what();
}

TEST(core_c3b_recordslots_parity, raw_partial_failure_cleanup_inline_and_table) {
  // Inline CleanupGuard path (nontrivial_count <= 4).
  g_tracked_live = 0;
  {
    const auto fail_small = rfl::json::read<RawSmallNonTrivial>(
        R"({"fixed":1,"s0":"a","s1":"b","tail":"not_an_int"})");
    EXPECT_FALSE(fail_small.has_value());
  }
  EXPECT_EQ(g_tracked_live, 0);

  {
    const auto ok_small = rfl::json::read<RawSmallNonTrivial>(
        R"({"fixed":5,"s0":"x","s1":"y","tail":9})");
    ASSERT_TRUE(ok_small) << ok_small.error().what();
    EXPECT_EQ(ok_small->fixed, 5);
    EXPECT_EQ(ok_small->s0.val, "x");
    EXPECT_EQ(ok_small->s1.val, "y");
    EXPECT_EQ(ok_small->tail, 9);
  }
  EXPECT_EQ(g_tracked_live, 0);

  // Table-driven CleanupGuard path (nontrivial_count > 4).
  {
    const auto fail_many = rfl::json::read<RawManyNonTrivial>(
        R"({"fixed":2,"s0":"0","s1":"1","s2":"2","s3":"3","s4":"4","s5":"5","tail":"bad"})");
    EXPECT_FALSE(fail_many.has_value());
  }
  EXPECT_EQ(g_tracked_live, 0);

  {
    const auto ok_many = rfl::json::read<RawManyNonTrivial>(
        R"({"fixed":7,"s0":"0","s1":"1","s2":"2","s3":"3","s4":"4","s5":"5","tail":42})");
    ASSERT_TRUE(ok_many) << ok_many.error().what();
    EXPECT_EQ(ok_many->fixed, 7);
    EXPECT_EQ(ok_many->s5.val, "5");
    EXPECT_EQ(ok_many->tail, 42);
  }
  EXPECT_EQ(g_tracked_live, 0);
}

TEST(core_c3b_recordslots_parity,
     seeded_extras_flatten_and_policy_flags_parity) {
  const auto seeded = rfl::json::read<SeededExtrasRec, rfl::DefaultIfMissing>(
      R"({"preset_over":999,"added":300})");
  ASSERT_TRUE(seeded) << seeded.error().what();
  EXPECT_EQ(seeded->id, 10);
  EXPECT_EQ(seeded->pinned, 20);
  EXPECT_EQ(seeded->extras.get("preset_keep").value(), 100);
  EXPECT_EQ(seeded->extras.get("preset_over").value(), 999);
  EXPECT_EQ(seeded->extras.get("added").value(), 300);

  const auto dup_fail =
      rfl::json::read<SeededExtrasRec, rfl::DefaultIfMissing,
                      rfl::NoDuplicateKeys>(R"({"id":1,"id":2})");
  EXPECT_FALSE(dup_fail.has_value());

  const auto dup_extra_fail =
      rfl::json::read<SeededExtrasRec, rfl::DefaultIfMissing,
                      rfl::NoDuplicateKeys>(R"({"k":1,"k":2})");
  EXPECT_FALSE(dup_extra_fail.has_value());

  const auto extra_rejected = rfl::json::read<LiveIndexed10, rfl::NoExtraFields>(
      R"({"f0":0,"f1":1,"f2":2,"f3":3,"f4":4,"f5":5,"f6":6,"f7":7,"f8":"a","unknown":1})");
  EXPECT_FALSE(extra_rejected.has_value());

  const auto fail_fast =
      rfl::json::read<LiveIndexed10, rfl::FailFast>(R"({"f0":"bad","f1":"bad"})");
  EXPECT_FALSE(fail_fast.has_value());

  const auto flat =
      rfl::json::read<FlatContainer, rfl::AddStructName<"kind">>(
          R"({"kind":"FlatContainer","hidden":999,"shown":5,"label":"ok"})");
  ASSERT_TRUE(flat) << flat.error().what();
  EXPECT_EQ(flat->inner.value().hidden, 77);
  EXPECT_EQ(flat->inner.value().shown, 5);
  EXPECT_EQ(flat->label, "ok");
}

TEST(core_c3b_recordslots_parity, direct_named_tuple_canonical_names_preserved) {
  using DirectNT =
      rfl::NamedTuple<rfl::Field<"snake_key", int>,
                      rfl::Field<"const_val", const std::string>>;
  // Direct NamedTuple with SnakeCaseToCamelCase must preserve NamedTuple's own
  // field names rather than re-running processed_t<NamedTuple, P>.
  const auto res = rfl::json::read<DirectNT, rfl::SnakeCaseToCamelCase>(
      R"({"snake_key":11,"const_val":"kept"})");
  ASSERT_TRUE(res) << res.error().what();
  EXPECT_EQ(rfl::get<"snake_key">(*res), 11);
  EXPECT_EQ(rfl::get<"const_val">(*res), "kept");

  const auto pos =
      rfl::json::read<DirectNT, rfl::NoFieldNames>(R"([22,"pos"])");
  ASSERT_TRUE(pos) << pos.error().what();
  EXPECT_EQ(rfl::get<"snake_key">(*pos), 22);
  EXPECT_EQ(rfl::get<"const_val">(*pos), "pos");

  const auto empty_nt = rfl::json::read<rfl::NamedTuple<>>("{}");
  ASSERT_TRUE(empty_nt) << empty_nt.error().what();
}

TEST(core_c3b_recordslots_parity,
     simp325_cvref_and_pointer_named_tuple_standalone_parity) {
  using NT = rfl::NamedTuple<rfl::Field<"snake_key", int>,
                             rfl::Field<"label", std::string>>;
  using NT_SC = rfl::NamedTuple<rfl::Field<"snakeKey", int>,
                                rfl::Field<"label", std::string>>;
  using P0 = rfl::Processors<>;
  using P1 = rfl::Processors<rfl::SnakeCaseToCamelCase>;

  // Exact CanonicalRecordNt parity with standalone cb28d6d9 processed_t:
  // unqualified NamedTuple preserves its own names; cv/ref/pointer NamedTuple
  // routes through processed_t<T, P> (never passing const/ref/ptr to
  // RecordNtTraits).
  static_assert(std::is_same_v<
                rfl::parsing::slot_detail::canonical_record_nt_t<NT, P0>, NT>);
  static_assert(std::is_same_v<
                rfl::parsing::slot_detail::canonical_record_nt_t<NT, P1>, NT>);
  static_assert(std::is_same_v<
                rfl::parsing::slot_detail::canonical_record_nt_t<const NT, P0>,
                NT>);
  static_assert(std::is_same_v<
                rfl::parsing::slot_detail::canonical_record_nt_t<const NT, P1>,
                NT_SC>);
  static_assert(
      std::is_same_v<
          rfl::parsing::slot_detail::canonical_record_nt_t<const NT&, P0>, NT>);
  static_assert(
      std::is_same_v<
          rfl::parsing::slot_detail::canonical_record_nt_t<NT&&, P0>, NT>);
  static_assert(
      std::is_same_v<
          rfl::parsing::slot_detail::canonical_record_nt_t<NT*, P0>, NT>);
  static_assert(
      std::is_same_v<
          rfl::parsing::slot_detail::canonical_record_nt_t<const NT*, P0>, NT>);

  using SlotsConst =
      rfl::parsing::RecordSlots<const NT, P0, NT, false, false, false>;
  using SlotsRef =
      rfl::parsing::RecordSlots<const NT&, P0, NT, false, false, false>;
  using SlotsPtr =
      rfl::parsing::RecordSlots<NT*, P0, NT, false, false, false>;
  using SlotsForConst =
      rfl::parsing::RecordSlotsFor<const NT, P0, false, false, false>;
  static_assert(SlotsConst::n == 2U);
  static_assert(SlotsRef::n == 2U);
  static_assert(SlotsPtr::n == 2U);
  static_assert(SlotsForConst::n == 2U);

  // Public call sites matching standalone cb28d6d9:
  const auto r_const =
      rfl::json::read<const NT>(R"({"snake_key":7,"label":"const_ok"})");
  ASSERT_TRUE(r_const) << r_const.error().what();
  EXPECT_EQ(rfl::get<"snake_key">(*r_const), 7);
  EXPECT_EQ(rfl::get<"label">(*r_const), "const_ok");

  const auto r_const_sc_def =
      rfl::json::read<const NT, rfl::DefaultIfMissing,
                      rfl::SnakeCaseToCamelCase>(R"({"snakeKey":42})");
  ASSERT_TRUE(r_const_sc_def) << r_const_sc_def.error().what();
  EXPECT_EQ(rfl::get<"snake_key">(*r_const_sc_def), 42);
  EXPECT_TRUE(rfl::get<"label">(*r_const_sc_def).empty());

  const auto r_const_sc_wrong =
      rfl::json::read<const NT, rfl::SnakeCaseToCamelCase>(
          R"({"snake_key":42,"label":"x"})");
  EXPECT_FALSE(r_const_sc_wrong.has_value());

  const NT val(rfl::make_field<"snake_key">(9),
               rfl::make_field<"label">(std::string("wr")));
  const NT* cptr = &val;
  EXPECT_EQ(rfl::json::write<rfl::AllowRawPtrs>(cptr),
            R"({"snake_key":9,"label":"wr"})");

  NT mut_val(rfl::make_field<"snake_key">(10),
             rfl::make_field<"label">(std::string("m")));
  NT* mptr = &mut_val;
  EXPECT_EQ(rfl::json::write<rfl::AllowRawPtrs>(mptr),
            R"({"snake_key":10,"label":"m"})");

  const auto gen = rfl::to_generic(val);
  const auto back_const = rfl::from_generic<const NT>(gen);
  ASSERT_TRUE(back_const) << back_const.error().what();
  EXPECT_EQ(rfl::get<"snake_key">(*back_const), 9);
  EXPECT_EQ(rfl::get<"label">(*back_const), "wr");

  const auto cup = rfl::json::read<std::unique_ptr<const NT>>(
      R"({"snake_key":13,"label":"cuptr"})");
  ASSERT_TRUE(cup) << cup.error().what();
  ASSERT_NE(*cup, nullptr);
  EXPECT_EQ(rfl::get<"snake_key">(**cup), 13);

  EXPECT_EQ(rfl::json::to_schema<NT>(), rfl::json::to_schema<const NT>());

  struct Holder {
    const NT fixed;
    std::unique_ptr<const NT> heap;
  };
  const auto h = rfl::json::read<Holder>(
      R"({"fixed":{"snake_key":21,"label":"f"},"heap":{"snake_key":22,"label":"h"}})");
  ASSERT_TRUE(h) << h.error().what();
  EXPECT_EQ(rfl::get<"snake_key">(h->fixed), 21);
  ASSERT_NE(h->heap, nullptr);
  EXPECT_EQ(rfl::get<"snake_key">(*h->heap), 22);
}

}  // namespace test_core_c3b_recordslots_parity
