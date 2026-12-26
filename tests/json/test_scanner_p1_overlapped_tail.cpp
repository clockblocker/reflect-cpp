#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <rfl/json.hpp>

namespace test_scanner_p1_overlapped_tail {

using rfl::json::detail::BoundaryBuf;
using rfl::json::detail::ScannerIsa;

constexpr std::array<ScannerIsa, 4> kAllIsas = {
    ScannerIsa::Scalar,
    ScannerIsa::Ssse3,
    ScannerIsa::Avx2Shift,
    ScannerIsa::Avx2,
};

// Exact-size heap allocation so ASan/UBSan place redzones immediately before
// byte 0 and immediately after byte `n - 1`, catching any 1-byte underflow
// (e.g. accidental `end - 64` on `len < 64`) or 1-byte overflow past `end`.
void check_all_isas_exact(const std::string& src, const bool expect_ok,
                          const char* ctx) {
  const std::size_t n = src.size();
  std::unique_ptr<char[]> exact(n > 0U ? new char[n] : nullptr);
  if (n > 0U) {
    std::memcpy(exact.get(), src.data(), n);
  }
  const std::string_view sv(n > 0U ? exact.get() : "", n);

  for (const ScannerIsa isa : kAllIsas) {
    BoundaryBuf bb;
    const auto res = rfl::json::detail::scan_with_isa(sv, bb, isa);
    EXPECT_EQ(res.has_value(), expect_ok)
        << ctx << " isa=" << static_cast<int>(isa) << " len=" << n
        << (res ? "" : (" err=" + res.error().what()));
  }
  BoundaryBuf bb_def;
  const auto res_def = rfl::json::detail::scan(sv, bb_def);
  EXPECT_EQ(res_def.has_value(), expect_ok)
      << ctx << " scan() len=" << n
      << (res_def ? "" : (" err=" + res_def.error().what()));
}

std::string make_exact_object(const std::size_t target_len) {
  const std::string pre = R"({"k":")";
  const std::string suf = R"("})";
  if (target_len < pre.size() + suf.size()) return "{}";
  return pre + std::string(target_len - pre.size() - suf.size(), 'a') + suf;
}

TEST(scanner_p1_overlapped_tail, exact_boundary_lengths_63_to_129) {
  constexpr std::size_t kLengths[] = {63U, 64U, 65U, 95U, 96U, 97U,
                                      127U, 128U, 129U};
  for (const std::size_t n : kLengths) {
    // 1. Valid compact JSON object of exact length `n`.
    const std::string valid_obj = make_exact_object(n);
    ASSERT_EQ(valid_obj.size(), n);
    check_all_isas_exact(valid_obj, true, "valid_obj");

    // 2. Valid JSON string of exact length `n`.
    const std::string valid_str = "\"" + std::string(n - 2U, 'x') + "\"";
    ASSERT_EQ(valid_str.size(), n);
    check_all_isas_exact(valid_str, true, "valid_str");

    // 3. Valid JSON integer of exact length `n`.
    const std::string valid_int = "1" + std::string(n - 1U, '2');
    ASSERT_EQ(valid_int.size(), n);
    check_all_isas_exact(valid_int, true, "valid_int");

    // 4. Valid object with trailing whitespace up to exact length `n`.
    const std::string padded_ws = R"({"a":1,"b":true})" +
                                  std::string(n - 16U, ' ');
    ASSERT_EQ(padded_ws.size(), n);
    check_all_isas_exact(padded_ws, true, "padded_ws");

    // 5. Unclosed string of exact length `n`.
    const std::string unclosed_str = "\"" + std::string(n - 1U, 'q');
    ASSERT_EQ(unclosed_str.size(), n);
    check_all_isas_exact(unclosed_str, false, "unclosed_str");

    // 6. Missing closing brace of exact length `n`.
    const std::string unclosed_obj =
        std::string(R"({"k":")") + std::string(n - 7U, 'v') + "\"";
    ASSERT_EQ(unclosed_obj.size(), n);
    check_all_isas_exact(unclosed_obj, false, "unclosed_obj");

    // 7. Trailing garbage byte at exact `end - 1`.
    const std::string trailing_bad =
        std::string(R"({"k":")") + std::string(n - 9U, 'v') + "\"}x";
    ASSERT_EQ(trailing_bad.size(), n);
    check_all_isas_exact(trailing_bad, false, "trailing_bad");

    // 8. Truncated backslash escape at exact `end - 1`.
    const std::string trunc_esc = "\"" + std::string(n - 2U, 'z') + "\\";
    ASSERT_EQ(trunc_esc.size(), n);
    check_all_isas_exact(trunc_esc, false, "trunc_esc");
  }
}

TEST(scanner_p1_overlapped_tail, short_and_fanuc_lengths_all_isas) {
  // < 64 B lengths exercising `fill_padded_tail_64` / `fill_padded_tail_64_avx2`
  // (including `rem == 32`, `33`, `48`, `63`) across all 4 ISAs.
  constexpr std::size_t kShortLengths[] = {8U,  9U,  15U, 16U, 17U,
                                           31U, 32U, 33U, 47U, 48U, 63U};
  for (const std::size_t n : kShortLengths) {
    const std::string obj = make_exact_object(n);
    ASSERT_EQ(obj.size(), n);
    check_all_isas_exact(obj, true, "short_ascii");

    // Short (< 64 B) with valid multi-byte UTF-8 (`€` = 3 bytes).
    if (n >= 11U) {
      const std::string pre = R"({"k":")";
      const std::string utf8 = "\xE2\x82\xAC";
      const std::string suf = R"("})";
      const std::string u =
          pre + std::string(n - pre.size() - utf8.size() - suf.size(), 'a') +
          utf8 + suf;
      ASSERT_EQ(u.size(), n);
      check_all_isas_exact(u, true, "short_utf8_valid");
    }

    // Short (< 64 B) with invalid UTF-8 lead before closing quote.
    if (n >= 9U) {
      const std::string pre = R"({"k":")";
      const std::string suf = R"("})";
      std::string bad =
          pre + std::string(n - pre.size() - 1U - suf.size(), 'a');
      bad.push_back(static_cast<char>(0xC3));
      bad += suf;
      ASSERT_EQ(bad.size(), n);
      check_all_isas_exact(bad, false, "short_utf8_invalid");
    }
  }

  // Real FANUC RMI packet lengths (96, 176, 190, 302 B) with 32/48/62/46 B tails.
  const std::string fanuc_packets[] = {
      R"({"Communication":"FRC_Connect","ErrorID":0,"PortNumber":16001,"MajorVersion":3,"MinorVersion":1})",
      R"({"Command":"FRC_ReadJointAngles","ErrorID":0,"TimeTag":123457,"JointAngle":{"J1":10.5,"J2":-25.25,"J3":45.0,"J4":0.0,"J5":-60.5,"J6":90.0,"J7":0.0,"J8":0.0,"J9":0.0},"Group":1})",
      R"({"Command":"FRC_GetStatus","ErrorID":0,"ServoReady":1,"TPMode":0,"RMIMotionStatus":1,"ProgramStatus":0,"SingleStepMode":0,"NumberUTool":1,"NextSequenceID":44,"NumberUFrame":2,"Override":100})",
      R"({"Command":"FRC_ReadCartesianPosition","ErrorID":0,"TimeTag":123456,"Configuration":{"UToolNumber":1,"UFrameNumber":2,"Front":1,"Up":1,"Left":0,"Flip":0,"Turn4":0,"Turn5":0,"Turn6":0},"Position":{"X":450.25,"Y":-120.5,"Z":300.75,"W":179.5,"P":0.25,"R":-45.0,"Ext1":0.0,"Ext2":0.0,"Ext3":0.0},"Group":1})",
  };
  for (const auto& pkt : fanuc_packets) {
    check_all_isas_exact(pkt, true, "fanuc_packet");
  }
}

TEST(scanner_p1_overlapped_tail, truncated_and_invalid_utf8_at_tail_positions) {
  constexpr std::size_t kLengths[] = {63U, 64U, 65U, 95U, 96U, 97U,
                                      127U, 128U, 129U};
  for (const std::size_t n : kLengths) {
    // 1. Truncated 2-byte sequence starting at `end - 1` (EOF right after lead).
    {
      std::string s = "\"" + std::string(n - 2U, 'a');
      s.push_back(static_cast<char>(0xC3));
      ASSERT_EQ(s.size(), n);
      check_all_isas_exact(s, false, "trunc_utf8_eof_end_minus_1");
    }
    // 2. Truncated 2-byte sequence at `end - 2` followed by closing `"` at `end - 1`.
    {
      std::string s = "\"" + std::string(n - 3U, 'a');
      s.push_back(static_cast<char>(0xC3));
      s.push_back('"');
      ASSERT_EQ(s.size(), n);
      check_all_isas_exact(s, false, "trunc_utf8_end_minus_2");
    }
    // 3. Truncated 3-byte sequence (`E2 82`) at `end - 3 .. end - 2` before `"`.
    {
      std::string s = "\"" + std::string(n - 4U, 'a');
      s.push_back(static_cast<char>(0xE2));
      s.push_back(static_cast<char>(0x82));
      s.push_back('"');
      ASSERT_EQ(s.size(), n);
      check_all_isas_exact(s, false, "trunc_utf8_3b_end_minus_3");
    }
    // 4. Truncated 4-byte sequence (`F0 9F 98`) at `end - 3 .. end - 1` (EOF).
    {
      std::string s = "\"" + std::string(n - 4U, 'a');
      s.push_back(static_cast<char>(0xF0));
      s.push_back(static_cast<char>(0x9F));
      s.push_back(static_cast<char>(0x98));
      ASSERT_EQ(s.size(), n);
      check_all_isas_exact(s, false, "trunc_utf8_4b_eof_end_minus_3");
    }
    // 5. Truncated 4-byte sequence (`F0 9F 98`) inside object before `"}`.
    {
      const std::string pre = R"({"k":")";
      const std::string suf = R"("})";
      std::string s =
          pre + std::string(n - pre.size() - 3U - suf.size(), 'a');
      s.push_back(static_cast<char>(0xF0));
      s.push_back(static_cast<char>(0x9F));
      s.push_back(static_cast<char>(0x98));
      s += suf;
      ASSERT_EQ(s.size(), n);
      check_all_isas_exact(s, false, "trunc_utf8_4b_before_close");
    }
    // 6. Lone continuation byte `0x80` at `end - 2` before `"`.
    {
      std::string s = "\"" + std::string(n - 3U, 'a');
      s.push_back(static_cast<char>(0x80));
      s.push_back('"');
      ASSERT_EQ(s.size(), n);
      check_all_isas_exact(s, false, "lone_cont_end_minus_2");
    }
    // 7. Overlong 2-byte `C0 80` at `end - 3 .. end - 2` before `"`.
    {
      std::string s = "\"" + std::string(n - 4U, 'a');
      s.push_back(static_cast<char>(0xC0));
      s.push_back(static_cast<char>(0x80));
      s.push_back('"');
      ASSERT_EQ(s.size(), n);
      check_all_isas_exact(s, false, "overlong2_end_minus_3");
    }
    // 8. Non-ASCII byte outside string at `end - 1`.
    {
      std::string s =
          std::string(R"({"k":")") + std::string(n - 9U, 'a') + "\"}";
      s.push_back(static_cast<char>(0xC3));
      ASSERT_EQ(s.size(), n);
      check_all_isas_exact(s, false, "non_ascii_outside_string_end_minus_1");
    }
  }
}

TEST(scanner_p1_overlapped_tail,
     ascii_gated_utf8_prev_non_ascii_catches_block_boundary_truncation) {
  // Mathematical proof check: block 0 `[0..63]` ends with an incomplete
  // multi-byte UTF-8 sequence, while block 1 `[64..end)` is 100% PURE ASCII!
  // `prev_non_ascii != 0` MUST trigger UTF-8 validation on block 1 (both for
  // full 64B blocks AND overlapped `< 64 B` tails) and reject!
  const std::string incomplete_tails[] = {
      std::string("\xC3", 1),          // incomplete 2-byte at byte 63
      std::string("\xE2\x82", 2),      // incomplete 3-byte at bytes 62..63
      std::string("\xF0\x9F\x98", 3),  // incomplete 4-byte at bytes 61..63
      std::string("\xE2", 1),          // 3-byte lead alone at byte 63
      std::string("\xF0\x9F", 2),      // 4-byte prefix at bytes 62..63
  };
  constexpr std::size_t kTailLens[] = {1U, 2U, 15U, 16U, 31U, 32U, 63U, 64U,
                                       65U, 128U};

  for (const auto& inc : incomplete_tails) {
    for (const std::size_t tail_len : kTailLens) {
      // Total length = 64 + tail_len. Bytes [0..63] = `"` + 'a'... + `inc`.
      // Bytes [64..64+tail_len-1] = pure ASCII ending in `"`!
      std::string doc = "\"" + std::string(64U - 1U - inc.size(), 'a') + inc;
      ASSERT_EQ(doc.size(), 64U);
      doc.append(tail_len - 1U, 'b');
      doc.push_back('"');
      ASSERT_EQ(doc.size(), 64U + tail_len);
      check_all_isas_exact(doc, false, "block0_incomplete_then_pure_ascii");
    }
  }

  // Multi-block state reset check:
  // Block 0 has VALID UTF-8, Block 1 is pure ASCII, Block 2 (or overlapped tail)
  // has either VALID or INVALID UTF-8.
  {
    const std::string blk0 =
        std::string(R"({"k":")") + "\xE2\x82\xAC" + std::string(55U, 'a');
    ASSERT_EQ(blk0.size(), 64U);
    const std::string blk1(64U, 'b');  // pure ASCII block
    const std::string valid_tail = std::string(10U, 'c') + "\xC3\xA9" + R"("})";
    check_all_isas_exact(blk0 + blk1 + valid_tail, true,
                         "valid_utf8_ascii_valid_utf8");

    const std::string bad_tail =
        std::string(10U, 'c') + std::string("\x80", 1) + R"("})";
    check_all_isas_exact(blk0 + blk1 + bad_tail, false,
                         "valid_utf8_ascii_bad_utf8");

    const std::string bad_blk0 =
        std::string(R"({"k":")") + "\xC0\x80" + std::string(56U, 'a');
    ASSERT_EQ(bad_blk0.size(), 64U);
    const std::string ascii_tail = std::string(12U, 'c') + R"("})";
    check_all_isas_exact(bad_blk0 + blk1 + ascii_tail, false,
                         "bad_utf8_then_two_ascii_blocks");
  }
}

TEST(scanner_p1_overlapped_tail,
     utf8_straddling_block_and_overlapped_window_boundaries) {
  const std::string valid_seqs[] = {
      "\xC3\xA9",          // U+00E9 'é' (2 bytes)
      "\xE2\x82\xAC",      // U+20AC '€' (3 bytes)
      "\xF0\x9F\x98\x80",  // U+1F600 '😀' (4 bytes)
  };
  const std::string invalid_seqs[] = {
      "\xC0\xAF",          // overlong 2-byte
      "\xE0\x80\xAF",      // overlong 3-byte
      "\xED\xA0\x80",      // UTF-16 surrogate U+D800
      "\xF0\x80\x80\xAF",  // overlong 4-byte
      "\xF4\x90\x80\x80",  // > U+10FFFF
  };

  // Test straddling:
  // - byte 63..64 (block 0 -> overlapped tail for len in 65..127, or block 1 for len >= 128)
  // - byte `end - 65..end - 64` (start of overlapped `[end - 64, end)` load window!)
  // - byte 127..128 (block 1 -> overlapped tail for len = 129, 150)
  struct Case {
    std::size_t total_len;
    std::size_t boundary;
  };
  const Case cases[] = {
      {80U, 64U},          // straddles 63..64 into 16B overlapped tail
      {80U, 80U - 64U},    // straddles end-65..end-64 (15..16)
      {96U, 64U},          // straddles 63..64 into 32B overlapped tail
      {96U, 96U - 64U},    // straddles end-65..end-64 (31..32)
      {127U, 64U},         // straddles 63..64 into 63B overlapped tail
      {127U, 127U - 64U},  // straddles end-65..end-64 (62..63)
      {129U, 64U},         // straddles 63..64 (block 0 -> block 1)
      {129U, 129U - 64U},  // straddles end-65..end-64 (64..65)
      {150U, 128U},        // straddles 127..128 into 22B overlapped tail
      {150U, 150U - 64U},  // straddles end-65..end-64 (85..86)
  };

  const std::string pre = R"({"k":")";
  const std::string suf = R"("})";

  for (const auto& c : cases) {
    for (const auto& seq : valid_seqs) {
      for (std::size_t split = 1U; split < seq.size(); ++split) {
        if (c.boundary < pre.size() + split) continue;
        const std::size_t left_pad = c.boundary - pre.size() - split;
        const std::size_t used = pre.size() + left_pad + seq.size() + suf.size();
        if (used > c.total_len) continue;
        const std::size_t right_pad = c.total_len - used;
        const std::string doc = pre + std::string(left_pad, 'a') + seq +
                                std::string(right_pad, 'b') + suf;
        ASSERT_EQ(doc.size(), c.total_len);
        check_all_isas_exact(doc, true, "valid_utf8_straddle");
      }
    }
    for (const auto& bad : invalid_seqs) {
      for (std::size_t split = 1U; split < bad.size(); ++split) {
        if (c.boundary < pre.size() + split) continue;
        const std::size_t left_pad = c.boundary - pre.size() - split;
        const std::size_t used = pre.size() + left_pad + bad.size() + suf.size();
        if (used > c.total_len) continue;
        const std::size_t right_pad = c.total_len - used;
        const std::string doc = pre + std::string(left_pad, 'a') + bad +
                                std::string(right_pad, 'b') + suf;
        ASSERT_EQ(doc.size(), c.total_len);
        check_all_isas_exact(doc, false, "invalid_utf8_straddle");
      }
    }
  }

  // End-to-end Pass 1 + Pass 2 decode check on valid UTF-8 in overlapped tail.
  {
    struct Msg {
      std::string k;
    };
    const std::string expected = std::string(58U, 'a') + "\xE2\x82\xAC" +
                                 std::string(10U, 'b') + "\xF0\x9F\x98\x80";
    const std::string doc = std::string(R"({"k":")") + expected + R"("})";
    ASSERT_GT(doc.size(), 64U);
    ASSERT_LT(doc.size(), 128U);
    const auto res = rfl::json::read<Msg>(doc);
    ASSERT_TRUE(res) << res.error().what();
    EXPECT_EQ(res->k, expected);
  }
}

TEST(scanner_p1_overlapped_tail, control_bytes_at_end_minus_1_and_end_minus_64) {
  // Unescaped control bytes 0x01..0x1F inside strings MUST be rejected at
  // `end - 1` (unclosed), `end - 2` (before `"`), and `end - 64` (start of
  // overlapped window).
  constexpr std::size_t kLengths[] = {64U, 65U, 80U, 96U, 127U, 129U};
  for (unsigned c = 0x01U; c <= 0x1FU; ++c) {
    const char ctrl = static_cast<char>(c);
    for (const std::size_t n : kLengths) {
      // 1. Control byte at `end - 1` (inside string).
      {
        std::string s = "\"" + std::string(n - 2U, 'a');
        s.push_back(ctrl);
        ASSERT_EQ(s.size(), n);
        check_all_isas_exact(s, false, "ctrl_at_end_minus_1");
      }
      // 2. Control byte at `end - 2` right before closing `"`.
      {
        std::string s = "\"" + std::string(n - 3U, 'a');
        s.push_back(ctrl);
        s.push_back('"');
        ASSERT_EQ(s.size(), n);
        check_all_isas_exact(s, false, "ctrl_at_end_minus_2");
      }
      // 3. Control byte at `end - 64` inside a valid-length string (for n >= 65
      //    so `end - 64 >= 1`, strictly inside the opening quote).
      if (n >= 65U) {
        std::string s = "\"" + std::string(n - 2U, 'a') + "\"";
        s[n - 64U] = ctrl;
        ASSERT_EQ(s.size(), n);
        check_all_isas_exact(s, false, "ctrl_at_end_minus_64");
      }
    }
  }

  // Valid RFC whitespace (\t, \n, \r) OUTSIDE strings at `end - 64` and `end - 1`
  // MUST be accepted (verifies overlapped shift does not misclassify ws/ctrl).
  for (const char ws : {'\t', '\n', '\r'}) {
    for (const std::size_t n : {65U, 80U, 96U, 127U, 129U}) {
      const std::string body = R"({"k":"v"})";
      std::string s(n - body.size() - 1U, ' ');
      s += body;
      s.push_back(ws);  // valid RFC ws at `end - 1`
      ASSERT_EQ(s.size(), n);
      s[n - 64U] = ws;  // valid RFC ws at `end - 64` (in leading spaces)
      check_all_isas_exact(s, true, "valid_ws_at_end_minus_64_and_end_minus_1");
    }
  }
}

TEST(scanner_p1_overlapped_tail, max_depth_0_1_256_257_1024_all_isas) {
  auto make_nested = [](const std::size_t depth, const std::size_t pad) {
    std::string s(pad, ' ');
    s.append(depth, '[');
    s.push_back('1');
    s.append(depth, ']');
    return s;
  };

  auto check_depth = [&](const std::string& doc, const std::size_t max_depth,
                         const bool expect_ok,
                         const std::string& expected_err_substr) {
    for (const ScannerIsa isa : kAllIsas) {
      BoundaryBuf bb;
      const auto res = rfl::json::detail::scan_with_isa(
          doc, bb, isa, rfl::json::read_default, nullptr, max_depth);
      EXPECT_EQ(res.has_value(), expect_ok)
          << "isa=" << static_cast<int>(isa) << " max_depth=" << max_depth
          << " len=" << doc.size();
      if (!expect_ok && !expected_err_substr.empty() && !res.has_value()) {
        EXPECT_NE(res.error().what().find(expected_err_substr),
                  std::string::npos)
            << "actual=" << res.error().what();
      }
    }
    BoundaryBuf bb_def;
    const auto res_def =
        rfl::json::detail::scan(doc, bb_def, rfl::json::read_default, max_depth);
    EXPECT_EQ(res_def.has_value(), expect_ok)
        << "scan() max_depth=" << max_depth << " len=" << doc.size();
  };

  // max_depth = 0 (default effective depth = 1024)
  check_depth(make_nested(256U, 0U), 0U, true, "");
  check_depth(make_nested(257U, 0U), 0U, true, "");
  check_depth(make_nested(1024U, 0U), 0U, true, "");
  check_depth(make_nested(1025U, 0U), 0U, false, "");

  // max_depth = 1 (both < 64 B and >= 64 B padded into SIMD path)
  check_depth(make_nested(1U, 0U), 1U, true, "");
  check_depth(make_nested(2U, 0U), 1U, false, "Maximum nesting depth of 1");
  check_depth(make_nested(1U, 70U), 1U, true, "");
  check_depth(make_nested(2U, 70U), 1U, false, "Maximum nesting depth of 1");

  // max_depth = 256 (exact SIMD limit boundary)
  check_depth(make_nested(256U, 0U), 256U, true, "");
  check_depth(make_nested(257U, 0U), 256U, false,
              "Maximum nesting depth of 256");

  // max_depth = 257 (triggers cold `scan_depth_overflow_fallback` from SIMD!)
  check_depth(make_nested(256U, 0U), 257U, true, "");
  check_depth(make_nested(257U, 0U), 257U, true, "");
  check_depth(make_nested(258U, 0U), 257U, false,
              "Maximum nesting depth of 257");

  // max_depth = 1024
  check_depth(make_nested(256U, 0U), 1024U, true, "");
  check_depth(make_nested(257U, 0U), 1024U, true, "");
  check_depth(make_nested(1024U, 0U), 1024U, true, "");
  check_depth(make_nested(1025U, 0U), 1024U, false,
              "Maximum nesting depth of 1024");

  // Lane 17 P2-1: scan_with_isa reports ScannerIsa::Scalar when depth > 256
  // triggers scalar depth-overflow fallback.
  {
    const std::string deep = make_nested(300U, 0U);
    BoundaryBuf bb;
    ScannerIsa exec = ScannerIsa::Avx2;
    const auto r = scan_with_isa(deep, bb, ScannerIsa::Avx2,
                                 rfl::json::read_default, &exec, 1024U);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(exec, ScannerIsa::Scalar);
  }

  // Lane 17 hardening: unescaped NUL (0x00) at end-1 and end-64, plus odd/even
  // backslash runs ending at byte 63 straddling into overlapped tail.
  for (const std::size_t n : {65U, 96U, 127U}) {
    std::string nul_tail(n, 'a');
    nul_tail[0] = '"';
    nul_tail[n - 1U] = '"';
    nul_tail[n - 2U] = '\0';
    check_all_isas_exact(nul_tail, false, "nul_at_end_minus_2");

    std::string nul_win(n, 'a');
    nul_win[0] = '"';
    nul_win[n - 1U] = '"';
    nul_win[n - 64U] = '\0';
    check_all_isas_exact(nul_win, false, "nul_at_end_minus_64");

    // Even backslash run (2 backslashes ending at byte 63) -> quote at 64 closes string.
    std::string even_bs = "\"" + std::string(61U, 'a') + "\\\\\"";
    even_bs.append(n - even_bs.size(), ' ');
    check_all_isas_exact(even_bs, true, "even_bs_straddle_63");

    // Odd backslash run (1 backslash at byte 63) -> quote at 64 is escaped -> unclosed.
    std::string odd_bs = "\"" + std::string(62U, 'a') + "\\\"";
    odd_bs.append(n - odd_bs.size(), ' ');
    check_all_isas_exact(odd_bs, false, "odd_bs_straddle_63");
  }
}

}  // namespace test_scanner_p1_overlapped_tail
