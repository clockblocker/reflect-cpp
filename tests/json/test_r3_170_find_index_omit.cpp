#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/Omit.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/as.hpp>
#include <rfl/internal/find_index.hpp>
#include <string>
#include <type_traits>

namespace test_r3_170_find_index_omit {

using EmptyFields = rfl::Tuple<>;
static_assert(rfl::internal::find_index_or_minus_one<"x", EmptyFields>() == -1);

using RawDupFields =
    rfl::Tuple<rfl::Field<"dup", int>, rfl::Field<"mid", double>,
               rfl::Field<"dup", std::string>>;
// Must preserve first-match semantics of the prior left-fold operator|.
static_assert(rfl::internal::find_index<"dup", RawDupFields>() == 0);
static_assert(rfl::internal::find_index<"mid", RawDupFields>() == 1);
static_assert(rfl::internal::find_index_or_minus_one<"dup", RawDupFields>() ==
              0);
static_assert(rfl::internal::find_index_or_minus_one<"missing", RawDupFields>() ==
              -1);

struct WideDto64 {
  int f00, f01, f02, f03, f04, f05, f06, f07;
  int f08, f09, f10, f11, f12, f13, f14, f15;
  int f16, f17, f18, f19, f20, f21, f22, f23;
  int f24, f25, f26, f27, f28, f29, f30, f31;
  int f32, f33, f34, f35, f36, f37, f38, f39;
  int f40, f41, f42, f43, f44, f45, f46, f47;
  int f48, f49, f50, f51, f52, f53, f54, f55;
  int f56, f57, f58, f59, f60, f61, f62, f63;
};

struct SmallDto {
  int a;
  std::string b;
  bool c;
};

struct ReorderedSmallDto {
  bool c;
  int a;
};

using OmitNone = rfl::Omit<SmallDto>;
static_assert(OmitNone::size() == 3U);

using OmitAll = rfl::Omit<SmallDto, "a", "b", "c">;
static_assert(std::is_same_v<OmitAll, rfl::NamedTuple<>>);

using OmitMiddle = rfl::Omit<SmallDto, "b">;
static_assert(
    std::is_same_v<OmitMiddle,
                   rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"c", bool>>>);

using WideOmitted = rfl::Omit<WideDto64, "f00", "f31", "f63">;
static_assert(WideOmitted::size() == 61U);

using WidePicked = rfl::Pick<WideDto64, "f63", "f31", "f00">;
static_assert(WidePicked::size() == 3U);

TEST(r3_170_find_index_omit, omit_pick_readonly_and_as_on_wide_dto) {
  WideDto64 w{};
  w.f00 = 100;
  w.f01 = 101;
  w.f30 = 130;
  w.f31 = 131;
  w.f32 = 132;
  w.f62 = 162;
  w.f63 = 163;

  const auto omitted = rfl::omit<"f00", "f31", "f63">(w);
  EXPECT_EQ(omitted.size(), 61U);
  EXPECT_EQ(rfl::get<"f01">(omitted), 101);
  EXPECT_EQ(rfl::get<"f30">(omitted), 130);
  EXPECT_EQ(rfl::get<"f32">(omitted), 132);
  EXPECT_EQ(rfl::get<"f62">(omitted), 162);

  const auto ov = rfl::omit_view<"f00", "f31", "f63">(w);
  EXPECT_EQ(ov.size(), 61U);
  EXPECT_EQ(*rfl::get<"f01">(ov), 101);
  EXPECT_EQ(*rfl::get<"f62">(ov), 162);

  const auto picked = rfl::pick<"f63", "f31", "f00">(w);
  EXPECT_EQ(rfl::get<0>(picked), 163);
  EXPECT_EQ(rfl::get<1>(picked), 131);
  EXPECT_EQ(rfl::get<2>(picked), 100);

  const auto ro = rfl::readonly(w);
  EXPECT_EQ(rfl::get<"f00">(ro), 100);
  EXPECT_EQ(rfl::get<"f63">(ro), 163);

  const SmallDto small{7, "hello", true};
  const auto omitted_none = rfl::omit<>(small);
  EXPECT_EQ(rfl::get<"a">(omitted_none), 7);
  EXPECT_EQ(rfl::get<"b">(omitted_none), "hello");
  EXPECT_TRUE(rfl::get<"c">(omitted_none));

  const auto omitted_all = rfl::omit<"a", "b", "c">(small);
  EXPECT_EQ(omitted_all.size(), 0U);

  const auto proj = rfl::as<ReorderedSmallDto>(small);
  EXPECT_EQ(proj.a, 7);
  EXPECT_TRUE(proj.c);
}

}  // namespace test_r3_170_find_index_omit
