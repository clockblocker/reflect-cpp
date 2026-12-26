#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <rfl.hpp>
#include <rfl/xml.hpp>
#include <string>
#include <type_traits>
#include <vector>

namespace test_r2_168_xml_writer {

using XmlW = rfl::xml::Writer;

static_assert(std::is_same_v<decltype(XmlW::XMLOutputVar::node_), pugi::xml_node>,
              "XMLOutputVar must store pugi::xml_node by value");
static_assert(
    std::is_same_v<decltype(XmlW::XMLOutputObject::node_), pugi::xml_node>,
    "XMLOutputObject must store pugi::xml_node by value");
static_assert(
    std::is_same_v<decltype(XmlW::XMLOutputArray::node_), pugi::xml_node>,
    "XMLOutputArray must store pugi::xml_node by value");
static_assert(sizeof(XmlW::XMLOutputVar) == sizeof(pugi::xml_node));
static_assert(sizeof(XmlW::XMLOutputObject) == sizeof(pugi::xml_node));
static_assert(std::is_trivially_copyable_v<XmlW::XMLOutputVar>);
static_assert(std::is_trivially_copyable_v<XmlW::XMLOutputObject>);
static_assert(std::is_trivially_copyable_v<XmlW::XMLOutputArray>);

struct LeafItem {
  rfl::Attribute<int> id;
  int64_t min_i64;
  int64_t max_i64;
  uint64_t max_u64;
  bool active;
  double score;
  std::optional<std::string> note;
  rfl::Commented<std::string> label;
};

struct XmlContentNode {
  rfl::Attribute<std::string> kind;
  std::string xml_content;
};

struct Envelope {
  std::vector<LeafItem> items;
  XmlContentNode banner;
};

TEST(xml, r2_168_value_handle_writer_roundtrip_and_extremes) {
  Envelope env{
      .items =
          {
              LeafItem{
                  .id = 1,
                  .min_i64 = std::numeric_limits<int64_t>::min(),
                  .max_i64 = std::numeric_limits<int64_t>::max(),
                  .max_u64 = std::numeric_limits<uint64_t>::max(),
                  .active = true,
                  .score = 12.5,
                  .note = std::nullopt,
                  .label = rfl::Commented<std::string>("first", "item comment"),
              },
              LeafItem{
                  .id = 2,
                  .min_i64 = -42,
                  .max_i64 = 0,
                  .max_u64 = 999999999999999999ULL,
                  .active = false,
                  .score = -0.25,
                  .note = std::string("present"),
                  .label = rfl::Commented<std::string>("second", "comment 2"),
              },
          },
      .banner = XmlContentNode{.kind = "info", .xml_content = "hello xml"},
  };

  const std::string xml_out = rfl::xml::write(env);
  EXPECT_NE(xml_out.find("id=\"1\""), std::string::npos);
  EXPECT_NE(xml_out.find("-9223372036854775808"), std::string::npos);
  EXPECT_NE(xml_out.find("9223372036854775807"), std::string::npos);
  EXPECT_NE(xml_out.find("18446744073709551615"), std::string::npos);
  EXPECT_NE(xml_out.find("<active>true</active>"), std::string::npos);
  EXPECT_NE(xml_out.find("<active>false</active>"), std::string::npos);
  EXPECT_NE(xml_out.find("<!--item comment-->"), std::string::npos);
  EXPECT_NE(xml_out.find("<banner kind=\"info\">hello xml</banner>"),
            std::string::npos);

  const auto parsed = rfl::xml::read<Envelope>(xml_out);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  ASSERT_EQ(parsed->items.size(), 2U);
  EXPECT_EQ(parsed->items[0].id.value(), 1);
  EXPECT_EQ(parsed->items[0].min_i64, std::numeric_limits<int64_t>::min());
  EXPECT_EQ(parsed->items[0].max_i64, std::numeric_limits<int64_t>::max());
  EXPECT_EQ(parsed->items[0].max_u64, std::numeric_limits<uint64_t>::max());
  EXPECT_TRUE(parsed->items[0].active);
  EXPECT_FALSE(parsed->items[0].note.has_value());
  EXPECT_EQ(parsed->items[0].label.value(), "first");
  EXPECT_EQ(parsed->items[1].id.value(), 2);
  EXPECT_FALSE(parsed->items[1].active);
  EXPECT_EQ(parsed->items[1].note, std::optional<std::string>("present"));
  EXPECT_EQ(parsed->banner.kind.value(), "info");
  EXPECT_EQ(parsed->banner.xml_content, "hello xml");
}

}  // namespace test_r2_168_xml_writer
