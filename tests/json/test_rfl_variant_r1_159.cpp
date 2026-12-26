#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <memory>
#include <rfl.hpp>
#include <rfl/Variant.hpp>
#include <rfl/parsing/schema/Type.hpp>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace test_rfl_variant_r1_159 {

struct EmptyTag {};
struct TrivialPair {
  int a = 0;
  double b = 0.0;
};
struct NotInVariant {};

// Constrained trivial destructor static_asserts (#159 / F-08).
static_assert(std::is_trivially_destructible_v<rfl::Variant<int>>);
static_assert(
    std::is_trivially_destructible_v<rfl::Variant<int, double, EmptyTag,
                                                  TrivialPair>>);
static_assert(
    !std::is_trivially_destructible_v<rfl::Variant<int, std::string>>);
static_assert(!std::is_trivially_destructible_v<
              rfl::Variant<int, std::unique_ptr<int>>>);
static_assert(std::is_nothrow_destructible_v<rfl::Variant<int, std::string>>);
static_assert(
    std::is_nothrow_default_constructible_v<rfl::Variant<int, std::string>>);
static_assert(std::is_trivially_destructible_v<
              rfl::TaggedUnion<"kind", EmptyTag, TrivialPair>>);

template <int N>
struct Alt {
  static constexpr int id = N;
  int value = N * 10;
  std::string label;
};

template <int N>
struct TrivialAlt {
  static constexpr int id = N;
  int value = N;
};

template <class Seq>
struct MakeVariant;

template <int... Is>
struct MakeVariant<std::integer_sequence<int, Is...>> {
  using NonTrivial = rfl::Variant<Alt<Is>...>;
  using Trivial = rfl::Variant<TrivialAlt<Is>...>;
};

using Variant29 =
    typename MakeVariant<std::make_integer_sequence<int, 29>>::NonTrivial;
using TrivialVariant29 =
    typename MakeVariant<std::make_integer_sequence<int, 29>>::Trivial;
using Variant35 =
    typename MakeVariant<std::make_integer_sequence<int, 35>>::NonTrivial;

static_assert(std::is_trivially_destructible_v<TrivialVariant29>);
static_assert(!std::is_trivially_destructible_v<Variant29>);
static_assert(!std::is_trivially_destructible_v<Variant35>);

struct ThrowOnMove {
  static inline int live = 0;
  static inline int throw_countdown = 0;

  std::string payload;

  explicit ThrowOnMove(std::string s) : payload(std::move(s)) { ++live; }
  ThrowOnMove(const ThrowOnMove& other) : payload(other.payload) { ++live; }
  ThrowOnMove(ThrowOnMove&& other) : payload(other.payload) {
    if (throw_countdown > 0 && --throw_countdown == 0) {
      throw std::runtime_error("ThrowOnMove boom");
    }
    other.payload.clear();
    ++live;
  }
  ThrowOnMove& operator=(const ThrowOnMove&) = default;
  ThrowOnMove& operator=(ThrowOnMove&& other) {
    if (throw_countdown > 0 && --throw_countdown == 0) {
      throw std::runtime_error("ThrowOnMove assign boom");
    }
    payload = std::move(other.payload);
    return *this;
  }
  ~ThrowOnMove() { --live; }
};

struct CopyOnlyLeaf {
  static inline int live = 0;
  std::string text;
  explicit CopyOnlyLeaf(std::string s) : text(std::move(s)) { ++live; }
  CopyOnlyLeaf(const CopyOnlyLeaf& other) : text(other.text) { ++live; }
  CopyOnlyLeaf(CopyOnlyLeaf&&) = delete;
  CopyOnlyLeaf& operator=(const CopyOnlyLeaf&) = delete;
  CopyOnlyLeaf& operator=(CopyOnlyLeaf&&) = delete;
  ~CopyOnlyLeaf() { --live; }
};

struct CopyOnlyHolder {
  CopyOnlyLeaf leaf;
  explicit CopyOnlyHolder(std::string s) : leaf(std::move(s)) {}
  CopyOnlyHolder(const CopyOnlyHolder& other) : leaf(other.leaf) {}
  CopyOnlyHolder(CopyOnlyHolder&&) = delete;
  CopyOnlyHolder& operator=(const CopyOnlyHolder&) = delete;
  CopyOnlyHolder& operator=(CopyOnlyHolder&&) = delete;
};

struct RecNode;
using RecVariant = rfl::Variant<std::string, RecNode>;

struct RecNode {
  static inline int live = 0;
  std::unique_ptr<RecVariant> child;
  std::string tag;

  RecNode(std::unique_ptr<RecVariant> c, std::string t)
      : child(std::move(c)), tag(std::move(t)) {
    ++live;
  }
  RecNode(const RecNode& other)
      : child(other.child ? std::make_unique<RecVariant>(*other.child)
                          : nullptr),
        tag(other.tag) {
    ++live;
  }
  RecNode(RecNode&& other) noexcept
      : child(std::move(other.child)), tag(std::move(other.tag)) {
    ++live;
  }
  RecNode& operator=(const RecNode& other) {
    if (this != &other) {
      auto next = other.child ? std::make_unique<RecVariant>(*other.child)
                              : nullptr;
      auto next_tag = other.tag;
      child = std::move(next);
      tag = std::move(next_tag);
    }
    return *this;
  }
  RecNode& operator=(RecNode&& other) noexcept {
    if (this != &other) {
      child = std::move(other.child);
      tag = std::move(other.tag);
    }
    return *this;
  }
  ~RecNode() { --live; }
};

template <class VariantT, int... Is>
void verify_all_alternatives(std::integer_sequence<int, Is...>) {
  auto check_one = []<int I>() {
    constexpr int kCount = static_cast<int>(sizeof...(Is));
    using Target = Alt<I>;
    VariantT v(Target{I * 100 + 7, "alt_" + std::to_string(I)});
    EXPECT_EQ(v.index(), I);
    EXPECT_FALSE(v.valueless_by_exception());

    // O(1) get_if<T> and get_if<I> on mutable and const pointers.
    auto* p_type = rfl::get_if<Target>(&v);
    ASSERT_NE(p_type, nullptr);
    EXPECT_EQ(p_type->value, I * 100 + 7);
    EXPECT_EQ(p_type->label, "alt_" + std::to_string(I));

    auto* p_idx = rfl::get_if<I>(&v);
    ASSERT_EQ(p_idx, p_type);

    const VariantT& cv = v;
    const auto* cp_type = rfl::get_if<Target>(&cv);
    ASSERT_EQ(cp_type, p_type);
    const auto* cp_idx = rfl::get_if<I>(&cv);
    ASSERT_EQ(cp_idx, p_type);

    // Non-matching alternative and non-alternative type return nullptr.
    constexpr int kOther = (I + 1) % kCount;
    EXPECT_EQ(rfl::get_if<Alt<kOther>>(&v), nullptr);
    EXPECT_EQ(rfl::get_if<kOther>(&v), nullptr);
    EXPECT_EQ(rfl::get_if<NotInVariant>(&v), nullptr);
    EXPECT_EQ(rfl::get_if<NotInVariant>(&cv), nullptr);
    EXPECT_EQ(rfl::get_if<Target>(static_cast<VariantT*>(nullptr)), nullptr);
    EXPECT_EQ(rfl::get_if<I>(static_cast<const VariantT*>(nullptr)), nullptr);

    // O(1) visit: value return, reference return, void mutable visitor,
    // move-only return, and const visit.
    const int visited_id =
        v.visit([](const auto& a) -> int { return a.id * 1000 + a.value; });
    EXPECT_EQ(visited_id, I * 1000 + I * 100 + 7);

    const std::string& label_ref =
        cv.visit([](const auto& a) -> const std::string& { return a.label; });
    EXPECT_EQ(&label_ref, &p_type->label);

    int accum = 0;
    v.visit([&accum](auto& a) mutable {
      a.value += 1;
      accum = a.value;
    });
    EXPECT_EQ(accum, I * 100 + 8);
    EXPECT_EQ(rfl::get<Target>(v).value, I * 100 + 8);

    auto boxed = v.visit(
        [](const auto& a) { return std::make_unique<int>(a.value); });
    ASSERT_NE(boxed, nullptr);
    EXPECT_EQ(*boxed, I * 100 + 8);

    // Copy/move construct and assign preserve index and value.
    VariantT copy_v(v);
    EXPECT_EQ(copy_v.index(), I);
    ASSERT_NE(rfl::get_if<Target>(&copy_v), nullptr);
    EXPECT_EQ(rfl::get<Target>(copy_v).label, "alt_" + std::to_string(I));

    VariantT move_v(std::move(copy_v));
    EXPECT_EQ(move_v.index(), I);
    ASSERT_NE(rfl::get_if<Target>(&move_v), nullptr);
    EXPECT_EQ(rfl::get<Target>(move_v).label, "alt_" + std::to_string(I));

    VariantT assigned;
    EXPECT_EQ(assigned.index(), 0);
    EXPECT_EQ(rfl::get<Alt<0>>(assigned).value, 0);
    assigned = v;
    EXPECT_EQ(assigned.index(), I);
    EXPECT_EQ(rfl::get<Target>(assigned).value, I * 100 + 8);

    VariantT move_assigned;
    move_assigned = std::move(assigned);
    EXPECT_EQ(move_assigned.index(), I);
    EXPECT_EQ(rfl::get<Target>(move_assigned).value, I * 100 + 8);
  };
  (check_one.template operator()<Is>(), ...);
}

TEST(json, test_rfl_variant_r1_159_29_alt_and_35_alt_visit_get_if) {
  verify_all_alternatives<Variant29>(std::make_integer_sequence<int, 29>{});
  verify_all_alternatives<Variant35>(std::make_integer_sequence<int, 35>{});

  // Also exercise real 28-alternative rfl::parsing::schema::Type.
  using rfl::parsing::schema::Type;
  Type t(Type::Int32{});
  EXPECT_NE(rfl::get_if<Type::Int32>(&t.variant_), nullptr);
  EXPECT_EQ(rfl::get_if<Type::String>(&t.variant_), nullptr);
  t = rfl::parsing::schema::wrap_description(std::move(t), "count field");
  ASSERT_NE(rfl::get_if<Type::Description>(&t.variant_), nullptr);
  EXPECT_EQ(rfl::get<Type::Description>(t.variant_).description_,
            "count field");
}

TEST(json, test_rfl_variant_r1_159_self_assignment_and_aliasing) {
  // 1. Direct self copy- and move-assignment on non-trivial and trivial
  //    variants.
  {
    rfl::Variant<int, std::string> v(
        std::string("self-assign-heap-payload-0123456789abcdef"));
    const auto& cref = v;
    v = cref;
    ASSERT_NE(rfl::get_if<std::string>(&v), nullptr);
    EXPECT_EQ(rfl::get<std::string>(v),
              "self-assign-heap-payload-0123456789abcdef");

    auto& mref = v;
    v = std::move(mref);
    ASSERT_NE(rfl::get_if<std::string>(&v), nullptr);
    EXPECT_EQ(rfl::get<std::string>(v),
              "self-assign-heap-payload-0123456789abcdef");

    TrivialVariant29 tv(TrivialAlt<17>{170});
    const auto& tcref = tv;
    tv = tcref;
    EXPECT_EQ(tv.index(), 17);
    EXPECT_EQ(rfl::get<TrivialAlt<17>>(tv).value, 170);
    auto& tmref = tv;
    tv = std::move(tmref);
    EXPECT_EQ(tv.index(), 17);
    EXPECT_EQ(rfl::get<TrivialAlt<17>>(tv).value, 170);
  }

  // 2. Recursive Variant self-subobject move and copy assignment (SIMP-85
  //    invariant: destroying `*this` before moving/copying from a child owned
  //    inside `*this` would be a UAF).
  RecNode::live = 0;
  {
    // Cross-alternative: RecNode -> child std::string
    RecVariant v(RecNode(
        std::make_unique<RecVariant>(
            std::string("owned-child-string-long-enough-for-heap-alloc")),
        "outer"));
    v = std::move(*rfl::get<RecNode>(v).child);
    ASSERT_NE(rfl::get_if<std::string>(&v), nullptr);
    EXPECT_EQ(rfl::get<std::string>(v),
              "owned-child-string-long-enough-for-heap-alloc");

    // Same-alternative: RecNode -> child RecNode (copy & move)
    RecVariant nested_move(RecNode(
        std::make_unique<RecVariant>(RecNode(
            std::make_unique<RecVariant>(std::string("grandchild-leaf")),
            "inner_tag_heap_payload_0123456789")),
        "outer_tag"));
    nested_move = std::move(*rfl::get<RecNode>(nested_move).child);
    ASSERT_NE(rfl::get_if<RecNode>(&nested_move), nullptr);
    EXPECT_EQ(rfl::get<RecNode>(nested_move).tag,
              "inner_tag_heap_payload_0123456789");
    ASSERT_NE(rfl::get<RecNode>(nested_move).child, nullptr);
    EXPECT_EQ(rfl::get<std::string>(*rfl::get<RecNode>(nested_move).child),
              "grandchild-leaf");

    RecVariant nested_copy(RecNode(
        std::make_unique<RecVariant>(RecNode(
            std::make_unique<RecVariant>(std::string("copy-grandchild")),
            "copy_inner_tag_heap_payload_0123456789")),
        "copy_outer_tag"));
    nested_copy = *rfl::get<RecNode>(nested_copy).child;
    ASSERT_NE(rfl::get_if<RecNode>(&nested_copy), nullptr);
    EXPECT_EQ(rfl::get<RecNode>(nested_copy).tag,
              "copy_inner_tag_heap_payload_0123456789");
  }
  EXPECT_EQ(RecNode::live, 0);

  // 3. Copy-only aliased subobject assignment (SIMP-100).
  CopyOnlyLeaf::live = 0;
  {
    using CopyOnlyV = rfl::Variant<CopyOnlyLeaf, CopyOnlyHolder>;
    const CopyOnlyHolder h("copy-only-heap-payload-0123456789abcdef");
    CopyOnlyV v(h);
    v = rfl::get<CopyOnlyHolder>(v).leaf;
    ASSERT_NE(rfl::get_if<CopyOnlyLeaf>(&v), nullptr);
    EXPECT_EQ(rfl::get<CopyOnlyLeaf>(v).text,
              "copy-only-heap-payload-0123456789abcdef");
  }
  EXPECT_EQ(CopyOnlyLeaf::live, 0);
}

TEST(json, test_rfl_variant_r1_159_valueless_by_exception_and_recovery) {
  ThrowOnMove::live = 0;
  ThrowOnMove::throw_countdown = 0;
  {
    using V = rfl::Variant<int, std::string, ThrowOnMove>;
    static_assert(!noexcept(std::declval<V&>() = std::declval<V&&>()));
    static_assert(!noexcept(std::declval<V&>().swap(std::declval<V&>())));

    V v(std::string("initial-payload-0123456789"));

    // 1st-move throw during Variant&& assignment keeps strong guarantee.
    V src_strong(ThrowOnMove("strong-src-0123456789"));
    ThrowOnMove::throw_countdown = 1;
    EXPECT_THROW(v = std::move(src_strong), std::runtime_error);
    ThrowOnMove::throw_countdown = 0;
    EXPECT_FALSE(v.valueless_by_exception());
    ASSERT_NE(rfl::get_if<std::string>(&v), nullptr);
    EXPECT_EQ(rfl::get<std::string>(v), "initial-payload-0123456789");

    // 2nd-move throw (post-destroy) leaves clean kValueless state.
    V src_valueless(ThrowOnMove("valueless-src-0123456789"));
    ThrowOnMove::throw_countdown = 2;
    EXPECT_THROW(v = std::move(src_valueless), std::runtime_error);
    ThrowOnMove::throw_countdown = 0;
    EXPECT_TRUE(v.valueless_by_exception());
    EXPECT_EQ(v.index(), -1);
    EXPECT_EQ(rfl::get_if<int>(&v), nullptr);
    EXPECT_EQ(rfl::get_if<std::string>(&v), nullptr);
    EXPECT_EQ(rfl::get_if<ThrowOnMove>(&v), nullptr);
    EXPECT_EQ(rfl::get_if<0>(&v), nullptr);
    EXPECT_EQ(rfl::get_if<1>(&v), nullptr);
    EXPECT_EQ(rfl::get_if<2>(&v), nullptr);
    EXPECT_FALSE(rfl::holds_alternative<int>(v));
    EXPECT_THROW(v.visit([](const auto&) { return 0; }),
                 std::bad_variant_access);
    EXPECT_THROW(v.visit([](const auto&) {}), std::bad_variant_access);
    const V& cv = v;
    EXPECT_THROW(cv.visit([](const auto&) { return 0; }),
                 std::bad_variant_access);

    // Self-assignment on valueless stays cleanly valueless.
    v = cv;
    EXPECT_TRUE(v.valueless_by_exception());
    auto& mref = v;
    v = std::move(mref);
    EXPECT_TRUE(v.valueless_by_exception());

    // Copy/move construct & assign from valueless propagate valueless state.
    V copy_val(v);
    EXPECT_TRUE(copy_val.valueless_by_exception());
    V move_val(std::move(copy_val));
    EXPECT_TRUE(move_val.valueless_by_exception());

    V live_target(42);
    live_target = v;
    EXPECT_TRUE(live_target.valueless_by_exception());
    live_target = 100;
    EXPECT_EQ(rfl::get<int>(live_target), 100);
    live_target = std::move(move_val);
    EXPECT_TRUE(live_target.valueless_by_exception());

    // Swap valueless <-> live and valueless <-> valueless.
    V other(std::string("swapped-in-value"));
    v.swap(other);
    EXPECT_FALSE(v.valueless_by_exception());
    EXPECT_EQ(rfl::get<std::string>(v), "swapped-in-value");
    EXPECT_TRUE(other.valueless_by_exception());
    live_target.swap(other);
    EXPECT_TRUE(live_target.valueless_by_exception());
    EXPECT_TRUE(other.valueless_by_exception());

    // Recovery onto valueless via value copy, value move, and Variant assign.
    other = std::string("recovered-move");
    EXPECT_FALSE(other.valueless_by_exception());
    EXPECT_EQ(rfl::get<std::string>(other), "recovered-move");

    const std::string copy_s = "recovered-copy";
    live_target = copy_s;
    EXPECT_FALSE(live_target.valueless_by_exception());
    EXPECT_EQ(rfl::get<std::string>(live_target), "recovered-copy");
  }
  EXPECT_EQ(ThrowOnMove::live, 0);
}

TEST(json, test_rfl_variant_r1_159_duplicate_type_in_place_index) {
  rfl::Variant<int, int> v(std::in_place_index<1>, 99);
  EXPECT_EQ(v.index(), 1);
  EXPECT_EQ(rfl::get_if<0>(&v), nullptr);
  ASSERT_NE(rfl::get_if<1>(&v), nullptr);
  EXPECT_EQ(*rfl::get_if<1>(&v), 99);
  ASSERT_NE(rfl::get_if<int>(&v), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&v), 99);

  rfl::Variant<int, int> copy_v(v);
  EXPECT_EQ(copy_v.index(), 1);
  EXPECT_EQ(*rfl::get_if<1>(&copy_v), 99);

  rfl::Variant<int, int> move_v(std::move(copy_v));
  EXPECT_EQ(move_v.index(), 1);
  EXPECT_EQ(*rfl::get_if<1>(&move_v), 99);

  // F-4: Duplicate const alternatives must never strip `const` via get_if<T>.
  rfl::Variant<const int, const int> cv(std::in_place_index<1>, 55);
  EXPECT_EQ(rfl::get_if<int>(&cv), nullptr);
  ASSERT_NE(rfl::get_if<const int>(&cv), nullptr);
  EXPECT_EQ(*rfl::get_if<const int>(&cv), 55);

  rfl::Variant<int, const int> mv_mixed(std::in_place_index<1>, 77);
  EXPECT_EQ(rfl::get_if<int>(&mv_mixed), nullptr);
  ASSERT_NE(rfl::get_if<const int>(&mv_mixed), nullptr);
  EXPECT_EQ(*rfl::get_if<const int>(&mv_mixed), 77);
  mv_mixed.emplace<0>(88);
  ASSERT_NE(rfl::get_if<int>(&mv_mixed), nullptr);
  EXPECT_EQ(*rfl::get_if<int>(&mv_mixed), 88);
}

TEST(json, test_rfl_variant_r1_159_edge_sizes_immobile_and_move_only) {
  // K == 1 and K == 2 direct branches + move-only alternative (no eager copy).
  rfl::Variant<std::unique_ptr<int>> v1(std::make_unique<int>(11));
  EXPECT_EQ(v1.index(), 0);
  EXPECT_EQ(*rfl::get<std::unique_ptr<int>>(v1), 11);
  rfl::Variant<std::unique_ptr<int>> v1_m(std::move(v1));
  EXPECT_EQ(*rfl::get<std::unique_ptr<int>>(v1_m), 11);

  rfl::Variant<int, std::unique_ptr<int>> v2(std::make_unique<int>(22));
  EXPECT_EQ(v2.index(), 1);
  rfl::Variant<int, std::unique_ptr<int>> v2_m(std::move(v2));
  EXPECT_EQ(*rfl::get<std::unique_ptr<int>>(v2_m), 22);

  // Immobile return type from visit() (C++17 guaranteed copy elision).
  struct Immobile {
    int n;
    explicit Immobile(int x) : n(x) {}
    Immobile(const Immobile&) = delete;
    Immobile(Immobile&&) = delete;
  };
  rfl::Variant<int, double> vi(42);
  Immobile imm = vi.visit([](const auto& x) { return Immobile(static_cast<int>(x)); });
  EXPECT_EQ(imm.n, 42);

  // K == 256 exercises uint16_t IndexType and dispatch_visit_table.
  auto check_256 = []<int... Is>(std::integer_sequence<int, Is...>) {
    using V256 = rfl::Variant<TrivialAlt<Is>...>;
    static_assert(sizeof(V256) >= 6U);
    V256 last(TrivialAlt<255>{2550});
    EXPECT_EQ(last.index(), 255);
    ASSERT_NE(rfl::get_if<TrivialAlt<255>>(&last), nullptr);
    EXPECT_EQ(last.visit([](const auto& a) { return a.value; }), 2550);
  };
  check_256(std::make_integer_sequence<int, 256>{});
}

}  // namespace test_rfl_variant_r1_159
