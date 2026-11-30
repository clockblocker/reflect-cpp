#include <gtest/gtest.h>

#include <memory>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <type_traits>
#include <utility>

namespace test_named_tuple_operations {

struct Tracked {
  inline static int copies = 0;
  inline static int moves = 0;

  int value = 0;

  Tracked() = default;
  explicit Tracked(int _v) : value(_v) {}
  Tracked(const Tracked& _other) : value(_other.value) { ++copies; }
  Tracked(Tracked&& _other) noexcept : value(_other.value) {
    _other.value = -1;
    ++moves;
  }
  Tracked& operator=(const Tracked& _other) {
    value = _other.value;
    ++copies;
    return *this;
  }
  Tracked& operator=(Tracked&& _other) noexcept {
    value = _other.value;
    _other.value = -1;
    ++moves;
    return *this;
  }

  static void reset() {
    copies = 0;
    moves = 0;
  }
};

struct Person {
  std::string name;
  int age;
};

TEST(json, test_named_tuple_operator_star_copy_move_counts) {
  auto nt1 = rfl::NamedTuple<rfl::Field<"a", Tracked>, rfl::Field<"b", Tracked>>(
      Tracked(1), Tracked(2));
  auto nt2 = rfl::NamedTuple<rfl::Field<"c", Tracked>, rfl::Field<"d", Tracked>>(
      Tracked(3), Tracked(4));

  // Lvalue * Lvalue: 1 copy per element, 0 moves.
  Tracked::reset();
  const auto copied_mul = nt1 * nt2;
  EXPECT_EQ(Tracked::copies, 4);
  EXPECT_EQ(Tracked::moves, 0);
  EXPECT_EQ(copied_mul.get<"a">().value, 1);
  EXPECT_EQ(copied_mul.get<"b">().value, 2);
  EXPECT_EQ(copied_mul.get<"c">().value, 3);
  EXPECT_EQ(copied_mul.get<"d">().value, 4);

  // Rvalue NamedTuple * Rvalue NamedTuple: 0 copies, 1 move per element.
  Tracked::reset();
  const auto moved_mul = std::move(nt1) * std::move(nt2);
  EXPECT_EQ(Tracked::copies, 0);
  EXPECT_EQ(Tracked::moves, 4);
  EXPECT_EQ(moved_mul.get<"a">().value, 1);
  EXPECT_EQ(moved_mul.get<"d">().value, 4);

  // NamedTuple * Field (lvalue and rvalue).
  auto nt3 = rfl::NamedTuple<rfl::Field<"a", Tracked>, rfl::Field<"b", Tracked>>(
      Tracked(10), Tracked(20));
  auto f_tail = rfl::Field<"c", Tracked>(Tracked(30));

  Tracked::reset();
  const auto copied_nt_f = nt3 * f_tail;
  EXPECT_EQ(Tracked::copies, 3);
  EXPECT_EQ(Tracked::moves, 0);
  EXPECT_EQ(copied_nt_f.get<"c">().value, 30);

  Tracked::reset();
  const auto moved_nt_f = std::move(nt3) * std::move(f_tail);
  EXPECT_EQ(Tracked::copies, 0);
  EXPECT_EQ(Tracked::moves, 3);
  EXPECT_EQ(moved_nt_f.get<"a">().value, 10);
  EXPECT_EQ(moved_nt_f.get<"b">().value, 20);
  EXPECT_EQ(moved_nt_f.get<"c">().value, 30);

  // Field * NamedTuple (lvalue and rvalue).
  auto f_head = rfl::Field<"head", Tracked>(Tracked(7));
  auto nt4 = rfl::NamedTuple<rfl::Field<"x", Tracked>, rfl::Field<"y", Tracked>>(
      Tracked(8), Tracked(9));

  Tracked::reset();
  const auto copied_f_nt = f_head * nt4;
  EXPECT_EQ(Tracked::copies, 3);
  EXPECT_EQ(Tracked::moves, 0);
  EXPECT_EQ(copied_f_nt.get<"head">().value, 7);
  EXPECT_EQ(copied_f_nt.get<"y">().value, 9);

  Tracked::reset();
  const auto moved_f_nt = std::move(f_head) * std::move(nt4);
  EXPECT_EQ(Tracked::copies, 0);
  EXPECT_EQ(Tracked::moves, 3);
  EXPECT_EQ(moved_f_nt.get<"head">().value, 7);
  EXPECT_EQ(moved_f_nt.get<"x">().value, 8);
  EXPECT_EQ(moved_f_nt.get<"y">().value, 9);

  // Move-only std::unique_ptr through all rvalue operator* overloads.
  auto u1 = rfl::NamedTuple<rfl::Field<"p1", std::unique_ptr<int>>>(
      std::make_unique<int>(11));
  auto u2 = rfl::NamedTuple<rfl::Field<"p2", std::unique_ptr<int>>>(
      std::make_unique<int>(22));
  auto u_both = std::move(u1) * std::move(u2);
  auto u_with_tail =
      std::move(u_both) * rfl::Field<"p3", std::unique_ptr<int>>(
                              std::make_unique<int>(33));
  auto u_with_head =
      rfl::Field<"p0", std::unique_ptr<int>>(std::make_unique<int>(0)) *
      std::move(u_with_tail);
  ASSERT_NE(u_with_head.get<"p0">(), nullptr);
  ASSERT_NE(u_with_head.get<"p1">(), nullptr);
  ASSERT_NE(u_with_head.get<"p2">(), nullptr);
  ASSERT_NE(u_with_head.get<"p3">(), nullptr);
  EXPECT_EQ(*u_with_head.get<"p0">(), 0);
  EXPECT_EQ(*u_with_head.get<"p1">(), 11);
  EXPECT_EQ(*u_with_head.get<"p2">(), 22);
  EXPECT_EQ(*u_with_head.get<"p3">(), 33);
}

TEST(json, test_named_tuple_add_copy_move_counts_and_mix) {
  auto nt1 = rfl::NamedTuple<rfl::Field<"a", Tracked>, rfl::Field<"b", Tracked>>(
      Tracked(1), Tracked(2));
  auto f1 = rfl::Field<"c", Tracked>(Tracked(3));
  auto nt2 = rfl::NamedTuple<rfl::Field<"d", Tracked>, rfl::Field<"e", Tracked>>(
      Tracked(4), Tracked(5));
  auto tup = rfl::make_tuple(rfl::Field<"f", Tracked>(Tracked(6)),
                             rfl::Field<"g", Tracked>(Tracked(7)));
  rfl::NamedTuple<> empty_nt;

  // Lvalue add with mixed Field, NamedTuple, Tuple, and empty NamedTuple.
  Tracked::reset();
  const auto copied = nt1.add(f1, nt2, empty_nt, tup);
  EXPECT_EQ(Tracked::copies, 7);
  EXPECT_EQ(Tracked::moves, 0);
  EXPECT_EQ(copied.get<"a">().value, 1);
  EXPECT_EQ(copied.get<"c">().value, 3);
  EXPECT_EQ(copied.get<"e">().value, 5);
  EXPECT_EQ(copied.get<"g">().value, 7);

  // Rvalue add with mixed sources: 0 copies, 1 move per element.
  Tracked::reset();
  const auto moved = std::move(nt1).add(std::move(f1), std::move(nt2),
                                        rfl::NamedTuple<>(), std::move(tup));
  EXPECT_EQ(Tracked::copies, 0);
  EXPECT_EQ(Tracked::moves, 7);
  EXPECT_EQ(moved.get<"a">().value, 1);
  EXPECT_EQ(moved.get<"c">().value, 3);
  EXPECT_EQ(moved.get<"e">().value, 5);
  EXPECT_EQ(moved.get<"g">().value, 7);

  // Empty NamedTuple<>::add (lvalue and rvalue).
  auto ef1 = rfl::Field<"x", Tracked>(Tracked(41));
  auto ef2 = rfl::Field<"y", Tracked>(Tracked(42));
  Tracked::reset();
  const auto from_empty_copy = empty_nt.add(ef1, ef2);
  EXPECT_EQ(Tracked::copies, 2);
  EXPECT_EQ(Tracked::moves, 0);
  EXPECT_EQ(from_empty_copy.get<"x">().value, 41);
  EXPECT_EQ(from_empty_copy.get<"y">().value, 42);

  Tracked::reset();
  const auto from_empty_move =
      rfl::NamedTuple<>().add(std::move(ef1), std::move(ef2));
  EXPECT_EQ(Tracked::copies, 0);
  EXPECT_EQ(Tracked::moves, 2);
  EXPECT_EQ(from_empty_move.get<"x">().value, 41);
  EXPECT_EQ(from_empty_move.get<"y">().value, 42);

  // Mixed move-only + copyable lvalue.
  auto u_nt = rfl::NamedTuple<rfl::Field<"u", std::unique_ptr<int>>>(
      std::make_unique<int>(99));
  const auto lval_int = rfl::Field<"k", int>(7);
  auto combined1 = std::move(u_nt).add(lval_int);
  EXPECT_EQ(*combined1.get<"u">(), 99);
  EXPECT_EQ(combined1.get<"k">(), 7);

  const auto copy_nt = rfl::NamedTuple<rfl::Field<"k", int>>(5);
  auto combined2 = copy_nt.add(
      rfl::Field<"u", std::unique_ptr<int>>(std::make_unique<int>(55)));
  EXPECT_EQ(combined2.get<"k">(), 5);
  EXPECT_EQ(*combined2.get<"u">(), 55);

  // Adding move-only field to a NamedTuple with a const-typed field.
  auto const_nt = rfl::NamedTuple<rfl::Field<"c", const int>>(13);
  auto combined3 = std::move(const_nt).add(
      rfl::Field<"u", std::unique_ptr<int>>(std::make_unique<int>(14)));
  EXPECT_EQ(combined3.get<"c">(), 13);
  EXPECT_EQ(*combined3.get<"u">(), 14);
}

TEST(json, test_named_tuple_replace_copy_move_counts_and_semantics) {
  auto nt = rfl::NamedTuple<rfl::Field<"a", Tracked>, rfl::Field<"b", Tracked>,
                            rfl::Field<"c", Tracked>, rfl::Field<"d", Tracked>>(
      Tracked(1), Tracked(2), Tracked(3), Tracked(4));
  auto r_b = rfl::Field<"b", Tracked>(Tracked(20));
  auto r_d = rfl::Field<"d", Tracked>(Tracked(40));

  // Lvalue multi-field replace: 1 copy per element, 0 moves.
  Tracked::reset();
  const auto replaced_copy = nt.replace(r_b, r_d);
  EXPECT_EQ(Tracked::copies, 4);
  EXPECT_EQ(Tracked::moves, 0);
  EXPECT_EQ(replaced_copy.get<"a">().value, 1);
  EXPECT_EQ(replaced_copy.get<"b">().value, 20);
  EXPECT_EQ(replaced_copy.get<"c">().value, 3);
  EXPECT_EQ(replaced_copy.get<"d">().value, 40);

  // Rvalue multi-field replace: 0 copies, 1 move per output element.
  Tracked::reset();
  const auto replaced_move =
      std::move(nt).replace(std::move(r_b), std::move(r_d));
  EXPECT_EQ(Tracked::copies, 0);
  EXPECT_EQ(Tracked::moves, 4);
  EXPECT_EQ(replaced_move.get<"a">().value, 1);
  EXPECT_EQ(replaced_move.get<"b">().value, 20);
  EXPECT_EQ(replaced_move.get<"c">().value, 3);
  EXPECT_EQ(replaced_move.get<"d">().value, 40);

  // Duplicate replacement in a single call: last replacement wins.
  auto nt_dup =
      rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", int>>(1, 2);
  const auto dup_res =
      nt_dup.replace(rfl::Field<"a", int>(10), rfl::Field<"b", int>(20),
                     rfl::Field<"a", int>(99));
  EXPECT_EQ(dup_res.get<"a">(), 99);
  EXPECT_EQ(dup_res.get<"b">(), 20);

  // Replace with NamedTuple, rfl::Tuple, and empty NamedTuple<>.
  auto nt_mix = rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", float>,
                                rfl::Field<"c", std::string>>(1, 2.0f, "init");
  const auto mix_res = nt_mix.replace(
      rfl::NamedTuple<>(), rfl::NamedTuple<rfl::Field<"b", double>>(3.5),
      rfl::make_tuple(rfl::Field<"c", const char*>("updated")));
  EXPECT_EQ(mix_res.get<"a">(), 1);
  EXPECT_FLOAT_EQ(mix_res.get<"b">(), 3.5f);
  EXPECT_EQ(mix_res.get<"c">(), "updated");

  // Move-only unique_ptr fields through NamedTuple::replace and rfl::replace.
  auto nt_u = rfl::NamedTuple<rfl::Field<"u1", std::unique_ptr<int>>,
                              rfl::Field<"u2", std::unique_ptr<int>>,
                              rfl::Field<"u3", std::unique_ptr<int>>>(
      std::make_unique<int>(1), std::make_unique<int>(2),
      std::make_unique<int>(3));
  auto nt_u2 = rfl::replace(
      std::move(nt_u),
      rfl::Field<"u2", std::unique_ptr<int>>(std::make_unique<int>(200)));
  EXPECT_EQ(*nt_u2.get<"u1">(), 1);
  EXPECT_EQ(*nt_u2.get<"u2">(), 200);
  EXPECT_EQ(*nt_u2.get<"u3">(), 3);

  // Free rfl::replace on NamedTuple preserves single-move zero-copy behavior.
  auto nt_free = rfl::NamedTuple<rfl::Field<"a", Tracked>,
                                 rfl::Field<"b", Tracked>,
                                 rfl::Field<"c", Tracked>>(
      Tracked(1), Tracked(2), Tracked(3));
  auto rf_a = rfl::Field<"a", Tracked>(Tracked(10));
  auto rf_c = rfl::Field<"c", Tracked>(Tracked(30));
  Tracked::reset();
  const auto nt_free_res =
      rfl::replace(std::move(nt_free), std::move(rf_a), std::move(rf_c));
  EXPECT_EQ(Tracked::copies, 0);
  EXPECT_EQ(Tracked::moves, 3);
  EXPECT_EQ(nt_free_res.get<"a">().value, 10);
  EXPECT_EQ(nt_free_res.get<"b">().value, 2);
  EXPECT_EQ(nt_free_res.get<"c">().value, 30);
}

TEST(json, test_named_tuple_replace_default_value) {
  // Lvalue replace with rfl::default_value on std::string (non-static_castable
  // from rfl::Default).
  const auto nt_copy =
      rfl::NamedTuple<rfl::Field<"a", std::string>, rfl::Field<"b", int>>(
          std::string("nonempty"), 42);
  const auto def_field = rfl::make_field<"a">(rfl::default_value);

  const auto lval_res1 = nt_copy.replace(rfl::make_field<"a">(rfl::default_value));
  EXPECT_EQ(lval_res1.get<"a">(), "");
  EXPECT_EQ(lval_res1.get<"b">(), 42);

  const auto lval_res2 = nt_copy.replace(def_field);
  EXPECT_EQ(lval_res2.get<"a">(), "");
  EXPECT_EQ(lval_res2.get<"b">(), 42);

  // Rvalue replace with rfl::default_value alongside move-only sibling.
  auto nt_move1 = rfl::NamedTuple<rfl::Field<"a", std::string>,
                                  rfl::Field<"u", std::unique_ptr<int>>>(
      std::string("hello"), std::make_unique<int>(77));
  auto rval_res1 =
      std::move(nt_move1).replace(rfl::make_field<"a">(rfl::default_value));
  EXPECT_EQ(rval_res1.get<"a">(), "");
  ASSERT_NE(rval_res1.get<"u">(), nullptr);
  EXPECT_EQ(*rval_res1.get<"u">(), 77);

  // Rvalue replace with lvalue default_value field + move-only sibling.
  auto nt_move2 = rfl::NamedTuple<rfl::Field<"a", std::string>,
                                  rfl::Field<"u", std::unique_ptr<int>>>(
      std::string("world"), std::make_unique<int>(88));
  auto rval_res2 = std::move(nt_move2).replace(def_field);
  EXPECT_EQ(rval_res2.get<"a">(), "");
  ASSERT_NE(rval_res2.get<"u">(), nullptr);
  EXPECT_EQ(*rval_res2.get<"u">(), 88);

  // Replacing a move-only field itself with rfl::default_value (rvalue and
  // lvalue receiver + lvalue default field).
  auto nt_move3 = rfl::NamedTuple<rfl::Field<"a", std::string>,
                                  rfl::Field<"u", std::unique_ptr<int>>>(
      std::string("keep"), std::make_unique<int>(99));
  auto rval_res3 =
      std::move(nt_move3).replace(rfl::make_field<"u">(rfl::default_value));
  EXPECT_EQ(rval_res3.get<"a">(), "keep");
  EXPECT_EQ(rval_res3.get<"u">(), nullptr);

  const auto nt_lval_with_u =
      rfl::NamedTuple<rfl::Field<"a", std::string>,
                      rfl::Field<"u", std::unique_ptr<int>>>(
          std::string("still_kept"), std::make_unique<int>(123));
  const auto def_u = rfl::make_field<"u">(rfl::default_value);
  auto lval_u_res = nt_lval_with_u.replace(def_u);
  EXPECT_EQ(lval_u_res.get<"a">(), "still_kept");
  EXPECT_EQ(lval_u_res.get<"u">(), nullptr);

  // Free rfl::replace with rfl::default_value on a plain struct.
  const Person p{.name = "Alice", .age = 30};
  const auto p2 = rfl::replace(p, rfl::make_field<"name">(rfl::default_value));
  EXPECT_EQ(p2.name, "");
  EXPECT_EQ(p2.age, 30);
}

TEST(json, test_named_tuple_const_field_with_move_only_and_tracked_siblings) {
  // Rvalue replace where replacement holds a const-typed field and destination
  // has a move-only std::unique_ptr<int> sibling.
  auto dst_u = rfl::NamedTuple<rfl::Field<"a", int>,
                               rfl::Field<"u", std::unique_ptr<int>>>(
      1, std::make_unique<int>(55));
  auto rep_const_int = rfl::NamedTuple<rfl::Field<"a", const int>>(99);
  auto res_u = std::move(dst_u).replace(std::move(rep_const_int));
  EXPECT_EQ(res_u.get<"a">(), 99);
  ASSERT_NE(res_u.get<"u">(), nullptr);
  EXPECT_EQ(*res_u.get<"u">(), 55);

  // Same scenario with a copyable Tracked sibling: must move, never silently
  // fall back to copying the sibling!
  auto dst_t =
      rfl::NamedTuple<rfl::Field<"a", std::string>, rfl::Field<"t", Tracked>>(
          std::string("old"), Tracked(7));
  auto rep_const_str =
      rfl::NamedTuple<rfl::Field<"a", const std::string>>(std::string("new"));
  Tracked::reset();
  auto res_t = std::move(dst_t).replace(std::move(rep_const_str));
  EXPECT_EQ(Tracked::copies, 0);
  EXPECT_EQ(Tracked::moves, 1);
  EXPECT_EQ(res_t.get<"a">(), "new");
  EXPECT_EQ(res_t.get<"t">().value, 7);

  // Converting-move constructor from NamedTuple with const field + move-only
  // unique_ptr sibling.
  using SrcConstU = rfl::NamedTuple<rfl::Field<"a", const int>,
                                    rfl::Field<"u", std::unique_ptr<int>>>;
  using DstNonConstU =
      rfl::NamedTuple<rfl::Field<"a", int>,
                      rfl::Field<"u", std::unique_ptr<int>>>;
  SrcConstU src_cu(12, std::make_unique<int>(34));
  DstNonConstU dst_cu(std::move(src_cu));
  EXPECT_EQ(dst_cu.get<"a">(), 12);
  ASSERT_NE(dst_cu.get<"u">(), nullptr);
  EXPECT_EQ(*dst_cu.get<"u">(), 34);

  // Converting-move constructor from NamedTuple with const std::string +
  // Tracked sibling: Tracked must be moved, not copied.
  using SrcConstT = rfl::NamedTuple<rfl::Field<"a", const std::string>,
                                    rfl::Field<"t", Tracked>>;
  using DstNonConstT =
      rfl::NamedTuple<rfl::Field<"a", std::string>, rfl::Field<"t", Tracked>>;
  SrcConstT src_ct(std::string("const_src"), Tracked(88));
  Tracked::reset();
  DstNonConstT dst_ct(std::move(src_ct));
  EXPECT_EQ(Tracked::copies, 0);
  EXPECT_EQ(Tracked::moves, 1);
  EXPECT_EQ(dst_ct.get<"a">(), "const_src");
  EXPECT_EQ(dst_ct.get<"t">().value, 88);
}

TEST(json, test_named_tuple_retrieve_fields_copy_move_counts) {
  using FullNT =
      rfl::NamedTuple<rfl::Field<"a", Tracked>, rfl::Field<"b", Tracked>,
                      rfl::Field<"c", Tracked>, rfl::Field<"d", Tracked>>;
  using SubNT =
      rfl::NamedTuple<rfl::Field<"d", Tracked>, rfl::Field<"b", Tracked>>;

  FullNT full(Tracked(1), Tracked(2), Tracked(3), Tracked(4));

  // Lvalue converting constructor: copies ONLY selected fields (2 copies, 0
  // moves).
  Tracked::reset();
  SubNT sub_copy(full);
  EXPECT_EQ(Tracked::copies, 2);
  EXPECT_EQ(Tracked::moves, 0);
  EXPECT_EQ(sub_copy.get<"d">().value, 4);
  EXPECT_EQ(sub_copy.get<"b">().value, 2);

  // Rvalue converting constructor: moves ONLY selected fields (0 copies, 2
  // moves).
  Tracked::reset();
  SubNT sub_move(std::move(full));
  EXPECT_EQ(Tracked::copies, 0);
  EXPECT_EQ(Tracked::moves, 2);
  EXPECT_EQ(sub_move.get<"d">().value, 4);
  EXPECT_EQ(sub_move.get<"b">().value, 2);

  // Copy-converting from a NamedTuple that has an unselected move-only field.
  using MixedNT =
      rfl::NamedTuple<rfl::Field<"k", int>,
                      rfl::Field<"u", std::unique_ptr<int>>,
                      rfl::Field<"s", std::string>>;
  const MixedNT mixed(42, std::make_unique<int>(7), std::string("ok"));
  rfl::NamedTuple<rfl::Field<"s", std::string>, rfl::Field<"k", int>>
      selected_copy(mixed);
  EXPECT_EQ(selected_copy.get<"k">(), 42);
  EXPECT_EQ(selected_copy.get<"s">(), "ok");

  // Converting from a NamedTuple with a Default sentinel field (lvalue &
  // rvalue).
  using DefSrcNT =
      rfl::NamedTuple<rfl::Field<"s", rfl::Default>, rfl::Field<"k", int>>;
  using StrDstNT =
      rfl::NamedTuple<rfl::Field<"s", std::string>, rfl::Field<"k", int>>;
  const DefSrcNT def_src(rfl::default_value, 9);
  StrDstNT from_def_copy(def_src);
  EXPECT_EQ(from_def_copy.get<"s">(), "");
  EXPECT_EQ(from_def_copy.get<"k">(), 9);
  StrDstNT from_def_move(DefSrcNT(rfl::default_value, 10));
  EXPECT_EQ(from_def_move.get<"s">(), "");
  EXPECT_EQ(from_def_move.get<"k">(), 10);
}

TEST(json, test_wide_32_field_named_tuple_add_and_replace) {
  using NT16A = rfl::NamedTuple<
      rfl::Field<"f00", int>, rfl::Field<"f01", int>, rfl::Field<"f02", int>,
      rfl::Field<"f03", int>, rfl::Field<"f04", int>, rfl::Field<"f05", int>,
      rfl::Field<"f06", int>, rfl::Field<"f07", int>, rfl::Field<"f08", int>,
      rfl::Field<"f09", int>, rfl::Field<"f10", int>, rfl::Field<"f11", int>,
      rfl::Field<"f12", int>, rfl::Field<"f13", int>, rfl::Field<"f14", int>,
      rfl::Field<"f15", int>>;
  using NT16B = rfl::NamedTuple<
      rfl::Field<"f16", int>, rfl::Field<"f17", int>, rfl::Field<"f18", int>,
      rfl::Field<"f19", int>, rfl::Field<"f20", int>, rfl::Field<"f21", int>,
      rfl::Field<"f22", int>, rfl::Field<"f23", int>, rfl::Field<"f24", int>,
      rfl::Field<"f25", int>, rfl::Field<"f26", int>, rfl::Field<"f27", int>,
      rfl::Field<"f28", int>, rfl::Field<"f29", int>, rfl::Field<"f30", int>,
      rfl::Field<"f31", int>>;

  NT16A a(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
  NT16B b(16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31);
  auto full32 = std::move(a).add(std::move(b));
  static_assert(full32.size() == 32);
  EXPECT_EQ(full32.get<"f00">(), 0);
  EXPECT_EQ(full32.get<"f15">(), 15);
  EXPECT_EQ(full32.get<"f16">(), 16);
  EXPECT_EQ(full32.get<"f31">(), 31);

  // Multi-source add (> 4 sources exercises the 4-way balanced tree).
  auto multi =
      rfl::NamedTuple<rfl::Field<"k0", int>>(0)
          .add(rfl::NamedTuple<rfl::Field<"k1", int>, rfl::Field<"k2", int>>(1,
                                                                             2),
               rfl::Field<"k3", int>(3),
               rfl::NamedTuple<rfl::Field<"k4", int>>(4),
               rfl::make_tuple(rfl::Field<"k5", int>(5)),
               rfl::NamedTuple<rfl::Field<"k6", int>>(6));
  static_assert(multi.size() == 7);
  EXPECT_EQ(multi.get<"k0">(), 0);
  EXPECT_EQ(multi.get<"k3">(), 3);
  EXPECT_EQ(multi.get<"k6">(), 6);

  // Replace 8 fields at once in the 32-field NamedTuple.
  auto rep32 = std::move(full32).replace(
      rfl::Field<"f00", int>(100), rfl::Field<"f04", int>(104),
      rfl::Field<"f08", int>(108), rfl::Field<"f12", int>(112),
      rfl::Field<"f16", int>(116), rfl::Field<"f20", int>(120),
      rfl::Field<"f24", int>(124), rfl::Field<"f28", int>(128));
  EXPECT_EQ(rep32.get<"f00">(), 100);
  EXPECT_EQ(rep32.get<"f01">(), 1);
  EXPECT_EQ(rep32.get<"f12">(), 112);
  EXPECT_EQ(rep32.get<"f28">(), 128);
  EXPECT_EQ(rep32.get<"f31">(), 31);
}

}  // namespace test_named_tuple_operations
