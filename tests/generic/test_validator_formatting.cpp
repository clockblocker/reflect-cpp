#include <gtest/gtest.h>

#include <cstdint>
#include <rfl/AnyOf.hpp>
#include <rfl/Literal.hpp>
#include <rfl/OneOf.hpp>
#include <rfl/PatternValidator.hpp>
#include <rfl/Result.hpp>
#include <rfl/Size.hpp>
#include <rfl/Validator.hpp>
#include <rfl/comparisons.hpp>
#include <string>

namespace test_validator_formatting {

namespace {

rfl::Error prefix_error(const rfl::Error& _err) {
  return rfl::Error("wrapped: " + _err.what());
}

enum class Level : int { low = 1, high = 10 };

}  // namespace

TEST(generic, comparisons_error_messages_integers) {
  const auto eq = rfl::EqualTo<5>::validate(3);
  ASSERT_FALSE(eq);
  EXPECT_EQ(eq.error().what(), "Value expected to be equal to 5, but got 3.");

  const auto min = rfl::Minimum<0>::validate(-7);
  ASSERT_FALSE(min);
  EXPECT_EQ(min.error().what(),
            "Value expected to be greater than or equal to 0, but got -7.");

  const auto emin = rfl::ExclusiveMinimum<10>::validate(10);
  ASSERT_FALSE(emin);
  EXPECT_EQ(emin.error().what(),
            "Value expected to be greater than 10, but got 10.");

  const auto max = rfl::Maximum<100>::validate(101);
  ASSERT_FALSE(max);
  EXPECT_EQ(max.error().what(),
            "Value expected to be less than or equal to 100, but got 101.");

  const auto emax = rfl::ExclusiveMaximum<50>::validate(50);
  ASSERT_FALSE(emax);
  EXPECT_EQ(emax.error().what(),
            "Value expected to be less than 50, but got 50.");

  const auto neq = rfl::NotEqualTo<42>::validate(42);
  ASSERT_FALSE(neq);
  EXPECT_EQ(neq.error().what(),
            "Value expected not to be equal to 42, but got 42.");

  const auto u64 =
      rfl::Minimum<uint64_t{1000000000000ULL}>::validate(uint64_t{999});
  ASSERT_FALSE(u64);
  EXPECT_EQ(
      u64.error().what(),
      "Value expected to be greater than or equal to 1000000000000, but got "
      "999.");
}

TEST(generic, comparisons_error_messages_floating_point) {
  const auto d1 = rfl::Minimum<1.5>::validate(0.25);
  ASSERT_FALSE(d1);
  EXPECT_EQ(d1.error().what(),
            "Value expected to be greater than or equal to 1.5, but got 0.25.");

  const auto d2 = rfl::Maximum<1.0>::validate(2.0);
  ASSERT_FALSE(d2);
  EXPECT_EQ(d2.error().what(),
            "Value expected to be less than or equal to 1, but got 2.");

  const auto f1 = rfl::ExclusiveMinimum<0.0f>::validate(-3.5f);
  ASSERT_FALSE(f1);
  EXPECT_EQ(f1.error().what(),
            "Value expected to be greater than 0, but got -3.5.");

  const auto ld1 = rfl::Maximum<2.5L>::validate(3.25L);
  ASSERT_FALSE(ld1);
  EXPECT_EQ(ld1.error().what(),
            "Value expected to be less than or equal to 2.5, but got 3.25.");
}

TEST(generic, comparisons_error_messages_char_bool_enum) {
  // Plain char formats as a character (matching prior std::stringstream).
  const auto c = rfl::Minimum<'b'>::validate('a');
  ASSERT_FALSE(c);
  EXPECT_EQ(c.error().what(),
            "Value expected to be greater than or equal to b, but got a.");

  // signed char / unsigned char (and int8_t / uint8_t) intentionally format as
  // decimal integers rather than raw characters.
  const auto sc =
      rfl::Minimum<static_cast<signed char>(66)>::validate(
          static_cast<signed char>(65));
  ASSERT_FALSE(sc);
  EXPECT_EQ(sc.error().what(),
            "Value expected to be greater than or equal to 66, but got 65.");

  const auto uc =
      rfl::Maximum<static_cast<unsigned char>(96)>::validate(
          static_cast<unsigned char>(97));
  ASSERT_FALSE(uc);
  EXPECT_EQ(uc.error().what(),
            "Value expected to be less than or equal to 96, but got 97.");

  const auto i8 = rfl::Minimum<int8_t{10}>::validate(int8_t{-5});
  ASSERT_FALSE(i8);
  EXPECT_EQ(i8.error().what(),
            "Value expected to be greater than or equal to 10, but got -5.");

  const auto u8 = rfl::Maximum<uint8_t{100}>::validate(uint8_t{200});
  ASSERT_FALSE(u8);
  EXPECT_EQ(u8.error().what(),
            "Value expected to be less than or equal to 100, but got 200.");

  const auto b = rfl::EqualTo<true>::validate(false);
  ASSERT_FALSE(b);
  EXPECT_EQ(b.error().what(), "Value expected to be equal to 1, but got 0.");

  const auto e = rfl::Minimum<Level::high>::validate(Level::low);
  ASSERT_FALSE(e);
  EXPECT_EQ(e.error().what(),
            "Value expected to be greater than or equal to 10, but got 1.");
}

TEST(generic, any_of_and_one_of_error_messages) {
  using Any = rfl::AnyOf<rfl::EqualTo<1>, rfl::EqualTo<2>>;
  const auto any_res = Any::validate(3);
  ASSERT_FALSE(any_res);
  EXPECT_EQ(
      any_res.error().what(),
      "Expected at least one of the following validations to pass, but none of "
      "them did:\n"
      "1) Value expected to be equal to 1, but got 3.\n"
      "2) Value expected to be equal to 2, but got 3.");

  using One = rfl::OneOf<rfl::EqualTo<1>, rfl::EqualTo<2>>;
  const auto one_res = One::validate(3);
  ASSERT_FALSE(one_res);
  EXPECT_EQ(one_res.error().what(),
            "Expected exactly 1 out of 2 validations to pass, but 0 of them "
            "did. The following errors were generated: \n"
            "1) Value expected to be equal to 1, but got 3.\n"
            "2) Value expected to be equal to 2, but got 3.");
}

TEST(generic, pattern_validator_and_size_error_messages) {
  using Digits = rfl::PatternValidator<R"(^[0-9]+$)", "Digits">;
  const auto pat_res = Digits::validate("abc");
  ASSERT_FALSE(pat_res);
  EXPECT_EQ(pat_res.error().what(),
            "String 'abc' did not match format 'Digits': '^[0-9]+$'.");

  using NonEmpty = rfl::Size<rfl::Minimum<1>>;
  const auto size_res = NonEmpty::validate(std::string{});
  ASSERT_FALSE(size_res);
  EXPECT_EQ(size_res.error().what(),
            "Size validation failed: Value expected to be greater than or "
            "equal to 1, but got 0.");
}

TEST(generic, validator_and_literal_std_hash) {
  using Positive = rfl::Validator<int, rfl::Minimum<1>>;
  const Positive p(42);
  EXPECT_EQ(std::hash<Positive>{}(p), std::hash<int>{}(42));

  using Color = rfl::Literal<"red", "green", "blue">;
  const Color c = Color::make<"green">();
  EXPECT_EQ(std::hash<Color>{}(c),
            std::hash<int>{}(static_cast<int>(c.value())));
}

TEST(generic, result_transform_error) {
  const rfl::Result<int> err_lval = rfl::error("boom");
  const auto t1 = err_lval.transform_error(prefix_error);
  ASSERT_FALSE(t1);
  EXPECT_EQ(t1.error().what(), "wrapped: boom");

  const auto t2 = rfl::Result<int>(rfl::error("boom"))
                      .transform_error([](const rfl::Error& _e) {
                        return rfl::Error("lambda: " + _e.what());
                      });
  ASSERT_FALSE(t2);
  EXPECT_EQ(t2.error().what(), "lambda: boom");

  const rfl::Result<int> ok_lval(7);
  const auto t3 = ok_lval.transform_error(prefix_error);
  ASSERT_TRUE(t3);
  EXPECT_EQ(*t3, 7);

  const auto t4 = rfl::Result<int>(9).transform_error(prefix_error);
  ASSERT_TRUE(t4);
  EXPECT_EQ(*t4, 9);
}

}  // namespace test_validator_formatting
