#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

#include "write_and_read.hpp"

namespace test_no_optionals {

struct Person {
  rfl::Rename<"firstName", std::string> first_name;
  rfl::Rename<"lastName", std::string> last_name = "Simpson";
  rfl::Rename<"children", std::optional<std::vector<Person>>> children;
};

TEST(json, test_no_optionals) {
  const auto bart = Person{.first_name = "Bart"};

  const auto lisa = Person{.first_name = "Lisa"};

  const auto maggie = Person{.first_name = "Maggie"};

  const auto homer =
      Person{.first_name = "Homer",
             .children = std::vector<Person>({bart, lisa, maggie})};

  write_and_read<rfl::NoOptionals>(
      homer,
      R"({"firstName":"Homer","lastName":"Simpson","children":[{"firstName":"Bart","lastName":"Simpson","children":null},{"firstName":"Lisa","lastName":"Simpson","children":null},{"firstName":"Maggie","lastName":"Simpson","children":null}]})");
}

TEST(json, test_no_optionals_schema_struct_and_named_tuple) {
  // Struct with std::optional field: NoOptionals must list it in `required`
  // while keeping its value schema nullable (anyOf [array, null]).
  const std::string person_default_schema = rfl::json::to_schema<Person>();
  EXPECT_NE(person_default_schema.find(
                R"("required":["firstName","lastName"])"),
            std::string::npos)
      << person_default_schema;

  const std::string person_no_opt_schema =
      rfl::json::to_schema<Person, rfl::NoOptionals>();
  EXPECT_NE(person_no_opt_schema.find(
                R"("required":["firstName","lastName","children"])"),
            std::string::npos)
      << person_no_opt_schema;

  // NamedTuple with optional fields (exact repro from DTO projection):
  // runtime read<Patch, NoOptionals>("{}") rejects missing keys, so schema
  // must list both keys in `required`.
  using Patch = rfl::NamedTuple<rfl::Field<"percent", std::optional<int>>,
                                rfl::Field<"muted", std::optional<bool>>>;

  EXPECT_FALSE((rfl::json::read<Patch, rfl::NoOptionals>("{}").has_value()));
  EXPECT_TRUE((rfl::json::read<Patch, rfl::NoOptionals>(
                   R"({"percent":null,"muted":null})")
                   .has_value()));

  const std::string patch_default_schema = rfl::json::to_schema<Patch>();
  EXPECT_NE(patch_default_schema.find(R"("required":[])"), std::string::npos)
      << patch_default_schema;

  const std::string patch_no_opt_schema =
      rfl::json::to_schema<Patch, rfl::NoOptionals>();
  EXPECT_NE(patch_no_opt_schema.find(R"("required":["percent","muted"])"),
            std::string::npos)
      << patch_no_opt_schema;
}

TEST(json, test_no_optionals_schema_default_val_description_and_default_if_missing) {
  struct Config {
    rfl::Description<"Optional label", std::optional<std::string>> label;
    rfl::DefaultVal<int> retries = 3;
    std::optional<int> timeout;
  };

  // Runtime parity: `retries` (DefaultVal) may be omitted even under
  // NoOptionals, whereas `label` and `timeout` are required.
  EXPECT_TRUE((rfl::json::read<Config, rfl::NoOptionals>(
                   R"({"label":null,"timeout":10})")
                   .has_value()));
  EXPECT_FALSE(
      (rfl::json::read<Config, rfl::NoOptionals>(R"({"timeout":10})")
           .has_value()));

  const std::string no_opt_schema =
      rfl::json::to_schema<Config, rfl::NoOptionals>();
  EXPECT_NE(no_opt_schema.find(R"("required":["label","timeout"])"),
            std::string::npos)
      << no_opt_schema;

  // DefaultIfMissing overrides NoOptionals for requiredness.
  const std::string both_schema =
      rfl::json::to_schema<Config, rfl::NoOptionals, rfl::DefaultIfMissing>();
  EXPECT_NE(both_schema.find(R"("required":[])"), std::string::npos)
      << both_schema;
}
}  // namespace test_no_optionals
