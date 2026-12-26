#include <gtest/gtest.h>

#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <rfl.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/Description.hpp>
#include <rfl/Rename.hpp>
#include <rfl/Validator.hpp>
#include <rfl/Variant.hpp>
#include <rfl/from_generic.hpp>
#include <rfl/json.hpp>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>

#ifdef YYJSON_H
#error "rfl/json.hpp must not expose yyjson.h"
#endif

namespace v31_flags_numconv_test {

struct CountHook {
  static inline int calls = 0;
  static rfl::Result<int> validate(int x) {
    ++calls;
    return x;
  }
};

// Compile-time strong flag direction checks (F1 / F2)
static_assert(!std::is_convertible_v<int, rfl::json::ReadFlags>);
static_assert(!std::is_convertible_v<int, rfl::json::WriteFlags>);
static_assert(!std::is_convertible_v<rfl::json::ReadFlags, rfl::json::WriteFlags>);
static_assert(!std::is_convertible_v<rfl::json::WriteFlags, rfl::json::ReadFlags>);
static_assert(std::is_convertible_v<rfl::json::ReadWriteFlags, rfl::json::ReadFlags>);
static_assert(std::is_convertible_v<rfl::json::ReadWriteFlags, rfl::json::WriteFlags>);
static_assert(std::is_same_v<decltype(rfl::json::pretty | rfl::json::escape_slashes),
                             rfl::json::WriteFlags>);
static_assert(std::is_same_v<decltype(rfl::json::allow_comments | rfl::json::allow_bom),
                             rfl::json::ReadFlags>);
static_assert(std::is_same_v<decltype(rfl::json::allow_inf_and_nan | rfl::json::pretty),
                             rfl::json::WriteFlags>);
static_assert(std::is_same_v<decltype(rfl::json::allow_inf_and_nan | rfl::json::allow_comments),
                             rfl::json::ReadFlags>);
template <class A, class B>
concept CanOrFlags = requires(A a, B b) { a | b; };
static_assert(!CanOrFlags<rfl::json::WriteFlags, rfl::json::ReadFlags>);
static_assert(!CanOrFlags<rfl::json::ReadFlags, rfl::json::WriteFlags>);
static_assert(CanOrFlags<rfl::json::WriteFlags, rfl::json::ReadWriteFlags>);
static_assert(CanOrFlags<rfl::json::ReadFlags, rfl::json::ReadWriteFlags>);
static_assert(
    std::is_same_v<decltype(rfl::json::allow_inf_and_nan ^
                            rfl::json::allow_inf_and_nan),
                   rfl::json::ReadWriteFlags>);
static_assert(std::is_same_v<decltype(rfl::json::allow_comments ^
                                      rfl::json::allow_inf_and_nan),
                             rfl::json::ReadFlags>);
static_assert(std::is_same_v<decltype(rfl::json::pretty ^
                                      rfl::json::allow_inf_and_nan),
                             rfl::json::WriteFlags>);
template <class T>
concept CanBitwiseNot = requires(T a) { ~a; };
static_assert(!CanBitwiseNot<rfl::json::ReadFlags>);
static_assert(!CanBitwiseNot<rfl::json::WriteFlags>);
static_assert(!CanBitwiseNot<rfl::json::ReadWriteFlags>);

TEST(json_flags_and_numconv, non_finite_write_default_rejects_and_flags_override) {
  const double qnan = std::numeric_limits<double>::quiet_NaN();
  const double pinf = std::numeric_limits<double>::infinity();
  const double ninf = -std::numeric_limits<double>::infinity();

  // P0 fix: write_default MUST throw on NaN / Infinity / -Infinity
  EXPECT_THROW((void)rfl::json::write(qnan), std::runtime_error);
  EXPECT_THROW((void)rfl::json::write(pinf), std::runtime_error);
  EXPECT_THROW((void)rfl::json::write(ninf), std::runtime_error);

  // allow_inf_and_nan emits standard non-finite tokens (-NaN -> NaN)
  EXPECT_EQ(rfl::json::write(qnan, rfl::json::allow_inf_and_nan), "NaN");
  EXPECT_EQ(rfl::json::write(-qnan, rfl::json::allow_inf_and_nan), "NaN");
  EXPECT_EQ(rfl::json::write(pinf, rfl::json::allow_inf_and_nan), "Infinity");
  EXPECT_EQ(rfl::json::write(ninf, rfl::json::allow_inf_and_nan), "-Infinity");

  // inf_and_nan_as_null emits null and wins over allow_inf_and_nan in either | order
  EXPECT_EQ(rfl::json::write(qnan, rfl::json::inf_and_nan_as_null), "null");
  EXPECT_EQ(rfl::json::write(pinf, rfl::json::inf_and_nan_as_null), "null");
  EXPECT_EQ(
      rfl::json::write(pinf, rfl::json::allow_inf_and_nan |
                                 rfl::json::inf_and_nan_as_null),
      "null");
  EXPECT_EQ(
      rfl::json::write(ninf, rfl::json::inf_and_nan_as_null |
                                 rfl::json::allow_inf_and_nan),
      "null");
}

TEST(json_flags_and_numconv, write_flags_and_prepared_key_escape_mask) {
  struct KeyEscapes {
    rfl::Rename<"a/b", std::string> slash_key;
    rfl::Rename<"café", std::string> utf8_key;
    int plain;
  };
  const KeyEscapes v{.slash_key = "x/y", .utf8_key = "café🚀", .plain = 7};

  EXPECT_EQ(rfl::json::write(v),
            R"({"a/b":"x/y","café":"café🚀","plain":7})");
  EXPECT_EQ(rfl::json::write(v, rfl::json::escape_slashes),
            R"({"a\/b":"x\/y","café":"café🚀","plain":7})");
  EXPECT_EQ(
      rfl::json::write(v, rfl::json::escape_unicode),
      R"({"a/b":"x/y","caf\u00E9":"caf\u00E9\uD83D\uDE80","plain":7})");
  EXPECT_EQ(rfl::json::write(v, rfl::json::escape_slashes |
                                    rfl::json::escape_unicode |
                                    rfl::json::newline_at_end),
            "{\"a\\/b\":\"x\\/y\",\"caf\\u00E9\":\"caf\\u00E9\\uD83D\\uDE80\",\"plain\":7}\n");

  // pretty_two_spaces takes precedence over pretty in either order
  struct Simple {
    int a;
  };
  const auto p4 = rfl::json::write(Simple{1}, rfl::json::pretty);
  const auto p2a = rfl::json::write(
      Simple{1}, rfl::json::pretty | rfl::json::pretty_two_spaces);
  const auto p2b = rfl::json::write(
      Simple{1}, rfl::json::pretty_two_spaces | rfl::json::pretty);
  EXPECT_EQ(p4, "{\n    \"a\": 1\n}");
  EXPECT_EQ(p2a, "{\n  \"a\": 1\n}");
  EXPECT_EQ(p2b, p2a);

  // write_into preserves strong exception safety & self-aliasing
  std::string buf = "saved";
  EXPECT_THROW(
      rfl::json::write_into(std::numeric_limits<double>::quiet_NaN(), buf),
      std::runtime_error);
  EXPECT_EQ(buf, "saved");
}

TEST(json_flags_and_numconv, read_flags_bom_comments_trailing_commas_and_nonfinite) {
  struct Pair {
    int a;
    int b;
  };
  const std::string with_bom = "\xEF\xBB\xBF{\"a\":1,\"b\":2}";
  EXPECT_FALSE(rfl::json::read<Pair>(with_bom));
  auto ok_bom = rfl::json::read<Pair>(with_bom, rfl::json::allow_bom);
  ASSERT_TRUE(ok_bom);
  EXPECT_EQ(ok_bom->a, 1);

  const std::string with_comments = R"(
    // leading comment
    { /* block */ "a": 1, "b": 2, } // trailing comma
  )";
  EXPECT_FALSE(rfl::json::read<Pair>(with_comments));
  EXPECT_FALSE(rfl::json::read<Pair>(with_comments, rfl::json::allow_comments));
  auto ok_both = rfl::json::read<Pair>(
      with_comments,
      rfl::json::allow_comments | rfl::json::allow_trailing_commas);
  ASSERT_TRUE(ok_both);
  EXPECT_EQ(ok_both->b, 2);

  // Unterminated block comment rejected even with allow_comments
  EXPECT_FALSE(rfl::json::read<Pair>("/* unterminated {\"a\":1,\"b\":2}",
                                     rfl::json::allow_comments));

  // Non-finite reads rejected by default, accepted under allow_inf_and_nan
  EXPECT_FALSE(rfl::json::read<double>("NaN"));
  EXPECT_FALSE(rfl::json::read<double>("-Infinity"));
  auto rnan = rfl::json::read<double>("NaN", rfl::json::allow_inf_and_nan);
  ASSERT_TRUE(rnan);
  EXPECT_TRUE(std::isnan(*rnan));
  auto rpinf =
      rfl::json::read<double>("Infinity", rfl::json::allow_inf_and_nan);
  ASSERT_TRUE(rpinf);
  EXPECT_TRUE(std::isinf(*rpinf) && !std::signbit(*rpinf));
  auto rninf =
      rfl::json::read<float>("-Infinity", rfl::json::allow_inf_and_nan);
  ASSERT_TRUE(rninf);
  EXPECT_TRUE(std::isinf(*rninf) && std::signbit(*rninf));
}

TEST(json_flags_and_numconv, float_no_double_rounding_and_flt_max) {
  // Research vectors N1..N4: direct binary32 parsing without binary64 double-rounding
  auto f1 = rfl::json::read<float>("1.0000000596046448");
  ASSERT_TRUE(f1);
  EXPECT_EQ(std::bit_cast<std::uint32_t>(*f1), 0x3F800001U);

  auto f2 = rfl::json::read<float>("7.038531e-26");
  ASSERT_TRUE(f2);
  EXPECT_EQ(std::bit_cast<std::uint32_t>(*f2), 0x15AE43FDU);

  auto f3 = rfl::json::read<float>("7.006492321624086e-46");
  ASSERT_TRUE(f3);
  EXPECT_EQ(std::bit_cast<std::uint32_t>(*f3), 0x00000001U);

  auto fmax = rfl::json::read<float>("3.4028235e38");
  ASSERT_TRUE(fmax);
  EXPECT_EQ(*fmax, FLT_MAX);

  // Overflow and non-zero underflow rejected
  EXPECT_FALSE(rfl::json::read<float>("1e-50"));
  EXPECT_FALSE(rfl::json::read<double>("1e500"));
}

TEST(json_flags_and_numconv, schubfach_edge_doubles_and_direct_schema) {
  const double edges[] = {
      0.0,
      -0.0,
      1.0,
      -1.0,
      0.1,
      0.2,
      0.3,
      1e-6,
      1e-7,
      1e20,
      1e21,
      std::numeric_limits<double>::min(),
      std::numeric_limits<double>::denorm_min(),
      std::numeric_limits<double>::max(),
      -std::numeric_limits<double>::max(),
  };
  for (const double d : edges) {
    const auto s = rfl::json::write(d);
    auto back = rfl::json::read<double>(s);
    ASSERT_TRUE(back) << "failed to parse " << s;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(*back),
              std::bit_cast<std::uint64_t>(d))
        << "roundtrip mismatch for " << s;
  }
  EXPECT_EQ(rfl::json::write(1e-6), "0.000001");
  EXPECT_EQ(rfl::json::write(1e-7), "1e-7");
  EXPECT_EQ(rfl::json::write(1e20), "100000000000000000000.0");
  EXPECT_EQ(rfl::json::write(1e21), "1e21");

  // Direct JSON Schema emission (zero yyjson_mut_doc) including Optional flattening
  struct SchemaModel {
    rfl::Description<"count", rfl::DefaultVal<int>> count = 5;
    std::optional<rfl::Variant<int, std::string>> opt_var;
    std::optional<int> opt_int;
  };
  const auto compact_schema = rfl::json::to_schema<SchemaModel>();
  EXPECT_NE(compact_schema.find("\"default\":5"), std::string::npos);
  EXPECT_NE(compact_schema.find("\"description\":\"count\""), std::string::npos);
  EXPECT_NE(compact_schema.find("\"anyOf\":["), std::string::npos);
  // Optional<Variant<int, string>> flattens anyOf instead of nesting anyOf inside anyOf
  EXPECT_EQ(compact_schema.find("\"anyOf\":[{\"anyOf\""), std::string::npos);

  const auto pretty_schema =
      rfl::json::to_schema<SchemaModel>(rfl::json::pretty_two_spaces |
                                        rfl::json::newline_at_end);
  ASSERT_FALSE(pretty_schema.empty());
  EXPECT_EQ(pretty_schema.back(), '\n');
  EXPECT_TRUE(rfl::json::read<rfl::Generic>(pretty_schema).has_value());
}

TEST(json_flags_and_numconv, long_double_and_generic_nonfinite_no_ub) {
  auto ld = rfl::json::read<long double>("1.5");
  ASSERT_TRUE(ld);
  EXPECT_DOUBLE_EQ(static_cast<double>(*ld), 1.5);

  auto g_ld = rfl::from_generic<long double>(rfl::Generic(2.25));
  ASSERT_TRUE(g_ld);
  EXPECT_DOUBLE_EQ(static_cast<double>(*g_ld), 2.25);

  const double pinf = std::numeric_limits<double>::infinity();
  auto g_inf = rfl::from_generic<double>(rfl::Generic(pinf));
  ASSERT_TRUE(g_inf);
  EXPECT_TRUE(std::isinf(*g_inf) && !std::signbit(*g_inf));

  auto g_finf = rfl::from_generic<float>(rfl::Generic(pinf));
  ASSERT_TRUE(g_finf);
  EXPECT_TRUE(std::isinf(*g_finf) && !std::signbit(*g_finf));

  // Finite double exceeding FLT_MAX is still rejected when narrowing to float.
  EXPECT_FALSE(rfl::from_generic<float>(rfl::Generic(1e100)));
}

TEST(json_flags_and_numconv, bogus_flags_and_scanner_edge_cases) {
  const rfl::json::ReadFlags bogus_read{1U << 31};
  const rfl::json::WriteFlags bogus_write{1U << 31};

  EXPECT_FALSE(rfl::json::read<int>("1", bogus_read));
  EXPECT_THROW((void)rfl::json::write(1, bogus_write), std::invalid_argument);
  std::string out = "keep";
  EXPECT_THROW(rfl::json::write_into(1, out, bogus_write),
               std::invalid_argument);
  EXPECT_EQ(out, "keep");
  EXPECT_THROW((void)rfl::json::to_schema<int>(bogus_write),
               std::invalid_argument);
  const auto tmp_path =
      (std::filesystem::temp_directory_path() / "rfl_bogus_flag_save.json")
          .string();
  EXPECT_FALSE(rfl::json::save(tmp_path, 1, bogus_write));

  // Comment edge cases
  EXPECT_FALSE(rfl::json::read<int>("/*/ 1", rfl::json::allow_comments));
  EXPECT_FALSE(rfl::json::read<int>("// only comment", rfl::json::allow_comments));
  auto c_eof = rfl::json::read<int>("42 // eof", rfl::json::allow_comments);
  ASSERT_TRUE(c_eof);
  EXPECT_EQ(*c_eof, 42);
  auto c_crlf = rfl::json::read<int>("// hdr\r\n42", rfl::json::allow_comments);
  ASSERT_TRUE(c_crlf);
  EXPECT_EQ(*c_crlf, 42);
  auto c_str = rfl::json::read<std::string>(R"("a//b/*c*/")",
                                            rfl::json::allow_comments);
  ASSERT_TRUE(c_str);
  EXPECT_EQ(*c_str, "a//b/*c*/");
  struct KV {
    int a;
  };
  auto c_kv = rfl::json::read<KV>(R"({"a" /*c*/ : /*d*/ 7 /*e*/ , /*f*/ })",
                                  rfl::json::allow_comments |
                                      rfl::json::allow_trailing_commas);
  ASSERT_TRUE(c_kv);
  EXPECT_EQ(c_kv->a, 7);

  // Trailing comma edge cases
  auto vec = rfl::json::read<std::vector<int>>("[1,2,]",
                                               rfl::json::allow_trailing_commas);
  ASSERT_TRUE(vec);
  EXPECT_EQ(*vec, (std::vector<int>{1, 2}));
  EXPECT_FALSE(
      rfl::json::read<std::vector<int>>("[,]", rfl::json::allow_trailing_commas));
  EXPECT_FALSE(rfl::json::read<KV>("{,}", rfl::json::allow_trailing_commas));
  EXPECT_FALSE(rfl::json::read<std::vector<int>>(
      "[1,,]", rfl::json::allow_trailing_commas));
  EXPECT_FALSE(
      rfl::json::read<KV>(R"({"a":1,,})", rfl::json::allow_trailing_commas));
  EXPECT_FALSE(rfl::json::read<int>("1,", rfl::json::allow_trailing_commas));

  // BOM edge cases
  EXPECT_FALSE(
      rfl::json::read<int>(" \xEF\xBB\xBF" "1", rfl::json::allow_bom));
  EXPECT_FALSE(rfl::json::read<int>("\xEF\xBB\xBF\xEF\xBB\xBF" "1",
                                    rfl::json::allow_bom));
  EXPECT_FALSE(rfl::json::read<int>("\xEF\xBB", rfl::json::allow_bom));
  EXPECT_FALSE(rfl::json::read<int>("\xEF\xBB\xBF", rfl::json::allow_bom));

  // Non-finite read edge cases
  for (const auto* s : {"+Infinity", "-Inf", "+Inf", "nan", "-NaN", "+NaN"}) {
    auto r = rfl::json::read<double>(s, rfl::json::allow_inf_and_nan);
    ASSERT_TRUE(r) << s;
  }
  for (const auto* bad : {"+1", "+0", "+-Infinity", "-+Infinity", "--Infinity",
                          "infa", "nana"}) {
    EXPECT_FALSE(rfl::json::read<double>(bad, rfl::json::allow_inf_and_nan))
        << bad;
  }
  EXPECT_FALSE(rfl::json::read<int>("NaN", rfl::json::allow_inf_and_nan));
  auto g_nan =
      rfl::json::read<rfl::Generic>("NaN", rfl::json::allow_inf_and_nan);
  ASSERT_TRUE(g_nan);
  EXPECT_TRUE(std::isnan(g_nan->to_double().value()));
  auto nested_nf = rfl::json::read<std::vector<double>>(
      "[NaN,-Infinity,+Inf]", rfl::json::allow_inf_and_nan);
  ASSERT_TRUE(nested_nf);
  ASSERT_EQ(nested_nf->size(), 3U);
  EXPECT_TRUE(std::isnan((*nested_nf)[0]));
  EXPECT_TRUE(std::isinf((*nested_nf)[1]) && std::signbit((*nested_nf)[1]));
  EXPECT_TRUE(std::isinf((*nested_nf)[2]) && !std::signbit((*nested_nf)[2]));

  // Malformed tail precedes user hooks under ALL read flags.
  struct Hooked {
    rfl::Validator<int, CountHook> id;
  };
  const auto all_read = rfl::json::allow_bom | rfl::json::allow_comments |
                        rfl::json::allow_trailing_commas |
                        rfl::json::allow_inf_and_nan;
  CountHook::calls = 0;
  EXPECT_FALSE(rfl::json::read<Hooked>(R"({"id":1} /* unterminated)", all_read));
  EXPECT_FALSE(rfl::json::read<Hooked>(R"({"id":1,,})", all_read));
  EXPECT_EQ(CountHook::calls, 0);
}

TEST(json_flags_and_numconv, writer_schema_and_fp_boundary_edges) {
  // Base64 Bytestring under escape_slashes (`0xFF,0xFF,0xFF` -> `"////"`)
  const rfl::Bytestring bs{std::byte{0xFF}, std::byte{0xFF}, std::byte{0xFF}};
  EXPECT_EQ(rfl::json::write(bs, rfl::json::escape_slashes),
            R"("\/\/\/\/")");

  // Invalid UTF-8 rejected under escape_unicode and escape_slashes
  const std::string bad_utf8s[] = {
      std::string("\xC0\xAF", 2),
      std::string("\xED\xA0\x80", 3),
      std::string("\xF0\x9F\x98", 3),
      std::string("\xF4\x90\x80\x80", 4),
  };
  for (const auto& s : bad_utf8s) {
    EXPECT_THROW((void)rfl::json::write(s, rfl::json::escape_unicode),
                 std::runtime_error);
    EXPECT_THROW((void)rfl::json::write(s, rfl::json::escape_slashes),
                 std::runtime_error);
  }

  // U+10000 and U+10FFFF surrogate pair boundaries + uppercase control hex
  EXPECT_EQ(rfl::json::write(std::string("\xF0\x90\x80\x80", 4),
                             rfl::json::escape_unicode),
            R"("\uD800\uDC00")");
  EXPECT_EQ(rfl::json::write(std::string("\xF4\x8F\xBF\xBF", 4),
                             rfl::json::escape_unicode),
            R"("\uDBFF\uDFFF")");
  EXPECT_EQ(rfl::json::write(std::string("\x1F", 1)), R"("\u001F")");

  // float non-finite
  EXPECT_THROW((void)rfl::json::write(std::numeric_limits<float>::quiet_NaN()),
               std::runtime_error);
  EXPECT_EQ(rfl::json::write(-std::numeric_limits<float>::infinity(),
                             rfl::json::allow_inf_and_nan),
            "-Infinity");
  EXPECT_EQ(rfl::json::write(std::numeric_limits<float>::quiet_NaN(),
                             rfl::json::inf_and_nan_as_null),
            "null");

  // newline_at_end appears once at root only
  struct Nested {
    struct Inner {
      int x;
    } inner;
  };
  const auto nl = rfl::json::write(Nested{{1}}, rfl::json::newline_at_end);
  EXPECT_EQ(nl, "{\"inner\":{\"x\":1}}\n");
  std::ostringstream oss;
  rfl::json::write(Nested{{1}}, oss, rfl::json::newline_at_end);
  EXPECT_EQ(oss.str(), nl);

  // FP boundary vectors + >128-byte decimal + irregular powers of 2
  EXPECT_FALSE(rfl::json::read<float>("3.4028236e38"));
  auto f_mid = rfl::json::read<float>("16777217.0000000001");
  ASSERT_TRUE(f_mid);
  EXPECT_EQ(std::bit_cast<std::uint32_t>(*f_mid), 0x4B800001U);
  EXPECT_FALSE(rfl::json::read<float>("7.006492321624085e-46"));
  auto d_min = rfl::json::read<double>("2.4703282292062328e-324");
  ASSERT_TRUE(d_min);
  EXPECT_EQ(std::bit_cast<std::uint64_t>(*d_min), 1ULL);
  EXPECT_FALSE(rfl::json::read<double>("2.4703282292062327e-324"));
  auto d_max = rfl::json::read<double>("1.7976931348623158e308");
  ASSERT_TRUE(d_max);
  EXPECT_EQ(*d_max, std::numeric_limits<double>::max());
  EXPECT_FALSE(rfl::json::read<double>("1.7976931348623159e308"));
  const std::string long_dec = "0." + std::string(310, '0') + "1";
  auto d_long = rfl::json::read<double>(long_dec);
  ASSERT_TRUE(d_long);
  EXPECT_DOUBLE_EQ(*d_long, 1e-311);
  EXPECT_FALSE(rfl::json::read<double>("0x1p0"));
  EXPECT_EQ(rfl::json::write(0.1f), "0.10000000149011612");
  for (const double v : {0.5, 4503599627370496.0, 9007199254740992.0, 1.5,
                         10.5, 100.5, 1000.5, 1234.5}) {
    const auto s = rfl::json::write(v);
    auto back = rfl::json::read<double>(s);
    ASSERT_TRUE(back) << s;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(*back),
              std::bit_cast<std::uint64_t>(v));
  }

  // Direct to_schema edge cases (incl. DefaultIfMissing without _no_required)
  struct OptEdges {
    int req;
    std::optional<std::optional<int>> nested_opt;
    std::optional<rfl::Description<"desc", rfl::Variant<int, std::string>>>
        described_var;
    std::optional<rfl::Variant<int, std::string>> plain_var;
    std::optional<rfl::Validator<int, rfl::NotEqualTo<0>>> neq;
  };
  const auto s_def = rfl::json::to_schema<OptEdges, rfl::DefaultIfMissing>(
      rfl::json::escape_slashes, "schema-comment");
  EXPECT_NE(s_def.find(R"("$comment":"schema-comment")"), std::string::npos);
  EXPECT_NE(s_def.find(R"("required":[])"), std::string::npos);
  EXPECT_NE(s_def.find(R"(https:\/\/json-schema.org\/draft\/2020-12\/schema)"),
            std::string::npos);
  // Nested optional emits exactly one {"type":"null"} in its anyOf, and
  // described_var stays wrapped (not flattened into bare anyOf).
  EXPECT_NE(
      s_def.find(R"("nested_opt":{"anyOf":[{"type":"integer"},{"type":"null"}]})"),
      std::string::npos)
      << s_def;
  EXPECT_NE(s_def.find(R"("description":"desc")"), std::string::npos) << s_def;
  // Negative hex-float tokens must be rejected consistently across all paths.
  EXPECT_FALSE(rfl::json::read<double>("-0x1p0"));
  EXPECT_FALSE(rfl::json::read<double>("0x1p0"));
  const auto s_oneof = rfl::json::to_schema<OptEdges, rfl::VariantsAsOneOf>();
  EXPECT_NE(s_oneof.find(R"("oneOf":[)"), std::string::npos);
}

}  // namespace v31_flags_numconv_test
