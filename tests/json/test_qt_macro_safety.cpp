#include <gtest/gtest.h>

// Simulate Qt's default keyword macros (QT_NO_KEYWORDS not defined) before
// including any reflect-cpp header.
#define slots
#define emit
#define signals public

#include <array>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/json/Raw.hpp>
#include <string>
#include <tuple>

#ifndef slots
#error "reflect-cpp headers must not undefine caller macro `slots`"
#endif
#ifndef emit
#error "reflect-cpp headers must not undefine caller macro `emit`"
#endif
#ifndef signals
#error "reflect-cpp headers must not undefine caller macro `signals`"
#endif

namespace test_qt_macro_safety {

struct QtLikeObject {
 public slots:
  int triggered = 0;

  void fire() { emit on_fire(); }

 signals:
  void on_fire() { ++triggered; }
};

struct NonDefaultItem {
  int value;
  explicit NonDefaultItem(const int _v) : value(_v) {}
};

}  // namespace test_qt_macro_safety

namespace rfl {
template <>
struct Reflector<test_qt_macro_safety::NonDefaultItem> {
  struct ReflType {
    int value;
  };
  static test_qt_macro_safety::NonDefaultItem to(const ReflType& _r) noexcept {
    return test_qt_macro_safety::NonDefaultItem(_r.value);
  }
  static ReflType from(const test_qt_macro_safety::NonDefaultItem& _v) {
    return ReflType{_v.value};
  }
};
}  // namespace rfl

namespace test_qt_macro_safety {

TEST(json, qt_macro_safety_preserves_macros_and_reads_arrays_and_tuples) {
  QtLikeObject obj;
  obj.fire();
  EXPECT_EQ(obj.triggered, 1);

  // Exercises DirectJsonReader's non-inplace array & tuple paths that hold
  // optional element slots.
  const auto arr = rfl::json::read<std::array<NonDefaultItem, 2>>(
      R"([{"value":10},{"value":20}])");
  ASSERT_TRUE(arr.has_value()) << arr.error().what();
  EXPECT_EQ((*arr)[0].value, 10);
  EXPECT_EQ((*arr)[1].value, 20);

  const auto tup = rfl::json::read<std::tuple<NonDefaultItem, int>>(
      R"([{"value":7},42])");
  ASSERT_TRUE(tup.has_value()) << tup.error().what();
  EXPECT_EQ(std::get<0>(*tup).value, 7);
  EXPECT_EQ(std::get<1>(*tup), 42);

  const auto rfl_tup = rfl::json::read<rfl::Tuple<NonDefaultItem, int>>(
      R"([{"value":9},99])");
  ASSERT_TRUE(rfl_tup.has_value()) << rfl_tup.error().what();
  EXPECT_EQ(rfl::get<0>(*rfl_tup).value, 9);
  EXPECT_EQ(rfl::get<1>(*rfl_tup), 99);
}

}  // namespace test_qt_macro_safety
