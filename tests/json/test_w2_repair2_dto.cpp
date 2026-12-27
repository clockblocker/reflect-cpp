#include <gtest/gtest.h>

#include <array>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/Extend.hpp>
#include <rfl/Omit.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/json.hpp>
#include <string>
#include <type_traits>
#include <utility>

namespace test_w2_repair2_dto {

struct Tracker {
  static inline int copies = 0;
  static inline int moves = 0;
  static void reset() {
    copies = 0;
    moves = 0;
  }

  int val = 0;
  explicit Tracker(const int _v = 0) : val(_v) {}
  Tracker(const Tracker& _o) : val(_o.val) { ++copies; }
  Tracker(Tracker&& _o) noexcept : val(_o.val) {
    _o.val = -1;
    ++moves;
  }
  Tracker& operator=(const Tracker& _o) {
    val = _o.val;
    ++copies;
    return *this;
  }
  Tracker& operator=(Tracker&& _o) noexcept {
    val = _o.val;
    _o.val = -1;
    ++moves;
    return *this;
  }
};

struct MoveOnly {
  std::unique_ptr<int> ptr;

  explicit MoveOnly(const int _v = 0) : ptr(std::make_unique<int>(_v)) {}
  MoveOnly(const MoveOnly&) = delete;
  MoveOnly& operator=(const MoveOnly&) = delete;
  MoveOnly(MoveOnly&&) noexcept = default;
  MoveOnly& operator=(MoveOnly&&) noexcept = default;
};

struct ExplicitBox {
  int v = 0;
  explicit ExplicitBox(const int _x = 0) : v(_x) {}
};

struct BorrowedInner {
  std::string s;
  Tracker tr;
};

struct OuterWithFlattenPtr {
  rfl::Flatten<BorrowedInner*> inner;
  std::string own_s;
  Tracker own_tr;
  int z;
};

struct OuterWithConstFlattenPtr {
  rfl::Flatten<const BorrowedInner*> inner;
  Tracker own_tr;
};

struct OuterWithDoubleFlattenPtr {
  rfl::Flatten<BorrowedInner**> inner;
  Tracker own_tr;
};

struct OuterWithNestedFlattenPtr {
  rfl::Flatten<OuterWithFlattenPtr> nested;
  Tracker top_tr;
};

struct OuterWithOwnedFlatten {
  rfl::Flatten<BorrowedInner> inner;
  std::string own_s;
  Tracker own_tr;
  int z;
};

struct FieldInner {
  rfl::Field<"s", std::string> s;
  rfl::Field<"tr", Tracker> tr;
};

struct FieldOuterPtr {
  rfl::Flatten<FieldInner*> inner;
  rfl::Field<"own_tr", Tracker> own_tr;
  rfl::Field<"z", int> z;
};

struct PlainStruct {
  std::string a;
  Tracker tr;
  int z;
};

struct FieldPlainStruct {
  rfl::Field<"a", std::string> a;
  rfl::Field<"tr", Tracker> tr;
  rfl::Field<"z", int> z;
};

struct PlainTarget {
  std::string a;
  Tracker tr;
};

struct FlatTarget {
  std::string s;
  Tracker tr;
  std::string own_s;
  Tracker own_tr;
  int z;
};

struct RenamedBorrowedInner {
  std::string s;
  rfl::Rename<"borrowed_tracker", Tracker> tr;
};

struct WireRenamedPtrOuter {
  rfl::Flatten<RenamedBorrowedInner*> inner;
  rfl::Rename<"owned_tracker", Tracker> own_tr;
};

// ============================================================================
// Compile-time ownership & pointer-reachability invariants
// ============================================================================

using ConstAndMutNT =
    rfl::NamedTuple<rfl::Field<"c", const Tracker>, rfl::Field<"m", Tracker>>;
using ConstAndMutView =
    decltype(rfl::internal::dto_to_view(std::declval<ConstAndMutNT&>()));

static_assert(!rfl::internal::dto_field_can_move_v<ConstAndMutNT&&,
                                                   ConstAndMutView, 0>);
static_assert(rfl::internal::dto_field_can_move_v<ConstAndMutNT&&,
                                                  ConstAndMutView, 1>);
static_assert(!rfl::internal::dto_field_can_move_v<const ConstAndMutNT&&,
                                                   ConstAndMutView, 1>);
static_assert(!rfl::internal::dto_field_can_move_v<ConstAndMutNT*,
                                                   ConstAndMutView, 1>);

// Readonly<PlainStruct*> is not constructible from a raw pointer (Readonly
// converting ctor requires std::is_aggregate_v<S>).
static_assert(
    !std::is_constructible_v<rfl::Readonly<PlainStruct*>, PlainStruct*>);
static_assert(
    !std::is_constructible_v<rfl::Readonly<PlainStruct>, PlainStruct*>);

// ============================================================================
// SIMP-221(1): pick / omit / Readonly / as / replace / extend must never steal
// through Flatten<Inner*>, const rvalues, or raw pointers while still moving
// owned rvalue sibling fields.
// ============================================================================

TEST(w2_repair2_dto, pick_omit_readonly_flatten_ptr_no_theft_owned_moves) {
  const std::string kExt =
      "external-shared-heap-string-must-never-be-stolen-0123456789";
  const std::string kOwn =
      "owned-rvalue-heap-string-should-move-cleanly-0123456789";

  // 1. rfl::pick on rvalue OuterWithFlattenPtr (including reordered pick).
  {
    BorrowedInner ext{kExt, Tracker(77)};
    OuterWithFlattenPtr outer{&ext, kOwn, Tracker(88), 9};

    Tracker::reset();
    const auto picked = rfl::pick<"own_tr", "s", "tr">(std::move(outer));
    EXPECT_EQ(rfl::get<"s">(picked), kExt);
    EXPECT_EQ(rfl::get<"tr">(picked).val, 77);
    EXPECT_EQ(rfl::get<"own_tr">(picked).val, 88);
    EXPECT_EQ(ext.s, kExt);
    EXPECT_EQ(ext.tr.val, 77);
    EXPECT_EQ(outer.own_tr.val, -1);
    EXPECT_EQ(Tracker::copies, 1);
    EXPECT_GE(Tracker::moves, 1);
  }

  // 2. rfl::omit on rvalue OuterWithFlattenPtr.
  {
    BorrowedInner ext{kExt, Tracker(77)};
    OuterWithFlattenPtr outer{&ext, kOwn, Tracker(88), 9};

    Tracker::reset();
    const auto omitted = rfl::omit<"z">(std::move(outer));
    EXPECT_EQ(rfl::get<"s">(omitted), kExt);
    EXPECT_EQ(rfl::get<"tr">(omitted).val, 77);
    EXPECT_EQ(rfl::get<"own_s">(omitted), kOwn);
    EXPECT_EQ(rfl::get<"own_tr">(omitted).val, 88);
    EXPECT_EQ(ext.s, kExt);
    EXPECT_EQ(ext.tr.val, 77);
    EXPECT_EQ(outer.own_tr.val, -1);
    EXPECT_EQ(Tracker::copies, 1);
    EXPECT_GE(Tracker::moves, 1);
  }

  // 3. rfl::Readonly<Outer> & rfl::readonly on rvalue OuterWithFlattenPtr.
  {
    BorrowedInner ext{kExt, Tracker(77)};
    OuterWithFlattenPtr outer{&ext, kOwn, Tracker(88), 9};

    Tracker::reset();
    const rfl::Readonly<OuterWithFlattenPtr> ro(std::move(outer));
    EXPECT_EQ(ro.get<"s">(), kExt);
    EXPECT_EQ(ro.get<"tr">().val, 77);
    EXPECT_EQ(ro.get<"own_s">(), kOwn);
    EXPECT_EQ(ro.get<"own_tr">().val, 88);
    EXPECT_EQ(ext.s, kExt);
    EXPECT_EQ(ext.tr.val, 77);
    EXPECT_EQ(outer.own_tr.val, -1);
    EXPECT_EQ(Tracker::copies, 1);
    EXPECT_GE(Tracker::moves, 1);
  }
  {
    BorrowedInner ext{kExt, Tracker(51)};
    OuterWithFlattenPtr outer{&ext, kOwn, Tracker(61), 9};

    Tracker::reset();
    const auto ro = rfl::readonly(std::move(outer));
    EXPECT_EQ(ro.get<"tr">().val, 51);
    EXPECT_EQ(ext.s, kExt);
    EXPECT_EQ(ext.tr.val, 51);
    EXPECT_EQ(ro.get<"own_tr">().val, 61);
    EXPECT_EQ(outer.own_tr.val, -1);
    EXPECT_EQ(Tracker::copies, 1);
  }

  // 4. Nested Flatten<OuterWithFlattenPtr>, Flatten<const Inner*>,
  //    Flatten<Inner**>, FieldOuterPtr, ReadonlyFlatten, and Rename.
  {
    BorrowedInner ext{kExt, Tracker(11)};
    OuterWithNestedFlattenPtr top{
        OuterWithFlattenPtr{&ext, kOwn, Tracker(22), 1}, Tracker(33)};

    Tracker::reset();
    const auto picked = rfl::pick<"tr", "own_tr", "top_tr">(std::move(top));
    EXPECT_EQ(rfl::get<"tr">(picked).val, 11);
    EXPECT_EQ(ext.tr.val, 11);
    EXPECT_EQ(rfl::get<"own_tr">(picked).val, 22);
    EXPECT_EQ(rfl::get<"top_tr">(picked).val, 33);
    EXPECT_EQ(top.nested.get().own_tr.val, -1);
    EXPECT_EQ(top.top_tr.val, -1);
    EXPECT_EQ(Tracker::copies, 1);
  }
  {
    const BorrowedInner c_ext{kExt, Tracker(12)};
    OuterWithConstFlattenPtr outer{&c_ext, Tracker(24)};
    Tracker::reset();
    const auto omitted = rfl::omit<"s">(std::move(outer));
    EXPECT_EQ(rfl::get<"tr">(omitted).val, 12);
    EXPECT_EQ(c_ext.tr.val, 12);
    EXPECT_EQ(rfl::get<"own_tr">(omitted).val, 24);
    EXPECT_EQ(outer.own_tr.val, -1);
    EXPECT_EQ(Tracker::copies, 1);
  }
  {
    BorrowedInner ext{kExt, Tracker(13)};
    BorrowedInner* ptr = &ext;
    OuterWithDoubleFlattenPtr outer{&ptr, Tracker(26)};
    Tracker::reset();
    const auto ro = rfl::readonly(std::move(outer));
    EXPECT_EQ(ro.get<"tr">().val, 13);
    EXPECT_EQ(ext.tr.val, 13);
    EXPECT_EQ(ext.s, kExt);
    EXPECT_EQ(ro.get<"own_tr">().val, 26);
    EXPECT_EQ(outer.own_tr.val, -1);
    EXPECT_EQ(Tracker::copies, 1);
  }
  {
    FieldInner ext{.s = kExt, .tr = Tracker(14)};
    FieldOuterPtr outer{.inner = &ext, .own_tr = Tracker(28), .z = 5};
    Tracker::reset();
    const auto omitted = rfl::omit<"z">(std::move(outer));
    EXPECT_EQ(rfl::get<"s">(omitted), kExt);
    EXPECT_EQ(ext.s.get(), kExt);
    EXPECT_EQ(ext.tr.get().val, 14);
    EXPECT_EQ(rfl::get<"own_tr">(omitted).val, 28);
    EXPECT_EQ(outer.own_tr.get().val, -1);
    EXPECT_EQ(Tracker::copies, 1);
  }
  {
    const auto ro_src = rfl::readonly(BorrowedInner{kExt, Tracker(15)});
    auto ro_mv = ro_src;
    Tracker::reset();
    const auto picked = rfl::pick<"tr">(std::move(ro_mv));
    EXPECT_EQ(rfl::get<"tr">(picked).val, 15);
    EXPECT_EQ(ro_mv.get<"tr">().val, 15);
    EXPECT_EQ(Tracker::copies, 1);
  }
  {
    RenamedBorrowedInner ext{kExt, rfl::Rename<"borrowed_tracker", Tracker>(
                                       Tracker(16))};
    WireRenamedPtrOuter outer{
        &ext, rfl::Rename<"owned_tracker", Tracker>(Tracker(32))};
    Tracker::reset();
    const auto picked =
        rfl::pick<"owned_tracker", "borrowed_tracker">(std::move(outer));
    EXPECT_EQ(rfl::get<"borrowed_tracker">(picked).value().val, 16);
    EXPECT_EQ(ext.tr.value().val, 16);
    EXPECT_EQ(rfl::get<"owned_tracker">(picked).value().val, 32);
    EXPECT_EQ(outer.own_tr.value().val, -1);
    EXPECT_EQ(Tracker::copies, 1);
  }

  // 5. Owned rfl::Flatten<BorrowedInner> (by value) STILL moves with 0 copies
  //    across pick, omit, Readonly, and extend.
  {
    OuterWithOwnedFlatten owned_p{BorrowedInner{kExt, Tracker(10)}, kOwn,
                                  Tracker(20), 1};
    Tracker::reset();
    const auto picked = rfl::pick<"tr", "own_tr">(std::move(owned_p));
    EXPECT_EQ(rfl::get<"tr">(picked).val, 10);
    EXPECT_EQ(rfl::get<"own_tr">(picked).val, 20);
    EXPECT_EQ(owned_p.inner.get().tr.val, -1);
    EXPECT_EQ(owned_p.own_tr.val, -1);
    EXPECT_EQ(Tracker::copies, 0);

    OuterWithOwnedFlatten owned_o{BorrowedInner{kExt, Tracker(30)}, kOwn,
                                  Tracker(40), 2};
    Tracker::reset();
    const auto omitted = rfl::omit<"z">(std::move(owned_o));
    EXPECT_EQ(rfl::get<"tr">(omitted).val, 30);
    EXPECT_EQ(rfl::get<"own_tr">(omitted).val, 40);
    EXPECT_EQ(owned_o.inner.get().tr.val, -1);
    EXPECT_EQ(owned_o.own_tr.val, -1);
    EXPECT_EQ(Tracker::copies, 0);

    OuterWithOwnedFlatten owned_r{BorrowedInner{kExt, Tracker(50)}, kOwn,
                                  Tracker(60), 3};
    Tracker::reset();
    const auto ro = rfl::readonly(std::move(owned_r));
    EXPECT_EQ(ro.get<"tr">().val, 50);
    EXPECT_EQ(ro.get<"own_tr">().val, 60);
    EXPECT_EQ(owned_r.inner.get().tr.val, -1);
    EXPECT_EQ(owned_r.own_tr.val, -1);
    EXPECT_EQ(Tracker::copies, 0);
  }
}

TEST(w2_repair2_dto, const_rvalue_and_raw_pointer_never_steal) {
  const std::string kExt =
      "const-or-raw-ptr-heap-string-must-never-be-stolen-0123456789";
  const std::string kOwn =
      "const-rvalue-owned-heap-string-must-never-be-stolen-0123456789";

  // 1. const rvalue with Flatten<Inner*> across pick, omit, Readonly, as,
  //    replace, and extend: NEITHER *inner NOR own fields are stolen.
  {
    BorrowedInner ext{kExt, Tracker(77)};
    const OuterWithFlattenPtr c_outer{&ext, kOwn, Tracker(88), 9};

    Tracker::reset();
    const auto p = rfl::pick<"s", "tr", "own_tr">(std::move(c_outer));
    EXPECT_EQ(rfl::get<"s">(p), kExt);
    EXPECT_EQ(rfl::get<"tr">(p).val, 77);
    EXPECT_EQ(rfl::get<"own_tr">(p).val, 88);
    EXPECT_EQ(ext.s, kExt);
    EXPECT_EQ(ext.tr.val, 77);
    EXPECT_EQ(c_outer.own_tr.val, 88);
    EXPECT_EQ(Tracker::copies, 2);

    Tracker::reset();
    const auto o = rfl::omit<"z">(std::move(c_outer));
    EXPECT_EQ(rfl::get<"s">(o), kExt);
    EXPECT_EQ(ext.s, kExt);
    EXPECT_EQ(ext.tr.val, 77);
    EXPECT_EQ(c_outer.own_tr.val, 88);
    EXPECT_EQ(Tracker::copies, 2);

    Tracker::reset();
    const rfl::Readonly<OuterWithFlattenPtr> ro(std::move(c_outer));
    EXPECT_EQ(ro.get<"s">(), kExt);
    EXPECT_EQ(ext.s, kExt);
    EXPECT_EQ(ext.tr.val, 77);
    EXPECT_EQ(c_outer.own_tr.val, 88);
    EXPECT_EQ(Tracker::copies, 2);

    Tracker::reset();
    const auto as_out = rfl::as<FlatTarget>(std::move(c_outer));
    EXPECT_EQ(as_out.s, kExt);
    EXPECT_EQ(ext.s, kExt);
    EXPECT_EQ(ext.tr.val, 77);
    EXPECT_EQ(c_outer.own_tr.val, 88);
    EXPECT_EQ(Tracker::copies, 2);

    FlatTarget base{"b", Tracker(1), "bo", Tracker(2), 0};
    Tracker::reset();
    const auto rep_out = rfl::replace(base, std::move(c_outer));
    EXPECT_EQ(rep_out.s, kExt);
    EXPECT_EQ(rep_out.z, 9);
    EXPECT_EQ(ext.s, kExt);
    EXPECT_EQ(ext.tr.val, 77);
    EXPECT_EQ(c_outer.own_tr.val, 88);
    EXPECT_EQ(Tracker::copies, 2);

    Tracker::reset();
    const auto ext_out =
        rfl::extend(std::move(c_outer), rfl::make_field<"extra">(123));
    EXPECT_EQ(rfl::get<"s">(ext_out), kExt);
    EXPECT_EQ(rfl::get<"extra">(ext_out), 123);
    EXPECT_EQ(ext.s, kExt);
    EXPECT_EQ(ext.tr.val, 77);
    EXPECT_EQ(c_outer.own_tr.val, 88);
    EXPECT_EQ(Tracker::copies, 2);
  }

  // 2. Rvalue raw pointers (&plain, &field_plain, &nt) across pick, omit, as,
  //    replace, and extend: pointee is NEVER stolen.
  {
    PlainStruct pl{kExt, Tracker(55), 7};

    Tracker::reset();
    const auto pp = rfl::pick<"a", "tr">(&pl);
    EXPECT_EQ(rfl::get<"a">(pp), kExt);
    EXPECT_EQ(rfl::get<"tr">(pp).val, 55);
    EXPECT_EQ(pl.a, kExt);
    EXPECT_EQ(pl.tr.val, 55);
    EXPECT_EQ(Tracker::copies, 1);

    Tracker::reset();
    const auto po = rfl::omit<"z">(&pl);
    EXPECT_EQ(rfl::get<"a">(po), kExt);
    EXPECT_EQ(rfl::get<"tr">(po).val, 55);
    EXPECT_EQ(pl.a, kExt);
    EXPECT_EQ(pl.tr.val, 55);
    EXPECT_EQ(Tracker::copies, 1);

    Tracker::reset();
    const auto pa = rfl::as<PlainTarget>(&pl);
    EXPECT_EQ(pa.a, kExt);
    EXPECT_EQ(pa.tr.val, 55);
    EXPECT_EQ(pl.a, kExt);
    EXPECT_EQ(pl.tr.val, 55);
    EXPECT_EQ(Tracker::copies, 1);

    PlainStruct base{"old", Tracker(1), 0};
    Tracker::reset();
    const auto pr = rfl::replace(base, &pl);
    EXPECT_EQ(pr.a, kExt);
    EXPECT_EQ(pr.tr.val, 55);
    EXPECT_EQ(pr.z, 7);
    EXPECT_EQ(pl.a, kExt);
    EXPECT_EQ(pl.tr.val, 55);
    EXPECT_EQ(Tracker::copies, 1);

    Tracker::reset();
    const auto pe = rfl::extend(&pl, rfl::make_field<"k">(99));
    EXPECT_EQ(rfl::get<"a">(pe), kExt);
    EXPECT_EQ(rfl::get<"tr">(pe).val, 55);
    EXPECT_EQ(rfl::get<"k">(pe), 99);
    EXPECT_EQ(pl.a, kExt);
    EXPECT_EQ(pl.tr.val, 55);
    EXPECT_EQ(Tracker::copies, 1);
  }
  {
    FieldPlainStruct fp{.a = kExt, .tr = Tracker(66), .z = 8};
    Tracker::reset();
    const auto pp = rfl::pick<"a", "tr">(&fp);
    EXPECT_EQ(rfl::get<"a">(pp), kExt);
    EXPECT_EQ(rfl::get<"tr">(pp).val, 66);
    EXPECT_EQ(fp.a.get(), kExt);
    EXPECT_EQ(fp.tr.get().val, 66);
    EXPECT_EQ(Tracker::copies, 1);
  }
  {
    using RawNT = rfl::NamedTuple<rfl::Field<"a", std::string>,
                                  rfl::Field<"tr", Tracker>,
                                  rfl::Field<"z", int>>;
    RawNT nt(kExt, Tracker(77), 9);
    Tracker::reset();
    const auto pp = rfl::pick<"a", "tr">(&nt);
    EXPECT_EQ(rfl::get<"a">(pp), kExt);
    EXPECT_EQ(rfl::get<"tr">(pp).val, 77);
    EXPECT_EQ(rfl::get<"a">(nt), kExt);
    EXPECT_EQ(rfl::get<"tr">(nt).val, 77);
    EXPECT_EQ(Tracker::copies, 1);
  }
}

// ============================================================================
// SIMP-221(2) & N-1: 1-field nested const and non-const NamedTuple projections
// ============================================================================

struct EmptyStruct {};

struct StructWithConstInnerNT {
  const rfl::NamedTuple<rfl::Field<"x", int>> nested;
};

struct StructWithMutInnerNT {
  rfl::NamedTuple<rfl::Field<"x", int>> nested;
};

TEST(w2_repair2_dto, single_field_nested_const_and_mutable_named_tuple) {
  using InnerNT = rfl::NamedTuple<rfl::Field<"x", int>>;
  using OuterConstNT = rfl::NamedTuple<rfl::Field<"nested", const InnerNT>>;
  using OuterMutNT = rfl::NamedTuple<rfl::Field<"nested", InnerNT>>;
  using TwoConstNT = rfl::NamedTuple<rfl::Field<"nested", const InnerNT>,
                                     rfl::Field<"other", int>>;
  using TwoMutNT = rfl::NamedTuple<rfl::Field<"nested", InnerNT>,
                                   rfl::Field<"other", int>>;

  // Direct construction (value rvalue, value lvalue, Field rvalue, Field lval).
  const OuterConstNT direct_rval(InnerNT(11));
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(direct_rval)), 11);

  const InnerNT lval_inner(12);
  const OuterConstNT direct_lval(lval_inner);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(direct_lval)), 12);

  const OuterConstNT from_field(rfl::Field<"nested", const InnerNT>(InnerNT(13)));
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(from_field)), 13);

  const auto from_make_nt =
      rfl::make_named_tuple(rfl::Field<"nested", const InnerNT>(InnerNT(14)));
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(from_make_nt)>,
                               OuterConstNT>);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(from_make_nt)), 14);

  // 1-field const InnerNT across as, replace, pick, omit, Readonly, extend.
  const OuterConstNT src_const(InnerNT(1));
  const auto as_const = rfl::as<OuterConstNT>(src_const);
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(as_const)>,
                               OuterConstNT>);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(as_const)), 1);

  const auto rep_const =
      rfl::replace(src_const, rfl::make_field<"nested">(InnerNT(2)));
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(rep_const)>,
                               OuterConstNT>);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(rep_const)), 2);

  const auto mem_rep =
      src_const.replace(rfl::make_field<"nested">(InnerNT(3)));
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(mem_rep)), 3);

  const TwoConstNT two_const(InnerNT(4), 99);
  const auto picked_const = rfl::pick<"nested">(two_const);
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(picked_const)>,
                               OuterConstNT>);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(picked_const)), 4);

  const auto omitted_const = rfl::omit<"other">(two_const);
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(omitted_const)>,
                               OuterConstNT>);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(omitted_const)), 4);

  const auto ro_const = rfl::as<rfl::Readonly<OuterConstNT>>(src_const);
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(ro_const)>,
                               rfl::Readonly<OuterConstNT>>);
  EXPECT_EQ(rfl::get<"x">(ro_const.get<"nested">()), 1);

  const rfl::Readonly<OuterConstNT> ro_direct(InnerNT(5));
  EXPECT_EQ(rfl::get<"x">(ro_direct.get<"nested">()), 5);

  const auto ro_rep =
      rfl::replace(ro_const, rfl::make_field<"nested">(InnerNT(6)));
  EXPECT_EQ(rfl::get<"x">(ro_rep.get<"nested">()), 6);

  const auto ro_two_const = rfl::readonly(two_const);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(rfl::pick<"nested">(ro_two_const))),
            4);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(rfl::omit<"other">(ro_two_const))),
            4);

  const auto ext_const = rfl::extend(EmptyStruct{}, src_const);
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(ext_const)>,
                               OuterConstNT>);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(ext_const)), 1);

  const auto ext_two = rfl::extend(src_const, rfl::make_field<"other">(42));
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(ext_two)), 1);
  EXPECT_EQ(rfl::get<"other">(ext_two), 42);

  // Cross-cv conversion (OuterMutNT <-> OuterConstNT) & narrowing ctor.
  OuterMutNT src_mut(InnerNT(20));
  const auto mut_to_const = rfl::as<OuterConstNT>(std::move(src_mut));
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(mut_to_const)), 20);

  const auto const_to_mut = rfl::as<OuterMutNT>(src_const);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(const_to_mut)), 1);

  const OuterConstNT narrowed(two_const);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(narrowed)), 4);

  // 1-field non-const InnerNT across as, replace, pick, omit, Readonly, extend.
  const OuterMutNT mut_base(InnerNT(30));
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(rfl::as<OuterMutNT>(mut_base))),
            30);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(
                rfl::replace(mut_base, rfl::make_field<"nested">(InnerNT(31))))),
            31);

  const TwoMutNT two_mut(InnerNT(32), 7);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(rfl::pick<"nested">(two_mut))), 32);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(rfl::omit<"other">(two_mut))), 32);
  EXPECT_EQ(rfl::get<"x">(rfl::readonly(mut_base).get<"nested">()), 30);
  EXPECT_EQ(rfl::get<"x">(rfl::get<"nested">(rfl::extend(EmptyStruct{}, mut_base))),
            30);

  // Aggregate structs holding const / non-const InnerNT.
  const StructWithConstInnerNT s_const{.nested = InnerNT(40)};
  EXPECT_EQ(rfl::get<"x">(rfl::readonly(s_const).get<"nested">()), 40);
  EXPECT_EQ(rfl::get<"x">(rfl::pick<"nested">(s_const).get<"nested">()), 40);
  EXPECT_EQ(rfl::get<"x">(rfl::as<OuterConstNT>(s_const).get<"nested">()), 40);

  StructWithMutInnerNT s_mut{.nested = InnerNT(41)};
  EXPECT_EQ(rfl::get<"x">(rfl::readonly(std::move(s_mut)).get<"nested">()), 41);
}

// ============================================================================
// MoveOnly, rfl::default_value, explicit conversions, and C-array parity
// ============================================================================

struct MoveOnlyPair {
  MoveOnly m;
  int drop;
};

struct ExplicitTarget {
  ExplicitBox box;
  std::optional<int> opt;
};

struct DefaultConstStruct {
  int keep;
  std::string s;
  std::optional<int> opt;
  rfl::DefaultVal<int> dv;
};

#ifdef REFLECT_CPP_C_ARRAYS_OR_INHERITANCE
struct CArrayDto {
  int v[3];
  std::string tag;
};
#endif

TEST(w2_repair2_dto, move_only_default_value_explicit_conversions_and_c_array) {
  // 1-field MoveOnly NamedTuple across as, replace, pick, omit, Readonly, extend.
  using MoveOnlyNT = rfl::NamedTuple<rfl::Field<"m", MoveOnly>>;
  using MoveOnlyTwoNT =
      rfl::NamedTuple<rfl::Field<"m", MoveOnly>, rfl::Field<"drop", int>>;

  {
    MoveOnlyNT src(MoveOnly(10));
    const auto out = rfl::as<MoveOnlyNT>(std::move(src));
    EXPECT_EQ(*rfl::get<"m">(out).ptr, 10);
  }
  {
    MoveOnlyNT src(MoveOnly(20));
    const auto out = rfl::replace(std::move(src),
                                  rfl::make_field<"m">(MoveOnly(21)));
    EXPECT_EQ(*rfl::get<"m">(out).ptr, 21);
  }
  {
    MoveOnlyTwoNT src(MoveOnly(30), 1);
    const auto picked = rfl::pick<"m">(std::move(src));
    EXPECT_EQ(*rfl::get<"m">(picked).ptr, 30);
  }
  {
    MoveOnlyTwoNT src(MoveOnly(40), 2);
    const auto omitted = rfl::omit<"drop">(std::move(src));
    EXPECT_EQ(*rfl::get<"m">(omitted).ptr, 40);
  }
  {
    MoveOnlyPair pair{MoveOnly(50), 3};
    const auto ro = rfl::readonly(std::move(pair));
    EXPECT_EQ(*ro.get<"m">().ptr, 50);
    EXPECT_EQ(ro.get<"drop">(), 3);
  }
  {
    MoveOnlyNT src(MoveOnly(60));
    const auto ext = rfl::extend(std::move(src), rfl::make_field<"tag">(7));
    EXPECT_EQ(*rfl::get<"m">(ext).ptr, 60);
    EXPECT_EQ(rfl::get<"tag">(ext), 7);
  }

  // Mixed const + MoveOnly NamedTuple construction and projection.
  using ConstAndMoveOnlyNT =
      rfl::NamedTuple<rfl::Field<"c", const int>, rfl::Field<"m", MoveOnly>>;
  {
    ConstAndMoveOnlyNT src(rfl::Field<"c", const int>(9),
                           rfl::Field<"m", MoveOnly>(MoveOnly(90)));
    const auto rep = rfl::replace(std::move(src), rfl::make_field<"c">(10));
    EXPECT_EQ(rfl::get<"c">(rep), 10);
    EXPECT_EQ(*rfl::get<"m">(rep).ptr, 90);
  }

  // rfl::default_value with const and non-const NamedTuple + struct fields.
  using ConstDefaultNT =
      rfl::NamedTuple<rfl::Field<"x", const int>,
                      rfl::Field<"s", const std::string>>;
  {
    const auto built = rfl::as<ConstDefaultNT>(
        rfl::make_field<"x">(rfl::default_value),
        rfl::make_field<"s">(rfl::default_value));
    EXPECT_EQ(rfl::get<"x">(built), 0);
    EXPECT_EQ(rfl::get<"s">(built), "");

    const ConstDefaultNT orig(42, std::string("abc"));
    const auto reset =
        rfl::replace(orig, rfl::make_field<"x">(rfl::default_value));
    EXPECT_EQ(rfl::get<"x">(reset), 0);
    EXPECT_EQ(rfl::get<"s">(reset), "abc");
  }
  {
    const auto s = rfl::as<DefaultConstStruct>(
        rfl::make_field<"keep">(7),
        rfl::make_field<"s">(rfl::default_value),
        rfl::make_field<"opt">(rfl::default_value),
        rfl::make_field<"dv">(rfl::default_value));
    EXPECT_EQ(s.keep, 7);
    EXPECT_EQ(s.s, "");
    EXPECT_FALSE(s.opt.has_value());
    EXPECT_EQ(s.dv.get(), 0);
  }

  // Explicit std::is_constructible_v conversions (const & non-const target).
  {
    const auto built = rfl::as<ExplicitTarget>(
        rfl::make_field<"box">(77), rfl::make_field<"opt">(88));
    EXPECT_EQ(built.box.v, 77);
    ASSERT_TRUE(built.opt.has_value());
    EXPECT_EQ(*built.opt, 88);

    using ConstExplicitNT = rfl::NamedTuple<rfl::Field<"box", const ExplicitBox>>;
    const auto cbox = rfl::as<ConstExplicitNT>(rfl::make_field<"box">(99));
    EXPECT_EQ(rfl::get<"box">(cbox).v, 99);
  }

  // rfl::internal::Array<int[3]> field projection parity (always compiled).
  {
    using ArrNT = rfl::NamedTuple<rfl::Field<"v", int[3]>,
                                  rfl::Field<"tag", std::string>>;
    const ArrNT arr_nt(rfl::internal::Array<int[3]>(std::array<int, 3>{1, 2, 3}),
                       std::string("ok"));
    const auto picked = rfl::pick<"v">(arr_nt);
    EXPECT_EQ(rfl::get<"v">(picked).arr_[0], 1);
    EXPECT_EQ(rfl::get<"v">(picked).arr_[2], 3);
  }

#ifdef REFLECT_CPP_C_ARRAYS_OR_INHERITANCE
  {
    const CArrayDto dto{.v = {4, 5, 6}, .tag = "arr"};
    const auto picked = rfl::pick<"v">(dto);
    EXPECT_EQ(rfl::get<"v">(picked).arr_[0], 4);
    EXPECT_EQ(rfl::get<"v">(picked).arr_[2], 6);

    const auto ro = rfl::readonly(dto);
    EXPECT_EQ(ro.get<"v">().arr_[1], 5);
    EXPECT_EQ(ro.get<"tag">(), "arr");

    const auto rep =
        rfl::replace(dto, rfl::make_field<"v", int[3]>({10, 20, 30}));
    EXPECT_EQ(rep.v[0], 10);
    EXPECT_EQ(rep.v[2], 30);
    EXPECT_EQ(rep.tag, "arr");
  }
#endif
}

}  // namespace test_w2_repair2_dto
