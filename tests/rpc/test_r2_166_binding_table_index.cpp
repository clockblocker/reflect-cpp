#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <rfl.hpp>
#include <rfl/rpc/Bind.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_r2_166_binding_table_index {

struct Empty {};

struct IntAdapter {
  using RawRequest = int;
  using RawResult = int;
  using EmptyPayload = Empty;

  template <class Success>
  using TypedOutcome = rfl::rpc::TypedResult<Success, int, Empty>;

  template <class Params>
  static rfl::Result<Params> parse_params(const RawRequest&) {
    return Params{};
  }

  static RawResult encode_parse_error(const RawRequest&, const rfl::Error&) {
    return -1;
  }

  template <class Success>
  static RawResult encode_outcome(TypedOutcome<Success>&& _outcome) {
    return _outcome ? 0 : _outcome.error();
  }
};

using P00 = rfl::rpc::Procedure<"svc.m00", Empty, Empty>;
using P01 = rfl::rpc::Procedure<"svc.m01", Empty, Empty>;
using P02 = rfl::rpc::Procedure<"svc.m02", Empty, Empty>;
using P03 = rfl::rpc::Procedure<"svc.m03", Empty, Empty>;
using P04 = rfl::rpc::Procedure<"svc.m04", Empty, Empty>;
using P05 = rfl::rpc::Procedure<"svc.m05", Empty, Empty>;
using P06 = rfl::rpc::Procedure<"svc.m06", Empty, Empty>;
using P07 = rfl::rpc::Procedure<"svc.m07", Empty, Empty>;
using P08 = rfl::rpc::Procedure<"svc.m08", Empty, Empty>;
using P09 = rfl::rpc::Procedure<"svc.m09", Empty, Empty>;
using P10 = rfl::rpc::Procedure<"svc.m10", Empty, Empty>;
using P11 = rfl::rpc::Procedure<"svc.m11", Empty, Empty>;
using P12 = rfl::rpc::Procedure<"svc.m12", Empty, Empty>;
using P13 = rfl::rpc::Procedure<"svc.m13", Empty, Empty>;
using P14 = rfl::rpc::Procedure<"svc.m14", Empty, Empty>;
using P15 = rfl::rpc::Procedure<"svc.m15", Empty, Empty>;
using P16 = rfl::rpc::Procedure<"svc.m16", Empty, Empty>;
using P17 = rfl::rpc::Procedure<"svc.m17", Empty, Empty>;
using P18 = rfl::rpc::Procedure<"svc.m18", Empty, Empty>;
using P19 = rfl::rpc::Procedure<"svc.m19", Empty, Empty>;
using P20 = rfl::rpc::Procedure<"svc.m20", Empty, Empty>;
using P21 = rfl::rpc::Procedure<"svc.m21", Empty, Empty>;
using P22 = rfl::rpc::Procedure<"svc.m22", Empty, Empty>;
using P23 = rfl::rpc::Procedure<"svc.m23", Empty, Empty>;
using P24 = rfl::rpc::Procedure<"svc.m24", Empty, Empty>;
using P25 = rfl::rpc::Procedure<"svc.m25", Empty, Empty>;
using P26 = rfl::rpc::Procedure<"svc.m26", Empty, Empty>;
using P27 = rfl::rpc::Procedure<"svc.m27", Empty, Empty>;
using P28 = rfl::rpc::Procedure<"svc.m28", Empty, Empty>;
using P29 = rfl::rpc::Procedure<"svc.m29", Empty, Empty>;
using P30 = rfl::rpc::Procedure<"svc.m30", Empty, Empty>;
using P31 = rfl::rpc::Procedure<"svc.m31", Empty, Empty>;
using P00Dup = rfl::rpc::Procedure<"svc.m00", Empty, Empty>;

using Group0 = rfl::rpc::Group<>;
using Group1 = rfl::rpc::Group<P00>;
using Group8 = rfl::rpc::Group<P00, P01, P02, P03, P04, P05, P06, P07>;
using Group9 = rfl::rpc::Group<P00, P01, P02, P03, P04, P05, P06, P07, P08>;
using Group32 = rfl::rpc::Group<
    P00, P01, P02, P03, P04, P05, P06, P07, P08, P09, P10, P11, P12, P13, P14,
    P15, P16, P17, P18, P19, P20, P21, P22, P23, P24, P25, P26, P27, P28, P29,
    P30, P31>;
using Group32Dup = rfl::rpc::Group<Group32, P00Dup>;

// Compile-time O(N log N) duplicate-key checks across all cardinalities.
static_assert(!rfl::rpc::has_duplicate_procedure_names_v<Group0>);
static_assert(!rfl::rpc::has_duplicate_procedure_names_v<Group1>);
static_assert(!rfl::rpc::has_duplicate_procedure_names_v<Group8>);
static_assert(!rfl::rpc::has_duplicate_procedure_names_v<Group9>);
static_assert(!rfl::rpc::has_duplicate_procedure_names_v<Group32>);
static_assert(rfl::rpc::has_duplicate_procedure_names_v<Group32Dup>);

// Verify constexpr usability of BindingTable::find / name_at / for_each.
constexpr int dummy_h0(const int& _x) { return _x + 1; }
constexpr int dummy_h1(const int& _x) { return _x + 2; }
constexpr char kConstexprNames[] = "alpha" "beta";
constexpr std::uint8_t kConstexprLens[] = {5U, 4U};
constexpr std::uint32_t kConstexprOffsets[] = {0U, 5U};
using ConstexprFn = int (*)(const int&);
constexpr ConstexprFn kConstexprHandlers[] = {&dummy_h0, &dummy_h1};
constexpr rfl::rpc::BindingTable<ConstexprFn> kConstexprTable{
    kConstexprNames, kConstexprLens, kConstexprHandlers, 2U, kConstexprOffsets,
    nullptr};

static_assert(kConstexprTable.size() == 2U);
static_assert(!kConstexprTable.empty());
static_assert(kConstexprTable.name_at(0) == "alpha");
static_assert(kConstexprTable.name_at(1) == "beta");
static_assert(kConstexprTable.name_at(2).empty());
static_assert(kConstexprTable.find("alpha") == &dummy_h0);
static_assert(kConstexprTable.find("beta") == &dummy_h1);
static_assert(kConstexprTable.find("gamma") == nullptr);

struct IndexedDispatcher {
  template <class Proc>
  int operator()(rfl::rpc::Of<Proc>, const int& _req) const {
    const std::string_view sv = rfl::rpc::ProcedureTraits<Proc>::name();
    const int tens = sv[sv.size() - 2] - '0';
    const int ones = sv[sv.size() - 1] - '0';
    return _req * 100 + tens * 10 + ones;
  }
};

template <class GroupT, bool ExpectIndex>
void verify_group_table(const std::size_t _expected_n) {
  const auto table =
      rfl::rpc::bind_procedures<GroupT, IntAdapter>(IndexedDispatcher{});

  ASSERT_EQ(table.size(), _expected_n);
  EXPECT_EQ(table.empty(), _expected_n == 0U);
  if (_expected_n == 0U) {
    EXPECT_EQ(table.name_offsets, nullptr);
    EXPECT_EQ(table.index_view, nullptr);
    EXPECT_EQ(table.name_at(0), "");
    EXPECT_EQ(table.find("svc.m00"), nullptr);
    return;
  }

  ASSERT_NE(table.name_offsets, nullptr);
  if constexpr (ExpectIndex) {
    ASSERT_NE(table.index_view, nullptr);
    EXPECT_EQ(table.index_view->count, _expected_n);
  } else {
    EXPECT_EQ(table.index_view, nullptr);
  }

  // O(1) name_at + declaration order via for_each + hit dispatch for every slot
  std::vector<std::string_view> iterated;
  table.for_each([&](const std::string_view _name, const auto _fn) {
    EXPECT_NE(_fn, nullptr);
    iterated.push_back(_name);
  });
  ASSERT_EQ(iterated.size(), _expected_n);

  for (std::size_t i = 0; i < _expected_n; ++i) {
    const std::string expected_name =
        "svc.m" + std::string(1, static_cast<char>('0' + (i / 10U))) +
        std::string(1, static_cast<char>('0' + (i % 10U)));
    EXPECT_EQ(table.name_at(i), expected_name);
    EXPECT_EQ(iterated[i], expected_name);
    const auto fn = table.find(expected_name);
    ASSERT_NE(fn, nullptr) << "Missing procedure: " << expected_name;
    EXPECT_EQ(fn(7), static_cast<int>(700 + i));
  }
  EXPECT_EQ(table.name_at(_expected_n), "");

  // Misses: empty, prefix, suffix, out-of-range, same-length near miss
  EXPECT_EQ(table.find(""), nullptr);
  EXPECT_EQ(table.find("svc.m"), nullptr);
  EXPECT_EQ(table.find("svc.m00x"), nullptr);
  EXPECT_EQ(table.find("svc.m99"), nullptr);
  EXPECT_EQ(table.find("xvc.m00"), nullptr);
}

TEST(rpc_bind, r2_166_binding_table_cardinalities_and_static_index) {
  verify_group_table<Group0, false>(0U);
  verify_group_table<Group1, false>(1U);
  verify_group_table<Group8, false>(8U);
  verify_group_table<Group9, true>(9U);
  verify_group_table<Group32, true>(32U);
}

TEST(rpc_bind, r2_166_four_field_aggregate_fallback) {
  // Hand-constructed legacy 4-field BindingTable (no name_offsets / index_view)
  const rfl::rpc::BindingTable<ConstexprFn> legacy{
      kConstexprNames, kConstexprLens, kConstexprHandlers, 2U};
  EXPECT_EQ(legacy.name_offsets, nullptr);
  EXPECT_EQ(legacy.index_view, nullptr);
  EXPECT_EQ(legacy.name_at(0), "alpha");
  EXPECT_EQ(legacy.name_at(1), "beta");
  EXPECT_EQ(legacy.find("alpha"), &dummy_h0);
  EXPECT_EQ(legacy.find("beta"), &dummy_h1);
  EXPECT_EQ(legacy.find("missing"), nullptr);
}

}  // namespace test_r2_166_binding_table_index
