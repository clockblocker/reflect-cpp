#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <rfl.hpp>
#include <rfl/internal/direct/KeyHash.hpp>
#include <rfl/internal/direct/StructMeta.hpp>
#include <rfl/internal/direct/TypeTraits.hpp>
#include <string>
#include <type_traits>
#include <vector>

namespace test_direct_core_foundation {

namespace d = rfl::internal::direct;

struct Inner {
  int a = 1;
  std::string b = "hi";
};

struct OuterFlattened {
  double x = 2.5;
  rfl::Flatten<Inner> inner;
  std::optional<int> opt = 7;
};

struct ValidatedRec {
  rfl::Validator<int, rfl::Minimum<1>> count;
  rfl::Flatten<Inner> inner;
};

struct WideStruct {
  int f0 = 0;
  int f1 = 1;
  int f2 = 2;
  int f3 = 3;
  int f4 = 4;
  int f5 = 5;
  std::optional<int> opt = 42;
  rfl::ExtraFields<int> extra;
};

struct ConstFieldStruct {
  const int fixed = 10;
  int dyn = 20;
};

enum class DenseColor : int { red = -1, green = 0, blue = 2 };
enum class SparseCode : int { low = -150, high = 150 };

struct TagA {
  int v = 0;
};
struct TagB {
  using Tag = rfl::Literal<"custom_b">;
  std::string s;
};
struct TagC {
  rfl::Literal<"custom_c", "alias_c"> kind;
  int n = 0;
};
using SampleTU = rfl::TaggedUnion<"kind", TagA, TagB, TagC>;

// Structural stdlib detectors (zero <chrono>/<filesystem>/<functional> drag-in)
static_assert(d::is_duration_v<std::chrono::milliseconds>);
static_assert(d::is_time_point_v<std::chrono::system_clock::time_point>);
static_assert(d::is_filepath_v<std::filesystem::path>);
static_assert(d::is_reference_wrapper_v<std::reference_wrapper<int>>);
static_assert(!d::is_duration_v<Inner>);
static_assert(!d::is_time_point_v<Inner>);
static_assert(!d::is_filepath_v<Inner>);
static_assert(!d::is_reference_wrapper_v<int>);

// Processor canonicalization
static_assert(
    std::is_same_v<d::canonical_direct_writer_processors_t<rfl::Processors<
                       rfl::NoExtraFields, rfl::FailFast,
                       rfl::SnakeCaseToCamelCase, rfl::DefaultIfMissing>>,
                   rfl::Processors<rfl::SnakeCaseToCamelCase>>);
static_assert(
    std::is_same_v<
        d::canonical_direct_reader_processors_t<rfl::Processors<
            rfl::NoExtraFields, rfl::VariantsAsOneOf, rfl::IntegerBounds>>,
        rfl::Processors<rfl::NoExtraFields>>);

TEST(generic, direct_field_ptrs_flatten_and_const) {
  OuterFlattened o{3.5, rfl::Flatten<Inner>{Inner{11, "world"}}, 99};
  const auto ptrs = d::tie_flattened_fields(o);
  static_assert(std::is_same_v<decltype(d::get_slot<0>(ptrs)), double&>);
  static_assert(std::is_same_v<decltype(d::get_slot<1>(ptrs)), int&>);
  static_assert(std::is_same_v<decltype(d::get_slot<2>(ptrs)), std::string&>);
  static_assert(
      std::is_same_v<decltype(d::get_slot<3>(ptrs)), std::optional<int>&>);

  EXPECT_DOUBLE_EQ(d::get_slot<0>(ptrs), 3.5);
  EXPECT_EQ(d::get_slot<1>(ptrs), 11);
  EXPECT_EQ(d::get_slot<2>(ptrs), "world");
  ASSERT_TRUE(d::get_slot<3>(ptrs).has_value());
  EXPECT_EQ(*d::get_slot<3>(ptrs), 99);

  d::get_slot<1>(ptrs) = 42;
  d::get_slot<2>(ptrs) = "updated";
  EXPECT_EQ(o.inner.value_.a, 42);
  EXPECT_EQ(o.inner.value_.b, "updated");

  const OuterFlattened& co = o;
  const auto cptrs = d::tie_flattened_fields(co);
  static_assert(std::is_same_v<decltype(d::get_slot<0>(cptrs)), const double&>);
  static_assert(std::is_same_v<decltype(d::get_slot<1>(cptrs)), const int&>);
  EXPECT_EQ(d::get_slot<1>(cptrs), 42);

  ConstFieldStruct cf{10, 20};
  const auto cf_ptrs = d::tie_flattened_fields(cf);
  static_assert(std::is_same_v<decltype(d::get_slot<0>(cf_ptrs)), const int&>);
  static_assert(std::is_same_v<decltype(d::get_slot<1>(cf_ptrs)), int&>);
  d::get_slot<1>(cf_ptrs) = 77;
  EXPECT_EQ(cf.fixed, 10);
  EXPECT_EQ(cf.dyn, 77);
}

TEST(generic, direct_flat_slots_and_validator_reconstruction) {
  static_assert(!d::is_default_init_safe<ValidatedRec>());
  static_assert(d::is_recursively_brace_reconstructible<ValidatedRec>());
  static_assert(d::is_direct_struct_base_v<ValidatedRec, rfl::Processors<>>);

  using FlatList = d::flattened_field_type_list_t<ValidatedRec>;
  d::DirectFlatSlots<FlatList> slots;
  auto v_res = rfl::Validator<int, rfl::Minimum<1>>::from_value(5);
  ASSERT_TRUE(v_res.has_value());
  d::get_slot<0>(slots).emplace(std::move(*v_res));
  d::get_slot<1>(slots).emplace(123);
  // Leave slot 2 empty and populate via fill_unseen_slots_cold.
  ASSERT_TRUE(
      (d::fill_unseen_slots_cold<ValidatedRec, rfl::Processors<>>(slots)));
  ASSERT_TRUE(d::get_slot<2>(slots).has_value());
  EXPECT_EQ(*d::get_slot<2>(slots), "");

  *d::get_slot<2>(slots) = "ok";
  const auto rec = d::reconstruct_from_slots<ValidatedRec, 0>(slots);
  EXPECT_EQ(rec.count.value(), 5);
  EXPECT_EQ(rec.inner.value_.a, 123);
  EXPECT_EQ(rec.inner.value_.b, "ok");
}

TEST(generic, direct_field_mask_and_layout_meta) {
  d::FieldMask<100> m100 = d::FieldMask<100>::all_low();
  EXPECT_TRUE(m100.any());
  EXPECT_TRUE(m100.test(0));
  EXPECT_TRUE(m100.test(63));
  EXPECT_TRUE(m100.test(64));
  EXPECT_TRUE(m100.test(99));
  m100.clear(64);
  EXPECT_FALSE(m100.test(64));
  EXPECT_FALSE(m100.test_c<64>());

  using M = d::StructLayoutMeta<WideStruct, rfl::Processors<>>;
  static_assert(M::kN == 8);
  static_assert(M::kPosExtra == 7);
  static_assert(M::kRequiredMask.test_c<0>());
  static_assert(M::kRequiredMask.test_c<5>());
  static_assert(!M::kRequiredMask.test_c<6>());
  static_assert(!M::kRequiredMask.test_c<7>());
  static_assert(M::kResettableMask.test_c<6>());
  static_assert(M::kHasOptionalFields);

  WideStruct w{};
  const auto refs = d::tie_flattened_fields(w);
  M::MaskT unseen{};
  unseen.set(6);
  d::reset_unseen_fields_cold<WideStruct, rfl::Processors<>>(refs, unseen);
  EXPECT_FALSE(w.opt.has_value());
  EXPECT_TRUE(
      (d::restore_nested_defaults_cold<false, WideStruct, rfl::Processors<>>(
          w, unseen)));
  EXPECT_EQ(w.opt, 42);

  // Binary dispatch across all indices.
  int sum = 0;
  for (int i = 0; i < 6; ++i) {
    sum += d::dispatch_field_index<0, 6>(
        i, [&]<std::size_t _k>() -> int { return static_cast<int>(_k) * 10; });
  }
  EXPECT_EQ(sum, 150);
}

TEST(generic, direct_key_table_tagged_union_and_enum_lut) {
  using KT = d::StructKeyTable<WideStruct, rfl::internal::DirectCasePipeline<>>;
  static_assert(KT::kUseHashTable);
  EXPECT_EQ(KT::match_key("f0"), 0);
  EXPECT_EQ(KT::match_key("f5"), 5);
  EXPECT_EQ(KT::match_key("opt"), 6);
  EXPECT_EQ(KT::match_key("extra"), -1);
  EXPECT_EQ(KT::match_key("missing"), -1);
  EXPECT_EQ(KT::match_key_fn("f3"), 3);

  using TUInfo = d::TaggedUnionInfo<SampleTU>;
  static_assert(!TUInfo::Lookup::has_duplicates());
  EXPECT_EQ(TUInfo::Lookup::find("TagA"), 0);
  EXPECT_EQ(TUInfo::Lookup::find("custom_b"), 1);
  EXPECT_EQ(TUInfo::Lookup::find("custom_c"), 2);
  EXPECT_EQ(TUInfo::Lookup::find("alias_c"), 2);
  EXPECT_EQ(TUInfo::Lookup::find("unknown"), -1);

  EXPECT_EQ(d::lookup_enum_single_wire_name(DenseColor::red), "red");
  EXPECT_EQ(d::lookup_enum_single_wire_name(DenseColor::green), "green");
  EXPECT_EQ(d::lookup_enum_single_wire_name(DenseColor::blue), "blue");
  EXPECT_FALSE(
      d::lookup_enum_single_wire_name(static_cast<DenseColor>(99)).has_value());

  EXPECT_EQ(d::lookup_enum_single_wire_name(SparseCode::low), "low");
  EXPECT_EQ(d::lookup_enum_single_wire_name(SparseCode::high), "high");
  EXPECT_FALSE(d::lookup_enum_single_wire_name(static_cast<SparseCode>(500))
                   .has_value());
}

struct EmptyKeyStruct {
  rfl::Rename<"", int> empty_key = 0;
  int a = 1;
};

struct WithReflType {
  using ReflectionType = int;
  int v = 0;
};

struct OuterWithRefl {
  int x = 0;
  WithReflType r;
};

TEST(generic, direct_empty_key_ubsan_and_lifted_helpers) {
  // Audit A [P1]: default-constructed std::string_view{} has data() == nullptr,
  // size() == 0; fast_key_eq must not pass nullptr to std::memcmp under UBSan.
  using EmptyKT =
      d::StructKeyTable<EmptyKeyStruct, rfl::internal::DirectCasePipeline<>>;
  const std::string_view null_sv{};
  ASSERT_EQ(null_sv.data(), nullptr);
  EXPECT_EQ(EmptyKT::match_key(null_sv), 0);
  EXPECT_EQ(EmptyKT::match_key(std::string_view{"", 0}), 0);
  EXPECT_EQ(EmptyKT::match_key("a"), 1);
  EXPECT_EQ(EmptyKT::match_key("missing"), -1);

  // Lifted format-agnostic helpers.
  static_assert(d::tuple_size_any_v<std::pair<int, double>> == 2);
  static_assert(d::tuple_size_any_v<std::tuple<int, double, char>> == 3);
  static_assert(d::tuple_size_any_v<rfl::Tuple<int, double, char, bool>> == 4);
  static_assert(
      d::all_fields_pack_v<
          rfl::Variant<rfl::Field<"a", int>, rfl::Field<"b", std::string>>>);
  static_assert(!d::all_fields_pack_v<rfl::Variant<int, std::string>>);
  static_assert(!d::tagged_union_owns_disc_v<TagA, "kind", true>);
  static_assert(d::tagged_union_owns_disc_v<TagC, "kind", true>);
  static_assert(!d::fail_fast_has_user_reflection<Inner>());
  static_assert(d::fail_fast_has_user_reflection<WithReflType>());
  static_assert(d::fail_fast_has_user_reflection<OuterWithRefl>());

  // direct_output_may_alias: self, subobject, string_view, and non-aliasing.
  std::string out = "0123456789abcdef0123456789abcdef";
  std::string other = "unrelated";
  EXPECT_TRUE(d::direct_output_may_alias(out, out));
  EXPECT_FALSE(d::direct_output_may_alias(other, out));
  EXPECT_TRUE(d::direct_output_may_alias(std::string_view(out), out));
  EXPECT_FALSE(d::direct_output_may_alias(std::string_view(other), out));
  Inner s{1, "abc"};
  EXPECT_TRUE(d::direct_output_may_alias(s, s.b));
  EXPECT_FALSE(d::direct_output_may_alias(s, out));
}

}  // namespace test_direct_core_foundation
