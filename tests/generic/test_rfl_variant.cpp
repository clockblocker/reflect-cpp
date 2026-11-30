#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <memory>
#include <rfl.hpp>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace test_rfl_variant_core {

template <int N>
struct TaggedAlt {
  int value = N;
  std::string label;
  bool operator==(const TaggedAlt& other) const = default;
};

struct NonDefault {
  int value;
  explicit NonDefault(int v) : value(v) {}
  bool operator==(const NonDefault& other) const = default;
};

struct MoveOnly {
  std::unique_ptr<int> ptr;
  explicit MoveOnly(int v) : ptr(std::make_unique<int>(v)) {}
  MoveOnly(const MoveOnly&) = delete;
  MoveOnly& operator=(const MoveOnly&) = delete;
  MoveOnly(MoveOnly&&) noexcept = default;
  MoveOnly& operator=(MoveOnly&&) noexcept = default;
};

struct NonMovableResult {
  int value;
  explicit NonMovableResult(int v) : value(v) {}
  NonMovableResult(const NonMovableResult&) = delete;
  NonMovableResult& operator=(const NonMovableResult&) = delete;
  NonMovableResult(NonMovableResult&&) = delete;
  NonMovableResult& operator=(NonMovableResult&&) = delete;
};

struct Tracked {
  static inline int live_count = 0;
  int value;

  explicit Tracked(int v = 0) : value(v) { ++live_count; }
  Tracked(const Tracked& other) : value(other.value) { ++live_count; }
  Tracked(Tracked&& other) noexcept : value(other.value) {
    other.value = -1;
    ++live_count;
  }
  Tracked& operator=(const Tracked& other) {
    value = other.value;
    return *this;
  }
  Tracked& operator=(Tracked&& other) noexcept {
    value = other.value;
    other.value = -1;
    return *this;
  }
  ~Tracked() { --live_count; }
};

struct ThrowingCopy {
  static inline int live_count = 0;
  static inline bool should_throw = false;
  int value;

  explicit ThrowingCopy(int v = 0) : value(v) { ++live_count; }
  ThrowingCopy(const ThrowingCopy& other) : value(other.value) {
    if (should_throw) {
      throw std::runtime_error("copy failed");
    }
    ++live_count;
  }
  ThrowingCopy(ThrowingCopy&& other) noexcept : value(other.value) {
    ++live_count;
  }
  ~ThrowingCopy() { --live_count; }
};

struct ThrowingMove {
  int value;

  explicit ThrowingMove(int v = 0) : value(v) {}
  ThrowingMove(const ThrowingMove&) = default;
  ThrowingMove(ThrowingMove&& other) noexcept(false) : value(other.value) {}
};

struct ValueCategoryProbe {
  int operator()(int&) const { return 1; }
  int operator()(const int&) const { return 2; }
  int operator()(int&&) const { return 3; }
  int operator()(const int&&) const { return 4; }
  int operator()(std::string&) const { return 11; }
  int operator()(const std::string&) const { return 12; }
  int operator()(std::string&&) const { return 13; }
  int operator()(const std::string&&) const { return 14; }
};

struct RvalueOnlyVisitor {
  int operator()(int& x) && { return x + 100; }
  int operator()(std::string& s) && { return static_cast<int>(s.size()) + 200; }
};

struct BadVisitor {};

struct WrongArgVisitor {
  int operator()(double*) const { return 0; }
};

struct OnlyFirstAltVisitor {
  int operator()(int& x) const { return x; }
};

struct MismatchedReturnVisitor {
  int operator()(int& x) const { return x; }
  std::string operator()(std::string& s) const { return s; }
};

struct ConstOnlyVisitor {
  int operator()(int&) const = delete;
  int operator()(const int& x) const { return x + 10; }
  int operator()(std::string&) const = delete;
  int operator()(const std::string& s) const {
    return static_cast<int>(s.size()) + 20;
  }
};

template <class V, class F>
concept CanMemberVisit = requires(V&& v, F&& f) {
  std::forward<V>(v).visit(std::forward<F>(f));
};

struct alignas(32) OverAligned {
  std::array<char, 40> bytes{};
};

TEST(Variant, element_index_behavior) {
  static_assert(rfl::internal::element_index<int>() == -1);
  static_assert(rfl::internal::element_index<int, int>() == 0);
  static_assert(rfl::internal::element_index<double, int>() == -1);
  static_assert(rfl::internal::element_index<const int&, double, int, char>() ==
                1);
  static_assert(
      rfl::internal::element_index<int, double, int, char, int>() == 1);
  static_assert(
      rfl::internal::element_index<TaggedAlt<31>, TaggedAlt<0>, TaggedAlt<1>,
                                   TaggedAlt<2>, TaggedAlt<3>, TaggedAlt<4>,
                                   TaggedAlt<5>, TaggedAlt<6>, TaggedAlt<7>,
                                   TaggedAlt<8>, TaggedAlt<9>, TaggedAlt<10>,
                                   TaggedAlt<11>, TaggedAlt<12>, TaggedAlt<13>,
                                   TaggedAlt<14>, TaggedAlt<15>, TaggedAlt<16>,
                                   TaggedAlt<17>, TaggedAlt<18>, TaggedAlt<19>,
                                   TaggedAlt<20>, TaggedAlt<21>, TaggedAlt<22>,
                                   TaggedAlt<23>, TaggedAlt<24>, TaggedAlt<25>,
                                   TaggedAlt<26>, TaggedAlt<27>, TaggedAlt<28>,
                                   TaggedAlt<29>, TaggedAlt<30>,
                                   TaggedAlt<31>>() == 31);
  SUCCEED();
}

TEST(Variant, find_max_size_behavior) {
  static_assert(rfl::internal::variant::find_max_size<>() == 0);
  static_assert(rfl::internal::variant::find_max_size<char>() == sizeof(char));
  static_assert(rfl::internal::variant::find_max_size<char, int, double>() ==
                sizeof(double));
  static_assert(
      rfl::internal::variant::find_max_size<char, OverAligned, int>() ==
      sizeof(OverAligned));

  using AlignedVar = rfl::Variant<char, OverAligned, int>;
  static_assert(alignof(AlignedVar) >= alignof(OverAligned));
  static_assert(sizeof(AlignedVar) >= sizeof(OverAligned));
  SUCCEED();
}

TEST(Variant, visit_value_categories_and_return_types) {
  using Var2 = rfl::Variant<int, std::string>;

  // Value category forwarding preserves baseline lvalue-reference semantics
  // (including when visit() is called on temporary/rvalue Variants).
  Var2 v1(42);
  const Var2 cv1(42);
  EXPECT_EQ(v1.visit(ValueCategoryProbe{}), 1);
  EXPECT_EQ(cv1.visit(ValueCategoryProbe{}), 2);
  EXPECT_EQ(std::move(v1).visit(ValueCategoryProbe{}), 1);
  EXPECT_EQ(std::move(cv1).visit(ValueCategoryProbe{}), 2);
  Var2(42).visit([](auto& x) { (void)x; });

  Var2 v2(std::string("hello"));
  const Var2 cv2(std::string("hello"));
  EXPECT_EQ(v2.visit(ValueCategoryProbe{}), 11);
  EXPECT_EQ(cv2.visit(ValueCategoryProbe{}), 12);
  EXPECT_EQ(std::move(v2).visit(ValueCategoryProbe{}), 11);
  EXPECT_EQ(std::move(cv2).visit(ValueCategoryProbe{}), 12);

  // Void visitor mutating through lvalue reference.
  Var2 v3(10);
  v3.visit([](auto& x) {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, int>) {
      x += 5;
    } else {
      x += "!";
    }
  });
  ASSERT_NE(rfl::get_if<int>(&v3), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&v3), 15);

  // Reference-returning visitor (mutable and const lvalue ref).
  rfl::Variant<TaggedAlt<0>, TaggedAlt<1>> ref_var(
      TaggedAlt<1>{.value = 77, .label = ""});
  int& mutable_ref = ref_var.visit([](auto& a) -> int& { return a.value; });
  mutable_ref = 88;
  const auto& const_ref_var = ref_var;
  const int& const_ref =
      const_ref_var.visit([](const auto& a) -> const int& { return a.value; });
  EXPECT_EQ(const_ref, 88);
  EXPECT_EQ(&const_ref, &mutable_ref);

  // Rvalue-reference returning visitor.
  rfl::Variant<TaggedAlt<0>, TaggedAlt<1>> rref_var(
      TaggedAlt<0>{.value = 99, .label = ""});
  int&& rref = std::move(rref_var).visit(
      [](auto&& a) -> int&& { return std::move(a.value); });
  EXPECT_EQ(rref, 99);

  // Non-movable, non-copyable, non-default-constructible return type.
  const NonMovableResult nm = v3.visit([](const auto& x) -> NonMovableResult {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, int>) {
      return NonMovableResult(x * 2);
    } else {
      return NonMovableResult(static_cast<int>(x.size()));
    }
  });
  EXPECT_EQ(nm.value, 30);

  // Result<int> with convertible Unexpected<Error> branch.
  const auto to_result = [](const auto& x) -> rfl::Result<int> {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, int>) {
      return x;
    } else {
      return rfl::error("not an int");
    }
  };
  const auto ok_res = v3.visit(to_result);
  ASSERT_TRUE(ok_res.has_value()) << ok_res.error().what();
  EXPECT_EQ(*ok_res, 15);
  const auto err_res = cv2.visit(to_result);
  EXPECT_FALSE(err_res.has_value());

  // Mutable stateful visitor & rvalue-only visitor.
  int acc = 0;
  auto stateful = [&acc](auto& x) mutable {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, int>) {
      acc += x;
    }
    return acc;
  };
  EXPECT_EQ(v3.visit(stateful), 15);
  EXPECT_EQ(v3.visit(stateful), 30);
  EXPECT_EQ(v3.visit(RvalueOnlyVisitor{}), 115);
}

TEST(Variant, move_only_and_non_default_constructible) {
  using Var = rfl::Variant<NonDefault, MoveOnly>;

  Var v1(NonDefault(7));
  EXPECT_EQ(v1.index(), 0);
  ASSERT_NE(rfl::get_if<NonDefault>(&v1), nullptr);
  EXPECT_EQ(rfl::get_if<NonDefault>(&v1)->value, 7);

  Var v2(MoveOnly(123));
  EXPECT_EQ(v2.index(), 1);
  ASSERT_NE(rfl::get_if<MoveOnly>(&v2), nullptr);
  EXPECT_EQ(*rfl::get_if<MoveOnly>(&v2)->ptr, 123);

  // Move construction and move assignment.
  Var v3(std::move(v2));
  EXPECT_EQ(v3.index(), 1);
  ASSERT_NE(rfl::get_if<1>(&v3), nullptr);
  EXPECT_EQ(*rfl::get_if<1>(&v3)->ptr, 123);

  v1 = std::move(v3);
  EXPECT_EQ(v1.index(), 1);
  ASSERT_NE(rfl::get_if<MoveOnly>(&v1), nullptr);
  EXPECT_EQ(*rfl::get_if<MoveOnly>(&v1)->ptr, 123);

  // Moving payload out via rvalue visit.
  std::unique_ptr<int> extracted = std::move(v1).visit([](auto&& x) {
    using T = std::decay_t<decltype(x)>;
    if constexpr (std::is_same_v<T, MoveOnly>) {
      return std::move(x.ptr);
    } else {
      return std::make_unique<int>(x.value);
    }
  });
  ASSERT_NE(extracted, nullptr);
  EXPECT_EQ(*extracted, 123);

  // Swap move-only variants.
  Var a(NonDefault(11));
  Var b(MoveOnly(22));
  a.swap(b);
  EXPECT_EQ(a.index(), 1);
  EXPECT_EQ(b.index(), 0);
  ASSERT_NE(rfl::get_if<MoveOnly>(&a), nullptr);
  EXPECT_EQ(*rfl::get_if<MoveOnly>(&a)->ptr, 22);
  ASSERT_NE(rfl::get_if<NonDefault>(&b), nullptr);
  EXPECT_EQ(rfl::get_if<NonDefault>(&b)->value, 11);

  // Multi-variant rfl::visit with rvalue.
  const int sum = rfl::visit(
      [](auto&& lhs, const auto& rhs) {
        int l = 0;
        if constexpr (std::is_same_v<std::decay_t<decltype(lhs)>, MoveOnly>) {
          l = *lhs.ptr;
        } else {
          l = lhs.value;
        }
        int r = 0;
        if constexpr (std::is_same_v<std::decay_t<decltype(rhs)>, MoveOnly>) {
          r = *rhs.ptr;
        } else {
          r = rhs.value;
        }
        return l + r;
      },
      std::move(a), b);
  EXPECT_EQ(sum, 33);
}

TEST(Variant, lifetime_self_assign_and_exception_safety) {
  static_assert(noexcept(std::declval<rfl::Variant<int, ThrowingMove>&>() =
                             std::declval<ThrowingMove&&>()));
  static_assert(!noexcept(
      rfl::Variant<int, ThrowingMove>(std::declval<ThrowingMove&&>())));
  static_assert(!noexcept(std::declval<rfl::Variant<int, ThrowingCopy>&>() =
                              std::declval<const ThrowingCopy&>()));
  static_assert(!noexcept(std::declval<rfl::Variant<int, ThrowingCopy>&>() =
                              std::declval<const ThrowingCopy&&>()));

  Tracked::live_count = 0;
  ThrowingCopy::live_count = 0;
  ThrowingCopy::should_throw = false;

  {
    using Var = rfl::Variant<int, Tracked, ThrowingCopy>;

    Var v1(Tracked(10));
    EXPECT_EQ(Tracked::live_count, 1);

    // Copy ctor and copy assign.
    Var v2(v1);
    EXPECT_EQ(Tracked::live_count, 2);
    ASSERT_NE(rfl::get_if<Tracked>(&v2), nullptr);
    EXPECT_EQ(rfl::get_if<Tracked>(&v2)->value, 10);

    // Self copy-assignment and self move-assignment.
    Var& self_ref = v1;
    v1 = self_ref;
    EXPECT_EQ(Tracked::live_count, 2);
    EXPECT_EQ(rfl::get_if<Tracked>(&v1)->value, 10);

    v1 = std::move(self_ref);
    EXPECT_EQ(Tracked::live_count, 2);
    EXPECT_EQ(rfl::get_if<Tracked>(&v1)->value, 10);

    // Swap and self-swap.
    Var v3(42);
    v1.swap(v3);
    EXPECT_EQ(Tracked::live_count, 2);
    EXPECT_EQ(v1.index(), 0);
    EXPECT_EQ(v3.index(), 1);
    EXPECT_EQ(rfl::get_if<Tracked>(&v3)->value, 10);
    v3.swap(v3);
    EXPECT_EQ(Tracked::live_count, 2);

    // Throwing copy constructor in Variant(const Variant&) and operator=.
    Var src(ThrowingCopy(55));
    EXPECT_EQ(ThrowingCopy::live_count, 1);

    ThrowingCopy::should_throw = true;
    EXPECT_THROW((void)Var(src), std::runtime_error);
    EXPECT_EQ(ThrowingCopy::live_count, 1);

    // Strong exception guarantee on copy assignment from Variant.
    EXPECT_THROW(v3 = src, std::runtime_error);
    EXPECT_EQ(v3.index(), 1);
    ASSERT_NE(rfl::get_if<Tracked>(&v3), nullptr);
    EXPECT_EQ(rfl::get_if<Tracked>(&v3)->value, 10);
    EXPECT_EQ(ThrowingCopy::live_count, 1);

    // Strong exception guarantee on copy assignment from lvalue alternative.
    ThrowingCopy lval(99);
    EXPECT_THROW(v3 = lval, std::runtime_error);
    EXPECT_EQ(v3.index(), 1);
    ASSERT_NE(rfl::get_if<Tracked>(&v3), nullptr);
    EXPECT_EQ(rfl::get_if<Tracked>(&v3)->value, 10);

    ThrowingCopy::should_throw = false;
  }

  EXPECT_EQ(Tracked::live_count, 0);
  EXPECT_EQ(ThrowingCopy::live_count, 0);
}

TEST(Variant, get_if_nullptr_missing_and_duplicates) {
  using Var = rfl::Variant<int, double, std::string>;
  Var* null_mut = nullptr;
  const Var* null_const = nullptr;

  EXPECT_EQ(rfl::get_if<int>(null_mut), nullptr);
  EXPECT_EQ(rfl::get_if<int>(null_const), nullptr);
  EXPECT_EQ(rfl::get_if<0>(null_mut), nullptr);
  EXPECT_EQ(rfl::get_if<0>(null_const), nullptr);

  Var v(3.5);
  const Var& cv = v;
  EXPECT_EQ(rfl::get_if<int>(&v), nullptr);
  EXPECT_EQ(rfl::get_if<int>(&cv), nullptr);
  ASSERT_NE(rfl::get_if<double>(&v), nullptr);
  EXPECT_DOUBLE_EQ(*rfl::get_if<double>(&v), 3.5);
  ASSERT_NE(rfl::get_if<double>(&cv), nullptr);
  EXPECT_DOUBLE_EQ(*rfl::get_if<double>(&cv), 3.5);
  ASSERT_NE(rfl::get_if<1>(&v), nullptr);
  EXPECT_DOUBLE_EQ(*rfl::get_if<1>(&v), 3.5);
  EXPECT_EQ(rfl::get_if<0>(&v), nullptr);
  EXPECT_EQ(rfl::get_if<2>(&cv), nullptr);

  // Type not present in Variant returns nullptr.
  EXPECT_EQ(rfl::get_if<char>(&v), nullptr);
  EXPECT_EQ(rfl::get_if<char>(&cv), nullptr);

  // Duplicate alternative types.
  using DupVar = rfl::Variant<int, double, int>;
  DupVar dv;
  dv.emplace<2>(99);
  EXPECT_EQ(dv.index(), 2);
  EXPECT_EQ(rfl::get_if<0>(&dv), nullptr);
  ASSERT_NE(rfl::get_if<2>(&dv), nullptr);
  EXPECT_EQ(*rfl::get_if<2>(&dv), 99);
  ASSERT_NE(rfl::get_if<int>(&dv), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&dv), 99);
  const DupVar& cdv = dv;
  ASSERT_NE(rfl::get_if<int>(&cdv), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&cdv), 99);
}

TEST(Variant, visit_sfinae_and_mutating_generic_lambdas) {
  using Var2 = rfl::Variant<int, std::string>;
  using TU2 = rfl::TaggedUnion<"tag", int, std::string>;

  // Non-invocable, wrong-argument, partial, and mismatched-return visitors
  // must SFINAE cleanly to false instead of hard-erroring in visit()'s body.
  static_assert(!CanMemberVisit<Var2&, BadVisitor>);
  static_assert(!CanMemberVisit<const Var2&, BadVisitor>);
  static_assert(!CanMemberVisit<Var2&&, BadVisitor>);
  static_assert(!CanMemberVisit<const Var2&&, BadVisitor>);
  static_assert(!CanMemberVisit<TU2&, BadVisitor>);
  static_assert(!CanMemberVisit<const TU2&, BadVisitor>);
  static_assert(!CanMemberVisit<TU2&&, BadVisitor>);
  static_assert(!CanMemberVisit<const TU2&&, BadVisitor>);

  static_assert(!CanMemberVisit<Var2&, WrongArgVisitor>);
  static_assert(!CanMemberVisit<const Var2&, WrongArgVisitor>);
  static_assert(!CanMemberVisit<TU2&, WrongArgVisitor>);
  static_assert(!CanMemberVisit<const TU2&, WrongArgVisitor>);

  static_assert(!CanMemberVisit<Var2&, OnlyFirstAltVisitor>);
  static_assert(!CanMemberVisit<const Var2&, OnlyFirstAltVisitor>);
  static_assert(!CanMemberVisit<TU2&, OnlyFirstAltVisitor>);
  static_assert(!CanMemberVisit<const TU2&, OnlyFirstAltVisitor>);

  static_assert(!CanMemberVisit<Var2&, MismatchedReturnVisitor>);
  static_assert(!CanMemberVisit<const Var2&, MismatchedReturnVisitor>);
  static_assert(!CanMemberVisit<TU2&, MismatchedReturnVisitor>);
  static_assert(!CanMemberVisit<const TU2&, MismatchedReturnVisitor>);

  // Visitor value category & constness SFINAE checks.
  static_assert(CanMemberVisit<Var2&, RvalueOnlyVisitor>);
  static_assert(!CanMemberVisit<Var2&, RvalueOnlyVisitor&>);
  static_assert(!CanMemberVisit<const Var2&, RvalueOnlyVisitor&>);
  static_assert(CanMemberVisit<TU2&, RvalueOnlyVisitor>);
  static_assert(!CanMemberVisit<TU2&, RvalueOnlyVisitor&>);
  static_assert(!CanMemberVisit<const TU2&, RvalueOnlyVisitor&>);

  auto stateful_mut = [count = 0](auto& x) mutable {
    ++count;
    (void)x;
    return count;
  };
  static_assert(CanMemberVisit<Var2&, decltype(stateful_mut)&>);
  static_assert(!CanMemberVisit<Var2&, const decltype(stateful_mut)&>);
  static_assert(!CanMemberVisit<const Var2&, const decltype(stateful_mut)&>);
  static_assert(CanMemberVisit<TU2&, decltype(stateful_mut)&>);
  static_assert(!CanMemberVisit<TU2&, const decltype(stateful_mut)&>);
  static_assert(!CanMemberVisit<const TU2&, const decltype(stateful_mut)&>);

  // Mutating generic lambdas (both void and value-returning) work cleanly
  // on both Variant and TaggedUnion (lvalue and rvalue) without tripping
  // const-overload substitution.
  auto mut_void = [](auto& x) {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, int>) {
      x += 1;
    } else {
      x += "!";
    }
  };
  auto mut_returning = [](auto& x) {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, int>) {
      x += 2;
      return x;
    } else {
      x += "?";
      return static_cast<int>(x.size());
    }
  };

  static_assert(CanMemberVisit<Var2&, decltype(mut_void)&>);
  static_assert(CanMemberVisit<Var2&&, decltype(mut_void)&>);
  static_assert(CanMemberVisit<TU2&, decltype(mut_void)&>);
  static_assert(CanMemberVisit<TU2&&, decltype(mut_void)&>);
  static_assert(CanMemberVisit<Var2&, decltype(mut_returning)&>);
  static_assert(CanMemberVisit<TU2&, decltype(mut_returning)&>);

  Var2 v(10);
  v.visit(mut_void);
  EXPECT_EQ(*rfl::get_if<int>(&v), 11);
  EXPECT_EQ(v.visit(mut_returning), 13);
  EXPECT_EQ(Var2(20).visit(mut_returning), 22);

  TU2 tu(std::string("hi"));
  tu.visit(mut_void);
  EXPECT_EQ(*rfl::get_if<std::string>(&tu.variant()), "hi!");
  EXPECT_EQ(tu.visit(mut_returning), 4);
  EXPECT_EQ(TU2(std::string("abc")).visit(mut_returning), 4);

  // Const visitors and const-only visitors work on both mutable and const
  // Variant / TaggedUnion.
  const auto const_reader = [](const auto& x) {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, int>) {
      return x;
    } else {
      return static_cast<int>(x.size());
    }
  };
  static_assert(CanMemberVisit<Var2&, const decltype(const_reader)&>);
  static_assert(CanMemberVisit<const Var2&, const decltype(const_reader)&>);
  static_assert(CanMemberVisit<TU2&, const decltype(const_reader)&>);
  static_assert(CanMemberVisit<const TU2&, const decltype(const_reader)&>);
  static_assert(CanMemberVisit<Var2&, ConstOnlyVisitor>);
  static_assert(CanMemberVisit<const Var2&, ConstOnlyVisitor>);
  static_assert(CanMemberVisit<TU2&, ConstOnlyVisitor>);
  static_assert(CanMemberVisit<const TU2&, ConstOnlyVisitor>);

  const Var2& cv = v;
  const TU2& ctu = tu;
  EXPECT_EQ(v.visit(const_reader), 13);
  EXPECT_EQ(cv.visit(const_reader), 13);
  EXPECT_EQ(tu.visit(const_reader), 4);
  EXPECT_EQ(ctu.visit(const_reader), 4);
  EXPECT_EQ(v.visit(ConstOnlyVisitor{}), 23);
  EXPECT_EQ(cv.visit(ConstOnlyVisitor{}), 23);
  EXPECT_EQ(tu.visit(ConstOnlyVisitor{}), 24);
  EXPECT_EQ(ctu.visit(ConstOnlyVisitor{}), 24);

  // Generic reference-returning lambda preserves mutability vs constness on
  // both Variant and TaggedUnion.
  using RefVar = rfl::Variant<TaggedAlt<0>, TaggedAlt<1>>;
  using RefTU = rfl::TaggedUnion<"tag", TaggedAlt<0>, TaggedAlt<1>>;
  const auto get_value_ref = [](auto& alt) -> auto& { return alt.value; };
  RefVar rv(TaggedAlt<1>{.value = 5, .label = ""});
  const RefVar& crv = rv;
  static_assert(std::is_same_v<decltype(rv.visit(get_value_ref)), int&>);
  static_assert(std::is_same_v<decltype(crv.visit(get_value_ref)), const int&>);
  rv.visit(get_value_ref) = 42;
  EXPECT_EQ(crv.visit(get_value_ref), 42);

  RefTU rtu(TaggedAlt<0>{.value = 7, .label = ""});
  const RefTU& crtu = rtu;
  static_assert(std::is_same_v<decltype(rtu.visit(get_value_ref)), int&>);
  static_assert(
      std::is_same_v<decltype(crtu.visit(get_value_ref)), const int&>);
  rtu.visit(get_value_ref) = 77;
  EXPECT_EQ(crtu.visit(get_value_ref), 77);

  // Non-movable return type on TaggedUnion and Variant.
  const auto make_nm = [](const auto& x) {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, int>) {
      return NonMovableResult(x);
    } else {
      return NonMovableResult(static_cast<int>(x.size()));
    }
  };
  static_assert(CanMemberVisit<Var2&, decltype(make_nm)>);
  static_assert(CanMemberVisit<const Var2&, decltype(make_nm)>);
  static_assert(CanMemberVisit<TU2&, decltype(make_nm)>);
  static_assert(CanMemberVisit<const TU2&, decltype(make_nm)>);
  const NonMovableResult nm_tu = ctu.visit(make_nm);
  EXPECT_EQ(nm_tu.value, 4);
}

TEST(Variant, get_if_cv_exact_and_const_variant) {
  // Variant<int, const int>: cv-exact matching on both mutable and const views.
  using MutFirst = rfl::Variant<int, const int>;
  MutFirst v1;
  v1.emplace<0>(10);
  const MutFirst& cv1 = v1;

  static_assert(std::is_same_v<decltype(rfl::get_if<int>(&v1)), int*>);
  static_assert(
      std::is_same_v<decltype(rfl::get_if<const int>(&v1)), const int*>);
  static_assert(std::is_same_v<decltype(rfl::get_if<int>(&cv1)), const int*>);
  static_assert(
      std::is_same_v<decltype(rfl::get_if<const int>(&cv1)), const int*>);
  static_assert(std::is_same_v<decltype(rfl::get_if<0>(&v1)), int*>);
  static_assert(std::is_same_v<decltype(rfl::get_if<1>(&v1)), const int*>);

  ASSERT_NE(rfl::get_if<int>(&v1), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&v1), 10);
  *rfl::get_if<int>(&v1) = 15;
  EXPECT_EQ(rfl::get_if<const int>(&v1), nullptr);
  ASSERT_NE(rfl::get_if<int>(&cv1), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&cv1), 15);
  EXPECT_EQ(rfl::get_if<const int>(&cv1), nullptr);
  EXPECT_EQ(rfl::get<int>(v1), 15);
  EXPECT_THROW((void)rfl::get<const int>(v1), std::runtime_error);

  v1.emplace<1>(25);
  EXPECT_EQ(rfl::get_if<int>(&v1), nullptr);
  ASSERT_NE(rfl::get_if<const int>(&v1), nullptr);
  EXPECT_EQ(*rfl::get_if<const int>(&v1), 25);
  EXPECT_EQ(rfl::get_if<int>(&cv1), nullptr);
  ASSERT_NE(rfl::get_if<const int>(&cv1), nullptr);
  EXPECT_EQ(*rfl::get_if<const int>(&cv1), 25);
  EXPECT_EQ(rfl::get_if<0>(&v1), nullptr);
  ASSERT_NE(rfl::get_if<1>(&v1), nullptr);
  EXPECT_EQ(*rfl::get_if<1>(&v1), 25);
  EXPECT_THROW((void)rfl::get<int>(v1), std::runtime_error);
  EXPECT_EQ(rfl::get<const int>(v1), 25);

  // Variant<const int, int>: reversed cv order must match index 1 for int
  // without attempting to convert const int* to int*.
  using ConstFirst = rfl::Variant<const int, int>;
  ConstFirst v2;
  v2.emplace<0>(31);
  const ConstFirst& cv2 = v2;

  static_assert(std::is_same_v<decltype(rfl::get_if<int>(&v2)), int*>);
  static_assert(
      std::is_same_v<decltype(rfl::get_if<const int>(&v2)), const int*>);
  static_assert(std::is_same_v<decltype(rfl::get_if<0>(&v2)), const int*>);
  static_assert(std::is_same_v<decltype(rfl::get_if<1>(&v2)), int*>);

  ASSERT_NE(rfl::get_if<const int>(&v2), nullptr);
  EXPECT_EQ(*rfl::get_if<const int>(&v2), 31);
  EXPECT_EQ(rfl::get_if<int>(&v2), nullptr);
  ASSERT_NE(rfl::get_if<const int>(&cv2), nullptr);
  EXPECT_EQ(*rfl::get_if<const int>(&cv2), 31);
  EXPECT_EQ(rfl::get_if<int>(&cv2), nullptr);

  v2.emplace<1>(42);
  EXPECT_EQ(rfl::get_if<const int>(&v2), nullptr);
  ASSERT_NE(rfl::get_if<int>(&v2), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&v2), 42);
  *rfl::get_if<int>(&v2) = 43;
  EXPECT_EQ(rfl::get_if<const int>(&cv2), nullptr);
  ASSERT_NE(rfl::get_if<int>(&cv2), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&cv2), 43);

  // Variant<const int, std::string>: non-const get_if<int> must never strip
  // const (returns nullptr), while const Variant get_if<int> safely returns
  // const int*.
  using ConstOnlyInt = rfl::Variant<const int, std::string>;
  ConstOnlyInt v3;
  v3.emplace<0>(55);
  const ConstOnlyInt& cv3 = v3;
  EXPECT_EQ(rfl::get_if<int>(&v3), nullptr);
  ASSERT_NE(rfl::get_if<const int>(&v3), nullptr);
  EXPECT_EQ(*rfl::get_if<const int>(&v3), 55);
  ASSERT_NE(rfl::get_if<const int>(&cv3), nullptr);
  EXPECT_EQ(*rfl::get_if<const int>(&cv3), 55);
  ASSERT_NE(rfl::get_if<int>(&cv3), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&cv3), 55);

  // Variant<int, std::string>: preserves existing get_if<const T> behavior on
  // both const and non-const Variants.
  using PlainVar = rfl::Variant<int, std::string>;
  PlainVar v4(88);
  const PlainVar& cv4 = v4;
  ASSERT_NE(rfl::get_if<int>(&v4), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&v4), 88);
  ASSERT_NE(rfl::get_if<const int>(&v4), nullptr);
  EXPECT_EQ(*rfl::get_if<const int>(&v4), 88);
  ASSERT_NE(rfl::get_if<int>(&cv4), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&cv4), 88);
  ASSERT_NE(rfl::get_if<const int>(&cv4), nullptr);
  EXPECT_EQ(*rfl::get_if<const int>(&cv4), 88);

  // Duplicate const alternatives and non-trivial const alternatives.
  using DupConst = rfl::Variant<const int, double, const int>;
  DupConst dc;
  dc.emplace<2>(91);
  const DupConst& cdc = dc;
  EXPECT_EQ(rfl::get_if<int>(&dc), nullptr);
  ASSERT_NE(rfl::get_if<const int>(&dc), nullptr);
  EXPECT_EQ(*rfl::get_if<const int>(&dc), 91);
  ASSERT_NE(rfl::get_if<const int>(&cdc), nullptr);
  EXPECT_EQ(*rfl::get_if<const int>(&cdc), 91);
  ASSERT_NE(rfl::get_if<int>(&cdc), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&cdc), 91);

  using StrCv = rfl::Variant<const std::string, std::string>;
  StrCv sc;
  sc.emplace<0>("frozen");
  EXPECT_EQ(rfl::get_if<std::string>(&sc), nullptr);
  ASSERT_NE(rfl::get_if<const std::string>(&sc), nullptr);
  EXPECT_EQ(*rfl::get_if<const std::string>(&sc), "frozen");
  sc.emplace<1>("mutable");
  EXPECT_EQ(rfl::get_if<const std::string>(&sc), nullptr);
  ASSERT_NE(rfl::get_if<std::string>(&sc), nullptr);
  *rfl::get_if<std::string>(&sc) += "!";
  EXPECT_EQ(*rfl::get_if<std::string>(&sc), "mutable!");
}

using Var16 = rfl::Variant<
    TaggedAlt<0>, TaggedAlt<1>, TaggedAlt<2>, TaggedAlt<3>, TaggedAlt<4>,
    TaggedAlt<5>, TaggedAlt<6>, TaggedAlt<7>, TaggedAlt<8>, TaggedAlt<9>,
    TaggedAlt<10>, TaggedAlt<11>, TaggedAlt<12>, TaggedAlt<13>, TaggedAlt<14>,
    TaggedAlt<15>>;

using Var32 = rfl::Variant<
    TaggedAlt<0>, TaggedAlt<1>, TaggedAlt<2>, TaggedAlt<3>, TaggedAlt<4>,
    TaggedAlt<5>, TaggedAlt<6>, TaggedAlt<7>, TaggedAlt<8>, TaggedAlt<9>,
    TaggedAlt<10>, TaggedAlt<11>, TaggedAlt<12>, TaggedAlt<13>, TaggedAlt<14>,
    TaggedAlt<15>, TaggedAlt<16>, TaggedAlt<17>, TaggedAlt<18>, TaggedAlt<19>,
    TaggedAlt<20>, TaggedAlt<21>, TaggedAlt<22>, TaggedAlt<23>, TaggedAlt<24>,
    TaggedAlt<25>, TaggedAlt<26>, TaggedAlt<27>, TaggedAlt<28>, TaggedAlt<29>,
    TaggedAlt<30>, TaggedAlt<31>>;

template <class VariantType, int... Is>
void verify_variant_scale(std::integer_sequence<int, Is...>) {
  auto check_one = []<int I>() {
    VariantType v(TaggedAlt<I>{.value = I * 10 + 3, .label = "alt"});
    EXPECT_EQ(v.index(), I);

    const auto& cv = v;
    ASSERT_NE(rfl::get_if<TaggedAlt<I>>(&v), nullptr);
    ASSERT_NE(rfl::get_if<I>(&cv), nullptr);
    EXPECT_EQ(rfl::get_if<I>(&cv)->value, I * 10 + 3);

    constexpr int other = (I + 1) % static_cast<int>(sizeof...(Is));
    EXPECT_EQ(rfl::get_if<TaggedAlt<other>>(&v), nullptr);
    EXPECT_EQ(rfl::get_if<other>(&cv), nullptr);

    const int visited_const =
        cv.visit([](const auto& alt) { return alt.value; });
    EXPECT_EQ(visited_const, I * 10 + 3);

    v.visit([](auto& alt) { alt.value += 1; });
    EXPECT_EQ(rfl::get_if<I>(&v)->value, I * 10 + 4);

    VariantType copied(v);
    EXPECT_EQ(copied.index(), I);
    EXPECT_EQ(rfl::get_if<I>(&copied)->value, I * 10 + 4);

    VariantType moved(std::move(copied));
    EXPECT_EQ(moved.index(), I);
    const std::string taken = std::move(moved).visit(
        [](auto&& alt) { return std::move(alt.label); });
    EXPECT_EQ(taken, "alt");
  };
  (check_one.template operator()<Is>(), ...);
}

TEST(Variant, scale_16_and_32_alternatives) {
  verify_variant_scale<Var16>(std::make_integer_sequence<int, 16>());
  verify_variant_scale<Var32>(std::make_integer_sequence<int, 32>());
}

using TU16 = rfl::TaggedUnion<
    "tag", TaggedAlt<0>, TaggedAlt<1>, TaggedAlt<2>, TaggedAlt<3>,
    TaggedAlt<4>, TaggedAlt<5>, TaggedAlt<6>, TaggedAlt<7>, TaggedAlt<8>,
    TaggedAlt<9>, TaggedAlt<10>, TaggedAlt<11>, TaggedAlt<12>, TaggedAlt<13>,
    TaggedAlt<14>, TaggedAlt<15>>;

using TU32 = rfl::TaggedUnion<
    "tag", TaggedAlt<0>, TaggedAlt<1>, TaggedAlt<2>, TaggedAlt<3>,
    TaggedAlt<4>, TaggedAlt<5>, TaggedAlt<6>, TaggedAlt<7>, TaggedAlt<8>,
    TaggedAlt<9>, TaggedAlt<10>, TaggedAlt<11>, TaggedAlt<12>, TaggedAlt<13>,
    TaggedAlt<14>, TaggedAlt<15>, TaggedAlt<16>, TaggedAlt<17>, TaggedAlt<18>,
    TaggedAlt<19>, TaggedAlt<20>, TaggedAlt<21>, TaggedAlt<22>, TaggedAlt<23>,
    TaggedAlt<24>, TaggedAlt<25>, TaggedAlt<26>, TaggedAlt<27>, TaggedAlt<28>,
    TaggedAlt<29>, TaggedAlt<30>, TaggedAlt<31>>;

TEST(TaggedUnion, equality_16_and_32_alternatives) {
  const TU16 a0(TaggedAlt<0>{.value = 1, .label = "x"});
  const TU16 b0(TaggedAlt<0>{.value = 1, .label = "x"});
  const TU16 c0(TaggedAlt<0>{.value = 2, .label = "x"});
  const TU16 a15(TaggedAlt<15>{.value = 1, .label = "x"});
  const TU16 b15(TaggedAlt<15>{.value = 1, .label = "x"});
  const TU16 c15(TaggedAlt<15>{.value = 1, .label = "y"});

  EXPECT_TRUE(a0 == b0);
  EXPECT_FALSE(a0 == c0);
  EXPECT_TRUE(a0 != c0);
  EXPECT_FALSE(a0 == a15);
  EXPECT_TRUE(a0 != a15);
  EXPECT_TRUE(a15 == b15);
  EXPECT_FALSE(a15 == c15);

  const TU32 x17(TaggedAlt<17>{.value = 17, .label = "mid"});
  const TU32 y17(TaggedAlt<17>{.value = 17, .label = "mid"});
  const TU32 z17(TaggedAlt<17>{.value = 18, .label = "mid"});
  const TU32 x31(TaggedAlt<31>{.value = 17, .label = "mid"});
  const TU32 y31(TaggedAlt<31>{.value = 17, .label = "mid"});

  EXPECT_TRUE(x17 == y17);
  EXPECT_FALSE(x17 == z17);
  EXPECT_FALSE(x17 == x31);
  EXPECT_TRUE(x31 == y31);

  // Duplicate alternative types with different active indices must not compare
  // equal.
  using DupTU = rfl::TaggedUnion<"tag", TaggedAlt<0>, TaggedAlt<1>, TaggedAlt<0>>;
  DupTU d0;
  d0.variant().emplace<0>(5, "same");
  DupTU d2;
  d2.variant().emplace<2>(5, "same");
  DupTU d2_same;
  d2_same.variant().emplace<2>(5, "same");
  EXPECT_FALSE(d0 == d2);
  EXPECT_TRUE(d2 == d2_same);

  // TaggedUnion::visit and rfl::visit preserve baseline lvalue-reference
  // semantics (including on temporary/rvalue TaggedUnions).
  using SimpleTU = rfl::TaggedUnion<"tag", int, std::string>;
  SimpleTU tu_mut(7);
  const SimpleTU tu_const(7);
  EXPECT_EQ(tu_mut.visit(ValueCategoryProbe{}), 1);
  EXPECT_EQ(tu_const.visit(ValueCategoryProbe{}), 2);
  EXPECT_EQ(std::move(tu_mut).visit(ValueCategoryProbe{}), 1);
  EXPECT_EQ(std::move(tu_const).visit(ValueCategoryProbe{}), 2);
  EXPECT_EQ(rfl::visit(ValueCategoryProbe{}, tu_mut), 1);
  EXPECT_EQ(rfl::visit(ValueCategoryProbe{}, tu_const), 2);
  EXPECT_EQ(rfl::visit(ValueCategoryProbe{}, std::move(tu_mut)), 1);
  EXPECT_EQ(rfl::visit(ValueCategoryProbe{}, std::move(tu_const)), 2);
  SimpleTU(7).visit([](auto& x) { (void)x; });
  rfl::visit([](auto& x) { (void)x; }, SimpleTU(7));

  // Moving payload out of an rvalue TaggedUnion via rfl::visit.
  using MoveOnlyTU = rfl::TaggedUnion<"tag", NonDefault, MoveOnly>;
  MoveOnlyTU mo_tu(MoveOnly(321));
  std::unique_ptr<int> extracted = rfl::visit(
      [](auto&& x) {
        if constexpr (std::is_same_v<std::decay_t<decltype(x)>, MoveOnly>) {
          return std::move(x.ptr);
        } else {
          return std::make_unique<int>(x.value);
        }
      },
      std::move(mo_tu));
  ASSERT_NE(extracted, nullptr);
  EXPECT_EQ(*extracted, 321);
}

}  // namespace test_rfl_variant_core
