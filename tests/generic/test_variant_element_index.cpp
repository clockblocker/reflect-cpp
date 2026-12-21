#include <gtest/gtest.h>

#include <string>
#include <type_traits>
#include <utility>

#include <rfl/Variant.hpp>
#include <rfl/internal/element_index.hpp>
#include <rfl/internal/variant/is_alternative_type.hpp>

namespace test_variant_element_index {

struct IncompleteType;

template <int N>
struct Tag {
  int value = N;
  bool operator==(const Tag&) const = default;
};

struct NonDefaultConstructible {
  int x;
  explicit NonDefaultConstructible(int _x) : x(_x) {}
};

// Empty pack
static_assert(rfl::internal::element_index<int>() == -1);
static_assert(!rfl::internal::variant::is_alternative_type_v<int>);
static_assert(!rfl::internal::variant::is_alternative_type<int>());

// Single match & miss
static_assert(rfl::internal::element_index<int, int>() == 0);
static_assert(rfl::internal::element_index<double, int>() == -1);
static_assert(rfl::internal::variant::is_alternative_type_v<int, int>);
static_assert(!rfl::internal::variant::is_alternative_type_v<double, int>);

// First-match semantics on duplicate alternative types
static_assert(rfl::internal::element_index<int, double, int, char, int>() == 1);
static_assert(rfl::internal::element_index<int, int, int, int>() == 0);
static_assert(rfl::internal::element_index<char, double, int, char, char>() ==
              2);
static_assert(
    rfl::internal::variant::is_alternative_type_v<int, double, int, char, int>);

// cv-ref stripping on both T and AlternativeTypes
static_assert(rfl::internal::element_index<const int&, double, int>() == 1);
static_assert(rfl::internal::element_index<int, double, const int&>() == 1);
static_assert(
    rfl::internal::element_index<const volatile int&&, char, volatile int&>() ==
    1);
static_assert(
    rfl::internal::variant::is_alternative_type_v<const int&, double, int>);
static_assert(
    rfl::internal::variant::is_alternative_type_v<int, double, const int&>);
static_assert(rfl::internal::variant::is_alternative_type<const volatile int&&,
                                                          char,
                                                          volatile int&>());

// Incomplete, void, non-default-constructible, and function-pointer types
static_assert(
    rfl::internal::element_index<IncompleteType, int, IncompleteType, void>() ==
    1);
static_assert(rfl::internal::element_index<void, int, IncompleteType, void>() ==
              2);
static_assert(
    rfl::internal::element_index<NonDefaultConstructible, int,
                                 NonDefaultConstructible>() == 1);
static_assert(
    rfl::internal::variant::is_alternative_type_v<IncompleteType, int,
                                                  IncompleteType, void>);

// Large 30-alternative Variant (mirrors schema::Type's 29-alternative variant)
using BigVariant =
    rfl::Variant<Tag<0>, Tag<1>, Tag<2>, Tag<3>, Tag<4>, Tag<5>, Tag<6>, Tag<7>,
                 Tag<8>, Tag<9>, Tag<10>, Tag<11>, Tag<12>, Tag<13>, Tag<14>,
                 Tag<15>, Tag<16>, Tag<17>, Tag<18>, Tag<19>, Tag<20>, Tag<21>,
                 Tag<22>, Tag<23>, Tag<24>, Tag<25>, Tag<26>, Tag<27>, Tag<28>,
                 Tag<29>>;

static_assert(
    rfl::internal::element_index<
        Tag<0>, Tag<0>, Tag<1>, Tag<2>, Tag<3>, Tag<4>, Tag<5>, Tag<6>, Tag<7>,
        Tag<8>, Tag<9>, Tag<10>, Tag<11>, Tag<12>, Tag<13>, Tag<14>, Tag<15>,
        Tag<16>, Tag<17>, Tag<18>, Tag<19>, Tag<20>, Tag<21>, Tag<22>, Tag<23>,
        Tag<24>, Tag<25>, Tag<26>, Tag<27>, Tag<28>, Tag<29>>() == 0);
static_assert(
    rfl::internal::element_index<
        const Tag<15>&, Tag<0>, Tag<1>, Tag<2>, Tag<3>, Tag<4>, Tag<5>, Tag<6>,
        Tag<7>, Tag<8>, Tag<9>, Tag<10>, Tag<11>, Tag<12>, Tag<13>, Tag<14>,
        Tag<15>, Tag<16>, Tag<17>, Tag<18>, Tag<19>, Tag<20>, Tag<21>, Tag<22>,
        Tag<23>, Tag<24>, Tag<25>, Tag<26>, Tag<27>, Tag<28>, Tag<29>>() == 15);
static_assert(
    rfl::internal::element_index<
        Tag<29>, Tag<0>, Tag<1>, Tag<2>, Tag<3>, Tag<4>, Tag<5>, Tag<6>, Tag<7>,
        Tag<8>, Tag<9>, Tag<10>, Tag<11>, Tag<12>, Tag<13>, Tag<14>, Tag<15>,
        Tag<16>, Tag<17>, Tag<18>, Tag<19>, Tag<20>, Tag<21>, Tag<22>, Tag<23>,
        Tag<24>, Tag<25>, Tag<26>, Tag<27>, Tag<28>, Tag<29>>() == 29);
static_assert(
    rfl::internal::element_index<
        Tag<30>, Tag<0>, Tag<1>, Tag<2>, Tag<3>, Tag<4>, Tag<5>, Tag<6>, Tag<7>,
        Tag<8>, Tag<9>, Tag<10>, Tag<11>, Tag<12>, Tag<13>, Tag<14>, Tag<15>,
        Tag<16>, Tag<17>, Tag<18>, Tag<19>, Tag<20>, Tag<21>, Tag<22>, Tag<23>,
        Tag<24>, Tag<25>, Tag<26>, Tag<27>, Tag<28>, Tag<29>>() == -1);

static_assert(std::is_constructible_v<BigVariant, Tag<0>>);
static_assert(std::is_constructible_v<BigVariant, const Tag<15>&>);
static_assert(std::is_constructible_v<BigVariant, Tag<29>>);
static_assert(!std::is_constructible_v<BigVariant, Tag<30>>);

template <int I>
void check_big_variant_index() {
  const Tag<I> src{100 + I};
  BigVariant v_copy(src);
  EXPECT_EQ(v_copy.index(), I);
  EXPECT_TRUE(rfl::holds_alternative<Tag<I>>(v_copy));
  EXPECT_FALSE(rfl::holds_alternative<Tag<(I + 1) % 30>>(v_copy));
  const auto* ptr = rfl::get_if<Tag<I>>(&v_copy);
  ASSERT_NE(ptr, nullptr);
  EXPECT_EQ(ptr->value, 100 + I);

  BigVariant v_move(Tag<I>{200 + I});
  EXPECT_EQ(v_move.index(), I);
  const int visited = v_move.visit([](const auto& t) { return t.value; });
  EXPECT_EQ(visited, 200 + I);

  BigVariant reassigned(Tag<(I + 7) % 30>{0});
  reassigned = src;
  EXPECT_EQ(reassigned.index(), I);
  EXPECT_TRUE(rfl::holds_alternative<Tag<I>>(reassigned));

  BigVariant move_reassigned(Tag<(I + 13) % 30>{0});
  move_reassigned = Tag<I>{300 + I};
  EXPECT_EQ(move_reassigned.index(), I);
  EXPECT_EQ(rfl::get_if<Tag<I>>(&move_reassigned)->value, 300 + I);
}

template <int... Is>
void check_all_big_variant_indices(std::integer_sequence<int, Is...>) {
  (check_big_variant_index<Is>(), ...);
}

TEST(generic, test_variant_element_index_big_variant) {
  check_all_big_variant_indices(std::make_integer_sequence<int, 30>{});
}

TEST(generic, test_variant_element_index_non_trivial_and_move) {
  using V = rfl::Variant<int, std::string, NonDefaultConstructible, double>;
  V v(std::string{"hello"});
  EXPECT_EQ(v.index(), 1);
  EXPECT_TRUE(rfl::holds_alternative<std::string>(v));
  EXPECT_EQ(*rfl::get_if<std::string>(&v), "hello");

  v = NonDefaultConstructible{42};
  EXPECT_EQ(v.index(), 2);
  EXPECT_TRUE(rfl::holds_alternative<NonDefaultConstructible>(v));
  EXPECT_EQ(rfl::get_if<NonDefaultConstructible>(&v)->x, 42);

  V v2(std::move(v));
  EXPECT_EQ(v2.index(), 2);
  EXPECT_EQ(rfl::get_if<NonDefaultConstructible>(&v2)->x, 42);
}

}  // namespace test_variant_element_index
