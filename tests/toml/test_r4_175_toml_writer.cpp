#include <gtest/gtest.h>

#include <map>
#include <rfl.hpp>
#include <rfl/toml.hpp>
#include <string>
#include <vector>

namespace test_r4_175_toml_writer {

struct Leaf {
  std::string name;
  int count;
};

struct Section {
  std::string title;
  std::vector<int> values;
  std::vector<std::vector<int>> matrix;
  std::vector<Leaf> leaves;
};

struct Document {
  Section primary;
  std::map<std::string, Section> sections;
};

TEST(r4_175_toml_writer, single_lookup_nested_tables_and_arrays) {
  const Document doc{
      .primary =
          Section{
              .title = "main",
              .values = {1, 2, 3, 4},
              .matrix = {{10, 20}, {}, {30}},
              .leaves = {Leaf{"a", 1}, Leaf{"b", 2}},
          },
      .sections =
          {
              {"sec_one",
               Section{
                   .title = "first",
                   .values = {},
                   .matrix = {{7}},
                   .leaves = {Leaf{"x", 9}},
               }},
              {"sec_two",
               Section{
                   .title = "second",
                   .values = {5, 6},
                   .matrix = {},
                   .leaves = {},
               }},
          },
  };

  const std::string encoded = rfl::toml::write(doc);
  const auto decoded = rfl::toml::read<Document>(encoded);
  ASSERT_TRUE(decoded) << decoded.error().what();
  EXPECT_EQ(decoded->primary.title, "main");
  EXPECT_EQ(decoded->primary.values, doc.primary.values);
  EXPECT_EQ(decoded->primary.matrix, doc.primary.matrix);
  ASSERT_EQ(decoded->primary.leaves.size(), 2U);
  EXPECT_EQ(decoded->primary.leaves[0].name, "a");
  EXPECT_EQ(decoded->primary.leaves[1].count, 2);
  ASSERT_EQ(decoded->sections.size(), 2U);
  EXPECT_EQ(decoded->sections.at("sec_one").title, "first");
  EXPECT_EQ(decoded->sections.at("sec_two").values, (std::vector<int>{5, 6}));
}

TEST(r4_175_toml_writer, duplicate_emplace_returns_existing_node) {
  ::toml::table root;
  rfl::toml::Writer writer(&root);
  auto obj = writer.object_as_root(2);

  auto sub1 = writer.add_object_to_object("sub", 1, &obj);
  writer.add_value_to_object("k", 1, &sub1);
  auto sub2 = writer.add_object_to_object("sub", 1, &obj);
  EXPECT_EQ(sub1.val_, sub2.val_);

  auto arr1 = writer.add_array_to_object("arr", 2, &obj);
  writer.add_value_to_array(10, &arr1);
  auto arr2 = writer.add_array_to_object("arr", 2, &obj);
  EXPECT_EQ(arr1.val_, arr2.val_);
}

}  // namespace test_r4_175_toml_writer
