#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <rfl.hpp>
#include <rfl/DefaultIfMissing.hpp>
#include <rfl/MaxDepth.hpp>
#include <rfl/NoDuplicateKeys.hpp>
#include <rfl/NoExtraFields.hpp>
#include <rfl/NoOptionals.hpp>
#include <rfl/Tuple.hpp>
#include <rfl/json.hpp>

namespace test_scanner_traversal_opt {

struct CustomTaggedInt {
  int value = 0;
  bool operator==(const CustomTaggedInt&) const = default;
};

inline int g_custom_tagged_reads = 0;

}  // namespace test_scanner_traversal_opt

namespace rfl::parsing {

template <class R, class W, class ProcessorsType>
struct Parser<R, W, test_scanner_traversal_opt::CustomTaggedInt,
              ProcessorsType> {
  using InputVarType = typename R::InputVarType;

  static Result<test_scanner_traversal_opt::CustomTaggedInt> read(
      const R& _r, const InputVarType& _var) {
    ++test_scanner_traversal_opt::g_custom_tagged_reads;
    return Parser<R, W, int, ProcessorsType>::read(_r, _var).transform(
        [](int v) {
          return test_scanner_traversal_opt::CustomTaggedInt{v * 10 + 1};
        });
  }

  template <class P>
  static void write(const W& _w,
                    const test_scanner_traversal_opt::CustomTaggedInt& _v,
                    const P& _parent) {
    Parser<R, W, int, ProcessorsType>::write(_w, _v.value, _parent);
  }
};

}  // namespace rfl::parsing

namespace test_scanner_traversal_opt {

using rfl::json::detail::BoundaryBuf;
using rfl::json::detail::ScannerIsa;

constexpr std::array<ScannerIsa, 4> kAllIsas = {
    ScannerIsa::Scalar,
    ScannerIsa::Ssse3,
    ScannerIsa::Avx2Shift,
    ScannerIsa::Avx2,
};

// Allocates an exact-length heap buffer so ASan/UBSan catch any 1-byte
// underflow or 16-byte/64-byte SIMD over-read past `end`.
template <class Fn>
auto with_exact_buf(const std::string& src, Fn&& fn) {
  const std::size_t n = src.size();
  std::unique_ptr<char[]> exact(n > 0U ? new char[n] : nullptr);
  if (n > 0U) {
    std::memcpy(exact.get(), src.data(), n);
  }
  const std::string_view sv(n > 0U ? exact.get() : "", n);
  return fn(sv);
}

void check_all_isas_exact(const std::string& src, const bool expect_ok,
                          const char* ctx, const std::size_t max_depth = 0U) {
  with_exact_buf(src, [&](const std::string_view sv) {
    for (const ScannerIsa isa : kAllIsas) {
      BoundaryBuf bb;
      const auto res = rfl::json::detail::scan_with_isa(
          sv, bb, isa, rfl::json::read_default, nullptr, max_depth);
      EXPECT_EQ(res.has_value(), expect_ok)
          << ctx << " isa=" << static_cast<int>(isa) << " len=" << sv.size()
          << (res ? "" : (" err=" + res.error().what()));
    }
    BoundaryBuf bb_def;
    const auto res_def = rfl::json::detail::scan(
        sv, bb_def, rfl::json::read_default, max_depth);
    EXPECT_EQ(res_def.has_value(), expect_ok)
        << ctx << " scan() len=" << sv.size()
        << (res_def ? "" : (" err=" + res_def.error().what()));
  });
}

// ============================================================================
// S1: Pass-2 SIMD/SWAR whitespace skipping, try_match_key_fast, tail elision
// ============================================================================

struct S1Obj {
  std::int64_t alpha = 0;
  std::string beta;
  std::vector<std::int64_t> gamma;
  bool delta = false;

  bool operator==(const S1Obj&) const = default;
};

TEST(scanner_traversal_opt, s1_whitespace_runs_and_eof_exact_buffers) {
  constexpr std::size_t kWsLens[] = {0U,  1U,  2U,  3U,  7U,  8U,  9U,
                                     15U, 16U, 17U, 29U, 32U, 33U, 64U};
  for (const std::size_t wlen : kWsLens) {
    std::string ws;
    ws.reserve(wlen);
    for (std::size_t i = 0U; i < wlen; ++i) {
      constexpr char kWsChars[4] = {' ', '\n', '\t', '\r'};
      ws.push_back(kWsChars[i & 3U]);
    }

    // In-order keys with variable whitespace before key, before ':', after ':',
    // before ',', after ',', inside array, and before '}' and EOF.
    const std::string in_order =
        "{" + ws + "\"alpha\"" + ws + ":" + ws + "123456789" + ws + "," + ws +
        "\"beta\"" + ws + ":" + ws + "\"hello\"" + ws + "," + ws + "\"gamma\"" +
        ws + ":[" + ws + "1" + ws + "," + ws + "2" + ws + "]" + ws + "," + ws +
        "\"delta\"" + ws + ":" + ws + "true" + ws + "}" + ws;

    with_exact_buf(in_order, [&](const std::string_view sv) {
      const auto res = rfl::json::read<S1Obj>(sv);
      ASSERT_TRUE(res) << "wlen=" << wlen << " err=" << res.error().what();
      EXPECT_EQ(res->alpha, 123456789);
      EXPECT_EQ(res->beta, "hello");
      EXPECT_EQ(res->gamma, (std::vector<std::int64_t>{1, 2}));
      EXPECT_TRUE(res->delta);
    });

    // Out-of-order keys (forces try_match_key_fast miss -> next_key_fast after
    // whitespace skip) plus escaped key spelling `\u0061lpha`.
    const std::string out_of_order =
        "{" + ws + "\"delta\"" + ws + ":" + ws + "false" + ws + "," + ws +
        "\"gamma\"" + ws + ":[]" + ws + "," + ws + "\"beta\"" + ws + ":" + ws +
        "\"world\"" + ws + "," + ws + "\"\\u0061lpha\"" + ws + ":" + ws +
        "987654321" + ws + "}";

    with_exact_buf(out_of_order, [&](const std::string_view sv) {
      const auto res = rfl::json::read<S1Obj>(sv);
      ASSERT_TRUE(res) << "ooo wlen=" << wlen << " err=" << res.error().what();
      EXPECT_EQ(res->alpha, 987654321);
      EXPECT_EQ(res->beta, "world");
      EXPECT_TRUE(res->gamma.empty());
      EXPECT_FALSE(res->delta);
    });
  }
}

TEST(scanner_traversal_opt, s1_nested_array_tail_elision_preserves_parent) {
  const std::string pretty =
      "[\n"
      "  [\n"
      "    [ 1 , 2    ] ,\n"
      "    [ 3 , 4    ]\n"
      "  ] ,\n"
      "  [\n"
      "    [ 5 , 6    ]\n"
      "  ]\n"
      "]";
  with_exact_buf(pretty, [&](const std::string_view sv) {
    using Grid = std::vector<std::vector<std::vector<int>>>;
    const auto res = rfl::json::read<Grid>(sv);
    ASSERT_TRUE(res) << res.error().what();
    const Grid expected{{{1, 2}, {3, 4}}, {{5, 6}}};
    EXPECT_EQ(*res, expected);
  });
}

// ============================================================================
// S2: VectorParser::read_into / read_into_lazy & empty-array fast path
// ============================================================================

struct AreaLike {
  std::int64_t areaId = 0;
  std::vector<std::int64_t> blockIds;

  bool operator==(const AreaLike&) const = default;
};

struct PresetVectorHolder {
  std::vector<int> nums = {9, 8, 7};
  std::optional<std::vector<int>> opt_nums;

  bool operator==(const PresetVectorHolder&) const = default;
};

TEST(scanner_traversal_opt, s2_vector_live_nsdmi_empty_and_rollback) {
  // CITM-like array of objects with compact empty `blockIds: []`.
  {
    const auto res = rfl::json::read<std::vector<AreaLike>>(
        R"([{"areaId":205706005,"blockIds":[]},{"areaId":205706006,"blockIds":[1,2]}])");
    ASSERT_TRUE(res) << res.error().what();
    ASSERT_EQ(res->size(), 2U);
    EXPECT_EQ((*res)[0].areaId, 205706005);
    EXPECT_TRUE((*res)[0].blockIds.empty());
    EXPECT_EQ((*res)[1].blockIds, (std::vector<std::int64_t>{1, 2}));
  }

  // NSDMI preset vector must be cleared on explicit `[]` and replaced on `[1,2]`,
  // while omitted key preserves the NSDMI preset.
  {
    const auto empty_res = rfl::json::read<PresetVectorHolder>(
        R"({"nums":[],"opt_nums":[]})");
    ASSERT_TRUE(empty_res) << empty_res.error().what();
    EXPECT_TRUE(empty_res->nums.empty());
    ASSERT_TRUE(empty_res->opt_nums.has_value());
    EXPECT_TRUE(empty_res->opt_nums->empty());

    const auto replace_res = rfl::json::read<PresetVectorHolder>(
        R"({"nums":[4,5],"opt_nums":[6]})");
    ASSERT_TRUE(replace_res) << replace_res.error().what();
    EXPECT_EQ(replace_res->nums, (std::vector<int>{4, 5}));
    ASSERT_TRUE(replace_res->opt_nums.has_value());
    EXPECT_EQ(*replace_res->opt_nums, (std::vector<int>{6}));

    const auto omit_res = rfl::json::read<PresetVectorHolder, rfl::DefaultIfMissing>(R"({})");
    ASSERT_TRUE(omit_res) << omit_res.error().what();
    EXPECT_EQ(omit_res->nums, (std::vector<int>{9, 8, 7}));
    EXPECT_FALSE(omit_res->opt_nums.has_value());
  }

  // Wrong-kind error before target mutation, including under NoDuplicateKeys
  // (Storage::raw) and nested in map/optional/vector.
  {
    const auto bad1 = rfl::json::read<PresetVectorHolder>(R"({"nums":123})");
    ASSERT_FALSE(bad1);
    EXPECT_NE(bad1.error().what().find("Could not cast to array!"),
              std::string::npos);

    const auto bad2 =
        rfl::json::read<PresetVectorHolder, rfl::NoDuplicateKeys>(
            R"({"nums":123})");
    ASSERT_FALSE(bad2);
    EXPECT_NE(bad2.error().what().find("Could not cast to array!"),
              std::string::npos);

    const auto bad3 =
        rfl::json::read<std::map<std::string, std::vector<int>>>(
            R"({"a":[1,2],"b":[3,"bad"]})");
    ASSERT_FALSE(bad3);

    const auto bad4 = rfl::json::read<std::vector<std::vector<int>>>(
        R"([[1,2],[3,"bad"]])");
    ASSERT_FALSE(bad4);
  }

  // Wrong-kind vs MaxDepth precedence preserved.
  {
    const auto wrong_kind =
        rfl::json::read<std::vector<int>, rfl::MaxDepth<1>>("123");
    ASSERT_FALSE(wrong_kind);
    EXPECT_NE(wrong_kind.error().what().find("Could not cast to array!"),
              std::string::npos);

    const auto ok_depth =
        rfl::json::read<std::vector<std::vector<int>>, rfl::MaxDepth<2>>(
            "[[1,2]]");
    ASSERT_TRUE(ok_depth) << ok_depth.error().what();

    const auto bad_depth =
        rfl::json::read<std::vector<std::vector<int>>, rfl::MaxDepth<1>>(
            "[[1,2]]");
    ASSERT_FALSE(bad_depth);
    EXPECT_NE(bad_depth.error().what().find("Maximum nesting depth"),
              std::string::npos);
  }

  // Custom element Parser specialization must remain respected (D3 invariant).
  {
    g_custom_tagged_reads = 0;
    const auto res =
        rfl::json::read<std::vector<CustomTaggedInt>>("[2,5]");
    ASSERT_TRUE(res) << res.error().what();
    EXPECT_EQ(g_custom_tagged_reads, 2);
    EXPECT_EQ((*res)[0].value, 21);
    EXPECT_EQ((*res)[1].value, 51);
  }
}

// ============================================================================
// S3: RecordReader live clean-string & live std::optional null fast paths
// ============================================================================

struct LiveOptAndStringRec {
  std::string s_short = "preset_short";
  std::string s_long = "preset_long_string_exceeding_sso_capacity";
  std::optional<std::string> opt_str = std::string("preset_opt_str");
  std::optional<std::int64_t> opt_i64 = 77;
  std::optional<double> opt_f64 = 1.5;
  std::optional<bool> opt_bool = true;
};

TEST(scanner_traversal_opt, s3_live_strings_and_optional_nulls_and_flags) {
  // Clean SSO + heap strings + explicit `null` resetting NSDMI-preset optionals.
  {
    const auto res = rfl::json::read<LiveOptAndStringRec>(
        R"({"s_short":"ok","s_long":"abcdefghijklmnopqrstuvwxyz0123456789","opt_str":null,"opt_i64":null,"opt_f64":null,"opt_bool":null})");
    ASSERT_TRUE(res) << res.error().what();
    EXPECT_EQ(res->s_short, "ok");
    EXPECT_EQ(res->s_long, "abcdefghijklmnopqrstuvwxyz0123456789");
    EXPECT_FALSE(res->opt_str.has_value());
    EXPECT_FALSE(res->opt_i64.has_value());
    EXPECT_FALSE(res->opt_f64.has_value());
    EXPECT_FALSE(res->opt_bool.has_value());
  }

  // Escaped string values on Storage::live still decode properly.
  {
    const auto res = rfl::json::read<LiveOptAndStringRec>(
        R"({"s_short":"a\"b\nc","s_long":"\u00e9-\uD83D\uDE00","opt_str":"x\\y","opt_i64":42,"opt_f64":2.25,"opt_bool":false})");
    ASSERT_TRUE(res) << res.error().what();
    EXPECT_EQ(res->s_short, "a\"b\nc");
    EXPECT_EQ(res->s_long, "\xC3\xA9-\xF0\x9F\x98\x80");
    ASSERT_TRUE(res->opt_str.has_value());
    EXPECT_EQ(*res->opt_str, "x\\y");
    EXPECT_EQ(res->opt_i64, 42);
    EXPECT_DOUBLE_EQ(*res->opt_f64, 2.25);
    EXPECT_EQ(res->opt_bool, false);
  }

  // NoOptionals still accepts explicit `"opt_str": null`, rejects missing key.
  {
    const auto ok_null =
        rfl::json::read<LiveOptAndStringRec, rfl::NoOptionals>(
            R"({"s_short":"a","s_long":"b","opt_str":null,"opt_i64":null,"opt_f64":null,"opt_bool":null})");
    ASSERT_TRUE(ok_null) << ok_null.error().what();
    EXPECT_FALSE(ok_null->opt_str.has_value());

    const auto missing =
        rfl::json::read<LiveOptAndStringRec, rfl::NoOptionals>(
            R"({"s_short":"a","s_long":"b","opt_i64":null,"opt_f64":null,"opt_bool":null})");
    ASSERT_FALSE(missing);
  }

  // NoDuplicateKeys (Storage::raw) rejects escaped duplicate keys and accepts
  // explicit `null` optionals; NoExtraFields rejects unknown keys.
  {
    const auto ok_raw =
        rfl::json::read<LiveOptAndStringRec, rfl::NoDuplicateKeys>(
            R"({"s_short":"a","s_long":"b","opt_str":null})");
    ASSERT_TRUE(ok_raw) << ok_raw.error().what();
    EXPECT_FALSE(ok_raw->opt_str.has_value());

    const auto dup_esc =
        rfl::json::read<LiveOptAndStringRec, rfl::NoDuplicateKeys>(
            R"({"s_short":"a","\u0073_short":"b","s_long":"c"})");
    ASSERT_FALSE(dup_esc);

    const auto extra =
        rfl::json::read<LiveOptAndStringRec, rfl::NoExtraFields>(
            R"({"s_short":"a","s_long":"b","opt_str":null,"unknown":1})");
    ASSERT_FALSE(extra);
  }

  // allow_inf_and_nan MUST NOT confuse `NaN` / `nan` with `null`!
  {
    const auto res_upper = rfl::json::read<LiveOptAndStringRec>(
        R"({"s_short":"a","s_long":"b","opt_str":null,"opt_f64":NaN})",
        rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(res_upper) << res_upper.error().what();
    EXPECT_FALSE(res_upper->opt_str.has_value());
    ASSERT_TRUE(res_upper->opt_f64.has_value());
    EXPECT_TRUE(std::isnan(*res_upper->opt_f64));

    const auto res_lower = rfl::json::read<LiveOptAndStringRec>(
        R"({"s_short":"a","s_long":"b","opt_str":null,"opt_f64":nan})",
        rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(res_lower) << res_lower.error().what();
    EXPECT_FALSE(res_lower->opt_str.has_value());
    ASSERT_TRUE(res_lower->opt_f64.has_value());
    EXPECT_TRUE(std::isnan(*res_lower->opt_f64));
  }

  // allow_comments + allow_trailing_commas + allow_bom with null optionals.
  {
    const std::string with_flags =
        "\xEF\xBB\xBF{/*c*/\"s_short\":\"a\",\"s_long\":\"b\","
        "\"opt_str\":null/*tail*/,\"opt_i64\":null,}";
    const auto res = rfl::json::read<LiveOptAndStringRec>(
        with_flags, rfl::json::allow_bom | rfl::json::allow_comments |
                        rfl::json::allow_trailing_commas);
    ASSERT_TRUE(res) << res.error().what();
    EXPECT_EQ(res->s_short, "a");
    EXPECT_FALSE(res->opt_str.has_value());
    EXPECT_FALSE(res->opt_i64.has_value());
  }
}

// ============================================================================
// S4: TupleParser & ParserArray read_into / read_into_lazy
// ============================================================================

struct TupleAndArrayHolder {
  std::tuple<double, double> coord = {9.0, 9.0};
  std::array<std::int64_t, 2> indices = {99, 99};
  rfl::Tuple<std::int64_t, std::string, bool> meta{std::int64_t{1}, std::string("old"), true};
};

TEST(scanner_traversal_opt, s4_tuple_and_array_read_into_and_error_parity) {
  // Happy path: nested Canada-like coordinates + Twitter-like indices + rfl::Tuple.
  {
    using Poly = std::vector<std::vector<std::tuple<double, double>>>;
    const auto poly = rfl::json::read<Poly>(
        R"([[[-65.613616999999977,43.420273000000009],[-65.619720000000029,43.418052999999986]],[[1,2.5]]])");
    ASSERT_TRUE(poly) << poly.error().what();
    ASSERT_EQ(poly->size(), 2U);
    ASSERT_EQ((*poly)[0].size(), 2U);
    EXPECT_DOUBLE_EQ(std::get<0>((*poly)[0][0]), -65.613616999999977);
    EXPECT_DOUBLE_EQ(std::get<1>((*poly)[0][0]), 43.420273000000009);
    EXPECT_DOUBLE_EQ(std::get<0>((*poly)[1][0]), 1.0);
    EXPECT_DOUBLE_EQ(std::get<1>((*poly)[1][0]), 2.5);

    const auto holder = rfl::json::read<TupleAndArrayHolder>(
        R"({"coord":[1.25,-2.5],"indices":[10,24],"meta":[7,"tag",false]})");
    ASSERT_TRUE(holder) << holder.error().what();
    EXPECT_EQ(holder->coord, (std::tuple<double, double>{1.25, -2.5}));
    EXPECT_EQ(holder->indices, (std::array<std::int64_t, 2>{10, 24}));
    EXPECT_EQ(rfl::get<0>(holder->meta), 7);
    EXPECT_EQ(rfl::get<1>(holder->meta), "tag");
    EXPECT_EQ(rfl::get<2>(holder->meta), false);
  }

  // Exact error messages: wrong kind, element-0 error precedence over too-many,
  // too-few, too-many for BOTH std::tuple and std::array.
  {
    const auto t_wrong =
        rfl::json::read<std::tuple<double, double>>("42");
    ASSERT_FALSE(t_wrong);
    EXPECT_NE(t_wrong.error().what().find("Could not cast to array!"),
              std::string::npos);

    const auto a_wrong =
        rfl::json::read<std::array<std::int64_t, 2>>("42");
    ASSERT_FALSE(a_wrong);
    EXPECT_NE(a_wrong.error().what().find("Could not cast to array!"),
              std::string::npos);

    // Element 0 parse error takes precedence over 3rd extra element.
    const auto t_prec =
        rfl::json::read<std::tuple<double, double>>(R"(["bad",1.0,2.0])");
    ASSERT_FALSE(t_prec);
    EXPECT_NE(t_prec.error().what().find("Failed to parse field 0:"),
              std::string::npos);

    const auto a_prec =
        rfl::json::read<std::array<double, 2>>(R"(["bad",1.0,2.0])");
    ASSERT_FALSE(a_prec);
    EXPECT_NE(a_prec.error().what().find("Failed to parse element 0:"),
              std::string::npos);

    // Too few elements.
    const auto t_few = rfl::json::read<std::tuple<double, double>>("[1.0]");
    ASSERT_FALSE(t_few);
    EXPECT_NE(t_few.error().what().find("Field 1 was required, but missing."),
              std::string::npos);

    const auto a_few = rfl::json::read<std::array<double, 2>>("[1.0]");
    ASSERT_FALSE(a_few);
    EXPECT_NE(a_few.error().what().find("Expected 2 elements, got 1."),
              std::string::npos);

    // Too many elements.
    const auto t_many =
        rfl::json::read<std::tuple<double, double>>("[1.0,2.0,3.0]");
    ASSERT_FALSE(t_many);
    EXPECT_NE(t_many.error().what().find(
                  "Expected 2 fields, but got at least one more."),
              std::string::npos);

    const auto a_many =
        rfl::json::read<std::array<double, 2>>("[1.0,2.0,3.0]");
    ASSERT_FALSE(a_many);
    EXPECT_NE(
        a_many.error().what().find("Expected 2 elements, got at least 3."),
        std::string::npos);
  }

  // Nested rollback, MaxDepth, allow_comments, and custom Parser preservation.
  {
    using Poly = std::vector<std::vector<std::tuple<double, double>>>;
    const auto bad_poly =
        rfl::json::read<Poly>(R"([[[1.0,2.0]],[[3.0,"bad"]]])");
    ASSERT_FALSE(bad_poly);

    const auto depth_ok =
        rfl::json::read<Poly, rfl::MaxDepth<3>>("[[[1.0,2.0]]]");
    ASSERT_TRUE(depth_ok) << depth_ok.error().what();

    const auto depth_bad =
        rfl::json::read<Poly, rfl::MaxDepth<2>>("[[[1.0,2.0]]]");
    ASSERT_FALSE(depth_bad);

    const auto comm = rfl::json::read<std::tuple<double, double>>(
        "[/*a*/ 1.5, /*b*/ 2.5]", rfl::json::allow_comments);
    ASSERT_TRUE(comm) << comm.error().what();
    EXPECT_EQ(*comm, (std::tuple<double, double>{1.5, 2.5}));

    g_custom_tagged_reads = 0;
    const auto custom_tup =
        rfl::json::read<std::tuple<CustomTaggedInt, int>>("[3,4]");
    ASSERT_TRUE(custom_tup) << custom_tup.error().what();
    EXPECT_EQ(g_custom_tagged_reads, 1);
    EXPECT_EQ(std::get<0>(*custom_tup).value, 31);
    EXPECT_EQ(std::get<1>(*custom_tup), 4);

    const auto custom_arr =
        rfl::json::read<std::array<CustomTaggedInt, 2>>("[6,7]");
    ASSERT_TRUE(custom_arr) << custom_arr.error().what();
    EXPECT_EQ(g_custom_tagged_reads, 3);
    EXPECT_EQ((*custom_arr)[0].value, 61);
    EXPECT_EQ((*custom_arr)[1].value, 71);
  }
}

// ============================================================================
// S5 & S6: Compact 16B Boundary, Pass-1 SWAR digits, fast_arr_value, UTF-8 tail
// ============================================================================

TEST(scanner_traversal_opt, s6_swar_numbers_and_array_dfa_all_isas) {
  // Valid integers and decimals of lengths 1..22 across 8-digit SWAR boundaries.
  for (std::size_t digits = 1U; digits <= 22U; ++digits) {
    std::string int_num = "1" + std::string(digits - 1U, '9');
    check_all_isas_exact("[" + int_num + "]", true, "valid_int_in_arr");
    check_all_isas_exact("[-" + int_num + "." + int_num + "]", true,
                         "valid_dec_in_arr");
    check_all_isas_exact(int_num, true, "valid_root_int");

    // Malformed suffixes immediately after 7, 8, 9, 16, 17 digits.
    check_all_isas_exact("[" + int_num + "x]", false, "bad_int_suffix");
    check_all_isas_exact("[1." + int_num + "x]", false, "bad_frac_suffix");
  }
  check_all_isas_exact("[01]", false, "leading_zero");
  check_all_isas_exact("[1.]", false, "trailing_dot");
  check_all_isas_exact("[1.2.3]", false, "double_dot");
  check_all_isas_exact("[1e]", false, "empty_exp");
  check_all_isas_exact("[-]", false, "bare_minus");

  // Nested arrays & compact `[]` inside objects/arrays shifted across all
  // 64-byte block alignments.
  const std::string nested_core =
      R"({"a":[],"b":[[],[1,2],[3,4],[]],"c":[1,234567890,[]]})";
  for (std::size_t pad = 0U; pad < 65U; ++pad) {
    const std::string shifted = std::string(pad, ' ') + nested_core;
    check_all_isas_exact(shifted, true, "shifted_nested_arrays");
  }

  // Malformed array structures exercising fast_arr_value error exits.
  check_all_isas_exact("[1,]", false, "arr_trailing_comma");
  check_all_isas_exact("[1 2]", false, "arr_missing_comma");
  check_all_isas_exact("[1}", false, "arr_wrong_close");
  check_all_isas_exact("[[1,2}]", false, "nested_arr_wrong_close");
  check_all_isas_exact(R"([{"a":1])", false, "obj_in_arr_wrong_close");
  check_all_isas_exact("[[1,2]", false, "unclosed_nested_arr");
  check_all_isas_exact("[[1,2]]]", false, "extra_close_arr");
  check_all_isas_exact(R"({"a":[1,]})", false, "obj_arr_trailing_comma");

  // Depth limit MUST still be enforced on compact `[]` inside fast_obj_value
  // and fast_arr_value!
  check_all_isas_exact(R"({"a":[]})", false, "depth1_obj_empty_arr", 1U);
  check_all_isas_exact(R"({"a":[]})", true, "depth2_obj_empty_arr", 2U);
  check_all_isas_exact("[[]]", false, "depth1_arr_empty_arr", 1U);
  check_all_isas_exact("[[]]", true, "depth2_arr_empty_arr", 2U);
}

TEST(scanner_traversal_opt, s6_utf8_block_tail_61_63_carry_all_isas) {
  // Valid UTF-8 sequences positioned so they end at bytes 59..63 OR split
  // across the 64-byte boundary (lead at 61, 62, 63), followed by pure-ASCII
  // 64B blocks and then another non-ASCII block.
  const std::array<std::string, 3> valid_seqs = {
      "\xC3\xA9",          // 2-byte U+00E9
      "\xE2\x82\xAC",      // 3-byte U+20AC
      "\xF0\x9F\x98\x80",  // 4-byte U+1F600
  };
  const std::string ascii_64(64U, 'a');
  const std::string non_ascii_tail = "z\xC3\xA9z";

  for (const std::string& seq : valid_seqs) {
    for (std::size_t pos = 58U; pos <= 64U; ++pos) {
      // `{"s":"` is 6 bytes; pad so `seq` starts at byte index `pos`.
      const std::string s =
          std::string(R"({"s":")") + std::string(pos - 6U, 'x') + seq +
          ascii_64 + ascii_64 + non_ascii_tail + R"("})";
      check_all_isas_exact(s, true, "utf8_valid_boundary");
    }
  }

  // Invalid / truncated UTF-8 bytes at positions 59..63 followed by pure ASCII
  // blocks (tests `prev_tail_non_ascii = m.non_ascii >> 61U`).
  const std::array<std::string, 6> bad_seqs = {
      "\xC3",              // truncated 2-byte lead
      "\xE2\x82",          // truncated 3-byte sequence
      "\xF0\x9F\x98",      // truncated 4-byte sequence
      "\xC0\xAF",          // overlong '/'
      "\xED\xA0\x80",      // UTF-16 surrogate half
      "\x80",              // stray continuation byte
  };
  for (const std::string& bad : bad_seqs) {
    for (std::size_t pos = 59U; pos <= 64U; ++pos) {
      const std::string s =
          std::string(R"({"s":")") + std::string(pos - 6U, 'x') + bad +
          ascii_64 + R"("})";
      check_all_isas_exact(s, false, "utf8_invalid_boundary");
    }
  }
}

TEST(scanner_traversal_opt, s5_boundary_spill_past_4096_roundtrip) {
  std::string json = "[";
  for (std::size_t i = 0U; i < 4200U; ++i) {
    if (i > 0U) json.push_back(',');
    json += "[]";
  }
  json.push_back(']');

  BoundaryBuf bb;
  const auto tok = rfl::json::detail::scan(json, bb);
  ASSERT_TRUE(tok) << tok.error().what();
  EXPECT_TRUE(bb.using_heap);
  EXPECT_EQ(bb.size(), 4200U);

  const auto parsed = rfl::json::read<std::vector<std::vector<int>>>(json);
  ASSERT_TRUE(parsed) << parsed.error().what();
  EXPECT_EQ(parsed->size(), 4200U);
  for (const auto& inner : *parsed) {
    EXPECT_TRUE(inner.empty());
  }
}

// ============================================================================
// S7: MapReader sorted-key hint & ParserUniquePtr in-place live construction
// ============================================================================

struct UniquePayload {
  std::int64_t id = 0;
  std::string text;
  std::vector<std::int64_t> tags;

  bool operator==(const UniquePayload&) const = default;
};

struct UniqueOuter {
  std::int64_t seq = 0;
  std::unique_ptr<UniquePayload> nested;
};

TEST(scanner_traversal_opt, s7_map_sorted_unsorted_comparators_and_dups) {
  const std::string sorted_json =
      R"({"a":1,"b":2,"c":3,"d":4,"e":5})";
  const std::string reverse_json =
      R"({"e":5,"d":4,"c":3,"b":2,"a":1})";
  const std::string dup_json =
      R"({"a":1,"b":2,"b":99,"c":3,"a":88})";

  // Standard std::map<std::string, int> (non-transparent std::less<std::string>).
  {
    const auto s = rfl::json::read<std::map<std::string, int>>(sorted_json);
    const auto r = rfl::json::read<std::map<std::string, int>>(reverse_json);
    ASSERT_TRUE(s) << s.error().what();
    ASSERT_TRUE(r) << r.error().what();
    EXPECT_EQ(*s, *r);
    EXPECT_EQ(s->size(), 5U);

    // Duplicate key keeps first value when NoDuplicateKeys is off.
    const auto d = rfl::json::read<std::map<std::string, int>>(dup_json);
    ASSERT_TRUE(d) << d.error().what();
    EXPECT_EQ(d->at("a"), 1);
    EXPECT_EQ(d->at("b"), 2);
    EXPECT_EQ(d->at("c"), 3);

    // NoDuplicateKeys rejects both raw and escaped duplicate keys.
    const auto d_err =
        rfl::json::read<std::map<std::string, int>, rfl::NoDuplicateKeys>(
            R"({"a":1,"\u0061":2})");
    ASSERT_FALSE(d_err);
  }

  // Transparent comparator std::less<>.
  {
    using TMap = std::map<std::string, int, std::less<>>;
    const auto s = rfl::json::read<TMap>(sorted_json);
    const auto r = rfl::json::read<TMap>(reverse_json);
    ASSERT_TRUE(s) << s.error().what();
    ASSERT_TRUE(r) << r.error().what();
    EXPECT_EQ(s->size(), 5U);
    EXPECT_EQ(s->at("c"), 3);
    EXPECT_EQ(r->at("c"), 3);
  }

  // Reverse comparator std::greater<std::string> (reverse_json hits fast path!).
  {
    using GMap = std::map<std::string, int, std::greater<std::string>>;
    const auto s = rfl::json::read<GMap>(sorted_json);
    const auto r = rfl::json::read<GMap>(reverse_json);
    const auto d = rfl::json::read<GMap>(dup_json);
    ASSERT_TRUE(s) << s.error().what();
    ASSERT_TRUE(r) << r.error().what();
    ASSERT_TRUE(d) << d.error().what();
    EXPECT_EQ(*s, *r);
    EXPECT_EQ(d->at("a"), 1);
    EXPECT_EQ(d->at("b"), 2);
  }
}

TEST(scanner_traversal_opt, s7_unique_ptr_inplace_null_wrong_kind_rollback) {
  // Valid object and null inside a vector of outer structs.
  {
    const auto res = rfl::json::read<std::vector<UniqueOuter>>(
        R"([{"seq":1,"nested":{"id":10,"text":"hi","tags":[1,2]}},{"seq":2,"nested":null}])");
    ASSERT_TRUE(res) << res.error().what();
    ASSERT_EQ(res->size(), 2U);
    ASSERT_NE((*res)[0].nested, nullptr);
    EXPECT_EQ((*res)[0].nested->id, 10);
    EXPECT_EQ((*res)[0].nested->text, "hi");
    EXPECT_EQ((*res)[0].nested->tags, (std::vector<std::int64_t>{1, 2}));
    EXPECT_EQ((*res)[1].nested, nullptr);
  }

  // Wrong kind rejects cleanly without leaking; partial-field failure rolls back.
  {
    const auto wrong = rfl::json::read<UniqueOuter>(R"({"seq":1,"nested":42})");
    ASSERT_FALSE(wrong);

    const auto partial = rfl::json::read<UniqueOuter>(
        R"({"seq":1,"nested":{"id":10,"text":"ok","tags":["bad"]}})");
    ASSERT_FALSE(partial);

    const auto strict_ok =
        rfl::json::read<UniqueOuter, rfl::NoExtraFields, rfl::NoDuplicateKeys>(
            R"({"seq":3,"nested":{"id":20,"text":"strict","tags":[]}})");
    ASSERT_TRUE(strict_ok) << strict_ok.error().what();
    ASSERT_NE(strict_ok->nested, nullptr);
    EXPECT_EQ(strict_ok->nested->id, 20);
  }
}

}  // namespace test_scanner_traversal_opt
