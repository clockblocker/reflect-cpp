#include <gtest/gtest.h>

#include <cstddef>
#include <rfl/json/internal/DirectJsonUtf8.hpp>
#include <string>
#include <string_view>

namespace test_direct_json_utf8 {

namespace u8 = rfl::json::internal::utf8_simd;

TEST(direct_json_utf8, validate_utf8_differential_and_rfc3629_boundaries) {
  const std::string valid_cases[] = {
      "",
      "plain ascii 0123456789",
      std::string(64, 'a') + "\xC2\x80" + std::string(64, 'b'),
      std::string(31, 'x') + "\xDF\xBF\xE0\xA0\x80\xED\x9F\xBF\xEE\x80\x80"
                             "\xEF\xBF\xBF\xF0\x90\x80\x80\xF4\x8F\xBF\xBF",
      std::string(129, 'z') + "\xF0\x9F\x98\x80" + std::string(17, 'y'),
  };
  for (const auto& s : valid_cases) {
    EXPECT_TRUE(u8::validate_utf8_scalar(s.data(), s.size()));
    EXPECT_TRUE(u8::validate_utf8(s.data(), s.size()));
#if (defined(__x86_64__) || defined(_M_AMD64)) && !defined(_M_ARM64EC)
    if (u8::active_isa() >= u8::IsaLevel::Ssse3) {
      EXPECT_TRUE(u8::validate_utf8_ssse3(s.data(), s.size()));
    }
    if (u8::active_isa() >= u8::IsaLevel::Avx2) {
      EXPECT_TRUE(u8::validate_utf8_avx2(s.data(), s.size()));
    }
#endif
  }

  // Overlongs, UTF-16 surrogates, > U+10FFFF, stray continuations, truncated
  const std::string invalid_cases[] = {
      std::string("\x80", 1),
      std::string("\xC0\xAF", 2),
      std::string("\xC1\xBF", 2),
      std::string("\xE0\x9F\xBF", 3),
      std::string("\xED\xA0\x80", 3),
      std::string("\xED\xBF\xBF", 3),
      std::string("\xF0\x8F\xBF\xBF", 4),
      std::string("\xF4\x90\x80\x80", 4),
      std::string("\xF5\x80\x80\x80", 4),
      std::string("\xC2", 1),
      std::string("\xE4\xB8", 2),
      std::string("\xF0\x9F\x98", 3),
      std::string(63, 'a') + std::string("\xED\xA0\x80", 3) + std::string(64, 'b'),
      std::string(65, 'a') + std::string("\xF0\x9F\x98", 3),
  };
  for (const auto& s : invalid_cases) {
    EXPECT_FALSE(u8::validate_utf8_scalar(s.data(), s.size()));
    EXPECT_FALSE(u8::validate_utf8(s.data(), s.size()));
#if (defined(__x86_64__) || defined(_M_AMD64)) && !defined(_M_ARM64EC)
    if (u8::active_isa() >= u8::IsaLevel::Ssse3) {
      EXPECT_FALSE(u8::validate_utf8_ssse3(s.data(), s.size()));
    }
    if (u8::active_isa() >= u8::IsaLevel::Avx2) {
      EXPECT_FALSE(u8::validate_utf8_avx2(s.data(), s.size()));
    }
#endif
  }
}

TEST(direct_json_utf8, fused_scan_and_escaped_copy_differential_and_chunks) {
  const std::string samples[] = {
      "simple\"tail",
      "path\\to\\file\"end",
      "ctrl\x01\x1F\b\f\n\r\t\"end",
      std::string(31, 'a') + "\xE4\xB8\xAD" + "\"esc\"\n" +
          std::string(30, 'b') + "\xF0\x9F\x98\x80",
      std::string(63, 'x') + "\xC3\xA9" + "\xE4\xB8\xAD" + "\x01\x02\\\"",
      std::string(15, '\xE4'),
      std::string("\xE4\xB8\xAD\xE4\xB8\xAD\xE4\xB8\xAD\xE4\xB8\xAD") +
          "\xED\xA0\x80" + std::string(128, 'a'),
  };

  for (const auto& s : samples) {
    const auto sc_scan =
        u8::scan_json_str_utf8_scalar(s.data(), s.data() + s.size());
    const auto dp_scan =
        u8::scan_json_str_utf8_fused(s.data(), s.data() + s.size());
    EXPECT_EQ(dp_scan.valid, sc_scan.valid);
    EXPECT_EQ(dp_scan.stop, sc_scan.stop);
#if (defined(__x86_64__) || defined(_M_AMD64)) && !defined(_M_ARM64EC)
    if (u8::active_isa() >= u8::IsaLevel::Ssse3) {
      const auto s3_scan =
          u8::scan_json_str_utf8_ssse3(s.data(), s.data() + s.size());
      EXPECT_EQ(s3_scan.valid, sc_scan.valid);
      EXPECT_EQ(s3_scan.stop, sc_scan.stop);
    }
    if (u8::active_isa() >= u8::IsaLevel::Avx2) {
      const auto a2_scan =
          u8::scan_json_str_utf8_avx2(s.data(), s.data() + s.size());
      EXPECT_EQ(a2_scan.valid, sc_scan.valid);
      EXPECT_EQ(a2_scan.stop, sc_scan.stop);
    }
#endif

    std::string c_sc(s.size() + 16U, '\0');
    std::string c_dp(s.size() + 16U, '\0');
    const auto cr_sc =
        u8::copy_json_str_utf8_scalar(c_sc.data(), s.data(), s.size());
    const auto cr_dp =
        u8::copy_json_str_utf8_fused(c_dp.data(), s.data(), s.size());
    EXPECT_EQ(cr_dp.valid, cr_sc.valid);
    EXPECT_EQ(cr_dp.consumed, cr_sc.consumed);
    if (cr_sc.valid) {
      EXPECT_EQ(std::string_view(c_dp.data(), cr_dp.consumed),
                std::string_view(c_sc.data(), cr_sc.consumed));
    }
#if (defined(__x86_64__) || defined(_M_AMD64)) && !defined(_M_ARM64EC)
    if (u8::active_isa() >= u8::IsaLevel::Ssse3) {
      std::string c_s3(s.size() + 16U, '\0');
      const auto cr_s3 =
          u8::copy_json_str_utf8_ssse3(c_s3.data(), s.data(), s.size());
      EXPECT_EQ(cr_s3.valid, cr_sc.valid);
      EXPECT_EQ(cr_s3.consumed, cr_sc.consumed);
      if (cr_sc.valid) {
        EXPECT_EQ(std::string_view(c_s3.data(), cr_s3.consumed),
                  std::string_view(c_sc.data(), cr_sc.consumed));
      }
    }
#endif

    const std::size_t cap = s.size() * 6U + 64U;
    std::string e_sc(cap, '\0');
    std::string e_dp(cap, '\0');
    const auto er_sc = u8::copy_json_str_utf8_escaped_scalar(
        e_sc.data(), cap, s.data(), s.size());
    const auto er_dp =
        u8::copy_json_str_utf8_escaped(e_dp.data(), cap, s.data(), s.size());
    EXPECT_EQ(er_dp.valid, er_sc.valid);
    EXPECT_EQ(er_dp.src_consumed, er_sc.src_consumed);
    EXPECT_EQ(er_dp.dst_written, er_sc.dst_written);
    if (er_sc.valid) {
      EXPECT_EQ(std::string_view(e_dp.data(), er_dp.dst_written),
                std::string_view(e_sc.data(), er_sc.dst_written));
    }
#if (defined(__x86_64__) || defined(_M_AMD64)) && !defined(_M_ARM64EC)
    if (u8::active_isa() >= u8::IsaLevel::Ssse3) {
      std::string e_s3(cap, '\0');
      const auto er_s3 = u8::copy_json_str_utf8_escaped_ssse3(
          e_s3.data(), cap, s.data(), s.size());
      EXPECT_EQ(er_s3.valid, er_sc.valid);
      EXPECT_EQ(er_s3.src_consumed, er_sc.src_consumed);
      EXPECT_EQ(er_s3.dst_written, er_sc.dst_written);
      if (er_sc.valid) {
        EXPECT_EQ(std::string_view(e_s3.data(), er_s3.dst_written),
                  std::string_view(e_sc.data(), er_sc.dst_written));
      }
    }
#endif
  }

  // Systematic 16/32/64B boundary straddling sweep + post-quote invalid UTF-8
  // stop + embedded NUL + small dst_cap rollback (1..64).
  const std::string toks[] = {"\xC3\xA9", "\xE4\xB8\xAD", "\xF0\x9F\x98\x80",
                              "\xED\xA0\x80", "\xF0\x9F", std::string("\0", 1)};
  for (std::size_t pad : {13U, 14U, 15U, 16U, 29U, 30U, 31U, 32U, 61U, 62U, 63U, 64U}) {
    for (const auto& tok : toks) {
      const std::string s = std::string(pad, 'a') + tok + "\"\xFF\xFE" +
                            std::string(64, 'b');
      const auto sc = u8::scan_json_str_utf8_scalar(s.data(), s.data() + s.size());
      const auto dp = u8::scan_json_str_utf8_fused(s.data(), s.data() + s.size());
      EXPECT_EQ(dp.valid, sc.valid);
      EXPECT_EQ(dp.stop, sc.stop);
#if (defined(__x86_64__) || defined(_M_AMD64)) && !defined(_M_ARM64EC)
      if (u8::active_isa() >= u8::IsaLevel::Ssse3) {
        const auto s3 = u8::scan_json_str_utf8_ssse3(s.data(), s.data() + s.size());
        EXPECT_EQ(s3.valid, sc.valid);
        EXPECT_EQ(s3.stop, sc.stop);
      }
#endif
    }
    // Valid bytes followed by '"' and trailing invalid UTF-8 MUST stop at '"'
    const std::string post_quote = std::string(pad, 'x') + "\"\xFF\xFE\x80";
    const auto pq = u8::scan_json_str_utf8_fused(
        post_quote.data(), post_quote.data() + post_quote.size());
    EXPECT_TRUE(pq.valid);
    EXPECT_EQ(static_cast<std::size_t>(pq.stop - post_quote.data()), pad);
  }

  // Small dst_cap rollback sweep (cap 1..64) on multi-byte + escaped input
  const std::string cap_input =
      "ab\xC3\xA9\"\\\x01\x1F\xE4\xB8\xAD\xF0\x9F\x98\x80" +
      std::string(40, 'k') + "\n\t";
  std::string ref_buf(cap_input.size() * 6U + 16U, '\0');
  const auto ref = u8::copy_json_str_utf8_escaped_scalar(
      ref_buf.data(), ref_buf.size(), cap_input.data(), cap_input.size());
  ASSERT_TRUE(ref.valid);
  const std::string_view ref_out(ref_buf.data(), ref.dst_written);
  for (std::size_t cap = 6U; cap <= 64U; cap += 3U) {
    std::string acc;
    std::string_view rem = cap_input;
    while (!rem.empty()) {
      std::string chunk(cap, '\0');
      const auto r =
          u8::copy_json_str_utf8_escaped(chunk.data(), cap, rem.data(), rem.size());
      ASSERT_TRUE(r.valid) << "cap=" << cap;
      ASSERT_GT(r.src_consumed, 0U) << "cap=" << cap;
      ASSERT_LE(r.dst_written, cap) << "cap=" << cap;
      acc.append(chunk.data(), r.dst_written);
      rem.remove_prefix(r.src_consumed);
    }
    EXPECT_EQ(acc, ref_out) << "cap=" << cap;
  }

  // Exercise 512-byte chunked loop with multi-byte UTF-8 and escapes straddling
  // chunk boundaries (Writer::quote uses char buf[512]).
  std::string long_str;
  for (int i = 0; i < 60; ++i) {
    long_str += "chunk_";
    long_str += "\xE4\xB8\xAD\xF0\x9F\x98\x80";
    long_str += "\"\\\x01\x1F\n";
  }
  std::string out_chunked;
  std::string_view rem = long_str;
  while (!rem.empty()) {
    char buf[512];
    const auto r =
        u8::copy_json_str_utf8_escaped(buf, sizeof(buf), rem.data(), rem.size());
    ASSERT_TRUE(r.valid);
    ASSERT_GT(r.src_consumed, 0U);
    out_chunked.append(buf, r.dst_written);
    rem.remove_prefix(r.src_consumed);
  }

  std::string out_scalar(long_str.size() * 6U + 64U, '\0');
  const auto full_sc = u8::copy_json_str_utf8_escaped_scalar(
      out_scalar.data(), out_scalar.size(), long_str.data(), long_str.size());
  ASSERT_TRUE(full_sc.valid);
  EXPECT_EQ(full_sc.src_consumed, long_str.size());
  EXPECT_EQ(out_chunked,
            std::string_view(out_scalar.data(), full_sc.dst_written));
}

}  // namespace test_direct_json_utf8
