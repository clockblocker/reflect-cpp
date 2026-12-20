#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/from_generic.hpp>
#include <rfl/to_generic.hpp>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace test_wrapper_noexcept_and_const_default {

struct ThrowingMove {
  int x = 0;
  bool throw_on_move = false;
  ThrowingMove() noexcept = default;
  explicit ThrowingMove(int v, bool t = false) noexcept
      : x(v), throw_on_move(t) {}
  ThrowingMove(const ThrowingMove& o) : x(o.x), throw_on_move(o.throw_on_move) {
    if (throw_on_move) throw std::runtime_error("copy boom");
  }
  ThrowingMove(ThrowingMove&& o) noexcept(false)
      : x(o.x), throw_on_move(o.throw_on_move) {
    if (throw_on_move) throw std::runtime_error("move boom");
  }
  ThrowingMove& operator=(const ThrowingMove& o) = default;
  ThrowingMove& operator=(ThrowingMove&& o) noexcept(false) {
    if (o.throw_on_move) throw std::runtime_error("move-assign boom");
    x = o.x;
    throw_on_move = o.throw_on_move;
    return *this;
  }
};

static_assert(
    !std::is_nothrow_move_constructible_v<rfl::Rename<"a", ThrowingMove>>);
static_assert(
    !std::is_nothrow_move_constructible_v<rfl::DefaultVal<ThrowingMove>>);
static_assert(
    !std::is_nothrow_move_constructible_v<rfl::Description<"d", ThrowingMove>>);
static_assert(!std::is_nothrow_move_constructible_v<
              rfl::Deprecated<"d", "x", ThrowingMove>>);
static_assert(
    !std::is_nothrow_move_constructible_v<rfl::Positional<ThrowingMove>>);
static_assert(
    !std::is_nothrow_move_constructible_v<rfl::Short<"s", ThrowingMove>>);
static_assert(
    !std::is_nothrow_move_constructible_v<rfl::Variant<int, ThrowingMove>>);
static_assert(
    !std::is_nothrow_move_assignable_v<rfl::Variant<int, ThrowingMove>>);
static_assert(!std::is_nothrow_assignable_v<rfl::Variant<int, ThrowingMove>&,
                                            ThrowingMove&&>);
static_assert(!noexcept(std::declval<rfl::Variant<int, ThrowingMove>&>().swap(
    std::declval<rfl::Variant<int, ThrowingMove>&>())));

static_assert(
    std::is_nothrow_move_constructible_v<rfl::Rename<"a", std::string>>);
static_assert(
    std::is_nothrow_move_constructible_v<rfl::DefaultVal<std::string>>);
static_assert(
    std::is_nothrow_move_constructible_v<rfl::Description<"d", std::string>>);
static_assert(std::is_nothrow_move_constructible_v<
              rfl::Deprecated<"d", "x", std::string>>);
static_assert(
    std::is_nothrow_move_constructible_v<rfl::Positional<std::string>>);
static_assert(
    std::is_nothrow_move_constructible_v<rfl::Short<"s", std::string>>);
static_assert(
    std::is_nothrow_move_constructible_v<rfl::Variant<int, std::string>>);
static_assert(
    std::is_nothrow_move_assignable_v<rfl::Variant<int, std::string>>);
static_assert(noexcept(std::declval<rfl::Variant<int, std::string>&>().swap(
    std::declval<rfl::Variant<int, std::string>&>())));
static_assert(std::is_nothrow_move_constructible_v<rfl::Generic>);

TEST(generic, wrapper_and_variant_throwing_move_propagates_exception) {
  rfl::Rename<"a", ThrowingMove> r(ThrowingMove(1, false));
  r.value().throw_on_move = true;
  EXPECT_THROW(([&]() {
                 auto r2 = std::move(r);
                 (void)r2;
               }()),
               std::runtime_error);

  rfl::Variant<int, ThrowingMove> v(ThrowingMove(2, false));
  rfl::get<ThrowingMove>(v).throw_on_move = true;
  EXPECT_THROW(([&]() {
                 auto v2 = std::move(v);
                 (void)v2;
               }()),
               std::runtime_error);

  // W3C-7: copy ctor (copy_from_type), move-assign (Variant&& & T&&), and swap
  // must propagate exceptions rather than calling std::terminate().
  const ThrowingMove tm_copy(3, true);
  EXPECT_THROW(([&]() {
                 rfl::Variant<int, ThrowingMove> vc(tm_copy);
                 (void)vc;
               }()),
               std::runtime_error);

  {
    rfl::Variant<int, ThrowingMove> dst(1);
    ThrowingMove src(4, true);
    EXPECT_THROW(dst = std::move(src), std::runtime_error);
  }
  {
    rfl::Variant<int, ThrowingMove> dst(1);
    rfl::Variant<int, ThrowingMove> src(ThrowingMove(5, false));
    rfl::get<ThrowingMove>(src).throw_on_move = true;
    EXPECT_THROW(dst = std::move(src), std::runtime_error);
  }
  {
    rfl::Variant<int, ThrowingMove> a(ThrowingMove(6, false));
    rfl::Variant<int, ThrowingMove> b(7);
    rfl::get<ThrowingMove>(a).throw_on_move = true;
    EXPECT_THROW(a.swap(b), std::runtime_error);
  }
}

struct NonTrivialThrow {
  inline static int live_count = 0;
  std::string payload;
  int throw_after_moves = 0;

  explicit NonTrivialThrow(std::string p, int t = 0)
      : payload(std::move(p)), throw_after_moves(t) {
    ++live_count;
  }
  NonTrivialThrow(const NonTrivialThrow& o)
      : payload(o.payload), throw_after_moves(o.throw_after_moves) {
    if (throw_after_moves == 1) throw std::runtime_error("nt copy boom");
    ++live_count;
  }
  NonTrivialThrow(NonTrivialThrow&& o) noexcept(false)
      : payload(std::move(o.payload)),
        throw_after_moves(o.throw_after_moves > 1 ? o.throw_after_moves - 1
                                                  : o.throw_after_moves) {
    if (o.throw_after_moves == 1) throw std::runtime_error("nt move boom");
    ++live_count;
  }
  ~NonTrivialThrow() { --live_count; }
};

TEST(generic, variant_valueless_by_exception_no_double_free_or_leak) {
  NonTrivialThrow::live_count = 0;
  const std::string kLongStr(64, 'A');
  const std::string kLongAlt(64, 'B');

  // 1a. Throwing on initial temporary materialization preserves prior value
  // (strong exception safety, no heap-subobject UAF, no leak).
  {
    rfl::Variant<std::string, NonTrivialThrow> dst(kLongStr);
    NonTrivialThrow src(kLongAlt, 1);
    EXPECT_THROW(dst = std::move(src), std::runtime_error);
    EXPECT_FALSE(dst.valueless_by_exception());
    EXPECT_EQ(rfl::get<std::string>(dst), kLongStr);
  }
  EXPECT_EQ(NonTrivialThrow::live_count, 0);

  // 1b. Throwing on placement into storage after destroy leaves dst valueless
  // without double-free or leak.
  {
    rfl::Variant<std::string, NonTrivialThrow> dst(kLongStr);
    NonTrivialThrow src(kLongAlt, 2);
    EXPECT_THROW(dst = std::move(src), std::runtime_error);
    EXPECT_TRUE(dst.valueless_by_exception());
    EXPECT_EQ(rfl::get_if<std::string>(&dst), nullptr);
    EXPECT_EQ(rfl::get_if<NonTrivialThrow>(&dst), nullptr);
    EXPECT_FALSE(rfl::holds_alternative<std::string>(dst));
    EXPECT_FALSE(rfl::holds_alternative<NonTrivialThrow>(dst));
    EXPECT_THROW((void)rfl::get<std::string>(dst), std::runtime_error);
    EXPECT_THROW(dst.visit([](const auto&) {}), std::runtime_error);
    // Copying/moving from a valueless variant stays safely valueless.
    rfl::Variant<std::string, NonTrivialThrow> copy_v(dst);
    EXPECT_TRUE(copy_v.valueless_by_exception());
    rfl::Variant<std::string, NonTrivialThrow> move_v(std::move(copy_v));
    EXPECT_TRUE(move_v.valueless_by_exception());
    // Recovery via assignment works cleanly.
    dst = std::string(64, 'R');
    EXPECT_FALSE(dst.valueless_by_exception());
    EXPECT_EQ(rfl::get<std::string>(dst), std::string(64, 'R'));
  }
  EXPECT_EQ(NonTrivialThrow::live_count, 0);

  // 2. Throwing operator=(Variant&&) after destroy leaves dst valueless
  // without double-free.
  {
    rfl::Variant<std::string, NonTrivialThrow> dst(kLongStr);
    rfl::Variant<std::string, NonTrivialThrow> src(
        NonTrivialThrow(kLongAlt, 0));
    rfl::get<NonTrivialThrow>(src).throw_after_moves = 2;
    EXPECT_THROW(dst = std::move(src), std::runtime_error);
    EXPECT_TRUE(dst.valueless_by_exception());
  }
  EXPECT_EQ(NonTrivialThrow::live_count, 0);

  // 3. Successful swap destroys moved-from alternative (no leak) and swaps.
  {
    rfl::Variant<std::string, NonTrivialThrow> a(NonTrivialThrow(kLongAlt, 0));
    rfl::Variant<std::string, NonTrivialThrow> b(kLongStr);
    a.swap(b);
    EXPECT_EQ(rfl::get<std::string>(a), kLongStr);
    EXPECT_EQ(rfl::get<NonTrivialThrow>(b).payload, kLongAlt);
    std::swap(a, b);
    EXPECT_EQ(rfl::get<NonTrivialThrow>(a).payload, kLongAlt);
    EXPECT_EQ(rfl::get<std::string>(b), kLongStr);
  }
  EXPECT_EQ(NonTrivialThrow::live_count, 0);

  // 4. Throwing swap when moving b -> a leaves a valueless (no leak/UB).
  {
    rfl::Variant<std::string, NonTrivialThrow> a(kLongStr);
    rfl::Variant<std::string, NonTrivialThrow> b(NonTrivialThrow(kLongAlt, 0));
    rfl::get<NonTrivialThrow>(b).throw_after_moves = 1;
    EXPECT_THROW(a.swap(b), std::runtime_error);
    EXPECT_TRUE(a.valueless_by_exception());
  }
  EXPECT_EQ(NonTrivialThrow::live_count, 0);

  // 5. Throwing emplace leaves dst valueless without double-free.
  {
    rfl::Variant<std::string, NonTrivialThrow> dst(kLongStr);
    EXPECT_THROW(dst.emplace<NonTrivialThrow>(kLongAlt, 1), std::runtime_error);
    EXPECT_TRUE(dst.valueless_by_exception());
  }
  EXPECT_EQ(NonTrivialThrow::live_count, 0);

  // 6. Self-alias & subobject-alias lvalue / rvalue assignments (no ASan UAF).
  {
    rfl::Variant<int, std::string> v(std::string(128, 'Z'));
    std::string& ref = rfl::get<std::string>(v);
    v = ref;
    EXPECT_EQ(rfl::get<std::string>(v), std::string(128, 'Z'));

    v = std::move(rfl::get<std::string>(v));
    EXPECT_EQ(rfl::get<std::string>(v), std::string(128, 'Z'));
  }
  {
    struct Wrap {
      std::string s;
    };
    rfl::Variant<Wrap, std::string> v(Wrap{std::string(128, 'Q')});
    v = rfl::get<Wrap>(v).s;
    EXPECT_EQ(rfl::get<std::string>(v), std::string(128, 'Q'));

    rfl::Variant<Wrap, std::string> v2(Wrap{std::string(128, 'R')});
    v2 = std::move(rfl::get<Wrap>(v2).s);
    EXPECT_EQ(rfl::get<std::string>(v2), std::string(128, 'R'));
  }

  // 7. Non-const lvalue throwing copy preserves strong exception safety.
  {
    struct ThrowCopy {
      std::string s;
      ThrowCopy() = default;
      ThrowCopy(const ThrowCopy&) { throw std::runtime_error("copy boom"); }
      ThrowCopy(ThrowCopy&&) noexcept = default;
    };
    rfl::Variant<std::string, ThrowCopy> v(kLongStr);
    ThrowCopy m;
    EXPECT_THROW(v = m, std::runtime_error);
    EXPECT_FALSE(v.valueless_by_exception());
    EXPECT_EQ(rfl::get<std::string>(v), kLongStr);
  }

  // 8. TaggedUnion::operator== returns true on two valueless instances.
  {
    struct TagA {
      std::string s;
      bool operator==(const TagA&) const = default;
    };
    struct TagB {
      NonTrivialThrow v;
      bool operator==(const TagB& _o) const {
        return v.payload == _o.v.payload;
      }
    };
    using TU = rfl::TaggedUnion<"t", TagA, TagB>;
    TU a(TagA{kLongStr});
    TU b(TagA{kLongStr});
    TagB tb_a{NonTrivialThrow(kLongAlt, 0)};
    tb_a.v.throw_after_moves = 2;
    TagB tb_b{NonTrivialThrow(kLongAlt, 0)};
    tb_b.v.throw_after_moves = 2;
    EXPECT_THROW(a.variant() = std::move(tb_a), std::runtime_error);
    EXPECT_THROW(b.variant() = std::move(tb_b), std::runtime_error);
    ASSERT_TRUE(a.variant().valueless_by_exception());
    ASSERT_TRUE(b.variant().valueless_by_exception());
    EXPECT_TRUE(a == b);
    TU c(TagA{kLongStr});
    EXPECT_FALSE(a == c);
  }
  EXPECT_EQ(NonTrivialThrow::live_count, 0);
}

struct ConstFieldWithDefault {
  const int fixed = 42;
  int dyn = 7;
};

TEST(generic, view_reader_with_default_const_field_no_ub) {
  {
    rfl::Generic::Object obj;
    obj["dyn"] = 99;
    const auto res =
        rfl::from_generic<ConstFieldWithDefault, rfl::DefaultIfMissing>(
            rfl::Generic(std::move(obj)));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res->fixed, 42);
    EXPECT_EQ(res->dyn, 99);
  }
  {
    // W3C-8: pass "fixed" explicitly so ViewReaderWithDefault::move_to's
    // const-field reconstruction path is exercised at runtime.
    rfl::Generic::Object obj;
    obj["fixed"] = 123;
    obj["dyn"] = 456;
    const auto res =
        rfl::from_generic<ConstFieldWithDefault, rfl::DefaultIfMissing>(
            rfl::Generic(std::move(obj)));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res->fixed, 123);
    EXPECT_EQ(res->dyn, 456);
  }
}

}  // namespace test_wrapper_noexcept_and_const_default
