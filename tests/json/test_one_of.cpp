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

TEST(json, test_one_of_first_branch_and_overlap) {
  // First (non-last) branch matches: must succeed.
  const auto maggie =
      Person{.first_name = "Maggie", .last_name = "Simpson", .age = 5};
  write_and_read(maggie,
                 R"({"firstName":"Maggie","lastName":"Simpson","age":5})");

  // Neither branch matches: must fail.
  const auto invalid_none = rfl::json::read<Person>(
      R"({"firstName":"Bart","lastName":"Simpson","age":20})");
  EXPECT_FALSE(invalid_none.has_value());

  // Multiple branches match simultaneously: must fail.
  using Overlapping =
      rfl::Validator<int, rfl::OneOf<rfl::Minimum<0>, rfl::Maximum<10>>>;
  EXPECT_FALSE(Overlapping::from_value(5).has_value());
  EXPECT_TRUE(Overlapping::from_value(-5).has_value());
  EXPECT_TRUE(Overlapping::from_value(15).has_value());
}
}  // namespace test_one_of
