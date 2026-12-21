#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <rfl/NoFieldNames.hpp>
#include <rfl/json.hpp>
#include <stdexcept>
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

TEST(json, write_f64_raw_and_hot_exact_parity_with_slow_oracle) {
  namespace nc = rfl::internal::numconv;

  auto check_double = [](const double v) {
    const std::uint64_t raw = std::bit_cast<std::uint64_t>(v);
    char b_raw[64];
    char b_hot[64];
    char b_slow[64];
    char* e_raw = nc::write_f64_raw(b_raw, v);
    char* e_hot = nc::write_f64_hot(b_hot, v);
    char* e_slow = nc::write_f64_schubfach_slow(b_slow, raw);
    ASSERT_NE(e_raw, nullptr);
    ASSERT_NE(e_hot, nullptr);
    ASSERT_NE(e_slow, nullptr);
    const std::string_view s_raw(b_raw, static_cast<std::size_t>(e_raw - b_raw));
    const std::string_view s_hot(b_hot, static_cast<std::size_t>(e_hot - b_hot));
    const std::string_view s_slow(b_slow,
                                  static_cast<std::size_t>(e_slow - b_slow));
    ASSERT_EQ(s_raw, s_slow) << "raw bits=0x" << std::hex << raw;
    ASSERT_EQ(s_hot, s_slow) << "raw bits=0x" << std::hex << raw;

    const auto parsed = rfl::json::read<double>(std::string(s_raw));
    ASSERT_TRUE(parsed) << "s_raw=" << s_raw;
    ASSERT_EQ(std::bit_cast<std::uint64_t>(*parsed), raw) << "s_raw=" << s_raw;
  };

  // Exhaustive curated special values spanning exact integers, dot_ofs 1..4
  // with short/long significands and trailing-zero trims, pre-zero, dot_ofs >=
  // 5, scientific notation, and subnormals.
  const double specials[] = {
      0.0,
      -0.0,
      1.0,
      -1.0,
      2.0,
      0.5,
      0.25,
      0.125,
      10.0,
      100.0,
      1000.0,
      9999.0,
      10000.0,
      static_cast<double>((std::uint64_t{1} << 52) - 1ULL),
      static_cast<double>(std::uint64_t{1} << 52),
      static_cast<double>((std::uint64_t{1} << 53) - 1ULL),
      static_cast<double>(std::uint64_t{1} << 53),
      -static_cast<double>((std::uint64_t{1} << 53) - 1ULL),
      -static_cast<double>(std::uint64_t{1} << 53),
      1.1,
      1.2,
      1.25,
      1.0001,
      9.5,
      9.999999999999998,
      12.3,
      12.34,
      12.345,
      12.34567890123456,
      100.25,
      123.4,
      123.45,
      123.4567890123456,
      1234.5,
      1234.56,
      1234.567890123456,
      9999.5,
      9999.999999999998,
      -65.613616999999977,
      43.420273000000009,
      -122.41941550000001,
      0.1,
      0.01,
      0.001,
      0.0001,
      0.00001,
      0.000001,
      0.0000009999999999999999,
      0.9999999999999999,
      -0.0000123456789012345,
      12345.6789,
      123456789.0123456,
      1e15 + 0.5,
      1e20,
      1e21,
      9.999999999999999e20,
      1e-6,
      1e-7,
      1.2345678901234567e-100,
      1e22,
      std::numeric_limits<double>::max(),
      -std::numeric_limits<double>::max(),
      std::numeric_limits<double>::min(),
      std::numeric_limits<double>::denorm_min(),
      -std::numeric_limits<double>::denorm_min(),
      std::bit_cast<double>(std::uint64_t{0x000FFFFFFFFFFFFFULL}),
  };
  for (const double v : specials) {
    check_double(v);
  }

  // Non-finite inputs must return nullptr from raw/hot formatters.
  char b_nf[64];
  EXPECT_EQ(nc::write_f64_raw(b_nf, std::numeric_limits<double>::quiet_NaN()),
            nullptr);
  EXPECT_EQ(nc::write_f64_raw(b_nf, std::numeric_limits<double>::infinity()),
            nullptr);
  EXPECT_EQ(nc::write_f64_raw(b_nf, -std::numeric_limits<double>::infinity()),
            nullptr);
  EXPECT_EQ(nc::write_f64_hot(b_nf, std::numeric_limits<double>::quiet_NaN()),
            nullptr);
  EXPECT_EQ(nc::write_f64_hot(b_nf, std::numeric_limits<double>::infinity()),
            nullptr);

  // Deterministic 20,000-sample sweep across full finite bit-patterns and
  // dense dot_ofs in [1, 4] values with varied trailing-zero lengths.
  std::uint64_t rng = 0x9E3779B97F4A7C15ULL;
  auto next_u64 = [&]() noexcept {
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return rng;
  };
  for (int i = 0; i < 10000; ++i) {
    std::uint64_t bits = next_u64();
    if (((bits >> 52) & 0x7FFU) == 0x7FFU) {
      bits ^= (std::uint64_t{1} << 52);
    }
    check_double(std::bit_cast<double>(bits));
  }
  const double scales[] = {1e-1, 1e-2, 1e-3, 1e-4, 1e-6, 1e-8, 1e-12};
  for (int i = 0; i < 10000; ++i) {
    const std::uint64_t r = next_u64();
    const double base = static_cast<double>((r % 9999000000ULL) + 1ULL);
    const double v =
        ((r & 1ULL) ? -1.0 : 1.0) * base * scales[(r >> 8) % std::size(scales)];
    check_double(v);
  }
}

TEST(json, coordinate_pair_batch_write_and_non_finite_handling) {
  auto make_val = [](const std::size_t i) -> double {
    switch (i % 10U) {
      case 0:
        return -65.613616999999977 - static_cast<double>(i) * 0.001;
      case 1:
        return 43.420273000000009 + static_cast<double>(i) * 0.0001;
      case 2:
        return 0.0;
      case 3:
        return -0.0;
      case 4:
        return static_cast<double>(i * 10U);
      case 5:
        return 0.0000125 * static_cast<double>(i + 1U);
      case 6:
        return 123456.789 + static_cast<double>(i);
      case 7:
        return 1.25e-12 * static_cast<double>(i + 1U);
      case 8:
        return std::numeric_limits<double>::denorm_min() *
               static_cast<double>(i + 1U);
      default:
        return -1.7976931348623157e308 / static_cast<double>(i + 1U);
    }
  };

  auto check_all_pair_types = [&](const std::size_t n) {
    std::vector<std::tuple<double, double>> vt;
    std::vector<std::pair<double, double>> vp;
    std::vector<std::array<double, 2>> va;
    std::string expected = "[";
    for (std::size_t i = 0; i < n; ++i) {
      const double a = make_val(i * 2U);
      const double b = make_val(i * 2U + 1U);
      vt.emplace_back(a, b);
      vp.emplace_back(a, b);
      va.push_back({a, b});
      if (i > 0) expected.push_back(',');
      expected.push_back('[');
      expected += rfl::json::write(a);
      expected.push_back(',');
      expected += rfl::json::write(b);
      expected.push_back(']');
    }
    expected.push_back(']');

    EXPECT_EQ(rfl::json::write(vt), expected);
    EXPECT_EQ(rfl::json::write(vp), expected);
    EXPECT_EQ(rfl::json::write(va), expected);

    // Reused output string path (direct bind_output + chunked fit).
    std::string reuse(expected.size() + 64U, 'x');
    rfl::json::write(vt, reuse);
    EXPECT_EQ(reuse, expected);
    rfl::json::write(va, reuse);
    EXPECT_EQ(reuse, expected);

    // Tightly sized reuse buffer forces slow-elem spill fallback mid-batch.
    std::string tiny_reuse(32U, 'x');
    rfl::json::write(vt, tiny_reuse);
    EXPECT_EQ(tiny_reuse, expected);

    // Round-trip bit-identity check.
    const auto rt =
        rfl::json::read<std::vector<std::tuple<double, double>>>(expected);
    ASSERT_TRUE(rt) << rt.error().what();
    ASSERT_EQ(rt->size(), n);
    for (std::size_t i = 0; i < n; ++i) {
      EXPECT_EQ(std::bit_cast<std::uint64_t>(std::get<0>((*rt)[i])),
                std::bit_cast<std::uint64_t>(std::get<0>(vt[i])));
      EXPECT_EQ(std::bit_cast<std::uint64_t>(std::get<1>((*rt)[i])),
                std::bit_cast<std::uint64_t>(std::get<1>(vt[i])));
    }
  };

  for (const std::size_t n :
       {0u, 1u, 2u, 31u, 32u, 33u, 47u, 48u, 49u, 63u, 64u, 65u, 140u}) {
    SCOPED_TRACE(n);
    check_all_pair_types(n);
  }

  // Non-finite values at start, mid-chunk, and second chunk must throw under
  // default flags and format cleanly under allow_inf_and_nan.
  for (const std::size_t bad_idx : {0u, 17u, 70u}) {
    std::vector<std::tuple<double, double>> vt(72u, {1.25, -2.5});
    std::vector<std::array<double, 2>> va(72u, {1.25, -2.5});
    std::get<0>(vt[bad_idx]) = std::numeric_limits<double>::quiet_NaN();
    std::get<1>(vt[bad_idx]) = -std::numeric_limits<double>::infinity();
    va[bad_idx][0] = std::numeric_limits<double>::infinity();
    va[bad_idx][1] = std::numeric_limits<double>::quiet_NaN();

    EXPECT_THROW((void)rfl::json::write(vt), std::runtime_error);
    EXPECT_THROW((void)rfl::json::write(va), std::runtime_error);

    const std::string allowed_t =
        rfl::json::write(vt, rfl::json::allow_inf_and_nan);
    const std::string allowed_a =
        rfl::json::write(va, rfl::json::allow_inf_and_nan);
    EXPECT_NE(allowed_t.find("[NaN,-Infinity]"), std::string::npos);
    EXPECT_NE(allowed_a.find("[Infinity,NaN]"), std::string::npos);
  }
}

TEST(json, nested_vector_write_reserve_hint_and_boundaries) {
  using Ring = std::vector<std::tuple<double, double>>;
  using MultiRing = std::vector<Ring>;

  // Empty outer and empty inner rings.
  EXPECT_EQ(rfl::json::write(MultiRing{}), "[]");
  EXPECT_EQ(rfl::json::write(MultiRing{{}, {}}), "[[],[]]");

  // GeoJSON-style multi-ring payload hitting nested reserve_hint (> 32 pairs).
  MultiRing rings;
  for (int r = 0; r < 10; ++r) {
    Ring ring;
    for (int i = 0; i < 12; ++i) {
      ring.emplace_back(-70.0 - r * 0.5 - i * 0.01, 45.0 + r * 0.25 + i * 0.01);
    }
    rings.push_back(std::move(ring));
  }
  const std::string fresh = rfl::json::write(rings);
  std::string reuse = fresh;
  rfl::json::write(rings, reuse);
  EXPECT_EQ(fresh, reuse);
  const auto rt = rfl::json::read<MultiRing>(fresh);
  ASSERT_TRUE(rt) << rt.error().what();
  EXPECT_EQ(*rt, rings);

  // Pathological > 4096 empty inner vectors stay bounded and exact.
  MultiRing many_empty(5000u);
  const std::string empty_json = rfl::json::write(many_empty);
  const auto empty_rt = rfl::json::read<MultiRing>(empty_json);
  ASSERT_TRUE(empty_rt) << empty_rt.error().what();
  EXPECT_EQ(empty_rt->size(), 5000u);
}

}  // namespace test_direct_json_arrays
