// Guard against Qt keyword macros (`slots`, `signals`, `emit`) in public
// reflect-cpp headers (e.g. qBittorrent / Qt consumers without QT_NO_KEYWORDS).
#define slots
#define signals public
#define emit

#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_qt_macro_safety {

struct QtConsumerDto {
  int id = 0;
  std::string name;
  rfl::ExtraFields<int> extras;
};

TEST(qt_macro_safety, headers_compile_with_qt_keywords_defined) {
  const auto parsed = rfl::json::read<QtConsumerDto>(
      R"({"id":7,"name":"qbt","tag":3})");
  ASSERT_TRUE(parsed) << parsed.error().what();
  EXPECT_EQ(parsed->id, 7);
  EXPECT_EQ(parsed->name, "qbt");
  EXPECT_EQ(parsed->extras.get("tag").value(), 3);
  EXPECT_EQ(rfl::json::write(*parsed), R"({"id":7,"name":"qbt","tag":3})");
}

}  // namespace test_qt_macro_safety
