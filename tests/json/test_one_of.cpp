#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

#include "write_and_read.hpp"

namespace test_one_of {

using Age =
    rfl::Validator<unsigned int,
                   rfl::OneOf<rfl::AllOf<rfl::Minimum<0>, rfl::Maximum<10>>,
                              rfl::AllOf<rfl::Minimum<40>, rfl::Maximum<130>>>>;

struct Person {
  rfl::Rename<"firstName", std::string> first_name;
  rfl::Rename<"lastName", std::string> last_name;
  Age age;
};

TEST(json, test_one_of) {
  const auto homer =
      Person{.first_name = "Homer", .last_name = "Simpson", .age = 45};

  write_and_read(homer,
                 R"({"firstName":"Homer","lastName":"Simpson","age":45})");
}

TEST(json, test_one_of_zero_one_two_matches) {
  using O3 = rfl::OneOf<rfl::EqualTo<1>, rfl::EqualTo<2>, rfl::EqualTo<3>>;
  EXPECT_TRUE(O3::validate(2).has_value());

  const auto none = O3::validate(99);
  ASSERT_FALSE(none.has_value());
  EXPECT_NE(none.error().what().find(
                "Expected exactly 1 out of 3 validations to pass, but 0 of "
                "them did."),
            std::string::npos);
  EXPECT_NE(none.error().what().find("\n3) "), std::string::npos);

  const auto both = rfl::OneOf<rfl::Minimum<0>, rfl::Maximum<10>>::validate(5);
  ASSERT_FALSE(both.has_value());
  EXPECT_NE(both.error().what().find(
                "Expected exactly 1 out of 2 validations to pass, but 2 of "
                "them did."),
            std::string::npos);

  EXPECT_TRUE(rfl::OneOf<rfl::EqualTo<7>>::validate(7).has_value());
  EXPECT_FALSE(rfl::OneOf<rfl::EqualTo<7>>::validate(8).has_value());
}

}  // namespace test_one_of
