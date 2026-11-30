#include <gtest/gtest.h>

#include <array>
#include <memory>
#include <rfl.hpp>
#include <rfl/internal/Array.hpp>
#include <rfl/internal/find_index.hpp>
#include <rfl/internal/has_arrays.hpp>
#include <rfl/internal/has_fields.hpp>
#include <rfl/internal/has_flatten_fields.hpp>
#include <rfl/internal/is_empty.hpp>
#include <rfl/json.hpp>
#include <rfl/parsing/TaggedUnionWrapper.hpp>
#include <string>
#include <tuple>
#include <utility>

namespace test_named_tuple_traits {

struct Incomplete;

struct Empty {};

struct Plain {
  int a = 0;
  std::string b;
};

struct Annotated {
  rfl::Field<"a", int> a = 0;
  rfl::Field<"b", std::string> b = "";
};

struct ConstAnnotated {
  const rfl::Field<"a", int> a;
};

struct FlattenedPlain {
  int x = 0;
  rfl::Flatten<Plain> inner;
};

struct FlattenedAnnotated {
  rfl::Field<"x", int> x = 0;
  rfl::Flatten<Annotated> inner;
};

struct FlattenedAnnotatedPtr {
  rfl::Field<"x", int> x = 0;
  rfl::Flatten<const Annotated*> inner;
};

struct FlattenedEmptyOnly {
  rfl::Flatten<Empty> empty;
};

struct AnnotatedWithFlattenedEmpty {
  rfl::Field<"x", int> x = 0;
  rfl::Flatten<Empty> empty;
};

struct FlattenedNamedTuple {
  rfl::Flatten<rfl::NamedTuple<rfl::Field<"a", int>>> nt;
};

struct FlattenedEmptyNamedTupleOnly {
  rfl::Flatten<rfl::NamedTuple<>> f;
};

struct FlattenedEmptyNamedTupleWithPlain {
  rfl::Flatten<rfl::NamedTuple<>> f;
  int a = 0;
};

struct FlattenedEmptyNamedTupleWithField {
  rfl::Flatten<rfl::NamedTuple<>> f;
  rfl::Field<"a", int> a = 0;
};

struct RawPointerToField {
  rfl::Field<"a", int>* p = nullptr;
};

struct RawPointerToFlatten {
  rfl::Flatten<Annotated>* p = nullptr;
};

struct RawPointerToIncompleteFlatten {
  rfl::Flatten<Incomplete>* p = nullptr;
};

struct WithExtraFieldsOnly {
  rfl::ExtraFields<rfl::Generic> extra;
};

struct WithExtraFieldsAtStart {
  rfl::ExtraFields<int> extra;
  int a = 1;
  int b = 2;
};

struct WithExtraFieldsInMiddle {
  int a = 1;
  rfl::ExtraFields<int> extra;
  int b = 2;
};

struct WithExtraFieldsAtEnd {
  int a = 1;
  int b = 2;
  rfl::ExtraFields<int> extra;
};

struct NonDefaultConstructible {
  int x;
  explicit NonDefaultConstructible(int _x) : x(_x) {}
};

struct WithNonDefaultConstructibleField {
  rfl::Field<"ndc", NonDefaultConstructible> ndc;
  rfl::Field<"ptr", std::unique_ptr<int>> ptr;
};

class DefaultConstructibleNonAggregate {
  int x_ = 0;

 public:
  int x() const { return x_; }
};

union SimpleUnion {
  int a;
  double b;
};

struct WidePlain {
  int f0, f1, f2, f3, f4, f5, f6, f7;
  int f8, f9, f10, f11, f12, f13, f14, f15;
  int f16, f17, f18, f19, f20, f21, f22, f23;
  int f24, f25, f26, f27, f28, f29, f30, f31;
  int f32, f33, f34, f35, f36, f37, f38, f39;
  int f40, f41, f42, f43, f44, f45, f46, f47;
  int f48, f49, f50, f51, f52, f53, f54, f55;
  int f56, f57, f58, f59, f60, f61, f62, f63;
};

#define RFL_TEST_WIDE_FIELD(i) rfl::Field<"f_" #i, int>
using WideNamedTuple = rfl::NamedTuple<
    RFL_TEST_WIDE_FIELD(0), RFL_TEST_WIDE_FIELD(1), RFL_TEST_WIDE_FIELD(2),
    RFL_TEST_WIDE_FIELD(3), RFL_TEST_WIDE_FIELD(4), RFL_TEST_WIDE_FIELD(5),
    RFL_TEST_WIDE_FIELD(6), RFL_TEST_WIDE_FIELD(7), RFL_TEST_WIDE_FIELD(8),
    RFL_TEST_WIDE_FIELD(9), RFL_TEST_WIDE_FIELD(10), RFL_TEST_WIDE_FIELD(11),
    RFL_TEST_WIDE_FIELD(12), RFL_TEST_WIDE_FIELD(13), RFL_TEST_WIDE_FIELD(14),
    RFL_TEST_WIDE_FIELD(15), RFL_TEST_WIDE_FIELD(16), RFL_TEST_WIDE_FIELD(17),
    RFL_TEST_WIDE_FIELD(18), RFL_TEST_WIDE_FIELD(19), RFL_TEST_WIDE_FIELD(20),
    RFL_TEST_WIDE_FIELD(21), RFL_TEST_WIDE_FIELD(22), RFL_TEST_WIDE_FIELD(23),
    RFL_TEST_WIDE_FIELD(24), RFL_TEST_WIDE_FIELD(25), RFL_TEST_WIDE_FIELD(26),
    RFL_TEST_WIDE_FIELD(27), RFL_TEST_WIDE_FIELD(28), RFL_TEST_WIDE_FIELD(29),
    RFL_TEST_WIDE_FIELD(30), RFL_TEST_WIDE_FIELD(31), RFL_TEST_WIDE_FIELD(32),
    RFL_TEST_WIDE_FIELD(33), RFL_TEST_WIDE_FIELD(34), RFL_TEST_WIDE_FIELD(35),
    RFL_TEST_WIDE_FIELD(36), RFL_TEST_WIDE_FIELD(37), RFL_TEST_WIDE_FIELD(38),
    RFL_TEST_WIDE_FIELD(39), RFL_TEST_WIDE_FIELD(40), RFL_TEST_WIDE_FIELD(41),
    RFL_TEST_WIDE_FIELD(42), RFL_TEST_WIDE_FIELD(43), RFL_TEST_WIDE_FIELD(44),
    RFL_TEST_WIDE_FIELD(45), RFL_TEST_WIDE_FIELD(46), RFL_TEST_WIDE_FIELD(47),
    RFL_TEST_WIDE_FIELD(48), RFL_TEST_WIDE_FIELD(49), RFL_TEST_WIDE_FIELD(50),
    RFL_TEST_WIDE_FIELD(51), RFL_TEST_WIDE_FIELD(52), RFL_TEST_WIDE_FIELD(53),
    RFL_TEST_WIDE_FIELD(54), RFL_TEST_WIDE_FIELD(55), RFL_TEST_WIDE_FIELD(56),
    RFL_TEST_WIDE_FIELD(57), RFL_TEST_WIDE_FIELD(58), RFL_TEST_WIDE_FIELD(59),
    RFL_TEST_WIDE_FIELD(60), RFL_TEST_WIDE_FIELD(61), RFL_TEST_WIDE_FIELD(62),
    RFL_TEST_WIDE_FIELD(63)>;
#undef RFL_TEST_WIDE_FIELD

template <std::size_t... _is>
WideNamedTuple make_wide_nt(std::index_sequence<_is...>) {
  return WideNamedTuple(static_cast<int>(_is)...);
}

TEST(json, test_find_index_and_wide_named_tuple) {
  using SmallFields =
      rfl::Tuple<rfl::Field<"first", int>, rfl::Field<"middle", double>,
                 rfl::Field<"last", std::string>>;
  static_assert(rfl::internal::find_index<"first", SmallFields>() == 0);
  static_assert(rfl::internal::find_index<"middle", SmallFields>() == 1);
  static_assert(rfl::internal::find_index<"last", SmallFields>() == 2);
  static_assert(rfl::internal::find_index<"last", const SmallFields&>() == 2);
  static_assert(
      rfl::internal::find_index_or_minus_one<"missing", SmallFields>() == -1);
  static_assert(
      rfl::internal::find_index_or_minus_one<"any", rfl::Tuple<>>() == -1);

  using StdFields =
      std::tuple<rfl::Field<"alpha", int>, rfl::Field<"beta", int>>;
  static_assert(rfl::internal::find_index<"alpha", StdFields>() == 0);
  static_assert(rfl::internal::find_index<"beta", StdFields>() == 1);
  static_assert(
      rfl::internal::find_index_or_minus_one<"gamma", StdFields>() == -1);
  static_assert(
      rfl::internal::find_index_or_minus_one<"any", std::tuple<>>() == -1);

  // Duplicate names preserve first-match semantics.
  using DupFields =
      rfl::Tuple<rfl::Field<"x", int>, rfl::Field<"dup", int>,
                 rfl::Field<"y", int>, rfl::Field<"dup", double>>;
  static_assert(rfl::internal::find_index<"dup", DupFields>() == 1);
  static_assert(rfl::internal::find_index_or_minus_one<"dup", DupFields>() ==
                1);

  // Wide 64-field NamedTuple lookup & make_fields (const& and &&).
  static_assert(WideNamedTuple::size() == 64);
  static_assert(WideNamedTuple::pos_extra_fields() == -1);
  static_assert(rfl::internal::find_index<"f_0", WideNamedTuple::Fields>() ==
                0);
  static_assert(rfl::internal::find_index<"f_31", WideNamedTuple::Fields>() ==
                31);
  static_assert(rfl::internal::find_index<"f_32", WideNamedTuple::Fields>() ==
                32);
  static_assert(rfl::internal::find_index<"f_63", WideNamedTuple::Fields>() ==
                63);
  static_assert(rfl::internal::find_index_or_minus_one<
                    "f_64", WideNamedTuple::Fields>() == -1);

  auto nt = make_wide_nt(std::make_index_sequence<64>());
  EXPECT_EQ(nt.get<"f_0">(), 0);
  EXPECT_EQ(nt.get<"f_31">(), 31);
  EXPECT_EQ(nt.get<"f_63">(), 63);

  const auto copied_fields = nt.fields();
  EXPECT_EQ(rfl::get<0>(copied_fields).value(), 0);
  EXPECT_EQ(rfl::get<63>(copied_fields).value(), 63);

  const auto extended_copy = nt.add(rfl::Field<"f_64", int>(64));
  EXPECT_EQ(extended_copy.size(), 65U);
  EXPECT_EQ(extended_copy.get<"f_0">(), 0);
  EXPECT_EQ(extended_copy.get<"f_64">(), 64);

  auto moved_fields = std::move(nt).fields();
  EXPECT_EQ(rfl::get<0>(moved_fields).value(), 0);
  EXPECT_EQ(rfl::get<63>(moved_fields).value(), 63);

  auto extended_move = make_wide_nt(std::make_index_sequence<64>())
                           .add(rfl::Field<"f_64", int>(64));
  EXPECT_EQ(extended_move.size(), 65U);
  EXPECT_EQ(extended_move.get<"f_63">(), 63);
  EXPECT_EQ(extended_move.get<"f_64">(), 64);
}

TEST(json, test_named_tuple_extra_fields_positions) {
  using EmptyNT = rfl::NamedTuple<>;
  using SingleNT = rfl::NamedTuple<rfl::Field<"a", int>>;
  using SingleExtraNT = rfl::NamedTuple<rfl::Field<"e", rfl::ExtraFields<int>>>;
  using ExtraStartNT =
      rfl::NamedTuple<rfl::Field<"e", rfl::ExtraFields<int>>,
                      rfl::Field<"a", int>, rfl::Field<"b", int>>;
  using ExtraMidNT =
      rfl::NamedTuple<rfl::Field<"a", int>,
                      rfl::Field<"e", rfl::ExtraFields<int>>,
                      rfl::Field<"b", int>>;
  using ExtraEndNT =
      rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", int>,
                      rfl::Field<"e", rfl::ExtraFields<int>>>;
  using ExtraPtrNT =
      rfl::NamedTuple<rfl::Field<"a", int*>,
                      rfl::Field<"e", const rfl::ExtraFields<int>*>>;

  static_assert(EmptyNT::pos_extra_fields() == -1);
  static_assert(SingleNT::pos_extra_fields() == -1);
  static_assert(SingleExtraNT::pos_extra_fields() == 0);
  static_assert(ExtraStartNT::pos_extra_fields() == 0);
  static_assert(ExtraMidNT::pos_extra_fields() == 1);
  static_assert(ExtraEndNT::pos_extra_fields() == 2);
  static_assert(ExtraPtrNT::pos_extra_fields() == 1);

  const auto start_res =
      rfl::json::read<WithExtraFieldsAtStart>(R"({"a":10,"b":20,"c":30})");
  ASSERT_TRUE(start_res.has_value()) << start_res.error().what();
  EXPECT_EQ(start_res.value().a, 10);
  EXPECT_EQ(start_res.value().b, 20);
  EXPECT_EQ(start_res.value().extra.at("c"), 30);

  const auto mid_res =
      rfl::json::read<WithExtraFieldsInMiddle>(R"({"a":11,"b":21,"d":31})");
  ASSERT_TRUE(mid_res.has_value()) << mid_res.error().what();
  EXPECT_EQ(mid_res.value().a, 11);
  EXPECT_EQ(mid_res.value().b, 21);
  EXPECT_EQ(mid_res.value().extra.at("d"), 31);

  const auto end_res =
      rfl::json::read<WithExtraFieldsAtEnd>(R"({"a":12,"b":22,"e":32})");
  ASSERT_TRUE(end_res.has_value()) << end_res.error().what();
  EXPECT_EQ(end_res.value().a, 12);
  EXPECT_EQ(end_res.value().b, 22);
  EXPECT_EQ(end_res.value().extra.at("e"), 32);
}

TEST(json, test_struct_and_tuple_traits) {
  using rfl::internal::has_arrays;
  using rfl::internal::has_fields;
  using rfl::internal::has_flatten_fields;
  using rfl::internal::is_empty;

  struct LocalPlain {
    int a;
  };
  struct LocalAnnotated {
    rfl::Field<"a", int> a;
  };

  // has_fields
  static_assert(!has_fields<Empty>());
  static_assert(!has_fields<Plain>());
  static_assert(!has_fields<const Plain&>());
  static_assert(!has_fields<const Plain*>());
  static_assert(!has_fields<WidePlain>());
  static_assert(!has_fields<LocalPlain>());
  static_assert(!has_fields<FlattenedPlain>());
  static_assert(!has_fields<FlattenedEmptyOnly>());
  static_assert(!has_fields<FlattenedEmptyNamedTupleOnly>());
  static_assert(!has_fields<FlattenedEmptyNamedTupleWithPlain>());
  static_assert(!has_fields<RawPointerToField>());
  static_assert(!has_fields<RawPointerToFlatten>());
  static_assert(!has_fields<RawPointerToIncompleteFlatten>());
  static_assert(!has_fields<WithExtraFieldsOnly>());
  static_assert(!has_fields<DefaultConstructibleNonAggregate>());
  static_assert(!has_fields<SimpleUnion>());
  static_assert(!has_fields<int>());
  static_assert(!has_fields<rfl::parsing::TaggedUnionWrapperNoFields<
                    Plain, rfl::Literal<"tag">, "t", true>>());
  static_assert(!has_fields<rfl::parsing::TaggedUnionWrapperNoFields<
                    Plain, rfl::Literal<"tag">, "t", false>>());

  static_assert(has_fields<rfl::NamedTuple<>>());
  static_assert(has_fields<rfl::NamedTuple<rfl::Field<"a", int>>>());
  static_assert(has_fields<const rfl::NamedTuple<rfl::Field<"a", int>>*>());
  static_assert(has_fields<Annotated>());
  static_assert(has_fields<const Annotated&>());
  static_assert(has_fields<const Annotated*>());
  static_assert(has_fields<ConstAnnotated>());
  static_assert(has_fields<LocalAnnotated>());
  static_assert(has_fields<FlattenedAnnotated>());
  static_assert(has_fields<FlattenedAnnotatedPtr>());
  static_assert(has_fields<AnnotatedWithFlattenedEmpty>());
  static_assert(has_fields<FlattenedNamedTuple>());
  static_assert(has_fields<FlattenedEmptyNamedTupleWithField>());
  static_assert(has_fields<WithNonDefaultConstructibleField>());
  static_assert(has_fields<rfl::parsing::TaggedUnionWrapperWithFields<
                    Annotated, rfl::Literal<"tag">, "t", true>>());
  static_assert(has_fields<rfl::parsing::TaggedUnionWrapperWithFields<
                    Annotated, rfl::Literal<"tag">, "t", false>>());

  // has_flatten_fields
  static_assert(!has_flatten_fields<rfl::Tuple<>>());
  static_assert(!has_flatten_fields<std::tuple<>>());
  static_assert(!has_flatten_fields<rfl::Tuple<int*, std::string*>>());
  static_assert(!has_flatten_fields<rfl::Tuple<rfl::Field<"a", int>>>());
  static_assert(!has_flatten_fields<rfl::Tuple<FlattenedPlain*>>());
  static_assert(!has_flatten_fields<WideNamedTuple::Fields>());

  static_assert(has_flatten_fields<rfl::Tuple<rfl::Flatten<Plain>>>());
  static_assert(has_flatten_fields<rfl::Tuple<int*, rfl::Flatten<Plain>*>>());
  static_assert(
      has_flatten_fields<const rfl::Tuple<const rfl::Flatten<Plain>*>&>());
  static_assert(has_flatten_fields<std::tuple<int, rfl::Flatten<Plain>*&>>());

  // has_arrays
  static_assert(!has_arrays<rfl::Tuple<>>());
  static_assert(!has_arrays<std::tuple<>>());
  static_assert(!has_arrays<rfl::Tuple<int*, std::array<int, 3>*>>());
  static_assert(!has_arrays<rfl::Tuple<int[3]>>());
  static_assert(!has_arrays<WideNamedTuple::Fields>());

  static_assert(has_arrays<rfl::Tuple<rfl::internal::Array<int[3]>>>());
  static_assert(
      has_arrays<rfl::Tuple<int*, rfl::internal::Array<int[3]>*>>());
  static_assert(
      has_arrays<const rfl::Tuple<const rfl::internal::Array<int[3]>*>&>());
  static_assert(
      has_arrays<std::tuple<int, rfl::internal::Array<int[3]>*&>>());

  // is_empty
  static_assert(is_empty<rfl::NamedTuple<>>());
  static_assert(is_empty<const rfl::NamedTuple<>*>());
  static_assert(is_empty<const rfl::NamedTuple<>*&>());
  static_assert(!is_empty<rfl::NamedTuple<rfl::Field<"a", int>>>());
  static_assert(is_empty<rfl::Tuple<>>());
  static_assert(!is_empty<rfl::Tuple<int>>());
  static_assert(is_empty<std::tuple<>>());
  static_assert(!is_empty<std::tuple<int>>());
  static_assert(is_empty<Empty>());
  static_assert(is_empty<const Empty&>());
  static_assert(is_empty<const Empty*>());
  static_assert(is_empty<const Empty*&>());
  static_assert(!is_empty<Plain>());
  static_assert(!is_empty<WidePlain>());
  static_assert(!is_empty<FlattenedEmptyOnly>());
  static_assert(!is_empty<WithExtraFieldsOnly>());

  SUCCEED();
}

}  // namespace test_named_tuple_traits
