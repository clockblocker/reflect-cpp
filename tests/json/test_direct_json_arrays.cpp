#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <rfl/json.hpp>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace test_direct_json_arrays {

struct Point2D {
  double x;
  double y;
  bool operator==(const Point2D&) const = default;
};

TEST(json, bounded_vector_presizing_tiny_large_and_malformed) {
  using rfl::json::internal::estimate_small_vec_init_cap;

  // Tiny valid arrays get exact element counts without wasting memory.
  {
    const std::string tiny_pairs = "[[1.5,-2.5],[3.5,4.5]]";
    const std::size_t cap = estimate_small_vec_init_cap(
        tiny_pairs.data() + 1, tiny_pairs.data() + tiny_pairs.size(), '[', ']',
        6U, 128U);
    EXPECT_EQ(cap, 2U);
  }
  {
    const std::string tiny_pts = R"([{"x":1,"y":2},{"x":3,"y":4}])";
    const std::size_t cap = estimate_small_vec_init_cap(
        tiny_pts.data() + 1, tiny_pts.data() + tiny_pts.size(), '{', '}', 3U,
        128U);
    EXPECT_EQ(cap, 2U);
  }

  // Huge malformed inputs without closing delimiters stay strictly bounded.
  {
    std::string malformed = "[";
    malformed.append(1U << 20, 'x');
    const std::size_t cap = estimate_small_vec_init_cap(
        malformed.data() + 1, malformed.data() + malformed.size(), '[', ']', 6U,
        128U);
    EXPECT_LE(cap, 4U);
    const auto res =
        rfl::json::read<std::vector<std::tuple<double, double>>>(malformed);
    EXPECT_FALSE(res);
  }
  {
    std::string malformed_after_one = "[[1.0,2.0],";
    malformed_after_one.append(1U << 20, 'x');
    const std::size_t cap = estimate_small_vec_init_cap(
        malformed_after_one.data() + 1,
        malformed_after_one.data() + malformed_after_one.size(), '[', ']', 6U,
        128U);
    EXPECT_LE(cap, 8U);
    const auto res = rfl::json::read<std::vector<std::tuple<double, double>>>(
        malformed_after_one);
    EXPECT_FALSE(res);
  }
  {
    std::string malformed_after_two = "[[1.0,2.0],[3.0,4.0],";
    malformed_after_two.append(1U << 20, 'x');
    const std::size_t cap = estimate_small_vec_init_cap(
        malformed_after_two.data() + 1,
        malformed_after_two.data() + malformed_after_two.size(), '[', ']', 6U,
        128U);
    EXPECT_LE(cap, 128U);
    const auto res = rfl::json::read<std::vector<std::tuple<double, double>>>(
        malformed_after_two);
    EXPECT_FALSE(res);
  }

  // Large valid vectors of GeoJSON pairs, fixed arrays, tuples, and structs
  // round-trip cleanly.
  {
    std::vector<std::tuple<double, double>> pairs;
    pairs.reserve(512);
    for (int i = 0; i < 512; ++i) {
      pairs.emplace_back(-65.5 + i * 0.001, 43.25 + i * 0.002);
    }
    const auto json_str = rfl::json::write(pairs);
    const auto parsed =
        rfl::json::read<std::vector<std::tuple<double, double>>>(json_str);
    ASSERT_TRUE(parsed) << parsed.error().what();
    EXPECT_EQ(*parsed, pairs);
  }
  {
    std::vector<std::array<int, 3>> triples;
    triples.reserve(512);
    for (int i = 0; i < 512; ++i) {
      triples.push_back({i, -i, i * 3});
    }
    const auto json_str = rfl::json::write(triples);
    const auto parsed =
        rfl::json::read<std::vector<std::array<int, 3>>>(json_str);
    ASSERT_TRUE(parsed) << parsed.error().what();
    EXPECT_EQ(*parsed, triples);
  }
  {
    std::vector<Point2D> pts;
    pts.reserve(512);
    for (int i = 0; i < 512; ++i) {
      pts.push_back({i * 0.5, -i * 0.25});
    }
    const auto json_str = rfl::json::write(pts);
    const auto parsed = rfl::json::read<std::vector<Point2D>>(json_str);
    ASSERT_TRUE(parsed) << parsed.error().what();
    EXPECT_EQ(*parsed, pts);
  }
}

}  // namespace test_direct_json_arrays
