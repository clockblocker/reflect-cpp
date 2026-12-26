#include <gtest/gtest.h>

#include <rfl/internal/cpp20/Result.hpp>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace test_result_exception_safety {

struct NonMovableValue {
  int v;
  explicit NonMovableValue(int _v) : v(_v) {}
  NonMovableValue(const NonMovableValue&) = delete;
  NonMovableValue(NonMovableValue&&) = delete;
  NonMovableValue& operator=(const NonMovableValue&) = delete;
  NonMovableValue& operator=(NonMovableValue&&) = delete;
};

struct ThrowingMoveValue {
  inline static int live_count = 0;
  inline static bool throw_on_move_ctor = false;
  int v;

  explicit ThrowingMoveValue(int _v) : v(_v) { ++live_count; }
  ThrowingMoveValue(const ThrowingMoveValue& _o) : v(_o.v) { ++live_count; }
  ThrowingMoveValue(ThrowingMoveValue&& _o) : v(_o.v) {
    if (throw_on_move_ctor) {
      throw std::runtime_error("move-ctor-boom");
    }
    ++live_count;
  }
  ThrowingMoveValue& operator=(const ThrowingMoveValue& _o) {
    v = _o.v;
    return *this;
  }
  ThrowingMoveValue& operator=(ThrowingMoveValue&& _o) {
    v = _o.v;
    return *this;
  }
  ~ThrowingMoveValue() { --live_count; }
};

TEST(generic, test_cpp20_result_from_factory_in_place) {
  using R = rfl::internal::cpp20::Result<NonMovableValue>;
  R ok(rfl::internal::cpp20::FromFactoryTag{},
       []() { return NonMovableValue(42); });
  ASSERT_TRUE(ok.has_value());
  EXPECT_EQ(ok.value().v, 42);

  EXPECT_THROW(
      (void)R(rfl::internal::cpp20::FromFactoryTag{},
              []() -> NonMovableValue {
                throw std::runtime_error("factory-boom");
              }),
      std::runtime_error);
}

TEST(generic, test_cpp20_result_throwing_move_assign_rollback) {
  using R = rfl::internal::cpp20::Result<ThrowingMoveValue>;
  static_assert(!std::is_nothrow_move_constructible_v<R>);
  static_assert(!std::is_nothrow_move_assignable_v<R>);

  ThrowingMoveValue::live_count = 0;
  ThrowingMoveValue::throw_on_move_ctor = false;
  {
    R dst(rfl::internal::cpp20::Unexpected<rfl::internal::Error>(
        rfl::internal::Error("original-err")));
    R src(ThrowingMoveValue(7));
    ASSERT_EQ(ThrowingMoveValue::live_count, 1);

    ThrowingMoveValue::throw_on_move_ctor = true;
    EXPECT_THROW(dst = std::move(src), std::runtime_error);
    ThrowingMoveValue::throw_on_move_ctor = false;

    EXPECT_FALSE(dst.has_value());
    EXPECT_EQ(dst.error().what(), "original-err");
    EXPECT_EQ(ThrowingMoveValue::live_count, 1);
  }
  EXPECT_EQ(ThrowingMoveValue::live_count, 0);
}

TEST(generic, test_cpp20_result_const_unexpected_and_converting_assign) {
  using R = rfl::internal::cpp20::Result<int>;
  R r(10);
  const rfl::internal::cpp20::Unexpected<rfl::internal::Error> err(
      rfl::internal::Error("copied-err"));
  r = err;
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().what(), "copied-err");

  const rfl::internal::cpp20::Result<short> r_short(static_cast<short>(123));
  r = r_short;
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(r.value(), 123);
}

}  // namespace test_result_exception_safety
