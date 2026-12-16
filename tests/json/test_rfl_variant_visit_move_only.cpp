#include <cassert>
#include <deque>
#include <memory>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

#include "write_and_read.hpp"

namespace test_rfl_variant_visit_move_only {

struct Rectangle {
  double height;
  std::unique_ptr<double> width;
};

struct Square {
  std::unique_ptr<double> width;
};

struct Circle {
  double const radius;
};

using Shapes = rfl::Variant<Rectangle, Square>;

TEST(json, test_rfl_variant_visit_move_only) {
  const Shapes r =
      Rectangle{.height = 10, .width = std::make_unique<double>(5.0)};
  const auto get_width = [](const auto& _s) -> const std::unique_ptr<double>& {
    return _s.width;
  };
  EXPECT_EQ(*rfl::visit(get_width, r), 5.0);
}

TEST(json, test_rfl_variant_visit_return_move_only_const) {
  auto const circle = Circle{.radius = 10};
  auto const variant = rfl::Variant<Circle>{circle};
  const auto get_radius = [](const auto& object) -> const double& {
    return object.radius;
  };
  auto const result = rfl::visit(get_radius, variant);
  EXPECT_EQ(result, circle.radius);
}

TEST(json, test_rfl_variant_visit_return_move_only) {
  auto circle = Circle{.radius = 10};
  auto variant = rfl::Variant<Circle>{circle};
  auto const get_radius = [](auto& object) -> double const& {
    return object.radius;
  };
  auto result = rfl::visit(get_radius, variant);
  EXPECT_EQ(result, circle.radius);
}

TEST(json, test_rfl_variant_move_assign_heap_owned_subobject) {
  using V = rfl::Variant<std::vector<std::string>, std::string>;
  V v{std::vector<std::string>{std::string(80, 'a')}};
  v = std::move(rfl::get<0>(v).front());
  ASSERT_EQ(v.index(), 1);
  EXPECT_EQ(rfl::get<1>(v), std::string(80, 'a'));

  struct RecBox;
  using RecV = rfl::Variant<rfl::Box<RecBox>, int>;
  struct RecBox {
    RecV inner;
  };
  RecV rv{rfl::make_box<RecBox>(RecBox{RecV{42}})};
  rv = std::move(rfl::get<0>(rv)->inner);
  ASSERT_EQ(rv.index(), 1);
  EXPECT_EQ(rfl::get<1>(rv), 42);
}

TEST(json, test_rfl_variant_move_only_in_vector_with_throwing_move_alt) {
  using V = rfl::Variant<std::unique_ptr<int>, std::deque<int>>;
  static_assert(!std::is_copy_constructible_v<V>);
  static_assert(!std::is_copy_assignable_v<V>);
  std::vector<V> vec;
  vec.emplace_back(std::make_unique<int>(1));
  vec.emplace_back(std::deque<int>{2, 3});
  vec.emplace_back(std::make_unique<int>(4));
  ASSERT_EQ(vec.size(), 3u);
  EXPECT_EQ(*rfl::get<0>(vec[0]), 1);
  EXPECT_EQ(rfl::get<1>(vec[1]).size(), 2u);
  EXPECT_EQ(*rfl::get<0>(vec[2]), 4);
}
}  // namespace test_rfl_variant_visit_move_only
