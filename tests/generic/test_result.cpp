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

namespace test_result_typed_error {

TEST(generic, result_same_type_preserves_failure) {
  using Outcome = rfl::Result<int, int>;
  const Outcome failed = rfl::Unexpected<int>(42);
  const auto decoded = rfl::from_generic<Outcome>(rfl::to_generic(failed));
  ASSERT_TRUE(decoded);
  ASSERT_FALSE(*decoded);
  EXPECT_EQ(decoded->error(), 42);

  const auto mapped = failed.transform([](int v) { return v + 1; });
  ASSERT_FALSE(mapped);
  EXPECT_EQ(mapped.error(), 42);
  const auto chained = failed.and_then([](int v) { return Outcome(v + 1); });
  ASSERT_FALSE(chained);
  EXPECT_EQ(chained.error(), 42);
  const auto message =
      failed.transform_error([](int e) { return std::to_string(e); });
  ASSERT_FALSE(message);
  EXPECT_EQ(message.error(), "42");
}

}  // namespace test_result_typed_error
