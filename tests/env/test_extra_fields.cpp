#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/env.hpp>
#include <string>

#include "write_and_read.hpp"

namespace test_extra_fields {

struct Person {
  rfl::Rename<"firstName", std::string> first_name;
  rfl::Rename<"lastName", std::string> last_name = "Simpson";
  rfl::ExtraFields<rfl::Generic> extra_fields;
};

TEST(env, test_extra_fields) {
  const auto scoped_environment = test_env::ScopedEnvironment();

  auto homer = Person{.first_name = "Homer"};

  homer.extra_fields["age"] = 45;
  homer.extra_fields["email"] = "homer@simpson.com";
  homer.extra_fields["town"] = "Springfield";

  rfl::env::write(homer);

  const auto read_homer = rfl::env::read<Person>();

  ASSERT_TRUE(read_homer);
  ASSERT_EQ(read_homer->first_name(), "Homer");
  ASSERT_EQ(read_homer->last_name(), "Simpson");
  ASSERT_EQ(read_homer->extra_fields.size(), 0);

  // SIMP-33 / F-06: env ignores NoFieldNames (reads named keys, not positional
  // arrays), so Person with ExtraFields compiles & reads cleanly under
  // NoFieldNames and missing-field diagnostics report the field name.
  const auto read_nfn = rfl::env::read<Person, rfl::NoFieldNames>();
  ASSERT_TRUE(read_nfn) << read_nfn.error().what();
  EXPECT_EQ(read_nfn->first_name(), "Homer");

  struct MissingEnvRow {
    int definitely_absent_env_var_xyz;
  };
  const auto missing_nfn = rfl::env::read<MissingEnvRow, rfl::NoFieldNames>();
  ASSERT_FALSE(missing_nfn);
  EXPECT_NE(missing_nfn.error().what().find("DEFINITELY_ABSENT_ENV_VAR_XYZ"),
            std::string::npos)
      << missing_nfn.error().what();
  EXPECT_EQ(missing_nfn.error().what().find("index 0"), std::string::npos)
      << missing_nfn.error().what();
}
}  // namespace test_extra_fields
