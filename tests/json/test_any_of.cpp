#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

#include "write_and_read.hpp"

namespace test_any_of {

using Age =
    rfl::Validator<unsigned int,
                   rfl::AnyOf<rfl::AllOf<rfl::Minimum<0>, rfl::Maximum<10>>,
                              rfl::AllOf<rfl::Minimum<40>, rfl::Maximum<130>>>>;

struct Person {
  rfl::Rename<"firstName", std::string> first_name;
  rfl::Rename<"lastName", std::string> last_name;
  Age age;
};

template <int Tag, bool ShouldPass>
struct BranchValidator {
  inline static std::vector<int>* log = nullptr;
  static rfl::Result<int> validate(const int& _v) {
    if (log) {
      log->push_back(Tag);
    }
    if constexpr (ShouldPass) {
      return _v;
    } else {
      return rfl::error("branch_" + std::to_string(Tag));
    }
  }
};

TEST(json, test_any_of) {
  const auto homer =
      Person{.first_name = "Homer", .last_name = "Simpson", .age = 45};

  write_and_read(homer,
                 R"({"firstName":"Homer","lastName":"Simpson","age":45})");
}

TEST(json, test_any_of_short_circuit_and_errors) {
  std::vector<int> log;
  BranchValidator<1, false>::log = &log;
  BranchValidator<2, true>::log = &log;
  BranchValidator<3, true>::log = &log;

  const auto ok =
      rfl::AnyOf<BranchValidator<1, false>, BranchValidator<2, true>,
                 BranchValidator<3, true>>::validate(10);
  ASSERT_TRUE(ok.has_value());
  EXPECT_EQ(*ok, 10);
  EXPECT_EQ(log, (std::vector<int>{1, 2}));

  BranchValidator<1, false>::log = nullptr;
  BranchValidator<2, true>::log = nullptr;
  BranchValidator<3, true>::log = nullptr;

  const auto fail = rfl::AnyOf<rfl::EqualTo<1>, rfl::EqualTo<2>>::validate(9);
  ASSERT_FALSE(fail.has_value());
  EXPECT_NE(fail.error().what().find("\n1) "), std::string::npos);
  EXPECT_NE(fail.error().what().find("\n2) "), std::string::npos);

  const auto single_fail = rfl::AnyOf<rfl::EqualTo<1>>::validate(9);
  ASSERT_FALSE(single_fail.has_value());
  EXPECT_NE(single_fail.error().what().find("\n1) "), std::string::npos);
}

}  // namespace test_any_of
