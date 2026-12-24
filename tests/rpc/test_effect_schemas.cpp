#include <gtest/gtest.h>

#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/effect.hpp>
#include <string>
#include <vector>

namespace test_effect_schemas {
struct Entry {
  int row_id;
};
struct Catalog {
  std::vector<Entry> entries;
};
struct Tree {
  std::vector<Tree> children;
};
namespace other {
struct Entry {
  bool enabled;
};
}  // namespace other

TEST(effect, standalone) {
  const auto source = rfl::effect::to_typescript<Catalog, Entry>(
      rfl::Processors<rfl::SnakeCaseToCamelCase>{});
  ASSERT_TRUE(source) << source.error().what();
  EXPECT_EQ(source->find("effect/rpc"), std::string::npos);
  EXPECT_EQ(source->find("msgpackr"), std::string::npos);
  EXPECT_NE(source->find(R"(["rowId"]:)"), std::string::npos);
  EXPECT_NE(source->find("Schema.Array(Entry)"), std::string::npos);
  EXPECT_NE(source->find("export const Catalog = Schema.Struct("),
            std::string::npos);
  EXPECT_EQ(source->find("export interface "), std::string::npos);
  EXPECT_EQ(source->find("export type "), std::string::npos);
  const auto pos = source->find("export const Entry ");
  EXPECT_LT(pos, source->find("export const Catalog "));
  EXPECT_EQ(pos, source->rfind("export const Entry "));
}

TEST(effect, invalid_graph) {
  EXPECT_FALSE(rfl::effect::to_typescript<Tree>());
#if RFL_HAS_EXCEPTIONS
  const auto duplicate = rfl::effect::to_typescript<Entry, other::Entry>();
  ASSERT_FALSE(duplicate);
  EXPECT_NE(duplicate.error().what().find("Duplicate"), std::string::npos);
#endif
}
}  // namespace test_effect_schemas
