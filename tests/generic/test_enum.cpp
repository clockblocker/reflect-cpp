#include <cassert>
#include <cstdint>
#include <rfl.hpp>

#include "write_and_read.hpp"

namespace test_enum {

enum class Color { red, green, blue, yellow };
enum Location { left, centre, right };  // Unscoped enum

enum class Signed64NoZero : int64_t { alpha = 1, beta = 2 };
enum class Unsigned64NoZero : uint64_t { gamma = 1, delta = 2 };
enum UnscopedSigned64NoZero : int64_t { u_alpha = 1, u_beta = 2 };
enum UnscopedUnsigned64NoZero : uint64_t { u_gamma = 1, u_delta = 2 };

struct WideEnums {
  Signed64NoZero s;
  Unsigned64NoZero u;
  UnscopedSigned64NoZero us;
  UnscopedUnsigned64NoZero uu;
};

struct Circle {
  float radius;
  Color color;
  Location location;
};

TEST(generic, test_enum) {
  const auto circle =
      Circle{.radius = 2.0, .color = Color::green, .location = centre};

  write_and_read(circle);
}

TEST(generic, test_enum_64bit_nonzero) {
  EXPECT_EQ(rfl::enum_to_string(Signed64NoZero::alpha), "alpha");
  EXPECT_EQ(rfl::enum_to_string(Signed64NoZero::beta), "beta");
  const auto parsed_s = rfl::string_to_enum<Signed64NoZero>("alpha");
  ASSERT_TRUE(parsed_s.has_value()) << parsed_s.error().what();
  EXPECT_EQ(*parsed_s, Signed64NoZero::alpha);

  EXPECT_EQ(rfl::enum_to_string(Unsigned64NoZero::gamma), "gamma");
  EXPECT_EQ(rfl::enum_to_string(Unsigned64NoZero::delta), "delta");
  const auto parsed_u = rfl::string_to_enum<Unsigned64NoZero>("delta");
  ASSERT_TRUE(parsed_u.has_value()) << parsed_u.error().what();
  EXPECT_EQ(*parsed_u, Unsigned64NoZero::delta);

  EXPECT_EQ(rfl::enum_to_string(u_alpha), "u_alpha");
  EXPECT_EQ(rfl::enum_to_string(u_beta), "u_beta");
  const auto parsed_us = rfl::string_to_enum<UnscopedSigned64NoZero>("u_alpha");
  ASSERT_TRUE(parsed_us.has_value()) << parsed_us.error().what();
  EXPECT_EQ(*parsed_us, u_alpha);

  EXPECT_EQ(rfl::enum_to_string(u_gamma), "u_gamma");
  EXPECT_EQ(rfl::enum_to_string(u_delta), "u_delta");
  const auto parsed_uu =
      rfl::string_to_enum<UnscopedUnsigned64NoZero>("u_delta");
  ASSERT_TRUE(parsed_uu.has_value()) << parsed_uu.error().what();
  EXPECT_EQ(*parsed_uu, u_delta);

  write_and_read(WideEnums{.s = Signed64NoZero::beta,
                           .u = Unsigned64NoZero::gamma,
                           .us = u_beta,
                           .uu = u_gamma});
}

}  // namespace test_enum
