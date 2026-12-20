#if __has_include(<rfl/json/internal/DirectJsonFastError.hpp>)

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "test_json_dom.hpp"

namespace test_direct_json_fast_error {

using test_json_dom::read_via_dom;

struct ProbePacket {
  std::string instruction;
  int sequence_id = 0;
  int error_id = 0;
};

struct ProbeWithDefaultVal {
  std::string instruction;
  rfl::DefaultVal<int> sequence_id = 1;
};

struct LeafRecord8 {
  int f0;
  int f1;
  double f2;
  bool f3;
  std::string f4;
  std::string f5;
  std::int64_t f6;
  std::uint64_t f7;
};

struct EscapedKeyTarget {
  rfl::Rename<"a\nb", int> newline_key = 0;
  int x = 0;
};

TEST(json, direct_fast_error_no_extra_and_fail_fast_contract) {
  auto check_exact_err = [](const auto& _dir, const auto& _yy,
                            const char* _label) {
    ASSERT_EQ(_dir.has_value(), _yy.has_value()) << _label;
    if (!_dir) {
      EXPECT_EQ(_dir.error().what(), _yy.error().what()) << _label;
      ASSERT_EQ(_dir.error().details().size(), _yy.error().details().size())
          << _label;
      for (std::size_t i = 0; i < _dir.error().details().size(); ++i) {
        EXPECT_EQ(_dir.error().details()[i].path, _yy.error().details()[i].path)
            << _label << " idx=" << i;
        EXPECT_EQ(_dir.error().details()[i].message,
                  _yy.error().details()[i].message)
            << _label << " idx=" << i;
      }
    }
  };

  // 1. Single & multiple unused keys + missing required fields parity.
  const std::string probe_miss =
      R"({"Command":"FRC_GetStatus","ErrorID":0,"ServoReady":1,"TPMode":0})";
  check_exact_err(rfl::json::read<ProbePacket, rfl::NoExtraFields>(probe_miss),
                  read_via_dom<ProbePacket, rfl::NoExtraFields>(probe_miss),
                  "no_extra_multi");
  check_exact_err(
      rfl::json::read<ProbePacket, rfl::NoExtraFields, rfl::FailFast>(
          probe_miss),
      read_via_dom<ProbePacket, rfl::NoExtraFields, rfl::FailFast>(probe_miss),
      "no_extra_fail_fast_first_key");

  // 2. B3 explicit contract:
  //    - NoExtraFields ALONE validates full JSON syntax & trailing bytes after
  //      an unknown key (exact yyjson parity).
  //    - NoExtraFields + FailFast intentionally early-aborts on the first
  //      unexpected key with "Value named '<k>' not used." without scanning
  //      malformed bytes after it.
  const std::string bad_tail = R"({"Command":"X", BROKEN_JSON_TAIL!!!)";
  check_exact_err(rfl::json::read<ProbePacket, rfl::NoExtraFields>(bad_tail),
                  read_via_dom<ProbePacket, rfl::NoExtraFields>(bad_tail),
                  "no_extra_alone_bad_tail_syntax");
  const std::string trailing_garbage = R"({"Command":"X"} trailing)";
  check_exact_err(
      rfl::json::read<ProbePacket, rfl::NoExtraFields>(trailing_garbage),
      read_via_dom<ProbePacket, rfl::NoExtraFields>(trailing_garbage),
      "no_extra_alone_trailing_garbage");

  const auto ff_early =
      rfl::json::read<ProbePacket, rfl::NoExtraFields, rfl::FailFast>(bad_tail);
  ASSERT_FALSE(ff_early.has_value());
  EXPECT_EQ(ff_early.error().what(), "Value named 'Command' not used.");
  ASSERT_EQ(ff_early.error().details().size(), 1u);
  ASSERT_EQ(ff_early.error().details()[0].path.size(), 1u);
  EXPECT_EQ(std::get<std::string>(ff_early.error().details()[0].path[0]),
            "Command");

  // 3. >16 unknown keys (exercises spill_unused_view_cold + kErrLimit = 10
  //    truncation message + full details() vector).
  std::string many_extra = "{";
  for (int i = 0; i < 20; ++i) {
    if (i > 0) many_extra.push_back(',');
    many_extra += "\"u" + std::to_string(i) + "\":" + std::to_string(i);
  }
  many_extra.push_back('}');
  check_exact_err(rfl::json::read<ProbePacket, rfl::NoExtraFields>(many_extra),
                  read_via_dom<ProbePacket, rfl::NoExtraFields>(many_extra),
                  "spill_20_extra_keys");
  check_exact_err(
      rfl::json::read<ProbePacket, rfl::NoExtraFields, rfl::DefaultIfMissing>(
          many_extra),
      read_via_dom<ProbePacket, rfl::NoExtraFields, rfl::DefaultIfMissing>(
          many_extra),
      "spill_20_extra_keys_default_if_missing");

  // 4. Escaped unknown keys (incl. unicode escape & embedded newline
  // indentation)
  //    and DefaultVal / DefaultIfMissing unused-field message suffix parity.
  const std::string esc_one =
      R"({"instruction":"ok","sequence_id":1,"error_id":0,"\u0066oo":1})";
  check_exact_err(rfl::json::read<ProbePacket, rfl::NoExtraFields>(esc_one),
                  read_via_dom<ProbePacket, rfl::NoExtraFields>(esc_one),
                  "escaped_extra_single");
  check_exact_err(
      rfl::json::read<ProbePacket, rfl::NoExtraFields, rfl::FailFast>(esc_one),
      read_via_dom<ProbePacket, rfl::NoExtraFields, rfl::FailFast>(esc_one),
      "escaped_extra_fail_fast");
  const std::string esc_bad_tail = R"({"\u0066oo":1, BROKEN_TAIL!!!)";
  const auto esc_ff_early =
      rfl::json::read<ProbePacket, rfl::NoExtraFields, rfl::FailFast>(
          esc_bad_tail);
  ASSERT_FALSE(esc_ff_early.has_value());
  EXPECT_EQ(esc_ff_early.error().what(), "Value named 'foo' not used.");
  const std::string esc_nl = R"({"a\nb":1,"x":2,"line1\nline2":3,"other":4})";
  check_exact_err(rfl::json::read<EscapedKeyTarget, rfl::NoExtraFields>(esc_nl),
                  read_via_dom<EscapedKeyTarget, rfl::NoExtraFields>(esc_nl),
                  "escaped_newline_key_indent");

  const std::string defval_extra = R"({"instruction":"ok","bogus":1})";
  check_exact_err(
      rfl::json::read<ProbeWithDefaultVal, rfl::NoExtraFields>(defval_extra),
      read_via_dom<ProbeWithDefaultVal, rfl::NoExtraFields>(defval_extra),
      "default_val_extra_single");
  const std::string defval_multi = R"({"bogus":1})";
  check_exact_err(
      rfl::json::read<ProbeWithDefaultVal, rfl::NoExtraFields>(defval_multi),
      read_via_dom<ProbeWithDefaultVal, rfl::NoExtraFields>(defval_multi),
      "default_val_extra_and_missing");
}

TEST(json, direct_leaf_straight_line_and_geojson_pair_reader) {
  static_assert(rfl::json::internal::DirectJsonReader<
                rfl::Processors<>>::StructMeta<LeafRecord8>::kLeafStraightLine);

  const LeafRecord8 orig{
      1,       -2,      3.5,           true,
      "hello", "world", -9999999999LL, 18446744073709551615ULL};
  const std::string in_order = rfl::json::write(orig);
  const auto r1 = rfl::json::read<LeafRecord8>(in_order);
  ASSERT_TRUE(r1.has_value());
  EXPECT_EQ(rfl::json::write(*r1), in_order);

  // Out-of-order fallthrough from kLeafStraightLine to hash lookup.
  const std::string out_of_order =
      R"({"f7":18446744073709551615,"f0":1,"f2":3.5,"f1":-2,"f5":"world","f3":true,"f6":-9999999999,"f4":"hello"})";
  const auto r2 = rfl::json::read<LeafRecord8>(out_of_order);
  ASSERT_TRUE(r2.has_value());
  EXPECT_EQ(rfl::json::write(*r2), in_order);

  // Extra trailing field after last leaf field + missing field error parity.
  const std::string with_extra =
      in_order.substr(0, in_order.size() - 1) + R"(,"extra_ignored":[1,2,3]})";
  const auto r3 = rfl::json::read<LeafRecord8>(with_extra);
  ASSERT_TRUE(r3.has_value());
  EXPECT_EQ(rfl::json::write(*r3), in_order);
  const auto r3_no_extra =
      rfl::json::read<LeafRecord8, rfl::NoExtraFields>(with_extra);
  const auto r3_no_extra_yy =
      read_via_dom<LeafRecord8, rfl::NoExtraFields>(with_extra);
  ASSERT_FALSE(r3_no_extra.has_value());
  EXPECT_EQ(r3_no_extra.error().what(), r3_no_extra_yy.error().what());

  const std::string missing_tail = R"({"f0":1,"f1":2})";
  const auto m_dir = rfl::json::read<LeafRecord8>(missing_tail);
  const auto m_yy = read_via_dom<LeafRecord8>(missing_tail);
  ASSERT_FALSE(m_dir.has_value());
  EXPECT_EQ(m_dir.error().what(), m_yy.error().what());

  // GeoJSON coordinate pair fast loop across array/pair/tuple + bare "-0"
  // parity.
  const std::string geo =
      R"([[-122.4194,37.7749],[0,-0],[-0.0,1.5e-4],[180.0,-90.0]])";
  const auto ga = rfl::json::read<std::vector<std::array<double, 2>>>(geo);
  const auto gay = read_via_dom<std::vector<std::array<double, 2>>>(geo);
  ASSERT_TRUE(ga.has_value() && gay.has_value());
  ASSERT_EQ(ga->size(), 4u);
  EXPECT_EQ(std::signbit((*ga)[1][1]), std::signbit((*gay)[1][1]));
  EXPECT_FALSE(std::signbit((*ga)[1][1]));  // bare "-0" -> +0.0 matching yyjson
  EXPECT_TRUE(std::signbit((*ga)[2][0]));   // "-0.0" -> -0.0 matching yyjson
  EXPECT_EQ(rfl::json::write(*ga), rfl::json::write(*gay));

  const auto gp = rfl::json::read<std::vector<std::pair<double, double>>>(geo);
  ASSERT_TRUE(gp.has_value());
  EXPECT_EQ(rfl::json::write(*gp), rfl::json::write(*gay));

  const auto gt = rfl::json::read<std::vector<std::tuple<double, double>>>(geo);
  ASSERT_TRUE(gt.has_value());
  EXPECT_EQ(rfl::json::write(*gt), rfl::json::write(*gay));

  // Malformed GeoJSON pair falls back cleanly and reports error.
  const auto bad_geo =
      rfl::json::read<std::vector<std::array<double, 2>>>("[[1.0,2.0,3.0]]");
  EXPECT_FALSE(bad_geo.has_value());
}

}  // namespace test_direct_json_fast_error

#endif
