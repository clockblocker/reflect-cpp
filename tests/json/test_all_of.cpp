#include <memory>
#include <rfl/json.hpp>
#include <string>
#include <vector>

// Make sure things still compile when
// rfl.hpp is included after rfl/json.hpp.
#include <rfl.hpp>

#include "write_and_read.hpp"

namespace test_all_of {

using Age = rfl::Validator<unsigned int, rfl::Minimum<0>, rfl::Maximum<130>>;

struct Person {
  rfl::Rename<"firstName", std::string> first_name;
  rfl::Rename<"lastName", std::string> last_name;
  Age age;
};

struct NonMoveAssignable {
  const int value;
};

template <int Tag, bool ShouldPass>
struct StepValidator {
  inline static std::vector<int>* log = nullptr;
  template <class T>
  static rfl::Result<T> validate(T _v) {
    if (log) {
      log->push_back(Tag);
    }
    if constexpr (ShouldPass) {
      return _v;
    } else {
      return rfl::error("fail_" + std::to_string(Tag));
    }
  }
};

TEST(json, test_all_of) {
  const auto homer =
      Person{.first_name = "Homer", .last_name = "Simpson", .age = 45};

  write_and_read(homer,
                 R"({"firstName":"Homer","lastName":"Simpson","age":45})");
}

TEST(json, test_all_of_short_circuit_and_non_move_assignable) {
  std::vector<int> log;
  StepValidator<1, true>::log = &log;
  StepValidator<2, false>::log = &log;
  StepValidator<3, true>::log = &log;

  const auto fail = rfl::AllOf<StepValidator<1, true>, StepValidator<2, false>,
                               StepValidator<3, true>>::validate(7);
  ASSERT_FALSE(fail.has_value());
  EXPECT_EQ(fail.error().what(), "fail_2");
  EXPECT_EQ(log, (std::vector<int>{1, 2}));

  EXPECT_TRUE(rfl::AllOf<rfl::Minimum<0>>::validate(5).has_value());

  log.clear();
  const auto nma_ok =
      rfl::AllOf<StepValidator<1, true>, StepValidator<3, true>>::validate(
          NonMoveAssignable{11});
  ASSERT_TRUE(nma_ok.has_value());
  EXPECT_EQ(nma_ok->value, 11);
  EXPECT_EQ(log, (std::vector<int>{1, 3}));

  log.clear();
  const auto nma_fail =
      rfl::AllOf<StepValidator<1, true>, StepValidator<2, false>,
                 StepValidator<3, true>>::validate(NonMoveAssignable{11});
  ASSERT_FALSE(nma_fail.has_value());
  EXPECT_EQ(nma_fail.error().what(), "fail_2");
  EXPECT_EQ(log, (std::vector<int>{1, 2}));

  StepValidator<1, true>::log = nullptr;
  StepValidator<2, false>::log = nullptr;
  StepValidator<3, true>::log = nullptr;

  const auto move_only =
      rfl::AllOf<StepValidator<1, true>, StepValidator<3, true>>::validate(
          std::make_unique<int>(42));
  ASSERT_TRUE(move_only.has_value());
  EXPECT_EQ(**move_only, 42);
}

}  // namespace test_all_of
