#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/parquet.hpp>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace test_parquet_r1_161_arrow_correctness {

struct TrackedString {
  using ReflectionType = std::string;
  inline static int live_count = 0;
  inline static int moved_from_dtors = 0;

  std::string value;
  bool moved_from = false;

  TrackedString() { ++live_count; }
  TrackedString(const std::string& _v) : value(_v) { ++live_count; }
  TrackedString(std::string&& _v) : value(std::move(_v)) { ++live_count; }
  TrackedString(const TrackedString& _o) : value(_o.value) { ++live_count; }
  TrackedString(TrackedString&& _o) noexcept : value(std::move(_o.value)) {
    _o.moved_from = true;
    ++live_count;
  }
  TrackedString& operator=(const TrackedString&) = default;
  TrackedString& operator=(TrackedString&& _o) noexcept {
    value = std::move(_o.value);
    _o.moved_from = true;
    return *this;
  }
  ~TrackedString() {
    --live_count;
    if (moved_from) {
      ++moved_from_dtors;
    }
  }

  const ReflectionType& reflection() const { return value; }
};

struct RejectingString {
  using ReflectionType = std::string;
  inline static bool reject_boom = false;

  std::string value;

  RejectingString() = default;
  RejectingString(const std::string& _v) : value(_v) {
    if (reject_boom && _v == "BOOM") {
      throw std::runtime_error("rejected BOOM cell");
    }
  }

  const ReflectionType& reflection() const { return value; }
};

struct TrackedRow {
  TrackedString label;
  int id;
};

struct PartialRow {
  TrackedString first;
  RejectingString second;
};

struct Item {
  int id;
  std::string name;
};

struct ItemWithKind {
  rfl::Literal<"Item"> kind;
  int id;
  std::string name;
};

TEST(parquet_r1_161, arrow_reader_destroys_moved_from_value_in_buf) {
  TrackedString::live_count = 0;
  TrackedString::moved_from_dtors = 0;

  std::vector<char> bytes;
  {
    const std::vector<TrackedRow> rows = {
        {TrackedString{"alpha"}, 1},
        {TrackedString{"beta"}, 2},
        {TrackedString{"gamma"}, 3},
        {TrackedString{"delta"}, 4},
        {TrackedString{"epsilon"}, 5},
    };
    bytes = rfl::parquet::write(rows);
  }
  ASSERT_EQ(TrackedString::live_count, 0);
  TrackedString::moved_from_dtors = 0;

  {
    const auto res = rfl::parquet::read<std::vector<TrackedRow>>(bytes);
    ASSERT_TRUE(res) << res.error().what();
    ASSERT_EQ(res->size(), 5U);
    EXPECT_EQ((*res)[0].label.value, "alpha");
    EXPECT_EQ((*res)[4].label.value, "epsilon");
    EXPECT_GE(TrackedString::moved_from_dtors, 5);
  }
  EXPECT_EQ(TrackedString::live_count, 0);
}

TEST(parquet_r1_161, arrow_reader_destroys_earlier_fields_on_partial_row_fail) {
  TrackedString::live_count = 0;
  RejectingString::reject_boom = false;

  std::vector<char> bytes;
  {
    const std::vector<PartialRow> rows = {
        {TrackedString{"row0_first"}, RejectingString{"ok"}},
        {TrackedString{"row1_first"}, RejectingString{"BOOM"}},
    };
    bytes = rfl::parquet::write(rows);
  }
  ASSERT_EQ(TrackedString::live_count, 0);

  RejectingString::reject_boom = true;
  const auto res = rfl::parquet::read<std::vector<PartialRow>>(bytes);
  RejectingString::reject_boom = false;

  EXPECT_FALSE(res);
  EXPECT_EQ(TrackedString::live_count, 0);
}

TEST(parquet_r1_161, arrow_writer_forwards_processors_add_struct_name) {
  const std::vector<Item> items = {
      {.id = 1, .name = "one"},
      {.id = 2, .name = "two"},
  };
  const auto bytes = rfl::parquet::write<rfl::AddStructName<"kind">>(items);
  const auto res = rfl::parquet::read<std::vector<ItemWithKind>>(bytes);
  ASSERT_TRUE(res) << res.error().what();
  ASSERT_EQ(res->size(), 2U);
  EXPECT_EQ((*res)[0].kind.name(), "Item");
  EXPECT_EQ((*res)[0].id, 1);
  EXPECT_EQ((*res)[0].name, "one");
  EXPECT_EQ((*res)[1].id, 2);
  EXPECT_EQ((*res)[1].name, "two");
}

}  // namespace test_parquet_r1_161_arrow_correctness
