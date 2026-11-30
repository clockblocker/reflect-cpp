#include <gtest/gtest.h>

#include <memory>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <type_traits>
#include <utility>

namespace adl_poison {

struct Poisoned {
  int value = 0;
};

template <std::size_t, class T>
void get_ref(T&) = delete;

template <std::size_t, class T>
void get_ref(const T&) = delete;

template <std::size_t, std::size_t, bool, class T>
void extract_concat_element(T&) = delete;

template <bool, class T, class S1, class S2>
void concat_impl(T&, S1, S2) = delete;

}  // namespace adl_poison

namespace test_tuple_cat {

struct CountedMoveOnly {
  static inline int moves = 0;
  int value = 0;

  explicit CountedMoveOnly(int _v) : value(_v) {}
  CountedMoveOnly(const CountedMoveOnly&) = delete;
  CountedMoveOnly& operator=(const CountedMoveOnly&) = delete;
  CountedMoveOnly(CountedMoveOnly&& _other) noexcept : value(_other.value) {
    ++moves;
  }
  CountedMoveOnly& operator=(CountedMoveOnly&& _other) noexcept {
    value = _other.value;
    ++moves;
    return *this;
  }
};

struct CountedCopyable {
  static inline int copies = 0;
  static inline int moves = 0;
  int value = 0;

  explicit CountedCopyable(int _v) : value(_v) {}
  CountedCopyable(const CountedCopyable& _other) : value(_other.value) {
    ++copies;
  }
  CountedCopyable& operator=(const CountedCopyable& _other) {
    value = _other.value;
    ++copies;
    return *this;
  }
  CountedCopyable(CountedCopyable&& _other) noexcept : value(_other.value) {
    ++moves;
  }
  CountedCopyable& operator=(CountedCopyable&& _other) noexcept {
    value = _other.value;
    ++moves;
    return *this;
  }
};

TEST(TupleCat, zero_and_empty_tuples) {
  const auto empty0 = rfl::tuple_cat();
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(empty0)>,
                               rfl::Tuple<>>);

  const auto empty1 = rfl::tuple_cat(rfl::Tuple<>());
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(empty1)>,
                               rfl::Tuple<>>);

  const auto empty2 =
      rfl::tuple_cat(rfl::Tuple<>(), rfl::Tuple<>(), rfl::Tuple<>());
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(empty2)>,
                               rfl::Tuple<>>);

  SUCCEED();
}

TEST(TupleCat, const_and_lvalue_tuples_copy_once) {
  const auto t1 = rfl::Tuple<CountedCopyable, int>(CountedCopyable(10), 20);
  const auto t2 = rfl::Tuple<CountedCopyable, std::string>(CountedCopyable(30),
                                                           std::string("ok"));

  CountedCopyable::copies = 0;
  CountedCopyable::moves = 0;

  const auto res = rfl::tuple_cat(t1, t2);
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(res)>,
                               rfl::Tuple<CountedCopyable, int, CountedCopyable,
                                          std::string>>);

  EXPECT_EQ(CountedCopyable::copies, 2);
  EXPECT_EQ(CountedCopyable::moves, 0);
  EXPECT_EQ(rfl::get<0>(res).value, 10);
  EXPECT_EQ(rfl::get<1>(res), 20);
  EXPECT_EQ(rfl::get<2>(res).value, 30);
  EXPECT_EQ(rfl::get<3>(res), "ok");

  auto m1 = rfl::Tuple<CountedCopyable>(CountedCopyable(1));
  auto m2 = rfl::Tuple<CountedCopyable>(CountedCopyable(2));
  CountedCopyable::copies = 0;
  CountedCopyable::moves = 0;
  const auto res_mut = rfl::tuple_cat(m1, m2);
  EXPECT_EQ(CountedCopyable::copies, 2);
  EXPECT_EQ(CountedCopyable::moves, 0);
  EXPECT_EQ(rfl::get<0>(res_mut).value, 1);
  EXPECT_EQ(rfl::get<1>(res_mut).value, 2);
}

TEST(TupleCat, single_tuple_lvalue_and_rvalue) {
  const auto t_const = rfl::Tuple<int, std::string>(42, "hello");
  const auto c_copy = rfl::tuple_cat(t_const);
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(c_copy)>,
                               rfl::Tuple<int, std::string>>);
  EXPECT_EQ(rfl::get<0>(c_copy), 42);
  EXPECT_EQ(rfl::get<1>(c_copy), "hello");

  auto t_move = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(7));
  CountedMoveOnly::moves = 0;
  const auto c_move = rfl::tuple_cat(std::move(t_move));
  EXPECT_EQ(CountedMoveOnly::moves, 1);
  EXPECT_EQ(rfl::get<0>(c_move).value, 7);
}

TEST(TupleCat, mixed_lvalue_rvalue_and_empty_tuples) {
  const auto lval = rfl::Tuple<int, std::string>(3, "mix");
  auto rval = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(99));

  CountedMoveOnly::moves = 0;
  const auto res =
      rfl::tuple_cat(rfl::Tuple<>(), lval, rfl::Tuple<>(), std::move(rval),
                     rfl::Tuple<>());
  static_assert(std::is_same_v<std::remove_cvref_t<decltype(res)>,
                               rfl::Tuple<int, std::string, CountedMoveOnly>>);

  EXPECT_EQ(CountedMoveOnly::moves, 1);
  EXPECT_EQ(rfl::get<0>(res), 3);
  EXPECT_EQ(rfl::get<1>(res), "mix");
  EXPECT_EQ(rfl::get<2>(res).value, 99);
}

TEST(TupleCat, exactly_one_move_per_element_across_many_tuples) {
  auto t0 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(0));
  auto t1 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(1));
  auto t2 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(2));
  auto t3 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(3));
  auto t4 = rfl::Tuple<CountedMoveOnly, CountedMoveOnly>(CountedMoveOnly(4),
                                                         CountedMoveOnly(5));
  auto t5 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(6));
  auto t6 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(7));
  auto t7 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(8));
  auto t8 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(9));
  auto t9 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(10));
  auto t10 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(11));
  auto t11 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(12));
  auto t12 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(13));
  auto t13 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(14));
  auto t14 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(15));
  auto t15 = rfl::Tuple<CountedMoveOnly, CountedMoveOnly>(CountedMoveOnly(16),
                                                          CountedMoveOnly(17));
  auto t16 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(18));
  auto t17 = rfl::Tuple<CountedMoveOnly>(CountedMoveOnly(19));

  CountedMoveOnly::moves = 0;
  const auto combined = rfl::tuple_cat(
      rfl::Tuple<>(), std::move(t0), std::move(t1), std::move(t2),
      std::move(t3), std::move(t4), rfl::Tuple<>(), std::move(t5),
      std::move(t6), std::move(t7), std::move(t8), std::move(t9),
      std::move(t10), std::move(t11), std::move(t12), std::move(t13),
      std::move(t14), std::move(t15), std::move(t16), std::move(t17),
      rfl::Tuple<>());

  static_assert(rfl::tuple_size_v<decltype(combined)> == 20);
  EXPECT_EQ(CountedMoveOnly::moves, 20);
  EXPECT_EQ(rfl::get<0>(combined).value, 0);
  EXPECT_EQ(rfl::get<5>(combined).value, 5);
  EXPECT_EQ(rfl::get<17>(combined).value, 17);
  EXPECT_EQ(rfl::get<19>(combined).value, 19);
}

TEST(TupleCat, adl_poisoned_get_ref_does_not_hijack) {
  const auto lval = rfl::Tuple<adl_poison::Poisoned>(adl_poison::Poisoned{11});
  auto rval =
      rfl::Tuple<adl_poison::Poisoned, int>(adl_poison::Poisoned{22}, 33);

  const auto mixed = rfl::tuple_cat(lval, std::move(rval));
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(mixed)>,
                     rfl::Tuple<adl_poison::Poisoned, adl_poison::Poisoned,
                                int>>);
  EXPECT_EQ(rfl::get<0>(mixed).value, 11);
  EXPECT_EQ(rfl::get<1>(mixed).value, 22);
  EXPECT_EQ(rfl::get<2>(mixed), 33);

  const auto both_const = rfl::tuple_cat(lval, lval);
  EXPECT_EQ(rfl::get<0>(both_const).value, 11);
  EXPECT_EQ(rfl::get<1>(both_const).value, 11);
}

struct EmptyStruct {};

struct SingleFieldStruct {
  int only = 0;
};

struct MoveOnlyStruct {
  std::unique_ptr<int> ptr;
  rfl::Box<std::string> label;
};

TEST(MoveFromTuple, empty_single_and_move_only_structs) {
  const auto empty_json = rfl::json::write(EmptyStruct{});
  const auto empty_res = rfl::json::read<EmptyStruct>(empty_json);
  ASSERT_TRUE(empty_res.has_value()) << empty_res.error().what();

  const auto single_res = rfl::json::read<SingleFieldStruct>(R"({"only":123})");
  ASSERT_TRUE(single_res.has_value()) << single_res.error().what();
  EXPECT_EQ(single_res.value().only, 123);

  auto mo = MoveOnlyStruct{.ptr = std::make_unique<int>(77),
                           .label = rfl::make_box<std::string>("move-only")};
  auto nt = rfl::to_named_tuple(std::move(mo));
  auto rebuilt = rfl::from_named_tuple<MoveOnlyStruct>(std::move(nt));
  ASSERT_NE(rebuilt.ptr, nullptr);
  EXPECT_EQ(*rebuilt.ptr, 77);
  EXPECT_EQ(*rebuilt.label, "move-only");

  const auto mo_json = rfl::json::write(rebuilt);
  const auto mo_res = rfl::json::read<MoveOnlyStruct>(mo_json);
  ASSERT_TRUE(mo_res.has_value()) << mo_res.error().what();
  ASSERT_NE(mo_res.value().ptr, nullptr);
  EXPECT_EQ(*mo_res.value().ptr, 77);
  EXPECT_EQ(*mo_res.value().label, "move-only");
}

struct InnerLeaf {
  int leaf_a;
  std::string leaf_b;
};

struct MidFlat {
  int mid_before;
  rfl::Flatten<InnerLeaf> leaf;
  double mid_after;
};

struct OuterNestedFlat {
  std::string head;
  rfl::Flatten<MidFlat> mid;
  rfl::Flatten<EmptyStruct> empty_flat;
  int tail;
};

TEST(MoveFromTuple, nested_flatten_and_empty_flatten_roundtrip) {
  auto orig = OuterNestedFlat{
      .head = "start",
      .mid = MidFlat{.mid_before = 1,
                     .leaf = InnerLeaf{.leaf_a = 2, .leaf_b = "deep"},
                     .mid_after = 3.5},
      .empty_flat = EmptyStruct{},
      .tail = 9};

  const auto json_str = rfl::json::write(orig);
  EXPECT_EQ(
      json_str,
      R"({"head":"start","mid_before":1,"leaf_a":2,"leaf_b":"deep","mid_after":3.5,"tail":9})");

  const auto res = rfl::json::read<OuterNestedFlat>(json_str);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res.value().head, "start");
  EXPECT_EQ(res.value().mid.get().mid_before, 1);
  EXPECT_EQ(res.value().mid.get().leaf.get().leaf_a, 2);
  EXPECT_EQ(res.value().mid.get().leaf.get().leaf_b, "deep");
  EXPECT_DOUBLE_EQ(res.value().mid.get().mid_after, 3.5);
  EXPECT_EQ(res.value().tail, 9);

  auto nt = rfl::to_named_tuple(std::move(orig));
  const auto rebuilt = rfl::from_named_tuple<OuterNestedFlat>(std::move(nt));
  EXPECT_EQ(rfl::json::write(rebuilt), json_str);
}

#define RFL_TEST_FIELDS_8(p) \
  int p##0;                  \
  int p##1;                  \
  int p##2;                  \
  int p##3;                  \
  int p##4;                  \
  int p##5;                  \
  int p##6;                  \
  int p##7;

struct Wide64 {
  RFL_TEST_FIELDS_8(a)
  RFL_TEST_FIELDS_8(b)
  RFL_TEST_FIELDS_8(c)
  RFL_TEST_FIELDS_8(d)
  RFL_TEST_FIELDS_8(e)
  RFL_TEST_FIELDS_8(f)
  RFL_TEST_FIELDS_8(g)
  RFL_TEST_FIELDS_8(h)
};

struct FlatPair {
  int fp0;
  int fp1;
};

struct WideFlatten64 {
  rfl::Flatten<FlatPair> pair;
  RFL_TEST_FIELDS_8(a)
  RFL_TEST_FIELDS_8(b)
  RFL_TEST_FIELDS_8(c)
  RFL_TEST_FIELDS_8(d)
  RFL_TEST_FIELDS_8(e)
  RFL_TEST_FIELDS_8(f)
  RFL_TEST_FIELDS_8(g)
  int z0;
  int z1;
  int z2;
  int z3;
  int z4;
  int z5;
};

#undef RFL_TEST_FIELDS_8

TEST(MoveFromTuple, wide_64_plain_and_flatten_roundtrip) {
  Wide64 w{};
  w.a0 = 1;
  w.d4 = 44;
  w.h7 = 64;

  const auto w_json = rfl::json::write(w);
  const auto w_res = rfl::json::read<Wide64>(w_json);
  ASSERT_TRUE(w_res.has_value()) << w_res.error().what();
  EXPECT_EQ(w_res.value().a0, 1);
  EXPECT_EQ(w_res.value().d4, 44);
  EXPECT_EQ(w_res.value().h7, 64);

  auto wf = WideFlatten64{};
  wf.pair.get().fp0 = 100;
  wf.pair.get().fp1 = 200;
  wf.a0 = 10;
  wf.g7 = 77;
  wf.z5 = 999;

  const auto wf_json = rfl::json::write(wf);
  const auto wf_res = rfl::json::read<WideFlatten64>(wf_json);
  ASSERT_TRUE(wf_res.has_value()) << wf_res.error().what();
  EXPECT_EQ(wf_res.value().pair.get().fp0, 100);
  EXPECT_EQ(wf_res.value().pair.get().fp1, 200);
  EXPECT_EQ(wf_res.value().a0, 10);
  EXPECT_EQ(wf_res.value().g7, 77);
  EXPECT_EQ(wf_res.value().z5, 999);

  auto wf_nt = rfl::to_named_tuple(std::move(wf));
  const auto wf_rebuilt =
      rfl::from_named_tuple<WideFlatten64>(std::move(wf_nt));
  EXPECT_EQ(rfl::json::write(wf_rebuilt), wf_json);
}

TEST(ConcatLiterals, edge_cases_and_order) {
  using rfl::internal::concat_literals;

  static_assert(std::is_same_v<decltype(concat_literals()), rfl::Literal<>>);
  static_assert(std::is_same_v<decltype(concat_literals(rfl::Literal<>{})),
                               rfl::Literal<>>);
  static_assert(std::is_same_v<decltype(concat_literals(rfl::Literal<"a">{})),
                               rfl::Literal<"a">>);
  static_assert(
      std::is_same_v<decltype(concat_literals(rfl::Literal<"a", "b">{})),
                     rfl::Literal<"a", "b">>);
  static_assert(
      std::is_same_v<decltype(concat_literals(rfl::Literal<"a">{},
                                              rfl::Literal<"b">{},
                                              rfl::Literal<"c">{})),
                     rfl::Literal<"a", "b", "c">>);
  static_assert(std::is_same_v<decltype(concat_literals(rfl::Literal<>{},
                                                        rfl::Literal<>{},
                                                        rfl::Literal<>{})),
                               rfl::Literal<>>);
  static_assert(
      std::is_same_v<
          decltype(concat_literals(rfl::Literal<>{}, rfl::Literal<"a", "b">{},
                                   rfl::Literal<>{}, rfl::Literal<"c">{},
                                   rfl::Literal<"d", "e", "f">{},
                                   rfl::Literal<>{})),
          rfl::Literal<"a", "b", "c", "d", "e", "f">>);
  static_assert(
      std::is_same_v<decltype(concat_literals(rfl::Literal<"x">{},
                                              rfl::Literal<"x", "y">{})),
                     rfl::Literal<"x", "x", "y">>);

  SUCCEED();
}

}  // namespace test_tuple_cat
