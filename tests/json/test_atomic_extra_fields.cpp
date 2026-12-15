#include <gtest/gtest.h>

#include <atomic>
#include <memory>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_atomic_extra_fields {

struct InnerWithExtra {
  int id = 0;
  rfl::ExtraFields<int> extra;
};

struct FlattenedWithExtra {
  std::string tag;
  rfl::Flatten<InnerWithExtra> inner;
};

struct WrappedPointers {
  rfl::Box<InnerWithExtra> boxed;
  rfl::Ref<InnerWithExtra> reffed;
  std::unique_ptr<InnerWithExtra> uptr;
  std::shared_ptr<InnerWithExtra> sptr;
  rfl::DefaultVal<InnerWithExtra> def;
};

struct AggWithReflectionType {
  using ReflectionType = int;
  int raw = 0;
  int reflection() const { return raw; }
};

struct AggWithReflector {
  int raw = 0;
};

struct AtomicAndExtra {
  std::atomic<int> a{0};
  rfl::ExtraFields<int> extra;
};

struct AtomicAndRefl {
  std::atomic<int> a{0};
  AggWithReflectionType r;
};

struct AtomicAndReflector {
  std::atomic<int> a{0};
  AggWithReflector r;
};

}  // namespace test_atomic_extra_fields

namespace rfl {
template <>
struct Reflector<test_atomic_extra_fields::AggWithReflector> {
  struct ReflType {
    int v = 0;
  };
  static test_atomic_extra_fields::AggWithReflector to(
      const ReflType& _r) noexcept {
    return test_atomic_extra_fields::AggWithReflector{.raw = _r.v};
  }
  static ReflType from(
      const test_atomic_extra_fields::AggWithReflector& _a) noexcept {
    return ReflType{.v = _a.raw};
  }
};
}  // namespace rfl

namespace test_atomic_extra_fields {

static_assert(!rfl::atomic::is_atomic_v<rfl::ExtraFields<int>>);
static_assert(!rfl::atomic::is_atomic<rfl::ExtraFields<int>>::value);
static_assert(!rfl::atomic::is_atomic_v<InnerWithExtra>);
static_assert(!rfl::atomic::is_atomic_v<FlattenedWithExtra>);
static_assert(!rfl::atomic::is_atomic_v<AggWithReflectionType>);
static_assert(!rfl::atomic::is_atomic<AggWithReflectionType>::value);
static_assert(!rfl::atomic::is_atomic_v<AggWithReflector>);
static_assert(!rfl::atomic::is_atomic<AggWithReflector>::value);
static_assert(rfl::atomic::is_atomic_v<AtomicAndExtra>);
static_assert(rfl::atomic::is_atomic_v<AtomicAndRefl>);
static_assert(rfl::atomic::is_atomic_v<AtomicAndReflector>);

TEST(json, test_atomic_extra_fields_and_reflector_wrappers) {
  const std::string input =
      R"({"boxed":{"id":1,"a":10},"reffed":{"id":2,"b":20},"uptr":{"id":3,"c":30},"sptr":{"id":4,"d":40}})";
  const auto res = rfl::json::read<WrappedPointers>(input);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res->boxed->id, 1);
  EXPECT_EQ(res->boxed->extra.at("a"), 10);
  EXPECT_EQ(res->reffed->id, 2);
  EXPECT_EQ(res->reffed->extra.at("b"), 20);
  ASSERT_NE(res->uptr, nullptr);
  EXPECT_EQ(res->uptr->id, 3);
  EXPECT_EQ(res->uptr->extra.at("c"), 30);
  ASSERT_NE(res->sptr, nullptr);
  EXPECT_EQ(res->sptr->id, 4);
  EXPECT_EQ(res->sptr->extra.at("d"), 40);
  EXPECT_EQ(res->def.value().id, 0);

  const auto box_rt = rfl::json::read<rfl::Box<AggWithReflectionType>>("42");
  ASSERT_TRUE(box_rt.has_value()) << box_rt.error().what();
  EXPECT_EQ((*box_rt)->raw, 42);

  const auto box_rf =
      rfl::json::read<rfl::Box<AggWithReflector>>(R"({"v":99})");
  ASSERT_TRUE(box_rf.has_value()) << box_rf.error().what();
  EXPECT_EQ((*box_rf)->raw, 99);

  const auto box_ae =
      rfl::json::read<rfl::Box<AtomicAndExtra>>(R"({"a":7,"k1":11,"k2":22})");
  ASSERT_TRUE(box_ae.has_value()) << box_ae.error().what();
  EXPECT_EQ((*box_ae)->a.load(), 7);
  EXPECT_EQ((*box_ae)->extra.at("k1"), 11);
  EXPECT_EQ((*box_ae)->extra.at("k2"), 22);

  const auto box_ar =
      rfl::json::read<rfl::Box<AtomicAndRefl>>(R"({"a":5,"r":42})");
  ASSERT_TRUE(box_ar.has_value()) << box_ar.error().what();
  EXPECT_EQ((*box_ar)->a.load(), 5);
  EXPECT_EQ((*box_ar)->r.raw, 42);

  const auto box_arf =
      rfl::json::read<rfl::Box<AtomicAndReflector>>(R"({"a":9,"r":{"v":77}})");
  ASSERT_TRUE(box_arf.has_value()) << box_arf.error().what();
  EXPECT_EQ((*box_arf)->a.load(), 9);
  EXPECT_EQ((*box_arf)->r.raw, 77);
}

}  // namespace test_atomic_extra_fields
