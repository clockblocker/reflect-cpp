#include <cassert>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

#include "write_and_read.hpp"

namespace test_flatten {

struct Person {
  rfl::Field<"firstName", std::string> first_name;
  rfl::Field<"lastName", rfl::Box<std::string>> last_name;
  rfl::Field<"age", int> age;
};

struct Employee {
  rfl::Flatten<Person> person;
  rfl::Field<"employer", rfl::Box<std::string>> employer;
  rfl::Field<"salary", float> salary;
};

TEST(json, test_flatten) {
  const auto employee = Employee{
      .person = Person{.first_name = "Homer",
                       .last_name = rfl::make_box<std::string>("Simpson"),
                       .age = 45},
      .employer = rfl::make_box<std::string>("Mr. Burns"),
      .salary = 60000.0};

  write_and_read(
      employee,
      R"({"firstName":"Homer","lastName":"Simpson","age":45,"employer":"Mr. Burns","salary":60000.0})");
}

struct MoveTrackedValue {
  inline static int move_ctor_count = 0;

  using ReflectionType = std::string;

  std::string value;

  explicit MoveTrackedValue(std::string _s) : value(std::move(_s)) {}
  MoveTrackedValue(const MoveTrackedValue& _other) : value(_other.value) {}
  MoveTrackedValue(MoveTrackedValue&& _other) noexcept
      : value(std::move(_other.value)) {
    ++move_ctor_count;
  }
  MoveTrackedValue& operator=(const MoveTrackedValue&) = default;
  MoveTrackedValue& operator=(MoveTrackedValue&&) noexcept = default;

  const std::string& reflection() const { return value; }
};

struct FlatTrackedReq {
  std::optional<MoveTrackedValue> name;
  rfl::Validator<int, rfl::Minimum<0>> id;
  int mode;
};

struct TrackedSelector {
  std::optional<MoveTrackedValue> name;
  rfl::Validator<int, rfl::Minimum<0>> id;
};

struct FlattenedTrackedReq {
  rfl::Flatten<TrackedSelector> selector;
  int mode;
};

struct NestedTrackedSelector {
  rfl::Flatten<TrackedSelector> inner;
};

struct NestedFlattenedTrackedReq {
  rfl::Flatten<NestedTrackedSelector> outer;
  int mode;
};

struct SingleFlattenWrapper {
  rfl::Flatten<TrackedSelector> only;
};

TEST(json, test_flatten_zero_extra_moves_and_triviality) {
  static_assert(std::is_trivially_copyable_v<rfl::Flatten<int>>);
  static_assert(rfl::num_fields<rfl::Flatten<TrackedSelector>> == 1);

  const std::string input = R"({"name":"scene-a","id":7,"mode":2})";

  MoveTrackedValue::move_ctor_count = 0;
  const auto flat = rfl::json::read<FlatTrackedReq>(input);
  ASSERT_TRUE(flat.has_value()) << flat.error().what();
  const int flat_moves = MoveTrackedValue::move_ctor_count;
  EXPECT_EQ(flat->name->value, "scene-a");
  EXPECT_EQ(flat->id.value(), 7);
  EXPECT_EQ(flat->mode, 2);

  MoveTrackedValue::move_ctor_count = 0;
  const auto flattened = rfl::json::read<FlattenedTrackedReq>(input);
  ASSERT_TRUE(flattened.has_value()) << flattened.error().what();
  const int flattened_moves = MoveTrackedValue::move_ctor_count;
  EXPECT_EQ(flattened->selector->name->value, "scene-a");
  EXPECT_EQ(flattened->selector->id.value(), 7);
  EXPECT_EQ(flattened->mode, 2);

  MoveTrackedValue::move_ctor_count = 0;
  const auto nested = rfl::json::read<NestedFlattenedTrackedReq>(input);
  ASSERT_TRUE(nested.has_value()) << nested.error().what();
  const int nested_moves = MoveTrackedValue::move_ctor_count;
  EXPECT_EQ(nested->outer->inner->name->value, "scene-a");
  EXPECT_EQ(nested->outer->inner->id.value(), 7);
  EXPECT_EQ(nested->mode, 2);

  // Flattened and nested-flattened reconstruction must incur zero extra moves
  // compared to an identical flat struct.
  EXPECT_EQ(flattened_moves, flat_moves);
  EXPECT_EQ(nested_moves, flat_moves);

  // Single-field aggregate wrapping rfl::Flatten must reconstruct cleanly too.
  const auto single =
      rfl::json::read<SingleFlattenWrapper>(R"({"name":"solo","id":3})");
  ASSERT_TRUE(single.has_value()) << single.error().what();
  EXPECT_EQ(single->only->name->value, "solo");
  EXPECT_EQ(single->only->id.value(), 3);
}
}  // namespace test_flatten
