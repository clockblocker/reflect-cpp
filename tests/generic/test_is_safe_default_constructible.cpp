#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <memory>
#include <optional>
#include <rfl/internal/is_safe_default_constructible.hpp>
#include <rfl.hpp>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

namespace test_is_safe_default_constructible {

struct NoDefault {
  int value;
  explicit NoDefault(int _v) : value(_v) {}
};

struct NonDefaultDeleter {
  explicit NonDefaultDeleter(int) {}
  void operator()(int* _p) const { delete _p; }
};

struct AlwaysValid {
  template <class T>
  static rfl::Result<T> validate(T _v) noexcept {
    return _v;
  }
};

struct CyclicBoxNode {
  int id = 0;
  rfl::Box<CyclicBoxNode> next;
};

struct CyclicRefNode {
  int id = 0;
  rfl::Ref<CyclicRefNode> next;
};

struct SafeRecursiveNode {
  int id = 0;
  std::optional<rfl::Box<SafeRecursiveNode>> next;
};

struct MutuallyCyclicB;
struct MutuallyCyclicA {
  rfl::Box<MutuallyCyclicB> b;
};
struct MutuallyCyclicB {
  rfl::Ref<MutuallyCyclicA> a;
};

struct AggregateWithDmi {
  NoDefault x = NoDefault{42};
  int y = 7;
};

struct AggregateWithWrappedDmi {
  rfl::Rename<"renamed", NoDefault> x = NoDefault{1};
  rfl::DefaultVal<NoDefault> y = NoDefault{2};
  rfl::Description<"desc", NoDefault> z = NoDefault{3};
};

struct AggregateWithUnsafeBox {
  rfl::Box<NoDefault> b;
};

struct AggregateWithFlattenedUnsafe {
  rfl::Flatten<AggregateWithUnsafeBox> inner;
};

struct AggregateWithFlattenedSafe {
  rfl::Flatten<AggregateWithDmi> inner;
};

struct AggregateWithArraySafe {
  std::array<int, 3> arr = {1, 2, 3};
};

struct AggregateWithArrayUnsafe {
  std::array<rfl::Box<NoDefault>, 2> arr;
};

// Nested struct with a deferred default member initializer referencing its
// enclosing type: wrapper default constructors must defer their constraint
// check until the enclosing class is complete (matching rfl::json::schema::Type).
struct OuterWithDeferredNestedDmi {
  struct Inner {
    std::vector<OuterWithDeferredNestedDmi> items{};
  };
  rfl::Rename<"inner", Inner> x;
  rfl::DefaultVal<Inner> y;
  rfl::Description<"d", Inner> z;
  rfl::Tuple<Inner> t;
  rfl::Variant<Inner, int> v;
};

TEST(generic, test_wrapper_default_ctor_constraints) {
  // All 10 wrappers must be default-constructible for int and NOT
  // default-constructible for NoDefault.
  static_assert(std::is_default_constructible_v<rfl::Attribute<int>>);
  static_assert(!std::is_default_constructible_v<rfl::Attribute<NoDefault>>);

  static_assert(std::is_default_constructible_v<rfl::Commented<int>>);
  static_assert(!std::is_default_constructible_v<rfl::Commented<NoDefault>>);

  static_assert(std::is_default_constructible_v<rfl::DefaultVal<int>>);
  static_assert(!std::is_default_constructible_v<rfl::DefaultVal<NoDefault>>);

  static_assert(
      std::is_default_constructible_v<rfl::Deprecated<"msg", "desc", int>>);
  static_assert(!std::is_default_constructible_v<
                rfl::Deprecated<"msg", "desc", NoDefault>>);

  static_assert(std::is_default_constructible_v<rfl::Description<"desc", int>>);
  static_assert(
      !std::is_default_constructible_v<rfl::Description<"desc", NoDefault>>);

  static_assert(std::is_default_constructible_v<rfl::Rename<"x", int>>);
  static_assert(!std::is_default_constructible_v<rfl::Rename<"x", NoDefault>>);

  static_assert(std::is_default_constructible_v<rfl::Tuple<int, std::string>>);
  static_assert(
      !std::is_default_constructible_v<rfl::Tuple<int, NoDefault>>);

  static_assert(
      std::is_default_constructible_v<rfl::Validator<int, AlwaysValid>>);
  static_assert(
      !std::is_default_constructible_v<rfl::Validator<NoDefault, AlwaysValid>>);

  static_assert(
      std::is_default_constructible_v<rfl::Variant<int, NoDefault>>);
  static_assert(
      !std::is_default_constructible_v<rfl::Variant<NoDefault, int>>);

  static_assert(std::is_default_constructible_v<rfl::Skip<int>>);
  static_assert(!std::is_default_constructible_v<rfl::Skip<NoDefault>>);

  // Also verify default construction works at runtime for all 10 wrappers.
  EXPECT_EQ(rfl::Attribute<int>{}.value(), 0);
  EXPECT_EQ(rfl::Commented<int>{}.value(), 0);
  EXPECT_EQ(rfl::DefaultVal<int>{}.value(), 0);
  EXPECT_EQ((rfl::Deprecated<"m", "d", int>{}.value()), 0);
  EXPECT_EQ((rfl::Description<"d", int>{}.value()), 0);
  EXPECT_EQ((rfl::Rename<"x", int>{}.value()), 0);
  EXPECT_EQ(rfl::get<0>(rfl::Tuple<int, std::string>{}), 0);
  EXPECT_EQ((rfl::Validator<int, AlwaysValid>{}.value()), 0);
  EXPECT_EQ((rfl::Variant<int, NoDefault>{}.index()), 0);
  EXPECT_EQ(rfl::Skip<int>{}.value(), 0);

  OuterWithDeferredNestedDmi outer{};
  EXPECT_TRUE(outer.x.value().items.empty());
  EXPECT_EQ(outer.v.index(), 0);
}

TEST(generic, test_is_safe_default_constructible_trait) {
  using rfl::internal::is_safe_default_constructible_v;

  // Primitives, references, nullables, pointers.
  static_assert(is_safe_default_constructible_v<int>);
  static_assert(is_safe_default_constructible_v<std::string>);
  static_assert(is_safe_default_constructible_v<rfl::Generic>);
  static_assert(is_safe_default_constructible_v<std::atomic_flag>);
  static_assert(!is_safe_default_constructible_v<int&>);
  static_assert(!is_safe_default_constructible_v<const int&>);
  static_assert(!is_safe_default_constructible_v<int&&>);
  static_assert(!is_safe_default_constructible_v<NoDefault>);

  static_assert(is_safe_default_constructible_v<std::optional<NoDefault>>);
  static_assert(is_safe_default_constructible_v<std::shared_ptr<NoDefault>>);
  static_assert(is_safe_default_constructible_v<std::unique_ptr<NoDefault>>);
  static_assert(!is_safe_default_constructible_v<
                std::unique_ptr<int, NonDefaultDeleter>>);
  static_assert(is_safe_default_constructible_v<NoDefault*>);
  static_assert(is_safe_default_constructible_v<rfl::ExtraFields<NoDefault>>);
  static_assert(is_safe_default_constructible_v<rfl::Object<NoDefault>>);

  // Box / Ref / cycles.
  static_assert(is_safe_default_constructible_v<rfl::Box<int>>);
  static_assert(!is_safe_default_constructible_v<rfl::Box<NoDefault>>);
  static_assert(is_safe_default_constructible_v<rfl::Ref<int>>);
  static_assert(!is_safe_default_constructible_v<rfl::Ref<NoDefault>>);
  static_assert(!is_safe_default_constructible_v<CyclicBoxNode>);
  static_assert(!is_safe_default_constructible_v<CyclicRefNode>);
  static_assert(!is_safe_default_constructible_v<MutuallyCyclicA>);
  static_assert(!is_safe_default_constructible_v<MutuallyCyclicB>);
  static_assert(is_safe_default_constructible_v<SafeRecursiveNode>);

  // Variants, TaggedUnions, Tuples, Pairs, Arrays.
  static_assert(
      is_safe_default_constructible_v<std::variant<int, rfl::Box<NoDefault>>>);
  static_assert(
      !is_safe_default_constructible_v<std::variant<rfl::Box<NoDefault>, int>>);
  static_assert(
      is_safe_default_constructible_v<rfl::Variant<int, rfl::Box<NoDefault>>>);
  static_assert(
      !is_safe_default_constructible_v<rfl::Variant<rfl::Box<NoDefault>, int>>);
  static_assert(is_safe_default_constructible_v<
                rfl::TaggedUnion<"t", AggregateWithDmi, AggregateWithUnsafeBox>>);
  static_assert(!is_safe_default_constructible_v<
                rfl::TaggedUnion<"t", AggregateWithUnsafeBox, AggregateWithDmi>>);
  static_assert(is_safe_default_constructible_v<std::tuple<int, std::string>>);
  static_assert(
      !is_safe_default_constructible_v<std::tuple<int, rfl::Box<NoDefault>>>);
  static_assert(is_safe_default_constructible_v<rfl::Tuple<int, std::string>>);
  static_assert(
      !is_safe_default_constructible_v<rfl::Tuple<int, rfl::Box<NoDefault>>>);
  static_assert(is_safe_default_constructible_v<std::pair<int, std::string>>);
  static_assert(
      !is_safe_default_constructible_v<std::pair<int, rfl::Box<NoDefault>>>);
  static_assert(is_safe_default_constructible_v<std::array<NoDefault, 0>>);
  static_assert(
      !is_safe_default_constructible_v<std::array<rfl::Box<NoDefault>, 2>>);
  static_assert(is_safe_default_constructible_v<rfl::internal::Array<int[3]>>);
  static_assert(!is_safe_default_constructible_v<
                rfl::internal::Array<rfl::Box<NoDefault>[2]>>);
  static_assert(is_safe_default_constructible_v<int[3]>);
  static_assert(!is_safe_default_constructible_v<rfl::Box<NoDefault>[2]>);
  static_assert(!is_safe_default_constructible_v<int[]>);

  // Wrappers around unsafe Box/Ref<NoDefault>.
  static_assert(
      !is_safe_default_constructible_v<rfl::Rename<"x", rfl::Box<NoDefault>>>);
  static_assert(
      !is_safe_default_constructible_v<rfl::DefaultVal<rfl::Box<NoDefault>>>);
  static_assert(!is_safe_default_constructible_v<
                rfl::Validator<rfl::Ref<NoDefault>, AlwaysValid>>);

  // Aggregates with DMIs, Flatten, and arrays (checked via apply_to_fields).
  static_assert(is_safe_default_constructible_v<AggregateWithDmi>);
  static_assert(is_safe_default_constructible_v<AggregateWithWrappedDmi>);
  static_assert(!is_safe_default_constructible_v<AggregateWithUnsafeBox>);
  static_assert(!is_safe_default_constructible_v<AggregateWithFlattenedUnsafe>);
  static_assert(is_safe_default_constructible_v<AggregateWithFlattenedSafe>);
  static_assert(is_safe_default_constructible_v<AggregateWithArraySafe>);
  static_assert(!is_safe_default_constructible_v<AggregateWithArrayUnsafe>);

  AggregateWithDmi agg{};
  EXPECT_EQ(agg.x.value, 42);
  EXPECT_EQ(agg.y, 7);
}

}  // namespace test_is_safe_default_constructible
