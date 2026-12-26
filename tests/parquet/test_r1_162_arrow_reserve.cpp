#include <gtest/gtest.h>

#include <deque>
#include <rfl.hpp>
#include <rfl/parquet.hpp>
#include <string>
#include <vector>

namespace test_parquet_r1_162_arrow_reserve {

struct Row {
  int id;
  std::string name;
};

TEST(parquet_r1_162, arrow_reader_reserves_vector_and_supports_deque) {
  std::vector<Row> rows;
  rows.reserve(200U);
  for (int i = 0; i < 200; ++i) {
    rows.push_back(Row{.id = i, .name = "row_" + std::to_string(i)});
  }

  const auto bytes = rfl::parquet::write(rows);

  const auto vec_res = rfl::parquet::read<std::vector<Row>>(bytes);
  ASSERT_TRUE(vec_res) << vec_res.error().what();
  ASSERT_EQ(vec_res->size(), 200U);
  EXPECT_GE(vec_res->capacity(), 200U);
  EXPECT_EQ((*vec_res)[0].id, 0);
  EXPECT_EQ((*vec_res)[199].name, "row_199");

  // Non-reservable containers (std::deque) must continue to compile and read.
  const auto deq_res = rfl::parquet::read<std::deque<Row>>(bytes);
  ASSERT_TRUE(deq_res) << deq_res.error().what();
  ASSERT_EQ(deq_res->size(), 200U);
  EXPECT_EQ((*deq_res)[199].id, 199);
}

}  // namespace test_parquet_r1_162_arrow_reserve
