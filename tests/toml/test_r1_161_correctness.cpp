#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/toml.hpp>
#include <stdexcept>
#include <string>

namespace test_toml_r1_161_correctness {

struct CountedInt {
  using ReflectionType = int;
  inline static int read_calls = 0;

  int value = 0;

  CountedInt() = default;
  CountedInt(int _v) : value(_v) {
    ++read_calls;
    if (_v < 0) {
      throw std::runtime_error("negative value rejected");
    }
  }

  ReflectionType reflection() const { return value; }
};

struct ThreeFields {
  CountedInt a;
  CountedInt b;
  CountedInt c;
};

TEST(toml_r1_161, fail_fast_stops_object_iteration_after_first_error) {
  const std::string input = "a = -1\nb = 2\nc = 3\n";

  CountedInt::read_calls = 0;
  const auto all_err = rfl::toml::read<ThreeFields>(input);
  EXPECT_FALSE(all_err);
  EXPECT_EQ(CountedInt::read_calls, 3);

  CountedInt::read_calls = 0;
  const auto ff_err = rfl::toml::read<ThreeFields, rfl::FailFast>(input);
  EXPECT_FALSE(ff_err);
  EXPECT_EQ(CountedInt::read_calls, 1);
}

}  // namespace test_toml_r1_161_correctness
