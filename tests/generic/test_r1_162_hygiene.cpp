#include <gtest/gtest.h>

#include <limits>
#include <rfl.hpp>
#include <rfl/generic/Writer.hpp>
#include <rfl/generic/read.hpp>
#include <rfl/generic/write.hpp>
#include <string>
#include <vector>

namespace test_r1_162_hygiene {

struct LeafRecord {
  int id;
  double score;
  bool active;
  std::string title;
  std::string long_description;
  std::optional<std::string> note;
};

TEST(generic_r1_162, writer_reserves_requested_array_capacities) {
  rfl::generic::Writer w;
  auto root_arr = w.array_as_root(128U);
  ASSERT_NE(root_arr.val_, nullptr);
  EXPECT_GE(root_arr.val_->capacity(), 128U);

  auto nested_arr = w.add_array_to_array(64U, &root_arr);
  ASSERT_NE(nested_arr.val_, nullptr);
  EXPECT_GE(nested_arr.val_->capacity(), 64U);
  w.add_value_to_array(std::string("alpha_long_string_avoid_sso_12345"),
                       &nested_arr);
  w.end_array(&nested_arr);

  auto nested_obj = w.add_object_to_array(16U, &root_arr);
  ASSERT_NE(nested_obj.val_, nullptr);
  auto obj_arr = w.add_array_to_object("items", 48U, &nested_obj);
  ASSERT_NE(obj_arr.val_, nullptr);
  EXPECT_GE(obj_arr.val_->capacity(), 48U);
  w.add_value_to_array(42, &obj_arr);
  w.add_null_to_array(&obj_arr);
  w.end_array(&obj_arr);
  w.add_value_to_object("label", std::string("beta_long_string_avoid_sso_1234"),
                        &nested_obj);
  w.add_null_to_object("empty", &nested_obj);
  w.end_object(&nested_obj);
  w.end_array(&root_arr);

  const auto arr_res = w.root().to_array();
  ASSERT_TRUE(arr_res) << arr_res.error().what();
  ASSERT_EQ(arr_res->size(), 2U);

  const auto inner_arr = (*arr_res)[0].to_array();
  ASSERT_TRUE(inner_arr);
  ASSERT_EQ(inner_arr->size(), 1U);
  EXPECT_EQ((*inner_arr)[0].to_string().value(),
            "alpha_long_string_avoid_sso_12345");

  const auto inner_obj = (*arr_res)[1].to_object();
  ASSERT_TRUE(inner_obj);
  EXPECT_EQ(inner_obj->get("label").value().to_string().value(),
            "beta_long_string_avoid_sso_1234");
  EXPECT_TRUE(inner_obj->get("empty").value().is_null());
}

TEST(generic_r1_162, to_generic_vector_roundtrip_and_root_scalars) {
  std::vector<LeafRecord> rows;
  rows.reserve(100U);
  for (int i = 0; i < 100; ++i) {
    rows.push_back(LeafRecord{
        .id = i,
        .score = static_cast<double>(i) * 0.25,
        .active = (i % 2 == 0),
        .title = "record_title_exceeding_sso_" + std::to_string(i),
        .long_description = std::string(96U, static_cast<char>('a' + (i % 26))),
        .note = (i % 3 == 0)
                    ? std::optional<std::string>("optional_note_payload_" +
                                                 std::to_string(i))
                    : std::nullopt,
    });
  }

  const rfl::Generic g = rfl::to_generic(rows);
  const auto* raw_arr = std::get_if<rfl::Generic::Array>(&g.variant());
  ASSERT_NE(raw_arr, nullptr);
  EXPECT_EQ(raw_arr->size(), 100U);
  EXPECT_GE(raw_arr->capacity(), 100U);

  const auto back = rfl::from_generic<std::vector<LeafRecord>>(g);
  ASSERT_TRUE(back) << back.error().what();
  ASSERT_EQ(back->size(), rows.size());
  for (std::size_t i = 0; i < rows.size(); ++i) {
    EXPECT_EQ((*back)[i].id, rows[i].id);
    EXPECT_DOUBLE_EQ((*back)[i].score, rows[i].score);
    EXPECT_EQ((*back)[i].active, rows[i].active);
    EXPECT_EQ((*back)[i].title, rows[i].title);
    EXPECT_EQ((*back)[i].long_description, rows[i].long_description);
    EXPECT_EQ((*back)[i].note, rows[i].note);
  }

  // Root primitive and null roundtrips via value_as_root / null_as_root.
  const std::string root_str = "root_string_exceeding_sso_threshold_123456";
  const rfl::Generic g_str = rfl::to_generic(root_str);
  EXPECT_EQ(g_str.to_string().value(), root_str);

  const rfl::Generic g_null = rfl::to_generic(std::optional<int>{});
  EXPECT_TRUE(g_null.is_null());
}

TEST(generic_r1_162, writer_oversized_reserve_hints_never_terminate) {
  // W1-P1-4: All 6 noexcept container builders ignore oversized `max_size()`
  // hints cleanly instead of throwing `std::length_error` across `noexcept`.
  constexpr std::size_t kHuge = std::numeric_limits<std::size_t>::max();
  {
    rfl::generic::Writer w;
    auto arr = w.array_as_root(kHuge);
    auto sub_arr = w.add_array_to_array(kHuge, &arr);
    w.add_value_to_array(7, &sub_arr);
    w.end_array(&sub_arr);
    auto sub_obj = w.add_object_to_array(kHuge, &arr);
    auto obj_arr = w.add_array_to_object("xs", kHuge, &sub_obj);
    w.add_value_to_array(9, &obj_arr);
    w.end_array(&obj_arr);
    auto obj_obj = w.add_object_to_object("m", kHuge, &sub_obj);
    w.add_value_to_object("k", std::string("v"), &obj_obj);
    w.end_object(&obj_obj);
    w.end_object(&sub_obj);
    w.end_array(&arr);
    ASSERT_TRUE(w.root().to_array().has_value());
    EXPECT_EQ(w.root().to_array()->size(), 2U);
  }
  {
    rfl::generic::Writer w;
    auto obj = w.object_as_root(kHuge);
    w.add_value_to_object("ok", true, &obj);
    w.end_object(&obj);
    ASSERT_TRUE(w.root().to_object().has_value());
    EXPECT_TRUE(w.root().to_object()->get("ok").value().to_bool().value());
  }
}

}  // namespace test_r1_162_hygiene
