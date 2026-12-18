#include <gtest/gtest.h>

#include <rfl.hpp>
#include <string>
#include <type_traits>

namespace test_result_cross_assign {

TEST(regression, result_cross_type_assign_error_clears_success) {
  auto ok = rfl::Result<int>(42);
  ASSERT_TRUE(ok);

  const auto err = rfl::Result<long>(rfl::error("fail"));
  ASSERT_FALSE(err);

  ok = err;
  EXPECT_FALSE(ok) << "After assigning an error Result<long> to Result<int>, "
                      "the target should be falsy";
}

}  // namespace test_result_cross_assign

namespace test_result_value_or_return_type {

TEST(regression, result_value_or_returns_value_not_rvalue_ref) {
  using ResultType = rfl::Result<std::string>;
  using ReturnType =
      decltype(std::declval<ResultType&&>().value_or(std::string("default")));
  constexpr bool returns_value = std::is_same_v<ReturnType, std::string>;
  EXPECT_TRUE(returns_value)
      << "Result::value_or(T&&) should return T by value, not T&&. "
         "Returning T&& can create dangling references.";
}

}  // namespace test_result_value_or_return_type

namespace test_result_error_rvalue_return_type {

TEST(regression, result_error_rvalue_qualified_returns_rvalue_ref) {
  using ResultType = rfl::Result<int>;
  using ReturnType = decltype(std::declval<ResultType&&>().error());
  constexpr bool returns_rvalue_ref = std::is_same_v<ReturnType, rfl::Error&&>;
  constexpr bool returns_lvalue_ref = std::is_same_v<ReturnType, rfl::Error&>;
  EXPECT_TRUE(returns_rvalue_ref)
      << "Result::error() && should return Error&&, not Error&. "
         "Currently returns lvalue ref: "
      << returns_lvalue_ref;
}

}  // namespace test_result_error_rvalue_return_type

namespace test_result_throwing_copy_assign {

struct ThrowingMovableProbe {
  static inline int live = 0;
  int tag = 0;
  bool throw_on_copy = false;

  explicit ThrowingMovableProbe(const int _tag = 0,
                                const bool _throw_on_copy = false)
      : tag(_tag), throw_on_copy(_throw_on_copy) {
    ++live;
  }
  ThrowingMovableProbe(ThrowingMovableProbe&& _o) noexcept
      : tag(_o.tag), throw_on_copy(_o.throw_on_copy) {
    ++live;
  }
  ThrowingMovableProbe(const ThrowingMovableProbe& _o)
      : tag(_o.tag), throw_on_copy(_o.throw_on_copy) {
    if (_o.throw_on_copy) {
      throw 42;
    }
    ++live;
  }
  ThrowingMovableProbe& operator=(const ThrowingMovableProbe&) = delete;
  ~ThrowingMovableProbe() { --live; }
};

struct ThrowingCopyOnlyProbe {
  static inline int live = 0;
  int tag = 0;
  bool throw_on_copy = false;

  explicit ThrowingCopyOnlyProbe(const int _tag = 0,
                                 const bool _throw_on_copy = false)
      : tag(_tag), throw_on_copy(_throw_on_copy) {
    ++live;
  }
  ThrowingCopyOnlyProbe(ThrowingCopyOnlyProbe&&) = delete;
  ThrowingCopyOnlyProbe(const ThrowingCopyOnlyProbe& _o)
      : tag(_o.tag), throw_on_copy(_o.throw_on_copy) {
    if (_o.throw_on_copy) {
      throw 99;
    }
    ++live;
  }
  ThrowingCopyOnlyProbe& operator=(const ThrowingCopyOnlyProbe&) = delete;
  ~ThrowingCopyOnlyProbe() { --live; }
};

TEST(regression, result_throwing_copy_assign_preserves_valid_state) {
  ThrowingMovableProbe::live = 0;
  {
    rfl::Result<ThrowingMovableProbe> dest = rfl::error("keep me");
    const rfl::Result<ThrowingMovableProbe> src(
        ThrowingMovableProbe(7, /*throw_on_copy=*/true));
    EXPECT_THROW(dest = src, int);
    EXPECT_FALSE(dest.has_value());
    EXPECT_EQ(dest.error().what(), "keep me");

    // Also test assigning Unexpected<Error> by const lvalue reference.
    const auto u = rfl::error("replaced");
    dest = u;
    EXPECT_FALSE(dest.has_value());
    EXPECT_EQ(dest.error().what(), "replaced");
  }
  EXPECT_EQ(ThrowingMovableProbe::live, 0);

  // Copy-only type: error -> throwing value preserves original error;
  // value -> throwing value leaves destination in a valid error state.
  ThrowingCopyOnlyProbe::live = 0;
  {
    rfl::Result<ThrowingCopyOnlyProbe> dest_err = rfl::error("original");
    const rfl::Result<ThrowingCopyOnlyProbe> src(
        std::in_place, 11, /*throw_on_copy=*/true);
    EXPECT_THROW(dest_err = src, int);
    EXPECT_FALSE(dest_err.has_value());
    EXPECT_EQ(dest_err.error().what(), "original");

    rfl::Result<ThrowingCopyOnlyProbe> dest_val(
        std::in_place, 22, /*throw_on_copy=*/false);
    EXPECT_THROW(dest_val = src, int);
    EXPECT_FALSE(dest_val.has_value());
    EXPECT_EQ(dest_val.error().what(), "");
  }
  EXPECT_EQ(ThrowingCopyOnlyProbe::live, 0);
}

}  // namespace test_result_throwing_copy_assign
