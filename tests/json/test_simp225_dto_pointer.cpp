#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <rfl/Extend.hpp>
#include <rfl/Field.hpp>
#include <rfl/NamedTuple.hpp>
#include <rfl/Omit.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Partial.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Present.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/Rename.hpp>
#include <rfl/Required.hpp>
#include <rfl/as.hpp>
#include <rfl/replace.hpp>
#include <string>
#include <type_traits>
#include <utility>

namespace test_simp225_dto_pointer {

struct Tracked {
  std::string val;
  bool moved_from = false;

  Tracked() = default;
  explicit Tracked(std::string _s) : val(std::move(_s)), moved_from(false) {}
  Tracked(const Tracked& _o) : val(_o.val), moved_from(false) {}
  Tracked(Tracked&& _o) noexcept : val(std::move(_o.val)), moved_from(false) {
    _o.moved_from = true;
  }
  Tracked& operator=(const Tracked& _o) {
    if (this != &_o) {
      val = _o.val;
      moved_from = false;
    }
    return *this;
  }
  Tracked& operator=(Tracked&& _o) noexcept {
    if (this != &_o) {
      val = std::move(_o.val);
      moved_from = false;
      _o.moved_from = true;
    }
    return *this;
  }
};

struct StructWithFieldPtr {
  rfl::Field<"x", int>* p;
  int keep;
};

struct StructWithConstFieldPtr {
  const rfl::Field<"x", int>* p;
  Tracked keep;
};

struct StructWithConstPtrMember {
  rfl::Field<"x", int>* const p;
  int keep;
};

struct StructWithNtPtr {
  rfl::NamedTuple<rfl::Field<"a", int>>* p;
  int keep;
};

// Target explicitly containing BOTH `value_` and `x` to prove Field<"x", T>*
// maps to `"x"` and NEVER silently corrupts `"value_"`.
struct TargetWithValueAndX {
  int value_;
  Tracked x;
};

struct TargetWithValueAndIntX {
  int value_;
  int x;
};

struct AggSrc {
  Tracked a;
  int b;
};

struct AggTarget {
  Tracked a;
  int b;
};

struct StructWithRename {
  rfl::Rename<"wire_x", Tracked> x;
  int keep;
};

struct BoolFlag {
  bool enabled;
};

// ============================================================================
// Compile-time type normalization & non-owning pointer invariants
// ============================================================================

using IntField = rfl::Field<"x", int>;
using OptField = rfl::Field<"x", std::optional<int>>;
using SampleNT = rfl::NamedTuple<rfl::Field<"a", Tracked>, rfl::Field<"b", int>>;

// Exact `"x"` field-name preservation (NOT `"value_"`) across pointer depths
// and cv-qualifications for Pick, Omit, Extend, Partial, Required, Readonly.
static_assert(std::is_same_v<rfl::Pick<IntField*, "x">,
                             rfl::NamedTuple<rfl::Field<"x", int>>>);
static_assert(std::is_same_v<rfl::Pick<const IntField*, "x">,
                             rfl::NamedTuple<rfl::Field<"x", int>>>);
static_assert(std::is_same_v<rfl::Pick<IntField* const, "x">,
                             rfl::NamedTuple<rfl::Field<"x", int>>>);
static_assert(std::is_same_v<rfl::Pick<IntField**, "x">,
                             rfl::NamedTuple<rfl::Field<"x", int>>>);
static_assert(std::is_same_v<rfl::Omit<IntField*, "x">, rfl::NamedTuple<>>);
static_assert(std::is_same_v<rfl::Omit<const IntField*>,
                             rfl::NamedTuple<rfl::Field<"x", int>>>);
static_assert(
    std::is_same_v<rfl::Extend<IntField*, rfl::Field<"y", int>*>,
                   rfl::NamedTuple<rfl::Field<"x", int>, rfl::Field<"y", int>>>);
static_assert(std::is_same_v<rfl::Partial<IntField*>,
                             rfl::NamedTuple<rfl::Field<"x", rfl::Omittable<int>>>>);
static_assert(
    std::is_same_v<
        rfl::Required<OptField*>,
        rfl::NamedTuple<rfl::Field<"x", rfl::Present<std::optional<int>>>>>);
static_assert(std::is_same_v<rfl::Readonly<IntField*>,
                             rfl::Readonly<rfl::NamedTuple<IntField>>>);
static_assert(std::is_same_v<rfl::Pick<SampleNT**, "a">,
                             rfl::NamedTuple<rfl::Field<"a", Tracked>>>);
static_assert(std::is_same_v<rfl::Pick<const rfl::Readonly<AggSrc>*, "a">,
                             rfl::NamedTuple<rfl::Field<"a", Tracked>>>);

// Pointer-first ownership arrays are strictly non-owning (compile-time only).
static_assert([]() consteval {
  std::array<bool, 1> out_f{true};
  std::size_t pos_f = 0;
  rfl::internal::dto_fill_field_ownership<IntField*, true>(out_f, pos_f);

  std::array<bool, 2> out_nt{true, true};
  std::size_t pos_nt = 0;
  rfl::internal::dto_fill_field_ownership<SampleNT**, true>(out_nt, pos_nt);

  std::array<bool, 2> out_ro{true, true};
  std::size_t pos_ro = 0;
  rfl::internal::dto_fill_field_ownership<rfl::Readonly<AggSrc>*, true>(out_ro,
                                                                        pos_ro);

  return !out_f[0] && !out_nt[0] && !out_nt[1] && !out_ro[0] && !out_ro[1];
}());

// ============================================================================
// 1. Structs containing Field* / const Field* / Field* const / NamedTuple*
// ============================================================================

TEST(simp225, struct_containing_field_and_named_tuple_ptr_members) {
  rfl::Field<"x", int> f{42};
  StructWithFieldPtr s{&f, 7};

  auto picked_keep = rfl::pick<"keep">(StructWithFieldPtr{nullptr, 7});
  EXPECT_EQ(picked_keep.get<"keep">(), 7);

  auto picked_ptr = rfl::pick<"p">(s);
  ASSERT_EQ(picked_ptr.get<"p">(), &f);
  EXPECT_EQ(picked_ptr.get<"p">()->value(), 42);

  auto omitted_ptr = rfl::omit<"p">(StructWithFieldPtr{&f, 9});
  EXPECT_EQ(omitted_ptr.get<"keep">(), 9);

  auto omitted_keep = rfl::omit<"keep">(StructWithFieldPtr{&f, 9});
  ASSERT_EQ(omitted_keep.get<"p">(), &f);
  EXPECT_EQ(omitted_keep.get<"p">()->value(), 42);

  auto ext_s = rfl::extend(s, rfl::make_field<"tag">(99));
  ASSERT_EQ(ext_s.get<"p">(), &f);
  EXPECT_EQ(ext_s.get<"keep">(), 7);
  EXPECT_EQ(ext_s.get<"tag">(), 99);

  auto rep_s = rfl::replace(s, rfl::make_field<"keep">(123));
  ASSERT_EQ(rep_s.p, &f);
  EXPECT_EQ(rep_s.keep, 123);

  auto as_s = rfl::as<StructWithFieldPtr>(s);
  ASSERT_EQ(as_s.p, &f);
  EXPECT_EQ(as_s.keep, 7);

  StructWithConstFieldPtr s2{&f, Tracked{"hello"}};
  auto picked_owned = rfl::pick<"keep">(std::move(s2));
  EXPECT_EQ(picked_owned.get<"keep">().val, "hello");
  EXPECT_TRUE(s2.keep.moved_from);

  StructWithConstPtrMember s3{&f, 15};
  auto picked_cp = rfl::pick<"p">(s3);
  ASSERT_EQ(picked_cp.get<"p">(), &f);
  EXPECT_EQ(picked_cp.get<"p">()->value(), 42);

  rfl::Readonly<StructWithFieldPtr> ro(StructWithFieldPtr{&f, 11});
  ASSERT_EQ(ro.get<"p">(), &f);
  EXPECT_EQ(ro.get<"keep">(), 11);

  rfl::NamedTuple<rfl::Field<"a", int>> inner_nt{77};
  StructWithNtPtr s_nt{&inner_nt, 5};
  auto pk_nt = rfl::pick<"p">(s_nt);
  ASSERT_EQ(pk_nt.get<"p">(), &inner_nt);
  EXPECT_EQ(pk_nt.get<"p">()->get<"a">(), 77);
  auto om_nt = rfl::omit<"p">(s_nt);
  EXPECT_EQ(om_nt.get<"keep">(), 5);
  auto ro_nt = rfl::readonly(s_nt);
  ASSERT_EQ(ro_nt.get<"p">(), &inner_nt);
  EXPECT_EQ(ro_nt.get<"keep">(), 5);
}

// ============================================================================
// 2. Direct Field*, const Field*, Field* const, Field** public APIs
//    Verifies exact `"x"` name preservation (NOT `"value_"`) & zero theft.
// ============================================================================

TEST(simp225, direct_field_ptr_public_apis_preserve_field_name_and_pointee) {
  rfl::Field<"x", Tracked> f{Tracked{"intact"}};
  rfl::Field<"x", Tracked>* fp = &f;
  const rfl::Field<"x", Tracked>* cfp = &f;
  rfl::Field<"x", Tracked>* const fpc = &f;
  rfl::Field<"x", Tracked>** fpp = &fp;

  // pick<"x"> across mutable, const, const-ptr, and double-ptr.
  auto pk_mut = rfl::pick<"x">(&f);
  static_assert(std::is_same_v<decltype(pk_mut),
                               rfl::NamedTuple<rfl::Field<"x", Tracked>>>);
  EXPECT_EQ(pk_mut.get<"x">().val, "intact");
  EXPECT_FALSE(f.value().moved_from);

  auto pk_const = rfl::pick<"x">(cfp);
  EXPECT_EQ(pk_const.get<"x">().val, "intact");
  EXPECT_FALSE(f.value().moved_from);

  auto pk_const_ptr = rfl::pick<"x">(fpc);
  EXPECT_EQ(pk_const_ptr.get<"x">().val, "intact");
  EXPECT_FALSE(f.value().moved_from);

  auto pk_dbl = rfl::pick<"x">(fpp);
  EXPECT_EQ(pk_dbl.get<"x">().val, "intact");
  EXPECT_FALSE(f.value().moved_from);

  // omit<"x"> and omit<> on mutable & const Field*.
  auto om_empty = rfl::omit<"x">(&f);
  static_assert(std::is_same_v<decltype(om_empty), rfl::NamedTuple<>>);
  EXPECT_EQ(om_empty.size(), 0U);
  EXPECT_FALSE(f.value().moved_from);

  auto om_none = rfl::omit<>(cfp);
  static_assert(std::is_same_v<decltype(om_none),
                               rfl::NamedTuple<rfl::Field<"x", Tracked>>>);
  EXPECT_EQ(om_none.get<"x">().val, "intact");
  EXPECT_FALSE(f.value().moved_from);

  // extend(base, &f), extend(&f, ...), and extend(&f1, &f2) — the third case
  // previously collided on `"value_"`!
  auto base = rfl::make_named_tuple(rfl::make_field<"base_k">(10));
  auto ext_rhs = rfl::extend(base, &f);
  static_assert(
      std::is_same_v<
          decltype(ext_rhs),
          rfl::NamedTuple<rfl::Field<"base_k", int>, rfl::Field<"x", Tracked>>>);
  EXPECT_EQ(ext_rhs.get<"base_k">(), 10);
  EXPECT_EQ(ext_rhs.get<"x">().val, "intact");
  EXPECT_FALSE(f.value().moved_from);

  auto ext_lhs = rfl::extend(cfp, rfl::make_field<"y">(20));
  EXPECT_EQ(ext_lhs.get<"x">().val, "intact");
  EXPECT_EQ(ext_lhs.get<"y">(), 20);
  EXPECT_FALSE(f.value().moved_from);

  rfl::Field<"y", int> fy{88};
  auto ext_two_ptrs = rfl::extend(&f, &fy);
  EXPECT_EQ(ext_two_ptrs.get<"x">().val, "intact");
  EXPECT_EQ(ext_two_ptrs.get<"y">(), 88);
  EXPECT_FALSE(f.value().moved_from);

  // as & replace targeting structs that have BOTH `value_` and `x`:
  // proves `&f` populates `x`, NEVER `value_`.
  auto built = rfl::as<TargetWithValueAndX>(&f, rfl::make_field<"value_">(999));
  EXPECT_EQ(built.value_, 999);
  EXPECT_EQ(built.x.val, "intact");
  EXPECT_FALSE(f.value().moved_from);

  rfl::Field<"x", int> f_int{42};
  const rfl::Field<"x", int>* cf_int = &f_int;
  auto built_int =
      rfl::as<TargetWithValueAndIntX>(cf_int, rfl::make_field<"value_">(7));
  EXPECT_EQ(built_int.value_, 7);
  EXPECT_EQ(built_int.x, 42);

  TargetWithValueAndX orig{.value_ = 555, .x = Tracked{"old"}};
  auto replaced = rfl::replace(orig, &f);
  EXPECT_EQ(replaced.value_, 555);
  EXPECT_EQ(replaced.x.val, "intact");
  EXPECT_FALSE(f.value().moved_from);

  auto replaced_c = rfl::replace(orig, cfp);
  EXPECT_EQ(replaced_c.value_, 555);
  EXPECT_EQ(replaced_c.x.val, "intact");
  EXPECT_FALSE(f.value().moved_from);

  // Views preserve exact `"x"` name and const qualification (deep const for
  // to_readonly_view on a mutable pointer!).
  auto pv_mut = rfl::pick_view<"x">(fp);
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(pv_mut.get<"x">())>,
                               Tracked*>);
  EXPECT_EQ(pv_mut.get<"x">(), &f.value_);

  auto pv_const = rfl::pick_view<"x">(cfp);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(pv_const.get<"x">())>,
                     const Tracked*>);
  EXPECT_EQ(pv_const.get<"x">(), &f.value_);

  auto rov = rfl::to_readonly_view(fp);
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(rov.get<"x">())>,
                               const Tracked*>);
  EXPECT_EQ(rov.get<"x">(), &f.value_);

  auto ro_as = rfl::as<rfl::Readonly<rfl::NamedTuple<rfl::Field<"x", Tracked>>>>(
      &f);
  EXPECT_EQ(ro_as.get<"x">().val, "intact");
  EXPECT_FALSE(f.value().moved_from);
}

// ============================================================================
// 3. Direct NamedTuple*, const NamedTuple*, NamedTuple**, Readonly*, Agg*
// ============================================================================

TEST(simp225, named_tuple_readonly_and_aggregate_pointers_public_apis) {
  // Mutable, const, and double NamedTuple pointers.
  SampleNT nt{Tracked{"nt-intact"}, 10};
  SampleNT* ntp = &nt;
  const SampleNT* cntp = &nt;
  SampleNT** ntpp = &ntp;

  for (const auto& pk : {rfl::pick<"a">(ntp), rfl::pick<"a">(cntp),
                         rfl::pick<"a">(ntpp)}) {
    EXPECT_EQ(pk.get<"a">().val, "nt-intact");
    EXPECT_FALSE(nt.get<"a">().moved_from);
  }

  for (const auto& om : {rfl::omit<"b">(ntp), rfl::omit<"b">(cntp),
                         rfl::omit<"b">(ntpp)}) {
    EXPECT_EQ(om.get<"a">().val, "nt-intact");
    EXPECT_FALSE(nt.get<"a">().moved_from);
  }

  auto ext_nt_lhs = rfl::extend(cntp, rfl::make_field<"k">(99));
  EXPECT_EQ(ext_nt_lhs.get<"a">().val, "nt-intact");
  EXPECT_EQ(ext_nt_lhs.get<"b">(), 10);
  EXPECT_EQ(ext_nt_lhs.get<"k">(), 99);
  EXPECT_FALSE(nt.get<"a">().moved_from);

  auto ext_nt_rhs = rfl::extend(rfl::make_field<"k">(99), ntpp);
  EXPECT_EQ(ext_nt_rhs.get<"a">().val, "nt-intact");
  EXPECT_EQ(ext_nt_rhs.get<"k">(), 99);
  EXPECT_FALSE(nt.get<"a">().moved_from);

  auto as_nt = rfl::as<AggTarget>(ntpp);
  EXPECT_EQ(as_nt.a.val, "nt-intact");
  EXPECT_EQ(as_nt.b, 10);
  EXPECT_FALSE(nt.get<"a">().moved_from);

  AggTarget agg_base{Tracked{"old"}, 1};
  auto rep_nt = rfl::replace(agg_base, cntp);
  EXPECT_EQ(rep_nt.a.val, "nt-intact");
  EXPECT_EQ(rep_nt.b, 10);
  EXPECT_FALSE(nt.get<"a">().moved_from);

  auto rov_nt = rfl::to_readonly_view(ntp);
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(rov_nt.get<"a">())>,
                               const Tracked*>);
  EXPECT_EQ(rov_nt.get<"a">(), &nt.get<"a">());

  // Readonly*, const Readonly*, Readonly**.
  auto ro = rfl::readonly(AggSrc{Tracked{"ro-intact"}, 20});
  auto* rop = &ro;
  const auto* crop = &ro;
  auto** ropp = &rop;

  auto pk_ro = rfl::pick<"a">(rop);
  EXPECT_EQ(pk_ro.get<"a">().val, "ro-intact");
  EXPECT_FALSE(ro.get<"a">().moved_from);

  auto om_ro = rfl::omit<"b">(crop);
  EXPECT_EQ(om_ro.get<"a">().val, "ro-intact");
  EXPECT_FALSE(ro.get<"a">().moved_from);

  auto ext_ro = rfl::extend(rfl::make_field<"z">(3), ropp);
  EXPECT_EQ(ext_ro.get<"z">(), 3);
  EXPECT_EQ(ext_ro.get<"a">().val, "ro-intact");
  EXPECT_EQ(ext_ro.get<"b">(), 20);
  EXPECT_FALSE(ro.get<"a">().moved_from);

  auto as_ro = rfl::as<AggTarget>(crop);
  EXPECT_EQ(as_ro.a.val, "ro-intact");
  EXPECT_EQ(as_ro.b, 20);
  EXPECT_FALSE(ro.get<"a">().moved_from);

  auto rep_ro = rfl::replace(agg_base, rop);
  EXPECT_EQ(rep_ro.a.val, "ro-intact");
  EXPECT_EQ(rep_ro.b, 20);
  EXPECT_FALSE(ro.get<"a">().moved_from);

  auto pv_ro = rfl::pick_view<"a">(rop);
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(pv_ro.get<"a">())>,
                               const Tracked*>);
  EXPECT_EQ(pv_ro.get<"a">(), &ro.get<"a">());

  // Aggregate pointer: Agg*, const Agg*, Agg**.
  AggSrc agg{Tracked{"agg-intact"}, 30};
  AggSrc* aggp = &agg;
  const AggSrc* caggp = &agg;
  AggSrc** aggpp = &aggp;

  auto pk_agg = rfl::pick<"a">(caggp);
  EXPECT_EQ(pk_agg.get<"a">().val, "agg-intact");
  EXPECT_FALSE(agg.a.moved_from);

  auto om_agg = rfl::omit<"b">(aggpp);
  EXPECT_EQ(om_agg.get<"a">().val, "agg-intact");
  EXPECT_FALSE(agg.a.moved_from);

  auto ext_agg = rfl::extend(aggp, rfl::make_field<"z">(4));
  EXPECT_EQ(ext_agg.get<"a">().val, "agg-intact");
  EXPECT_EQ(ext_agg.get<"b">(), 30);
  EXPECT_EQ(ext_agg.get<"z">(), 4);
  EXPECT_FALSE(agg.a.moved_from);

  auto as_agg = rfl::as<AggTarget>(aggpp);
  EXPECT_EQ(as_agg.a.val, "agg-intact");
  EXPECT_EQ(as_agg.b, 30);
  EXPECT_FALSE(agg.a.moved_from);

  auto rep_agg = rfl::replace(agg_base, caggp);
  EXPECT_EQ(rep_agg.a.val, "agg-intact");
  EXPECT_EQ(rep_agg.b, 30);
  EXPECT_FALSE(agg.a.moved_from);

  auto rov_agg = rfl::to_readonly_view(aggp);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(rov_agg.get<"a">())>,
                     const Tracked*>);
  EXPECT_EQ(rov_agg.get<"a">(), &agg.a);

  // rfl::readonly(pointer) peels pointers and copies from pointees safely
  // (SIMP-256), never converting a non-null Flag* into enabled = true.
  BoolFlag flag{false};
  BoolFlag* flagp = &flag;
  BoolFlag** flagpp = &flagp;
  const auto ro_flag = rfl::readonly(&flag);
  EXPECT_FALSE(ro_flag.get<"enabled">());
  const auto ro_flag_dbl = rfl::readonly(flagpp);
  EXPECT_FALSE(ro_flag_dbl.get<"enabled">());

  const auto ro_from_aggp = rfl::readonly(&agg);
  EXPECT_EQ(ro_from_aggp.get<"a">().val, "agg-intact");
  EXPECT_EQ(ro_from_aggp.get<"b">(), 30);
  EXPECT_FALSE(agg.a.moved_from);

  const auto ro_from_ntp = rfl::readonly(ntpp);
  EXPECT_EQ(ro_from_ntp.get<"a">().val, "nt-intact");
  EXPECT_FALSE(nt.get<"a">().moved_from);

  const auto ro_from_rop = rfl::readonly(ropp);
  EXPECT_EQ(ro_from_rop.get<"a">().val, "ro-intact");
  EXPECT_FALSE(ro.get<"a">().moved_from);

  rfl::Field<"x", Tracked> rf{Tracked{"field-ro-intact"}};
  const auto ro_from_fp = rfl::readonly(&rf);
  EXPECT_EQ(ro_from_fp.get<"x">().val, "field-ro-intact");
  EXPECT_FALSE(rf.value().moved_from);

  // StructWithRename* preserves rfl::Rename wire names across all public DTO
  // APIs without stealing pointee storage (Research P2-3(2)).
  StructWithRename renamed{.x = Tracked{"wire-intact"}, .keep = 12};
  StructWithRename* rp = &renamed;
  const StructWithRename* crp = &renamed;
  StructWithRename** rpp = &rp;

  const auto pk_ren = rfl::pick<"wire_x">(crp);
  EXPECT_EQ(pk_ren.get<"wire_x">().value().val, "wire-intact");
  EXPECT_FALSE(renamed.x.value().moved_from);

  const auto om_ren = rfl::omit<"keep">(rpp);
  EXPECT_EQ(om_ren.get<"wire_x">().value().val, "wire-intact");
  EXPECT_FALSE(renamed.x.value().moved_from);

  const auto ext_ren = rfl::extend(rp, rfl::make_field<"extra">(5));
  EXPECT_EQ(ext_ren.get<"wire_x">().value().val, "wire-intact");
  EXPECT_EQ(ext_ren.get<"keep">(), 12);
  EXPECT_EQ(ext_ren.get<"extra">(), 5);
  EXPECT_FALSE(renamed.x.value().moved_from);

  const auto pv_ren = rfl::pick_view<"wire_x">(rp);
  EXPECT_EQ(pv_ren.get<"wire_x">(), &renamed.x);

  const auto rov_ren = rfl::to_readonly_view(&renamed);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(rov_ren.get<"wire_x">())>,
                     const rfl::Rename<"wire_x", Tracked>*>);
  EXPECT_EQ(rov_ren.get<"wire_x">(), &renamed.x);

  const auto ro_ren = rfl::readonly(&renamed);
  EXPECT_EQ(ro_ren.get<"wire_x">().value().val, "wire-intact");
  EXPECT_EQ(ro_ren.get<"keep">(), 12);
  EXPECT_FALSE(renamed.x.value().moved_from);

  const auto as_ren = rfl::as<StructWithRename>(crp);
  EXPECT_EQ(as_ren.x.value().val, "wire-intact");
  EXPECT_EQ(as_ren.keep, 12);
  EXPECT_FALSE(renamed.x.value().moved_from);

  StructWithRename ren_base{.x = Tracked{"old"}, .keep = 1};
  const auto rep_ren = rfl::replace(ren_base, crp);
  EXPECT_EQ(rep_ren.x.value().val, "wire-intact");
  EXPECT_EQ(rep_ren.keep, 12);
  EXPECT_FALSE(renamed.x.value().moved_from);
}

// ============================================================================
// 4. Value Field & Value NamedTuple paths (lvalue copy vs rvalue move)
// ============================================================================

TEST(simp225, value_field_and_named_tuple_paths_preserved) {
  // Value Field: lvalue copies, rvalue moves.
  rfl::Field<"x", Tracked> f_lval{Tracked{"f-lval"}};
  auto pk_f_lval = rfl::pick<"x">(f_lval);
  EXPECT_EQ(pk_f_lval.get<"x">().val, "f-lval");
  EXPECT_FALSE(f_lval.value().moved_from);

  rfl::Field<"x", Tracked> f_rval{Tracked{"f-rval"}};
  auto pk_f_rval = rfl::pick<"x">(std::move(f_rval));
  EXPECT_EQ(pk_f_rval.get<"x">().val, "f-rval");
  EXPECT_TRUE(f_rval.value().moved_from);

  rfl::Field<"x", int> f2{5};
  auto ext_f = rfl::extend(f2, rfl::make_field<"y">(6));
  EXPECT_EQ(ext_f.get<"x">(), 5);
  EXPECT_EQ(ext_f.get<"y">(), 6);

  // Value NamedTuple: lvalue copies, rvalue moves.
  SampleNT nt_lval{Tracked{"nt-lval"}, 1};
  auto pk_nt_lval = rfl::pick<"a">(nt_lval);
  EXPECT_EQ(pk_nt_lval.get<"a">().val, "nt-lval");
  EXPECT_FALSE(nt_lval.get<"a">().moved_from);

  SampleNT nt_rval{Tracked{"nt-rval"}, 2};
  auto pk_nt_rval = rfl::pick<"a">(std::move(nt_rval));
  EXPECT_EQ(pk_nt_rval.get<"a">().val, "nt-rval");
  EXPECT_TRUE(nt_rval.get<"a">().moved_from);
}

}  // namespace test_simp225_dto_pointer
