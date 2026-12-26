#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/avro.hpp>
#include <stdexcept>

namespace test_avro_r1_161_correctness {

struct CountedInt {
  using ReflectionType = int;
  inline static int read_calls = 0;
  inline static bool reject_negative = false;

  int value = 0;

  CountedInt() = default;
  CountedInt(int _v) : value(_v) {
    if (reject_negative) {
      ++read_calls;
      if (_v < 0) {
        throw std::runtime_error("negative value rejected");
      }
    }
  }

  ReflectionType reflection() const { return value; }
};

struct ThreeFields {
  CountedInt a;
  CountedInt b;
  CountedInt c;
};

TEST(avro_r1_161, fail_fast_stops_object_iteration_after_first_error) {
  CountedInt::reject_negative = false;
  const ThreeFields sample{CountedInt{-1}, CountedInt{2}, CountedInt{3}};
  const auto bytes = rfl::avro::write(sample);

  CountedInt::reject_negative = true;

  CountedInt::read_calls = 0;
  const auto all_err = rfl::avro::read<ThreeFields>(bytes);
  EXPECT_FALSE(all_err);
  EXPECT_EQ(CountedInt::read_calls, 3);

  CountedInt::read_calls = 0;
  const auto ff_err = rfl::avro::read<ThreeFields, rfl::FailFast>(bytes);
  EXPECT_FALSE(ff_err);
  EXPECT_EQ(CountedInt::read_calls, 1);

  CountedInt::reject_negative = false;
}

}  // namespace test_avro_r1_161_correctness
