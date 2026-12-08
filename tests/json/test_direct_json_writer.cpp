#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <sstream>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace test_direct_json_writer {

namespace {

template <class... Ps, class T>
std::string write_via_dom(const T& _obj, const yyjson_write_flag _flag = 0) {
  using CleanT = std::remove_cvref_t<T>;
  using ParentType = rfl::parsing::Parent<rfl::json::Writer>;
  auto w = rfl::json::Writer();
  rfl::json::Parser<CleanT, rfl::Processors<Ps...>>::write(
      w, _obj, typename ParentType::Root{});
  yyjson_write_err err;
  const char* json_c_str =
      yyjson_mut_write_opts(w.doc(), _flag, NULL, NULL, &err);
  if (!json_c_str) {
    throw std::runtime_error("An error occured while writing to JSON: " +
                             std::string(err.msg));
  }
  const auto json_str = std::string(json_c_str);
  free((void*)json_c_str);
  return json_str;
}

template <class... Ps, class T>
void expect_parity_with_dom(const T& _obj) {
  const std::string direct = rfl::json::write<Ps...>(_obj);
  const std::string dom = write_via_dom<Ps...>(_obj, 0);
  EXPECT_EQ(direct, dom);

  std::ostringstream oss;
  rfl::json::write<Ps...>(_obj, oss);
  EXPECT_EQ(oss.str(), dom);
}

}  // namespace

TEST(json, direct_writer_ascii_and_swar_lane_offsets) {
  // All 128 ASCII bytes (including embedded NUL, controls, quotes, backslash,
  // forward slash, and 0x7F DEL) tested across SWAR 8-byte alignment offsets.
  for (int c = 0; c < 128; ++c) {
    for (std::size_t prefix_len : {0u, 1u, 7u, 8u, 9u, 15u, 16u, 17u}) {
      std::string s(prefix_len, 'a');
      s.push_back(static_cast<char>(c));
      s.append("tail");
      expect_parity_with_dom(s);
    }
  }

  // All 32 control characters plus special chars in one string.
  std::string all_ctrl;
  for (int c = 0; c < 0x20; ++c) {
    all_ctrl.push_back(static_cast<char>(c));
  }
  all_ctrl.push_back('"');
  all_ctrl.push_back('\\');
  all_ctrl.push_back('/');
  all_ctrl.push_back(static_cast<char>(0x7F));
  expect_parity_with_dom(all_ctrl);
}

TEST(json, direct_writer_utf8_valid_and_invalid) {
  // Boundary valid 2-, 3-, and 4-byte UTF-8 sequences + ASCII mixes.
  const std::vector<std::string> valid = {
      "\xC2\x80",              // U+0080
      "\xDF\xBF",              // U+07FF
      "\xE0\xA0\x80",          // U+0800
      "\xED\x9F\xBF",          // U+D7FF
      "\xEE\x80\x80",          // U+E000
      "\xEF\xBF\xBF",          // U+FFFF
      "\xF0\x90\x80\x80",      // U+10000
      "\xF4\x8F\xBF\xBF",      // U+10FFFF
      "prefix_caf\xC3\xA9_\xE2\x82\xAC_\xF0\x9F\x98\x80_suffix",
      "01234567\xC3\xA9\"\\\n\t\xF0\x9F\x9A\x80",
  };
  for (const auto& s : valid) {
    expect_parity_with_dom(s);
  }

  // Invalid UTF-8 sequences must throw just like yyjson_mut_write_opts(flag=0).
  const std::vector<std::string> invalid = {
      "\x80",                  // lone continuation
      "\xC0\xAF",              // overlong 2-byte
      "\xC1\xBF",              // overlong 2-byte
      "\xE0\x80\x80",          // overlong 3-byte
      "\xED\xA0\x80",          // UTF-16 high surrogate U+D800
      "\xED\xBF\xBF",          // UTF-16 low surrogate U+DFFF
      "\xF0\x80\x80\x80",      // overlong 4-byte
      "\xF4\x90\x80\x80",      // > U+10FFFF
      "\xC2",                  // truncated 2-byte
      "\xE2\x82",              // truncated 3-byte
      "\xF0\x9F\x98",          // truncated 4-byte
      "0123456789\xFF",        // invalid byte after SWAR chunk
  };
  for (const auto& bad : invalid) {
    EXPECT_THROW(static_cast<void>(rfl::json::write(bad)), std::runtime_error);
    EXPECT_THROW(static_cast<void>(write_via_dom(bad, 0)), std::runtime_error);
  }
}

TEST(json, direct_writer_numbers_and_extremes) {
  struct NumBox {
    std::int64_t i_min = std::numeric_limits<std::int64_t>::min();
    std::int64_t i_max = std::numeric_limits<std::int64_t>::max();
    std::int64_t i_zero = 0;
    std::int64_t i_neg1 = -1;
    std::uint64_t u_zero = 0;
    std::uint64_t u_max = std::numeric_limits<std::uint64_t>::max();
    std::vector<std::int64_t> i_bounds = {
        -10000, -9999, -1000, -999, -100, -99, -10, -9, -1,
        0,      1,     9,     10,   99,   100, 999, 1000, 9999, 10000};
    std::vector<double> d_bounds = {
        0.0,
        -0.0,
        1.0,
        -1.0,
        0.5,
        -0.25,
        3.141592653589793,
        9007199254740991.0,
        -9007199254740991.0,
        9007199254740992.0,
        1e20,
        1e21,
        -1e21,
        std::numeric_limits<double>::min(),
        std::numeric_limits<double>::max(),
        std::numeric_limits<double>::denorm_min(),
    };
  };
  expect_parity_with_dom(NumBox{});

  // NaN / Inf must throw under default flag=0, and route cleanly under flags.
  const double nan_val = std::numeric_limits<double>::quiet_NaN();
  const double inf_val = std::numeric_limits<double>::infinity();
  EXPECT_THROW(static_cast<void>(rfl::json::write(nan_val)), std::runtime_error);
  EXPECT_THROW(static_cast<void>(rfl::json::write(inf_val)), std::runtime_error);
  EXPECT_THROW(static_cast<void>(rfl::json::write(-inf_val)), std::runtime_error);
  EXPECT_EQ(rfl::json::write(nan_val, YYJSON_WRITE_INF_AND_NAN_AS_NULL), "null");
  EXPECT_EQ(rfl::json::write(inf_val, YYJSON_WRITE_ALLOW_INF_AND_NAN),
            "Infinity");
}

TEST(json, direct_writer_stack_to_heap_spill_boundaries) {
  // Exercise 4 KiB stack buffer boundary, 64 KiB initial heap spill, and >128 KiB
  // multi-grow paths for both std::string and std::ostream outputs.
  for (std::size_t n : {0u, 4092u, 4093u, 4094u, 4095u, 4096u, 4097u, 8192u,
                        65534u, 65535u, 65536u, 65537u, 200000u}) {
    std::string payload(n, 'x');
    if (n > 10) {
      payload[n - 3] = '"';
      payload[n - 2] = '\n';
    }
    expect_parity_with_dom(payload);
  }
}

TEST(json, direct_writer_complex_types_and_flags) {
  struct Inner {
    std::string key;
    std::optional<int> opt;
  };
  struct Outer {
    bool flag = true;
    rfl::Bytestring bytes;
    std::variant<int, Inner> var;
    std::map<std::string, std::string> esc_keys;
    rfl::ExtraFields<std::string> extras;
  };

  Outer o;
  o.bytes = {std::byte{0x00}, std::byte{0xFF}, std::byte{0x42}};
  o.var = Inner{"nested\"val", 7};
  o.esc_keys["k\"1\n"] = "v\\1\t";
  o.esc_keys["caf\xC3\xA9"] = "ok";
  o.extras["ex\"a"] = "val";

  expect_parity_with_dom(o);
  expect_parity_with_dom<rfl::NoOptionals>(o);

  struct Pos {
    int a = 1;
    std::string b = "two";
    std::optional<int> c = std::nullopt;
  };
  expect_parity_with_dom<rfl::NoFieldNames>(Pos{});

  // Non-zero formatting flags must continue using yyjson_mut_write_opts.
  const std::string slash = "a/b";
  EXPECT_EQ(rfl::json::write(slash, YYJSON_WRITE_ESCAPE_SLASHES), "\"a\\/b\"");
  EXPECT_EQ(rfl::json::write(Pos{}, rfl::json::pretty),
            write_via_dom(Pos{}, rfl::json::pretty));
}

}  // namespace test_direct_json_writer
