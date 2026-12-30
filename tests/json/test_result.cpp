#include <memory>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

#include "write_and_read.hpp"

namespace test_result {

struct Person {
  rfl::Rename<"firstName", std::string> first_name;
  rfl::Rename<"lastName", std::string> last_name = "Simpson";
  std::vector<rfl::Result<Person>> children;
};

TEST(json, test_result) {
  const rfl::Result<Person> bart = Person{.first_name = "Bart"};

  const rfl::Result<Person> lisa = Person{.first_name = "Lisa"};

  const rfl::Result<Person> maggie = rfl::error("Some error occurred.");

  const auto homer = Person{
      .first_name = "Homer",
      .children = std::vector<rfl::Result<Person>>({bart, lisa, maggie})};

  write_and_read(
      homer,
      R"({"firstName":"Homer","lastName":"Simpson","children":[{"tag":"Success","success":{"firstName":"Bart","lastName":"Simpson","children":[]}},{"tag":"Success","success":{"firstName":"Lisa","lastName":"Simpson","children":[]}},{"tag":"Failure","failure":"Some error occurred."}]})");
}

struct Reply {
  std::string error;
};

TEST(json, result_distinguishes_error_field_from_failure) {
  using Outcome = rfl::Result<Reply>;
  const Outcome ok = Reply{"denied"};
  const Outcome failed = rfl::error("denied");
  write_and_read(ok, R"({"tag":"Success","success":{"error":"denied"}})");
  write_and_read(failed, R"({"tag":"Failure","failure":"denied"})");

  const auto decoded =
      rfl::json::read<Outcome>(R"({"failure":"denied","tag":"Failure"})");
  ASSERT_TRUE(decoded);
  ASSERT_FALSE(*decoded);
  EXPECT_EQ(decoded->error().what(), "denied");

  for (const auto* invalid : {R"({"error":"denied"})", R"({"tag":"Other"})",
                              R"({"tag":"Failure","success":"denied"})",
                              R"({"tag":"Success","success":42})"}) {
    EXPECT_FALSE(rfl::json::read<Outcome>(invalid));
  }
}

struct Rejection {
  int code;
};

TEST(json, result_typed_failure_and_schema) {
  using Outcome = rfl::Result<int, Rejection>;
  const Outcome failed = rfl::Unexpected<Rejection>(Rejection{403});
  write_and_read(failed, R"({"tag":"Failure","failure":{"code":403}})");
  const auto schema = rfl::json::to_schema<Outcome>();
  for (const auto* fragment :
       {R"("oneOf":[)", R"("enum":["Success"])", R"("enum":["Failure"])",
        R"("success":{"type":"integer"})", R"("required":["tag","failure"])",
        R"("code":{"type":"integer"})"}) {
    EXPECT_NE(schema.find(fragment), std::string::npos) << schema;
  }
}

TEST(json, result_nested_failure_is_a_successful_payload) {
  using Inner = rfl::Result<int>;
  const rfl::Result<Inner> ok = Inner(rfl::error("denied"));
  write_and_read(
      ok,
      R"({"tag":"Success","success":{"tag":"Failure","failure":"denied"}})");
}

TEST(json, result_move_only_payload) {
  const rfl::Result<std::unique_ptr<int>> ok = std::make_unique<int>(42);
  write_and_read(ok, R"({"tag":"Success","success":42})");
}

}  // namespace test_result
