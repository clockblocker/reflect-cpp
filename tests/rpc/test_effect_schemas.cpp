#include <gtest/gtest.h>

#include <rfl/Description.hpp>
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
  EXPECT_NE(
      source->find("export const Catalog: Schema.Struct<CatalogFields> = "),
      std::string::npos);
  EXPECT_EQ(source->find("export interface "), std::string::npos);
  EXPECT_EQ(source->find("export type "), std::string::npos);
  const auto pos = source->find("export const Entry:");
  EXPECT_LT(pos, source->find("export const Catalog:"));
  EXPECT_EQ(pos, source->rfind("export const Entry:"));
}

TEST(effect, invalid_graph) {
  EXPECT_FALSE(rfl::effect::to_typescript<Tree>());
#if RFL_HAS_EXCEPTIONS
  const auto duplicate = rfl::effect::to_typescript<Entry, other::Entry>();
  ASSERT_FALSE(duplicate);
  EXPECT_NE(duplicate.error().what().find("Duplicate"), std::string::npos);
#endif
}

enum class Phase { start, finish };

struct Code {
  using ReflectionType = std::string;
  std::string value;
  const std::string& reflection() const { return value; }
};
struct Product {
  rfl::Description<"Stable product code.", Code> code;
  Phase phase;
};
}  // namespace test_effect_schemas

template <>
struct rfl::Metadata<test_effect_schemas::Product> {
  static constexpr std::string_view description = "A catalog entry.";
};

template <>
struct rfl::config::enum_descriptions<test_effect_schemas::Phase> {
  static constexpr bool has_descriptions = true;
  static constexpr std::string_view get(test_effect_schemas::Phase value) {
    return value == test_effect_schemas::Phase::start ? "Initial phase."
                                                      : "Done.";
  }
};

namespace test_effect_schemas {
TEST(effect, documented_schemas) {
  const rfl::effect::StringEnums enums{
      {"Code", {{"Alpha", "a\"1", "First */\nitem."}, {"Beta", "b"}}}};
  const auto source = rfl::effect::to_typescript<Product>(enums);
  ASSERT_TRUE(source) << source.error().what();
  EXPECT_NE(source->find("/** A catalog entry. */\nexport const Product"),
            std::string::npos);
  EXPECT_NE(source->find("type CodeMembers = { [K in keyof typeof "
                         "$$Code.enums]: typeof $$Code.enums[K] };"),
            std::string::npos);
  EXPECT_NE(source->find("export const Code: Schema.Enum<CodeMembers>"),
            std::string::npos);
  EXPECT_NE(source->find("/** First * / item. */"), std::string::npos);
  EXPECT_NE(source->find(R"(["Alpha"]: "a\"1")"), std::string::npos);
  EXPECT_NE(source->find("/** Stable product code. */"), std::string::npos);
  EXPECT_NE(
      source->find(R"(Code.annotate({ description: "Stable product code." }))"),
      std::string::npos);
  EXPECT_NE(source->find("/** Initial phase. */"), std::string::npos);
  EXPECT_NE(source->find(R"(["start"]: "start")"), std::string::npos);
  EXPECT_EQ(*source, *rfl::effect::to_typescript<Product>(enums));
}

TEST(effect, reject_inconsistent_enums) {
  const auto valid = [](const rfl::effect::StringEnums& enums) {
    return static_cast<bool>(rfl::effect::to_typescript<Product>(enums));
  };
  EXPECT_FALSE(valid({{"Code", {}}}));
  EXPECT_FALSE(valid({{"Code", {{"A", "1"}, {"A", "2"}}}}));
  EXPECT_FALSE(valid({{"Code", {{"A", "1"}, {"B", "1"}}}}));
  EXPECT_FALSE(valid({{"Unknown", {{"A", "1"}}}}));
  EXPECT_FALSE(valid({{"Product", {{"A", "1"}}}}));
}
}  // namespace test_effect_schemas
