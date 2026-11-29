#include <gtest/gtest.h>

#include <rfl/type_name.hpp>
#include <rfl/type_name_t.hpp>
#include <string_view>

namespace test_type_name {

struct SampleStruct {
  int a;
  double b;
};

enum class Color { red, green, blue };

static_assert(!rfl::type_name_v<SampleStruct>.empty());
static_assert(rfl::type_name<SampleStruct>() == rfl::type_name_v<SampleStruct>);
static_assert(rfl::type_name_v<SampleStruct>.find("SampleStruct") !=
              std::string_view::npos);
static_assert(rfl::type_name_v<Color>.find("Color") != std::string_view::npos);

TEST(json, test_type_name_matches_type_name_t) {
  EXPECT_EQ(rfl::type_name<SampleStruct>(),
            rfl::type_name_t<SampleStruct>().str());
  EXPECT_EQ(rfl::type_name_v<Color>, rfl::type_name_t<Color>().str());
}

}  // namespace test_type_name
