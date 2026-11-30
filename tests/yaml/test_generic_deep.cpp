#include <gtest/gtest.h>

#include <cstdint>
#include <rfl.hpp>
#include <rfl/yaml.hpp>
#include <string>
#include <utility>

namespace test_yaml_generic_deep {

static rfl::Generic make_nested_generic(const int _depth) {
  if (_depth == 0) {
    return rfl::Generic(std::string("leaf"));
  }
  rfl::Generic::Object obj;
  obj.insert(std::string("level"), rfl::Generic(static_cast<int64_t>(_depth)));
  if (_depth % 2 == 0) {
    obj.insert(std::string("next"), make_nested_generic(_depth - 1));
  } else {
    rfl::Generic::Array arr;
    arr.push_back(rfl::Generic(true));
    arr.push_back(make_nested_generic(_depth - 1));
    obj.insert(std::string("items"), rfl::Generic(std::move(arr)));
  }
  return rfl::Generic(std::move(obj));
}

TEST(yaml, test_generic_deep_round_trip) {
  const rfl::Generic original = make_nested_generic(50);
  const std::string yaml_str = rfl::yaml::write(original);
  const auto parsed = rfl::yaml::read<rfl::Generic>(yaml_str);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(*parsed, original);
  EXPECT_EQ(rfl::yaml::write(*parsed), yaml_str);
}

}  // namespace test_yaml_generic_deep
