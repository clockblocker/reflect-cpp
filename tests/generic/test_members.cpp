#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <rfl/Flatten.hpp>
#include <rfl/NamedTuple.hpp>
#include <rfl/Rename.hpp>
#include <rfl/field_names_t.hpp>
#include <rfl/members.hpp>

namespace test_members {

enum class Mode { fast, balanced, full };

#define RFL_MEM_BLOCK_8(base)                                      \
  bool flag_##base = ((base) % 2 == 0);                            \
  int count_##base = static_cast<int>(base);                       \
  std::int64_t ts_##base = static_cast<std::int64_t>(base) * 1000; \
  double ratio_##base = static_cast<double>(base) + 0.5;           \
  std::string name_##base = "item_" #base;                         \
  std::optional<int> opt_i_##base =                                \
      ((base) % 3 == 0) ? std::optional<int>{base} : std::nullopt; \
  std::optional<std::string> opt_s_##base =                        \
      ((base) % 4 == 0) ? std::optional<std::string>{"opt_" #base} \
                        : std::nullopt;                            \
  Mode mode_##base = static_cast<Mode>((base) % 3)

#define RFL_MEM_32(p)  \
  RFL_MEM_BLOCK_8(p##0); \
  RFL_MEM_BLOCK_8(p##1); \
  RFL_MEM_BLOCK_8(p##2); \
  RFL_MEM_BLOCK_8(p##3)

struct EmptyAgg {};

struct SimpleZip {
  int a = 0;
  int b = 0;
  int c = 0;
  int d = 0;
};

struct WithConstMember {
  const int id = 7;
  std::string label = "ok";
};

struct RenamedAgg {
  rfl::Rename<"wire_alpha", int> cpp_alpha = 10;
  std::string plain_beta = "ok";
};

struct InnerFlat {
  int u = 1;
  int v = 2;
};

struct DirectFlatAgg {
  rfl::Flatten<InnerFlat> base{};
  int w = 3;
};

struct NestedFlatMemberAgg {
  DirectFlatAgg nested{};
  int top = 4;
};

struct NonAggregate {
  int x;
  explicit NonAggregate(int _x) : x(_x) {}
};

union RawUnion {
  int a;
  float b;
};

struct Wide128 {
  RFL_MEM_32(1);
  RFL_MEM_32(2);
  RFL_MEM_32(3);
  RFL_MEM_32(4);
};

struct Wide129 {
  RFL_MEM_32(1);
  RFL_MEM_32(2);
  RFL_MEM_32(3);
  RFL_MEM_32(4);
  int tail_129 = 129;
};

struct Wide240 {
  RFL_MEM_32(1);
  RFL_MEM_32(2);
  RFL_MEM_32(3);
  RFL_MEM_32(4);
  RFL_MEM_32(5);
  RFL_MEM_32(6);
  RFL_MEM_32(7);
  RFL_MEM_BLOCK_8(80);
  RFL_MEM_BLOCK_8(81);
};

struct Wide256 {
  RFL_MEM_32(1);
  RFL_MEM_32(2);
  RFL_MEM_32(3);
  RFL_MEM_32(4);
  RFL_MEM_32(5);
  RFL_MEM_32(6);
  RFL_MEM_32(7);
  RFL_MEM_32(8);
};

template <class T>
concept HasMemberCount = requires { rfl::member_count_v<T>; };

template <class T>
concept HasMemberNames = requires { rfl::member_names<T>(); };

template <class T>
concept CanApplyToMembers = requires(T& x) {
  rfl::apply_to_members(x, [](auto&...) {});
};

// Arity & cv-ref stripping checks (0..256).
static_assert(rfl::member_count_v<EmptyAgg> == 0U);
static_assert(rfl::member_names<EmptyAgg>().empty());
static_assert(rfl::member_count_v<const SimpleZip&> == 4U);
static_assert(rfl::member_count_v<WithConstMember> == 2U);
static_assert(rfl::member_names<WithConstMember>()[0] == "id");
static_assert(rfl::member_names<WithConstMember>()[1] == "label");
static_assert(rfl::member_count_v<Wide128> == 128U);
static_assert(rfl::member_count_v<Wide129> == 129U);
static_assert(rfl::member_count_v<Wide240> == 240U);
static_assert(rfl::member_count_v<Wide256> == 256U);
static_assert(rfl::member_names<Wide240>().size() == 240U);
static_assert(rfl::member_names<Wide240>()[0] == "flag_10");
static_assert(rfl::member_names<Wide240>()[239] == "mode_81");
static_assert(rfl::member_names<Wide256>().size() == 256U);
static_assert(rfl::member_names<Wide256>()[255] == "mode_83");

// Direct C++ member identifiers vs wire names (`rfl::Rename`).
static_assert(rfl::member_count_v<RenamedAgg> == 2U);
static_assert(rfl::member_names<RenamedAgg>().size() ==
              rfl::member_count_v<RenamedAgg>);
static_assert(rfl::member_names<RenamedAgg>()[0] == "cpp_alpha");
static_assert(rfl::member_names<RenamedAgg>()[1] == "plain_beta");
static_assert(rfl::field_names_t<RenamedAgg>::template name_of<0>().name_view() ==
              "wire_alpha");

// Nested struct containing Flatten is allowed at outer level; direct Flatten is
// rejected by `rfl::member_names<T>()` to preserve arity invariant.
static_assert(rfl::member_count_v<NestedFlatMemberAgg> == 2U);
static_assert(rfl::member_names<NestedFlatMemberAgg>()[0] == "nested");
static_assert(rfl::member_names<NestedFlatMemberAgg>()[1] == "top");
static_assert(rfl::member_count_v<DirectFlatAgg> == 2U);
static_assert(!HasMemberNames<DirectFlatAgg>);
static_assert(CanApplyToMembers<DirectFlatAgg>);

// Non-aggregates, unions, and NamedTuple are cleanly constrained out.
static_assert(!HasMemberCount<int>);
static_assert(!HasMemberCount<std::string>);
static_assert(!HasMemberCount<NonAggregate>);
static_assert(!HasMemberCount<RawUnion>);
static_assert(!HasMemberCount<rfl::NamedTuple<rfl::Field<"a", int>>>);
static_assert(!HasMemberNames<NonAggregate>);
static_assert(!CanApplyToMembers<NonAggregate>);

// Constexpr nested zip evaluation.
constexpr int constexpr_zip_sum() {
  constexpr SimpleZip lhs{1, 2, 3, 4};
  constexpr SimpleZip rhs{10, 20, 30, 40};
  int acc = 0;
  rfl::apply_to_members(lhs, [&](const auto&... ls) {
    rfl::apply_to_members(rhs, [&](const auto&... rs) {
      ((acc += ls + rs), ...);
    });
  });
  return acc;
}
static_assert(constexpr_zip_sum() == 110);

TEST(generic_members, empty_const_mutable_rvalue_and_4way_zip) {
  EmptyAgg empty{};
  int calls = 0;
  rfl::apply_to_members(empty, [&](auto&... args) {
    static_assert(sizeof...(args) == 0U);
    ++calls;
  });
  EXPECT_EQ(calls, 1);

  const WithConstMember wc{};
  rfl::apply_to_members(wc, [](const auto& id_ref, const auto& label_ref) {
    static_assert(std::is_const_v<std::remove_reference_t<decltype(id_ref)>>);
    EXPECT_EQ(id_ref, 7);
    EXPECT_EQ(label_ref, "ok");
  });

  // Rvalue temporary forwarding.
  const int rval_sum = rfl::apply_to_members(
      SimpleZip{2, 4, 6, 8},
      [](const auto&... ms) { return (0 + ... + ms); });
  EXPECT_EQ(rval_sum, 20);

  // 4-struct nested zip (cur, prev, delta, merged).
  const SimpleZip cur{10, 20, 35, 40};
  const SimpleZip prev{10, 15, 35, 30};
  SimpleZip delta{0, 0, 0, 0};
  SimpleZip merged{0, 0, 0, 0};
  rfl::apply_to_members(cur, [&](const auto&... cs) {
    static_assert((std::is_const_v<std::remove_reference_t<decltype(cs)>> &&
                   ...));
    rfl::apply_to_members(prev, [&](const auto&... ps) {
      rfl::apply_to_members(delta, [&](auto&... ds) {
        rfl::apply_to_members(merged, [&](auto&... ms) {
          (([&] {
             ds = cs - ps;
             ms = (ds != 0) ? cs : ps;
           }()),
           ...);
        });
      });
    });
  });
  EXPECT_EQ(delta.a, 0);
  EXPECT_EQ(delta.b, 5);
  EXPECT_EQ(delta.c, 0);
  EXPECT_EQ(delta.d, 10);
  EXPECT_EQ(merged.a, 10);
  EXPECT_EQ(merged.b, 20);
  EXPECT_EQ(merged.c, 35);
  EXPECT_EQ(merged.d, 40);
}

TEST(generic_members, rename_arity_and_wide_240_diff_sync) {
  RenamedAgg r{};
  std::size_t arity = 0;
  rfl::apply_to_members(r, [&](auto&... ms) { arity = sizeof...(ms); });
  EXPECT_EQ(arity, rfl::member_names<RenamedAgg>().size());

  const Wide240 a{};
  Wide240 b{};
  b.count_10 = 999;
  b.name_81 = "updated";
  constexpr auto kNames = rfl::member_names<Wide240>();
  std::vector<std::string_view> changed;
  rfl::apply_to_members(a, [&](const auto&... as) {
    rfl::apply_to_members(b, [&](auto&... bs) {
      std::size_t idx = 0;
      (([&] {
         if (as != bs) {
           changed.push_back(kNames[idx]);
           bs = as;
         }
         ++idx;
       }()),
       ...);
    });
  });
  ASSERT_EQ(changed.size(), 2U);
  EXPECT_EQ(changed[0], "count_10");
  EXPECT_EQ(changed[1], "name_81");
  EXPECT_EQ(b.count_10, a.count_10);
  EXPECT_EQ(b.name_81, a.name_81);
}

}  // namespace test_members
