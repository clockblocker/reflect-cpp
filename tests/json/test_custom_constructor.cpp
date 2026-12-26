#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

#include "write_and_read.hpp"

namespace test_custom_constructor {

struct Person {
  rfl::Field<"firstName", std::string> first_name;
  rfl::Field<"lastName", std::string> last_name;
  rfl::Field<"birthday", rfl::Timestamp<"%Y-%m-%d">> birthday;
};

}  // namespace test_custom_constructor

template <>
struct rfl::Reflector<test_custom_constructor::Person> {
  using Person = test_custom_constructor::Person;
  using ReflType = rfl::named_tuple_t<Person>;

  static Person to(ReflType value) {
    return rfl::replace(rfl::from_named_tuple<Person>(std::move(value)),
                        rfl::Field<"firstName", std::string>("Bart"));
  }
};

namespace test_custom_constructor {
TEST(json, test_custom_constructor) {
  const auto res = rfl::json::read<Person>(
      R"({"firstName":"Homer","lastName":"Simpson","birthday":"1987-04-19"})");

  EXPECT_TRUE(res && true);

  EXPECT_EQ(res.value().first_name(), "Bart");
}
}  // namespace test_custom_constructor
