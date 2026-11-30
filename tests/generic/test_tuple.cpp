#include <gtest/gtest.h>

#include <compare>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <rfl.hpp>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace test_tuple_spaceship {

TEST(Tuple, spaceship_single_less) {
  const auto a = rfl::Tuple<int>(1);
  const auto b = rfl::Tuple<int>(2);
  EXPECT_EQ(a <=> b, std::strong_ordering::less);
}

TEST(Tuple, spaceship_single_greater) {
  const auto a = rfl::Tuple<int>(3);
  const auto b = rfl::Tuple<int>(1);
  EXPECT_EQ(a <=> b, std::strong_ordering::greater);
}

TEST(Tuple, spaceship_single_equivalent) {
  const auto a = rfl::Tuple<int>(5);
  const auto b = rfl::Tuple<int>(5);
  EXPECT_EQ(a <=> b, std::strong_ordering::equivalent);
}

TEST(Tuple, spaceship_multi_first_differs) {
  const auto a = rfl::Tuple<int, int, int>(1, 10, 10);
  const auto b = rfl::Tuple<int, int, int>(2, 10, 10);
  EXPECT_EQ(a <=> b, std::strong_ordering::less);
}

TEST(Tuple, spaceship_multi_second_differs) {
  const auto a = rfl::Tuple<int, int, int>(1, 2, 10);
  const auto b = rfl::Tuple<int, int, int>(1, 3, 10);
  EXPECT_EQ(a <=> b, std::strong_ordering::less);
}

TEST(Tuple, spaceship_multi_last_differs) {
  const auto a = rfl::Tuple<int, int, int>(1, 2, 3);
  const auto b = rfl::Tuple<int, int, int>(1, 2, 4);
  EXPECT_EQ(a <=> b, std::strong_ordering::less);
}

TEST(Tuple, spaceship_multi_all_equivalent) {
  const auto a = rfl::Tuple<int, int, int>(1, 2, 3);
  const auto b = rfl::Tuple<int, int, int>(1, 2, 3);
  EXPECT_EQ(a <=> b, std::strong_ordering::equivalent);
}

TEST(Tuple, spaceship_multi_greater_first_decides) {
  const auto a = rfl::Tuple<int, int>(5, 1);
  const auto b = rfl::Tuple<int, int>(3, 9);
  EXPECT_EQ(a <=> b, std::strong_ordering::greater);
}

TEST(Tuple, spaceship_multi_greater_later_element) {
  const auto a = rfl::Tuple<int, int, int>(1, 2, 5);
  const auto b = rfl::Tuple<int, int, int>(1, 2, 3);
  EXPECT_EQ(a <=> b, std::strong_ordering::greater);
}

TEST(Tuple, spaceship_partial_ordering) {
  const auto a = rfl::Tuple<double>(1.0);
  const auto b = rfl::Tuple<double>(2.0);
  EXPECT_EQ(a <=> b, std::partial_ordering::less);
}

TEST(Tuple, spaceship_nan_unordered) {
  const auto a = rfl::Tuple<double>(std::numeric_limits<double>::quiet_NaN());
  const auto b = rfl::Tuple<double>(1.0);
  EXPECT_EQ(a <=> b, std::partial_ordering::unordered);
}

TEST(Tuple, spaceship_lexicographic_order) {
  // First element decides, even if later elements disagree.
  const auto a = rfl::Tuple<int, int>(1, 100);
  const auto b = rfl::Tuple<int, int>(2, 0);
  EXPECT_EQ(a <=> b, std::strong_ordering::less);
}

TEST(Tuple, spaceship_mixed_types) {
  const auto a = rfl::Tuple<int, std::string>(1, "abc");
  const auto b = rfl::Tuple<int, std::string>(1, "abd");
  EXPECT_EQ(a <=> b, std::strong_ordering::less);
}

TEST(Tuple, spaceship_mixed_types_first_decides) {
  const auto a = rfl::Tuple<int, std::string>(2, "aaa");
  const auto b = rfl::Tuple<int, std::string>(1, "zzz");
  EXPECT_EQ(a <=> b, std::strong_ordering::greater);
}

TEST(Tuple, equality_single) {
  const auto a = rfl::Tuple<int>(42);
  const auto b = rfl::Tuple<int>(42);
  EXPECT_TRUE(a == b);
  EXPECT_FALSE(a == rfl::Tuple<int>(43));
}

TEST(Tuple, equality_multi) {
  const auto a = rfl::Tuple<int, std::string>(1, "hello");
  const auto b = rfl::Tuple<int, std::string>(1, "hello");
  const auto c = rfl::Tuple<int, std::string>(1, "world");
  EXPECT_TRUE(a == b);
  EXPECT_FALSE(a == c);
}

TEST(Tuple, cross_type_equality_and_spaceship) {
  const auto a = rfl::Tuple<int, double>(1, 2.5);
  const auto b = rfl::Tuple<long, float>(1L, 2.5f);
  const auto c = rfl::Tuple<long, float>(1L, 3.0f);
  EXPECT_TRUE(a == b);
  EXPECT_FALSE(a == c);
  EXPECT_EQ(a <=> b, std::partial_ordering::equivalent);
  EXPECT_EQ(a <=> c, std::partial_ordering::less);
}

namespace {

struct alignas(32) OverAligned32 {
  int value = 0;
  auto operator<=>(const OverAligned32&) const = default;
};

struct LifetimeCounter {
  inline static int alive = 0;
  inline static int copies = 0;
  inline static int moves = 0;
  inline static int dtors = 0;

  static void reset() {
    alive = 0;
    copies = 0;
    moves = 0;
    dtors = 0;
  }

  int value = 0;
  bool throw_on_copy = false;

  explicit LifetimeCounter(int _v = 0, bool _throw_on_copy = false)
      : value(_v), throw_on_copy(_throw_on_copy) {
    ++alive;
  }

  LifetimeCounter(const LifetimeCounter& _other)
      : value(_other.value), throw_on_copy(_other.throw_on_copy) {
    if (throw_on_copy) {
      throw std::runtime_error("copy failed");
    }
    ++copies;
    ++alive;
  }

  LifetimeCounter(LifetimeCounter&& _other) noexcept
      : value(_other.value), throw_on_copy(_other.throw_on_copy) {
    _other.value = -1;
    ++moves;
    ++alive;
  }

  LifetimeCounter& operator=(const LifetimeCounter&) = delete;
  LifetimeCounter& operator=(LifetimeCounter&&) = delete;

  ~LifetimeCounter() {
    --alive;
    ++dtors;
  }

  bool operator==(const LifetimeCounter& _other) const noexcept {
    return value == _other.value;
  }
};

template <int Tag>
struct IndexedElem {
  int value = Tag;
  auto operator<=>(const IndexedElem&) const = default;
};

}  // namespace

TEST(Tuple, empty_and_single_and_traits) {
  const auto empty = rfl::Tuple<>();
  static_assert(rfl::tuple_size_v<decltype(empty)> == 0);
  static_assert(std::is_trivially_destructible_v<rfl::Tuple<>>);
  EXPECT_EQ(rfl::apply([]() { return 7; }, empty), 7);

  constexpr auto empty_pos = rfl::internal::tuple::calculate_positions<>();
  static_assert(empty_pos.size() == 1);
  static_assert(empty_pos[0] == 0);

  auto single = rfl::Tuple<int>(42);
  static_assert(rfl::tuple_size_v<decltype(single)> == 1);
  static_assert(std::is_same_v<rfl::tuple_element_t<0, decltype(single)>, int>);
  static_assert(std::is_trivially_destructible_v<rfl::Tuple<int, double>>);
  static_assert(std::is_trivially_destructible_v<rfl::Tuple<const int, int*>>);
  static_assert(
      !std::is_trivially_destructible_v<rfl::Tuple<int, std::string>>);

  EXPECT_EQ(rfl::get<0>(single), 42);
  EXPECT_EQ(std::get<0>(single), 42);
  rfl::get<0>(single) = 99;
  EXPECT_EQ(single.get<0>(), 99);
}

TEST(Tuple, mixed_alignments_and_layout) {
  using Mixed = rfl::Tuple<char, OverAligned32, double, bool>;

  constexpr auto pos =
      rfl::internal::tuple::calculate_positions<char, OverAligned32, double,
                                                bool>();
  static_assert(pos.size() == 5);
  static_assert(pos[0] == 0);
  static_assert(pos[1] == 32);
  static_assert(pos[2] == 64);
  static_assert(pos[3] == 72);
  static_assert(pos[4] == 73);

  static_assert(alignof(Mixed) == alignof(OverAligned32));
  static_assert(sizeof(Mixed) >= pos[4]);
  static_assert(sizeof(Mixed) % alignof(OverAligned32) == 0);

  Mixed t('z', OverAligned32{123}, 3.5, true);
  EXPECT_EQ(rfl::get<0>(t), 'z');
  EXPECT_EQ(rfl::get<1>(t).value, 123);
  EXPECT_DOUBLE_EQ(rfl::get<2>(t), 3.5);
  EXPECT_TRUE(rfl::get<3>(t));

  EXPECT_EQ(reinterpret_cast<std::uintptr_t>(&rfl::get<1>(t)) %
                alignof(OverAligned32),
            0u);
  EXPECT_EQ(reinterpret_cast<std::uintptr_t>(&rfl::get<2>(t)) % alignof(double),
            0u);
}

TEST(Tuple, copy_move_assign_and_move_only) {
  auto moved_only =
      rfl::Tuple<std::unique_ptr<int>, std::string>(std::make_unique<int>(7),
                                                    "abc");
  EXPECT_EQ(*rfl::get<0>(moved_only), 7);
  EXPECT_EQ(rfl::get<1>(moved_only), "abc");

  auto moved_ctor = std::move(moved_only);
  EXPECT_EQ(rfl::get<0>(moved_only), nullptr);
  ASSERT_NE(rfl::get<0>(moved_ctor), nullptr);
  EXPECT_EQ(*rfl::get<0>(moved_ctor), 7);
  EXPECT_EQ(rfl::get<1>(moved_ctor), "abc");

  rfl::Tuple<std::unique_ptr<int>, std::string> moved_assign(
      std::make_unique<int>(1), "old");
  moved_assign = std::move(moved_ctor);
  ASSERT_NE(rfl::get<0>(moved_assign), nullptr);
  EXPECT_EQ(*rfl::get<0>(moved_assign), 7);
  EXPECT_EQ(rfl::get<1>(moved_assign), "abc");

  auto& self_move_ref = moved_assign;
  moved_assign = std::move(self_move_ref);
  ASSERT_NE(rfl::get<0>(moved_assign), nullptr);
  EXPECT_EQ(*rfl::get<0>(moved_assign), 7);

  auto made = rfl::make_tuple(10, std::string("hi"), 2.5);
  const auto sum = rfl::apply(
      [](int _a, const std::string& _b, double _c) {
        return static_cast<double>(_a) + static_cast<double>(_b.size()) + _c;
      },
      made);
  EXPECT_DOUBLE_EQ(sum, 14.5);

  const auto catted =
      rfl::tuple_cat(rfl::Tuple<int>(1), rfl::Tuple<std::string>("two"));
  EXPECT_EQ(rfl::get<0>(catted), 1);
  EXPECT_EQ(rfl::get<1>(catted), "two");

  struct Pair {
    int first;
    std::string second;
  };
  const auto pair = rfl::make_from_tuple<Pair>(catted);
  EXPECT_EQ(pair.first, 1);
  EXPECT_EQ(pair.second, "two");

  const rfl::Tuple<const int, const std::string> const_elems(5, "const");
  EXPECT_EQ(rfl::get<0>(const_elems), 5);
  EXPECT_EQ(rfl::get<1>(const_elems), "const");
}

TEST(Tuple, lifetime_counts_and_exception_rollback) {
  LifetimeCounter::reset();
  {
    rfl::Tuple<LifetimeCounter, int, LifetimeCounter> t1(
        LifetimeCounter(10), 20, LifetimeCounter(30));
    EXPECT_EQ(LifetimeCounter::alive, 2);
    EXPECT_EQ(LifetimeCounter::copies, 0);
    EXPECT_EQ(LifetimeCounter::moves, 2);

    auto t2 = t1;
    EXPECT_EQ(LifetimeCounter::alive, 4);
    EXPECT_EQ(LifetimeCounter::copies, 2);
    EXPECT_EQ(rfl::get<0>(t2).value, 10);
    EXPECT_EQ(rfl::get<1>(t2), 20);
    EXPECT_EQ(rfl::get<2>(t2).value, 30);

    auto t3 = std::move(t2);
    EXPECT_EQ(LifetimeCounter::alive, 6);
    EXPECT_EQ(LifetimeCounter::moves, 4);
    EXPECT_EQ(rfl::get<0>(t3).value, 10);
    EXPECT_EQ(rfl::get<2>(t3).value, 30);

    rfl::Tuple<LifetimeCounter, int, LifetimeCounter> t4(
        LifetimeCounter(1), 2, LifetimeCounter(3));
    EXPECT_EQ(LifetimeCounter::moves, 6);

    t4 = t1;
    EXPECT_EQ(LifetimeCounter::copies, 4);
    EXPECT_EQ(LifetimeCounter::moves, 8);
    EXPECT_EQ(rfl::get<0>(t4).value, 10);
    EXPECT_EQ(rfl::get<2>(t4).value, 30);

    auto& self_copy_ref = t4;
    t4 = self_copy_ref;
    EXPECT_EQ(LifetimeCounter::copies, 4);
    EXPECT_EQ(LifetimeCounter::moves, 8);
    EXPECT_EQ(rfl::get<0>(t4).value, 10);
    EXPECT_EQ(rfl::get<2>(t4).value, 30);

    t4 = std::move(t3);
    EXPECT_EQ(LifetimeCounter::moves, 10);
    EXPECT_EQ(rfl::get<0>(t4).value, 10);
    EXPECT_EQ(rfl::get<2>(t4).value, 30);
  }
  EXPECT_EQ(LifetimeCounter::alive, 0);
  EXPECT_GT(LifetimeCounter::dtors, 0);

  // Exception during mid-tuple copy must destroy already-constructed elements.
  LifetimeCounter::reset();
  {
    rfl::Tuple<LifetimeCounter, LifetimeCounter, LifetimeCounter> src(
        LifetimeCounter(1, false), LifetimeCounter(2, true),
        LifetimeCounter(3, false));
    EXPECT_EQ(LifetimeCounter::alive, 3);

    EXPECT_THROW(
        {
          const auto copy = src;
          (void)copy;
        },
        std::runtime_error);
    EXPECT_EQ(LifetimeCounter::alive, 3);

    rfl::Tuple<LifetimeCounter, LifetimeCounter, LifetimeCounter> dst(
        LifetimeCounter(7, false), LifetimeCounter(8, false),
        LifetimeCounter(9, false));
    EXPECT_EQ(LifetimeCounter::alive, 6);

    EXPECT_THROW({ dst = src; }, std::runtime_error);
    EXPECT_EQ(LifetimeCounter::alive, 6);
    EXPECT_EQ(rfl::get<0>(dst).value, 7);
    EXPECT_EQ(rfl::get<1>(dst).value, 8);
    EXPECT_EQ(rfl::get<2>(dst).value, 9);
  }
  EXPECT_EQ(LifetimeCounter::alive, 0);
}

TEST(Tuple, wide_64_elements) {
  using WideTuple = rfl::Tuple<
      IndexedElem<0>, IndexedElem<1>, IndexedElem<2>, IndexedElem<3>,
      IndexedElem<4>, IndexedElem<5>, IndexedElem<6>, IndexedElem<7>,
      IndexedElem<8>, IndexedElem<9>, IndexedElem<10>, IndexedElem<11>,
      IndexedElem<12>, IndexedElem<13>, IndexedElem<14>, IndexedElem<15>,
      IndexedElem<16>, IndexedElem<17>, IndexedElem<18>, IndexedElem<19>,
      IndexedElem<20>, IndexedElem<21>, IndexedElem<22>, IndexedElem<23>,
      IndexedElem<24>, IndexedElem<25>, IndexedElem<26>, IndexedElem<27>,
      IndexedElem<28>, IndexedElem<29>, IndexedElem<30>, IndexedElem<31>,
      IndexedElem<32>, IndexedElem<33>, IndexedElem<34>, IndexedElem<35>,
      IndexedElem<36>, IndexedElem<37>, IndexedElem<38>, IndexedElem<39>,
      IndexedElem<40>, IndexedElem<41>, IndexedElem<42>, IndexedElem<43>,
      IndexedElem<44>, IndexedElem<45>, IndexedElem<46>, IndexedElem<47>,
      IndexedElem<48>, IndexedElem<49>, IndexedElem<50>, IndexedElem<51>,
      IndexedElem<52>, IndexedElem<53>, IndexedElem<54>, IndexedElem<55>,
      IndexedElem<56>, IndexedElem<57>, IndexedElem<58>, IndexedElem<59>,
      IndexedElem<60>, IndexedElem<61>, IndexedElem<62>, IndexedElem<63>>;

  static_assert(rfl::tuple_size_v<WideTuple> == 64);
  static_assert(std::is_trivially_destructible_v<WideTuple>);

  WideTuple a;
  WideTuple b(a);
  EXPECT_TRUE(a == b);
  EXPECT_EQ(a <=> b, std::strong_ordering::equivalent);
  EXPECT_EQ(rfl::get<0>(b).value, 0);
  EXPECT_EQ(rfl::get<31>(b).value, 31);
  EXPECT_EQ(rfl::get<63>(b).value, 63);

  rfl::get<63>(b).value = 100;
  EXPECT_FALSE(a == b);
  EXPECT_EQ(a <=> b, std::strong_ordering::less);
  EXPECT_EQ(b <=> a, std::strong_ordering::greater);

  WideTuple c;
  c = b;
  EXPECT_TRUE(c == b);
  WideTuple d(std::move(c));
  EXPECT_EQ(rfl::get<63>(d).value, 100);
}

}  // namespace test_tuple_spaceship
