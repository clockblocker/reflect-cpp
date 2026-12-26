#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <rfl/internal/strings/utf8_conversions.hpp>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace test_r5_162_utf8_conversions {

using rfl::internal::strings::utf8_to_wstring;
using rfl::internal::strings::wstring_to_utf8;
using rfl::internal::strings::utf8_detail::utf8_to_wide_impl;
using rfl::internal::strings::utf8_detail::wide_to_utf8_impl;

std::string bytes(std::initializer_list<unsigned char> _xs) {
  std::string s;
  s.reserve(_xs.size());
  for (const unsigned char b : _xs) {
    s.push_back(static_cast<char>(b));
  }
  return s;
}

TEST(generic_r5_162, wstring_valid_round_trips_and_boundaries) {
  // Empty string.
  const auto empty_w = utf8_to_wstring("");
  ASSERT_TRUE(empty_w.has_value());
  EXPECT_TRUE(empty_w->empty());
  const auto empty_u8 = wstring_to_utf8(L"");
  ASSERT_TRUE(empty_u8.has_value());
  EXPECT_TRUE(empty_u8->empty());

  // Embedded NUL byte (U+0000) and ASCII boundary (U+007F).
  const std::string with_nul = bytes({'a', 0x00, 0x7F, 'z'});
  const auto nul_w = utf8_to_wstring(with_nul);
  ASSERT_TRUE(nul_w.has_value());
  EXPECT_EQ(nul_w->size(), 4U);
  EXPECT_EQ((*nul_w)[1], L'\0');
  EXPECT_EQ((*nul_w)[2], static_cast<wchar_t>(0x7F));
  const auto nul_u8 = wstring_to_utf8(*nul_w);
  ASSERT_TRUE(nul_u8.has_value());
  EXPECT_EQ(*nul_u8, with_nul);

  // All UTF-8 length boundaries:
  // U+0080 (2B min), U+07FF (2B max), U+0800 (3B min), U+D7FF (pre-surrogate),
  // U+E000 (post-surrogate), U+FFFF (3B max), U+10000 (4B min),
  // U+1F4A9 (emoji), U+10FFFF (max Unicode scalar value).
  const std::vector<std::string> boundary_cases = {
      bytes({0xC2, 0x80}),              // U+0080
      bytes({0xDF, 0xBF}),              // U+07FF
      bytes({0xE0, 0xA0, 0x80}),        // U+0800
      bytes({0xED, 0x9F, 0xBF}),        // U+D7FF
      bytes({0xEE, 0x80, 0x80}),        // U+E000
      bytes({0xEF, 0xBF, 0xBF}),        // U+FFFF
      bytes({0xF0, 0x90, 0x80, 0x80}),  // U+10000
      bytes({0xF0, 0x9F, 0x92, 0xA9}),  // U+1F4A9
      bytes({0xF4, 0x8F, 0xBF, 0xBF}),  // U+10FFFF
  };

  for (const auto& u8 : boundary_cases) {
    const auto w = utf8_to_wstring(u8);
    ASSERT_TRUE(w.has_value());
    const auto back = wstring_to_utf8(*w);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(*back, u8);
  }

  // Mixed multilingual + astral-plane string.
  const std::wstring mixed = L"Hello René Привіт 中文 ひらがな \U0001F4A9\U0001F600";
  const auto mixed_u8 = wstring_to_utf8(mixed);
  ASSERT_TRUE(mixed_u8.has_value());
  const auto mixed_back = utf8_to_wstring(*mixed_u8);
  ASSERT_TRUE(mixed_back.has_value());
  EXPECT_EQ(*mixed_back, mixed);
}

TEST(generic_r5_162, utf8_validation_rejects_malformed_sequences) {
  const std::vector<std::string> invalid_utf8 = {
      // Stray continuation bytes & invalid leading bytes.
      bytes({0x80}),
      bytes({0xBF}),
      bytes({0xF5, 0x80, 0x80, 0x80}),
      bytes({0xF8, 0x80, 0x80, 0x80}),
      bytes({0xFE}),
      bytes({0xFF}),

      // Truncated 2-, 3-, and 4-byte sequences.
      bytes({0xC2}),
      bytes({0xE0, 0xA0}),
      bytes({0xE2, 0x82}),
      bytes({0xF0, 0x90}),
      bytes({0xF0, 0x90, 0x80}),

      // Bad continuation bytes at each position.
      bytes({0xC2, 0x20}),
      bytes({0xC2, 0xC0}),
      bytes({0xE2, 0x20, 0xAC}),
      bytes({0xE2, 0x82, 0x20}),
      bytes({0xF0, 0x20, 0x80, 0x80}),
      bytes({0xF0, 0x90, 0x20, 0x80}),
      bytes({0xF0, 0x90, 0x80, 0x20}),

      // Overlong encodings (2-, 3-, and 4-byte).
      bytes({0xC0, 0x80}),              // overlong NUL
      bytes({0xC0, 0xAF}),              // overlong '/'
      bytes({0xC1, 0xBF}),              // overlong U+007F
      bytes({0xE0, 0x80, 0x80}),        // overlong 3B NUL
      bytes({0xE0, 0x9F, 0xBF}),        // overlong U+07FF
      bytes({0xF0, 0x80, 0x80, 0x80}),  // overlong 4B NUL
      bytes({0xF0, 0x8F, 0xBF, 0xBF}),  // overlong U+FFFF

      // UTF-16 surrogates encoded in UTF-8 (U+D800..U+DFFF).
      bytes({0xED, 0xA0, 0x80}),  // U+D800
      bytes({0xED, 0xAD, 0xBF}),  // U+DB7F
      bytes({0xED, 0xAE, 0x80}),  // U+DB80
      bytes({0xED, 0xAF, 0xBF}),  // U+DBFF
      bytes({0xED, 0xB0, 0x80}),  // U+DC00
      bytes({0xED, 0xBF, 0xBF}),  // U+DFFF

      // Above Unicode maximum (> U+10FFFF).
      bytes({0xF4, 0x90, 0x80, 0x80}),  // U+110000
      bytes({0xF4, 0xBF, 0xBF, 0xBF}),  // U+13FFFF
      bytes({0xF7, 0xBF, 0xBF, 0xBF}),  // U+1FFFFF
  };

  for (const auto& bad : invalid_utf8) {
    EXPECT_FALSE(utf8_to_wstring(bad).has_value());
    EXPECT_FALSE(utf8_to_wide_impl<char16_t>(bad).has_value());
    EXPECT_FALSE(utf8_to_wide_impl<char32_t>(bad).has_value());
    // Also reject when preceded/followed by valid ASCII.
    const std::string wrapped = "ok" + bad + "end";
    EXPECT_FALSE(utf8_to_wstring(wrapped).has_value());
    EXPECT_FALSE(utf8_to_wide_impl<char16_t>(wrapped).has_value());
  }
}

TEST(generic_r5_162, utf32_and_signed_wchar_validation) {
  // Valid UTF-32 boundaries (char32_t + signed int32_t).
  const std::vector<std::int32_t> valid_i32 = {
      0x0000, 0x0041, 0x007F, 0x0080, 0x07FF, 0x0800,
      0xD7FF, 0xE000, 0xFFFF, 0x10000, 0x1F4A9, 0x10FFFF};
  const auto u8 = wide_to_utf8_impl(valid_i32.data(), valid_i32.size());
  ASSERT_TRUE(u8.has_value());
  const auto back32 = utf8_to_wide_impl<char32_t>(*u8);
  ASSERT_TRUE(back32.has_value());
  ASSERT_EQ(back32->size(), valid_i32.size());
  for (std::size_t i = 0; i < valid_i32.size(); ++i) {
    EXPECT_EQ((*back32)[i], static_cast<char32_t>(valid_i32[i]));
  }

  // Negative signed 32-bit values, surrogates, and > 0x10FFFF must be rejected.
  const std::vector<std::int32_t> bad_i32 = {
      -1,
      -128,
      -0x10000,
      (std::numeric_limits<std::int32_t>::min)(),
      0xD800,
      0xDBFF,
      0xDC00,
      0xDFFF,
      0x110000,
      (std::numeric_limits<std::int32_t>::max)(),
  };
  for (const std::int32_t bad_cp : bad_i32) {
    const std::int32_t s[3] = {static_cast<std::int32_t>('a'), bad_cp,
                               static_cast<std::int32_t>('z')};
    EXPECT_FALSE(wide_to_utf8_impl(s, 3U).has_value());
  }

  // On platforms with 32-bit wchar_t, verify public wstring_to_utf8 directly.
  if constexpr (sizeof(wchar_t) >= 4) {
    EXPECT_FALSE(
        wstring_to_utf8(std::wstring(1U, static_cast<wchar_t>(0xD800)))
            .has_value());
    EXPECT_FALSE(
        wstring_to_utf8(std::wstring(1U, static_cast<wchar_t>(0xDFFF)))
            .has_value());
    EXPECT_FALSE(
        wstring_to_utf8(std::wstring(1U, static_cast<wchar_t>(0x110000)))
            .has_value());
    if constexpr (std::is_signed_v<wchar_t>) {
      EXPECT_FALSE(
          wstring_to_utf8(std::wstring(1U, static_cast<wchar_t>(-1)))
              .has_value());
    }
  }
}

TEST(generic_r5_162, utf16_surrogate_pairs_and_unpaired_surrogates) {
  // Directly exercises the Windows sizeof(wchar_t) == 2 UTF-16 code path on
  // every platform via char16_t (and signed int16_t).
  const std::string u8_astral =
      "A" + bytes({0xC3, 0xA9}) +             // 'é' (U+00E9)
      bytes({0xED, 0x9F, 0xBF}) +             // U+D7FF
      bytes({0xEE, 0x80, 0x80}) +             // U+E000
      bytes({0xEF, 0xBF, 0xBF}) +             // U+FFFF
      bytes({0xF0, 0x90, 0x80, 0x80}) +       // U+10000 -> D800 DC00
      bytes({0xF0, 0x9F, 0x92, 0xA9}) +       // U+1F4A9 -> D83D DCA9
      bytes({0xF4, 0x8F, 0xBF, 0xBF});        // U+10FFFF -> DBFF DFFF

  const auto u16 = utf8_to_wide_impl<char16_t>(u8_astral);
  ASSERT_TRUE(u16.has_value());
  const std::u16string expected_u16 = {
      u'A',   0x00E9, 0xD7FF, 0xE000, 0xFFFF,
      0xD800, 0xDC00, 0xD83D, 0xDCA9, 0xDBFF, 0xDFFF};
  EXPECT_EQ(*u16, expected_u16);

  const auto back_u8 = wide_to_utf8_impl(u16->data(), u16->size());
  ASSERT_TRUE(back_u8.has_value());
  EXPECT_EQ(*back_u8, u8_astral);

  // Also verify signed 16-bit WideChar treats 0x8000..0xFFFF as unsigned UTF-16
  // code units (never sign-extended negative).
  std::vector<std::int16_t> s16;
  s16.reserve(u16->size());
  for (const char16_t cu : *u16) {
    s16.push_back(static_cast<std::int16_t>(cu));
  }
  const auto s16_back = wide_to_utf8_impl(s16.data(), s16.size());
  ASSERT_TRUE(s16_back.has_value());
  EXPECT_EQ(*s16_back, u8_astral);

  // Unpaired surrogates and malformed surrogate sequences MUST return nullopt.
  const std::vector<std::u16string> invalid_u16 = {
      std::u16string{0xD800},                 // lone high surrogate at end
      std::u16string{0xDBFF},                 // max high surrogate at end
      std::u16string{0xD800, u'a'},           // high surrogate + ASCII
      std::u16string{0xD800, 0xD800},         // high + high
      std::u16string{0xD800, 0xDBFF, 0xDC00}, // high + valid pair
      std::u16string{0xDC00},                 // lone low surrogate
      std::u16string{0xDFFF},                 // max low surrogate
      std::u16string{u'a', 0xDC00, u'b'},     // embedded lone low surrogate
      std::u16string{0xDC00, 0xD800},         // reversed surrogate pair
  };
  for (const auto& bad : invalid_u16) {
    EXPECT_FALSE(wide_to_utf8_impl(bad.data(), bad.size()).has_value());
  }
}

}  // namespace test_r5_162_utf8_conversions
