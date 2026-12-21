#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <rfl/NoFieldNames.hpp>
#include <rfl/json.hpp>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "test_json_dom.hpp"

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

TEST(json, float_scanner_15plus_digits_boundaries_and_exactness) {
  // Exercise every fractional length 0..24 across varying integer lengths,
  // leading fractional zeros, 19-digit truncation boundary, exact ties,
  // subnormals, signed zero, scientific notation, and short buffer tails.
  const std::vector<std::string> literals = {
      "0",
      "-0",
      "0.0",
      "-0.0",
      "-0.0000000000",
      "0.0000000001234567890123",
      "-65.613616999999977",
      "43.420273000000009",
      "-123.45678901234567",
      "-123.456789012345678",
      "-123.4567890123456789",
      "1234.5678901234567",
      "1234567.890123456789012",
      "123456789.0123456789012",
      "12345678901.234567890123",
      "123456789012.3456789",
      "12345678901234.5678",
      "12345678901234.56789012",
      "1.2345678901234567890123456",
      "9007199254740991.0",
      "9007199254740992.0",
      "9007199254740993.0",
      "1.7976931348623157e308",
      "2.2250738585072014e-308",
      "5e-324",
      "2.225073858507201e-308",
      "1.2",
      "3.456",
      "1.2345",
      "1.23456",
      "1.234567",
      "1.2345678",
      "1.23456789",
      "1.234567890",
      "1.2345678901",
      "1.23456789012",
      "1.234567890123",
      "1.2345678901234",
      "1.23456789012345",
      "1.234567890123456",
      "1.2345678901234567",
      "1.23456789012345678",
      "1.234567890123456789",
      "1.234567890123456789e-5",
      "1.234567890123456789E+12",
  };

  for (const auto& lit : literals) {
    SCOPED_TRACE(lit);
    // Standalone (tests short tail < 8 bytes before buffer end).
    const auto single = rfl::json::read<double>(lit);
    const auto single_dom = test_json_dom::read_via_dom<double>(lit);
    ASSERT_TRUE(single) << single.error().what();
    ASSERT_TRUE(single_dom);
    EXPECT_EQ(std::bit_cast<std::uint64_t>(*single),
              std::bit_cast<std::uint64_t>(*single_dom));

    // Inside vector<double> (hits inlined scan_f64_fast with >= 8 bytes tail).
    const std::string arr = "[" + lit + "," + lit + ",1.0]";
    const auto vec = rfl::json::read<std::vector<double>>(arr);
    ASSERT_TRUE(vec) << vec.error().what();
    ASSERT_EQ(vec->size(), 3u);
    EXPECT_EQ(std::bit_cast<std::uint64_t>((*vec)[0]),
              std::bit_cast<std::uint64_t>(*single_dom));
    EXPECT_EQ(std::bit_cast<std::uint64_t>((*vec)[1]),
              std::bit_cast<std::uint64_t>(*single_dom));

    // Inside GeoJSON pair vector (hits fused `],[` + inlined scan_f64_fast).
    const std::string pairs = "[[" + lit + "," + lit + "],[" + lit + ",0.5]]";
    const auto pv =
        rfl::json::read<std::vector<std::tuple<double, double>>>(pairs);
    ASSERT_TRUE(pv) << pv.error().what();
    ASSERT_EQ(pv->size(), 2u);
    EXPECT_EQ(std::bit_cast<std::uint64_t>(std::get<0>((*pv)[0])),
              std::bit_cast<std::uint64_t>(*single_dom));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(std::get<1>((*pv)[0])),
              std::bit_cast<std::uint64_t>(*single_dom));
  }

  // Non-ASCII bytes >= 0xCA immediately following digits must be rejected
  // cleanly (exercises SWAR +0x06 carry-boundary safety).
  for (const unsigned char bad_byte :
       {static_cast<unsigned char>(0xCA), static_cast<unsigned char>(0xFE),
        static_cast<unsigned char>(0xFF)}) {
    std::string bad = "[1.234";
    bad.push_back(static_cast<char>(bad_byte));
    bad += "56789012345]";
    EXPECT_FALSE(rfl::json::read<std::vector<double>>(bad));
  }
}

TEST(json, minified_and_whitespace_array_syntax_strictness) {
  // GeoJSON pairs with arbitrary valid RFC 8259 whitespace vs minified.
  const std::string ws_pairs =
      "[\n\t [ -65.613616999999977 , 43.420273000000009 ] ,\r\n"
      " [ -65.625 , 43.421379000000059 ] \n]";
  const auto parsed_pairs =
      rfl::json::read<std::vector<std::tuple<double, double>>>(ws_pairs);
  ASSERT_TRUE(parsed_pairs) << parsed_pairs.error().what();
  ASSERT_EQ(parsed_pairs->size(), 2u);
  EXPECT_DOUBLE_EQ(std::get<0>((*parsed_pairs)[0]), -65.613616999999977);
  EXPECT_DOUBLE_EQ(std::get<1>((*parsed_pairs)[1]), 43.421379000000059);

  // Strict syntax rejections on GeoJSON pair vectors.
  for (const auto* bad : {"[[1,2],]", "[[1,2],[", "[[1,2],[3,4]",
                          "[[1,2][3,4]]", "[[1,2,3]]", "[[1]]",
                          "[[1,2],3]", "[[01.5,2]]", "[[1.,2]]"}) {
    SCOPED_TRACE(bad);
    EXPECT_FALSE(
        (rfl::json::read<std::vector<std::tuple<double, double>>>(bad)));
  }

  // Fixed arrays with whitespace vs minified and malformed cases.
  const auto arr_ws =
      rfl::json::read<std::vector<std::array<int, 3>>>(
          "[ [ 1 , 2 , 3 ] , [ 4 , 5 , 6 ] ]");
  ASSERT_TRUE(arr_ws) << arr_ws.error().what();
  ASSERT_EQ(arr_ws->size(), 2u);
  EXPECT_EQ((*arr_ws)[0], (std::array<int, 3>{1, 2, 3}));
  EXPECT_EQ((*arr_ws)[1], (std::array<int, 3>{4, 5, 6}));

  for (const auto* bad : {"[[1,2,3],]", "[[1,2]]", "[[1,2,3,4]]",
                          "[[1,2,3] [4,5,6]]"}) {
    SCOPED_TRACE(bad);
    EXPECT_FALSE((rfl::json::read<std::vector<std::array<int, 3>>>(bad)));
  }

  // Positional struct with arbitrary whitespace vs minified.
  const auto pos_ws = rfl::json::read<std::vector<Point2D>, rfl::NoFieldNames>(
      "[\n [ 1.25 , -2.5 ] , \t [ 3.75 , 4.5 ] \r\n]");
  ASSERT_TRUE(pos_ws) << pos_ws.error().what();
  ASSERT_EQ(pos_ws->size(), 2u);
  EXPECT_EQ((*pos_ws)[0], (Point2D{1.25, -2.5}));
  EXPECT_EQ((*pos_ws)[1], (Point2D{3.75, 4.5}));
}

}  // namespace test_direct_json_arrays
