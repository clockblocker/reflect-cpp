#include <gtest/gtest.h>

#include <rfl.hpp>
#include <string>
#include <type_traits>
#include <utility>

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

namespace test_result_error_noexcept {

static_assert(noexcept(rfl::error(std::declval<std::string&&>())));
static_assert(noexcept(rfl::error(std::declval<rfl::Error&&>())));
static_assert(!noexcept(rfl::error(std::declval<const std::string&>())));
static_assert(!noexcept(rfl::error(std::declval<const rfl::Error&>())));
static_assert(!noexcept(std::declval<rfl::Result<int>&>() =
                            std::declval<const rfl::Unexpected<rfl::Error>&>()));

TEST(regression, result_error_rvalue_overloads_are_noexcept) {
  auto u1 = rfl::error(std::string("from-rvalue-string"));
  EXPECT_EQ(u1.error().what(), "from-rvalue-string");

  auto u2 = rfl::error(rfl::Error("from-rvalue-error"));
  EXPECT_EQ(u2.error().what(), "from-rvalue-error");
}

}  // namespace test_result_error_noexcept

#if defined(__cpp_exceptions) || defined(__EXCEPTIONS) || defined(_CPPUNWIND)

namespace test_result_throwing_copy_assign {

struct ThrowingCopyAssignProbe {
  static inline int live = 0;
  int tag = 0;
  bool throw_on_copy = false;
  bool throw_on_assign = false;

  explicit ThrowingCopyAssignProbe(const int _tag = 0,
                                   const bool _throw_on_copy = false,
                                   const bool _throw_on_assign = false)
      : tag(_tag),
        throw_on_copy(_throw_on_copy),
        throw_on_assign(_throw_on_assign) {
    ++live;
  }
  ThrowingCopyAssignProbe(ThrowingCopyAssignProbe&& _o) noexcept
      : tag(_o.tag),
        throw_on_copy(_o.throw_on_copy),
        throw_on_assign(_o.throw_on_assign) {
    ++live;
  }
  ThrowingCopyAssignProbe(const ThrowingCopyAssignProbe& _o)
      : tag(_o.tag),
        throw_on_copy(_o.throw_on_copy),
        throw_on_assign(_o.throw_on_assign) {
    if (_o.throw_on_copy) {
      throw 17;
    }
    ++live;
  }
  ThrowingCopyAssignProbe& operator=(const ThrowingCopyAssignProbe& _o) {
    if (_o.throw_on_assign) {
      throw 19;
    }
    tag = _o.tag;
    throw_on_copy = _o.throw_on_copy;
    throw_on_assign = _o.throw_on_assign;
    return *this;
  }
  ~ThrowingCopyAssignProbe() { --live; }
};

struct ThrowingCopyOnlyAssignableProbe {
  static inline int live = 0;
  int tag = 0;
  bool throw_on_copy = false;
  bool throw_on_assign = false;

  explicit ThrowingCopyOnlyAssignableProbe(const int _tag = 0,
                                           const bool _throw_on_copy = false,
                                           const bool _throw_on_assign = false)
      : tag(_tag),
        throw_on_copy(_throw_on_copy),
        throw_on_assign(_throw_on_assign) {
    ++live;
  }
  ThrowingCopyOnlyAssignableProbe(ThrowingCopyOnlyAssignableProbe&&) = delete;
  ThrowingCopyOnlyAssignableProbe(const ThrowingCopyOnlyAssignableProbe& _o)
      : tag(_o.tag),
        throw_on_copy(_o.throw_on_copy),
        throw_on_assign(_o.throw_on_assign) {
    if (_o.throw_on_copy) {
      throw 29;
    }
    ++live;
  }
  ThrowingCopyOnlyAssignableProbe& operator=(
      const ThrowingCopyOnlyAssignableProbe& _o) {
    if (_o.throw_on_assign) {
      throw 31;
    }
    tag = _o.tag;
    throw_on_copy = _o.throw_on_copy;
    throw_on_assign = _o.throw_on_assign;
    return *this;
  }
  ~ThrowingCopyOnlyAssignableProbe() { --live; }
};

TEST(regression, result_copy_assign_transitions_and_exception_safety) {
  ThrowingCopyAssignProbe::live = 0;
  {
    // Value -> Value (succeeding, throwing, self-assign)
    rfl::Result<ThrowingCopyAssignProbe> a(ThrowingCopyAssignProbe(1));
    const rfl::Result<ThrowingCopyAssignProbe> b(ThrowingCopyAssignProbe(2));
    a = b;
    ASSERT_TRUE(a.has_value());
    EXPECT_EQ(a->tag, 2);

    const rfl::Result<ThrowingCopyAssignProbe> throwing_assign(
        ThrowingCopyAssignProbe(3, /*throw_on_copy=*/false,
                                /*throw_on_assign=*/true));
    EXPECT_THROW(a = throwing_assign, int);
    ASSERT_TRUE(a.has_value());
    EXPECT_EQ(a->tag, 2);

    const auto& self_val = a;
    a = self_val;
    ASSERT_TRUE(a.has_value());
    EXPECT_EQ(a->tag, 2);

    // Value -> Error
    const rfl::Result<ThrowingCopyAssignProbe> err1 = rfl::error("err-1");
    a = err1;
    ASSERT_FALSE(a.has_value());
    EXPECT_EQ(a.error().what(), "err-1");

    // Error -> Error (self-assign and replacement)
    const auto& self_err = a;
    a = self_err;
    ASSERT_FALSE(a.has_value());
    EXPECT_EQ(a.error().what(), "err-1");

    const rfl::Result<ThrowingCopyAssignProbe> err2 = rfl::error("err-2");
    a = err2;
    ASSERT_FALSE(a.has_value());
    EXPECT_EQ(a.error().what(), "err-2");

    // Error -> Value (throwing copy preserves original error)
    const rfl::Result<ThrowingCopyAssignProbe> throwing_copy(
        ThrowingCopyAssignProbe(4, /*throw_on_copy=*/true));
    EXPECT_THROW(a = throwing_copy, int);
    ASSERT_FALSE(a.has_value());
    EXPECT_EQ(a.error().what(), "err-2");

    // Error -> Value (succeeding)
    a = b;
    ASSERT_TRUE(a.has_value());
    EXPECT_EQ(a->tag, 2);

    // Value -> Unexpected<Error> lvalue and Error -> Unexpected<Error> lvalue
    const auto u1 = rfl::error("unexp-1");
    a = u1;
    ASSERT_FALSE(a.has_value());
    EXPECT_EQ(a.error().what(), "unexp-1");

    const auto u2 = rfl::error("unexp-2");
    a = u2;
    ASSERT_FALSE(a.has_value());
    EXPECT_EQ(a.error().what(), "unexp-2");
  }
  EXPECT_EQ(ThrowingCopyAssignProbe::live, 0);

  // Copy-only (move-deleted) copy-assignable type: Err -> throwing T restores
  // original error; T -> throwing T preserves original value.
  ThrowingCopyOnlyAssignableProbe::live = 0;
  {
    const ThrowingCopyOnlyAssignableProbe seed(10);
    rfl::Result<ThrowingCopyOnlyAssignableProbe> src(seed);
    src->throw_on_copy = true;
    src->throw_on_assign = true;

    rfl::Result<ThrowingCopyOnlyAssignableProbe> dest_err =
        rfl::error("keep-copy-only-err");
    EXPECT_THROW(dest_err = src, int);
    ASSERT_FALSE(dest_err.has_value());
    EXPECT_EQ(dest_err.error().what(), "keep-copy-only-err");

    const ThrowingCopyOnlyAssignableProbe init(20);
    rfl::Result<ThrowingCopyOnlyAssignableProbe> dest_val(init);
    EXPECT_THROW(dest_val = src, int);
    ASSERT_TRUE(dest_val.has_value());
    EXPECT_EQ(dest_val->tag, 20);
  }
  EXPECT_EQ(ThrowingCopyOnlyAssignableProbe::live, 0);
}

#ifndef REFLECTCPP_USE_STD_EXPECTED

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

    // Value -> throwing value on non-copy-assignable nothrow-movable type
    // preserves original value.
    rfl::Result<ThrowingMovableProbe> dest_val(ThrowingMovableProbe(20));
    EXPECT_THROW(dest_val = src, int);
    ASSERT_TRUE(dest_val.has_value());
    EXPECT_EQ(dest_val->tag, 20);

    // Value -> non-throwing value succeeds.
    const rfl::Result<ThrowingMovableProbe> good_src(ThrowingMovableProbe(30));
    dest_val = good_src;
    ASSERT_TRUE(dest_val.has_value());
    EXPECT_EQ(dest_val->tag, 30);

    // Also test assigning Unexpected<Error> by const lvalue reference.
    const auto u = rfl::error("replaced");
    dest = u;
    EXPECT_FALSE(dest.has_value());
    EXPECT_EQ(dest.error().what(), "replaced");

    dest_val = u;
    EXPECT_FALSE(dest_val.has_value());
    EXPECT_EQ(dest_val.error().what(), "replaced");
  }
  EXPECT_EQ(ThrowingMovableProbe::live, 0);

  // Copy-only non-copy-assignable type: error -> throwing value preserves
  // original error; value -> throwing value leaves destination in a valid
  // empty error state.
  ThrowingCopyOnlyProbe::live = 0;
  {
    const ThrowingCopyOnlyProbe seed(11, /*throw_on_copy=*/false);
    rfl::Result<ThrowingCopyOnlyProbe> src(seed);
    src->throw_on_copy = true;

    rfl::Result<ThrowingCopyOnlyProbe> dest_err = rfl::error("original");
    EXPECT_THROW(dest_err = src, int);
    EXPECT_FALSE(dest_err.has_value());
    EXPECT_EQ(dest_err.error().what(), "original");

    const ThrowingCopyOnlyProbe init(22, /*throw_on_copy=*/false);
    rfl::Result<ThrowingCopyOnlyProbe> dest_val(init);
    EXPECT_THROW(dest_val = src, int);
    EXPECT_FALSE(dest_val.has_value());
    EXPECT_EQ(dest_val.error().what(), "");

    const ThrowingCopyOnlyProbe good(33, /*throw_on_copy=*/false);
    const rfl::Result<ThrowingCopyOnlyProbe> good_src(good);
    dest_val = good_src;
    ASSERT_TRUE(dest_val.has_value());
    EXPECT_EQ(dest_val->tag, 33);
  }
  EXPECT_EQ(ThrowingCopyOnlyProbe::live, 0);
}

#endif  // !REFLECTCPP_USE_STD_EXPECTED

}  // namespace test_result_throwing_copy_assign

#endif  // exceptions enabled
