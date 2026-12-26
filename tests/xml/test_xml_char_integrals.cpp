#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <rfl.hpp>
#include <rfl/xml.hpp>
#include <string>
#include <type_traits>

namespace test_xml_char_integrals {

using XmlW = rfl::xml::Writer;

// Verify Ref<pugi::xml_node> compat constructors preserve trivial copyability
// and value-handle layout (C-P2-3).
static_assert(std::is_constructible_v<XmlW::XMLOutputArray, std::string_view,
                                      const rfl::Ref<pugi::xml_node>&>);
static_assert(std::is_constructible_v<XmlW::XMLOutputObject,
                                      const rfl::Ref<pugi::xml_node>&>);
static_assert(std::is_constructible_v<XmlW::XMLOutputVar,
                                      const rfl::Ref<pugi::xml_node>&>);
static_assert(sizeof(XmlW::XMLOutputVar) == sizeof(pugi::xml_node));
static_assert(sizeof(XmlW::XMLOutputObject) == sizeof(pugi::xml_node));
static_assert(std::is_trivially_copyable_v<XmlW::XMLOutputVar>);
static_assert(std::is_trivially_copyable_v<XmlW::XMLOutputObject>);
static_assert(std::is_trivially_copyable_v<XmlW::XMLOutputArray>);

struct CharAndIntLimits {
  rfl::Attribute<char16_t> attr_c16;
  char plain_c;
  signed char sc_min;
  unsigned char uc_max;
  wchar_t wc_val;
  char8_t c8_min;
  char8_t c8_max;
  char16_t c16_min;
  char16_t c16_max;
  char32_t c32_min;
  char32_t c32_max;
  std::int8_t i8_min;
  std::int8_t i8_max;
  std::uint8_t u8_min;
  std::uint8_t u8_max;
  std::int64_t i64_min;
  std::int64_t i64_max;
  std::uint64_t u64_min;
  std::uint64_t u64_max;
};

struct SmallChar8 {
  char8_t c8;
};

struct SmallChar16 {
  char16_t c16;
};

TEST(xml, char_integrals_and_integer_limits_roundtrip) {
  const CharAndIntLimits expected{
      .attr_c16 = u'Z',
      .plain_c = 'A',
      .sc_min = (std::numeric_limits<signed char>::min)(),
      .uc_max = (std::numeric_limits<unsigned char>::max)(),
      .wc_val = L'W',
      .c8_min = (std::numeric_limits<char8_t>::min)(),
      .c8_max = (std::numeric_limits<char8_t>::max)(),
      .c16_min = (std::numeric_limits<char16_t>::min)(),
      .c16_max = (std::numeric_limits<char16_t>::max)(),
      .c32_min = (std::numeric_limits<char32_t>::min)(),
      .c32_max = (std::numeric_limits<char32_t>::max)(),
      .i8_min = (std::numeric_limits<std::int8_t>::min)(),
      .i8_max = (std::numeric_limits<std::int8_t>::max)(),
      .u8_min = (std::numeric_limits<std::uint8_t>::min)(),
      .u8_max = (std::numeric_limits<std::uint8_t>::max)(),
      .i64_min = (std::numeric_limits<std::int64_t>::min)(),
      .i64_max = (std::numeric_limits<std::int64_t>::max)(),
      .u64_min = (std::numeric_limits<std::uint64_t>::min)(),
      .u64_max = (std::numeric_limits<std::uint64_t>::max)(),
  };

  const std::string xml_out = rfl::xml::write(expected);
  EXPECT_NE(xml_out.find("attr_c16=\"90\""), std::string::npos);
  EXPECT_NE(xml_out.find("<plain_c>65</plain_c>"), std::string::npos);
  EXPECT_NE(xml_out.find("<wc_val>87</wc_val>"), std::string::npos);
  EXPECT_NE(xml_out.find("<c8_max>255</c8_max>"), std::string::npos);
  EXPECT_NE(xml_out.find("<c16_max>65535</c16_max>"), std::string::npos);
  EXPECT_NE(xml_out.find("<c32_max>4294967295</c32_max>"), std::string::npos);
  EXPECT_NE(xml_out.find("<i8_min>-128</i8_min>"), std::string::npos);
  EXPECT_NE(xml_out.find("<i8_max>127</i8_max>"), std::string::npos);
  EXPECT_NE(xml_out.find("<u8_max>255</u8_max>"), std::string::npos);
  EXPECT_NE(xml_out.find("<i64_min>-9223372036854775808</i64_min>"),
            std::string::npos);
  EXPECT_NE(xml_out.find("<i64_max>9223372036854775807</i64_max>"),
            std::string::npos);
  EXPECT_NE(xml_out.find("<u64_max>18446744073709551615</u64_max>"),
            std::string::npos);

  const auto parsed = rfl::xml::read<CharAndIntLimits>(xml_out);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->attr_c16.value(), expected.attr_c16.value());
  EXPECT_EQ(parsed->plain_c, expected.plain_c);
  EXPECT_EQ(parsed->sc_min, expected.sc_min);
  EXPECT_EQ(parsed->uc_max, expected.uc_max);
  EXPECT_EQ(parsed->wc_val, expected.wc_val);
  EXPECT_EQ(parsed->c8_min, expected.c8_min);
  EXPECT_EQ(parsed->c8_max, expected.c8_max);
  EXPECT_EQ(parsed->c16_min, expected.c16_min);
  EXPECT_EQ(parsed->c16_max, expected.c16_max);
  EXPECT_EQ(parsed->c32_min, expected.c32_min);
  EXPECT_EQ(parsed->c32_max, expected.c32_max);
  EXPECT_EQ(parsed->i8_min, expected.i8_min);
  EXPECT_EQ(parsed->i8_max, expected.i8_max);
  EXPECT_EQ(parsed->u8_min, expected.u8_min);
  EXPECT_EQ(parsed->u8_max, expected.u8_max);
  EXPECT_EQ(parsed->i64_min, expected.i64_min);
  EXPECT_EQ(parsed->i64_max, expected.i64_max);
  EXPECT_EQ(parsed->u64_min, expected.u64_min);
  EXPECT_EQ(parsed->u64_max, expected.u64_max);
}

TEST(xml, char_integrals_out_of_range_read_rejected) {
  EXPECT_FALSE(
      rfl::xml::read<SmallChar8>("<SmallChar8><c8>256</c8></SmallChar8>")
          .has_value());
  EXPECT_FALSE(
      rfl::xml::read<SmallChar8>("<SmallChar8><c8>-1</c8></SmallChar8>")
          .has_value());
  EXPECT_FALSE(
      rfl::xml::read<SmallChar16>("<SmallChar16><c16>70000</c16></SmallChar16>")
          .has_value());
}

TEST(xml, output_ref_compat_constructors) {
  pugi::xml_document doc;
  const auto root = doc.append_child("root");
  const auto ref = rfl::Ref<pugi::xml_node>::make(root);
  const XmlW::XMLOutputArray arr("item", ref);
  const XmlW::XMLOutputObject obj(ref);
  const XmlW::XMLOutputVar var(ref);
  EXPECT_EQ(arr.name_, "item");
  EXPECT_EQ(arr.node_, root);
  EXPECT_EQ(obj.node_, root);
  EXPECT_EQ(var.node_, root);
}

#if defined(__SIZEOF_INT128__) && !defined(__STRICT_ANSI__)
struct Int128Limits {
  __int128 s_min;
  __int128 s_zero;
  __int128 s_max;
  unsigned __int128 u_max;
};

TEST(xml, gnu_int128_write_exact_decimal) {
  const unsigned __int128 umax = ~static_cast<unsigned __int128>(0);
  const __int128 smax = static_cast<__int128>(umax >> 1);
  const __int128 smin = -smax - 1;
  const Int128Limits val{
      .s_min = smin,
      .s_zero = 0,
      .s_max = smax,
      .u_max = umax,
  };
  const std::string xml_out = rfl::xml::write(val);
  EXPECT_NE(xml_out.find("<s_min>-170141183460469231731687303715884105728</s_min>"),
            std::string::npos);
  EXPECT_NE(xml_out.find("<s_zero>0</s_zero>"), std::string::npos);
  EXPECT_NE(xml_out.find("<s_max>170141183460469231731687303715884105727</s_max>"),
            std::string::npos);
  EXPECT_NE(xml_out.find("<u_max>340282366920938463463374607431768211455</u_max>"),
            std::string::npos);
}
#endif

}  // namespace test_xml_char_integrals
