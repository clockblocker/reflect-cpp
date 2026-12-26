#include <gtest/gtest.h>

#include <cstddef>
#include <rfl/NamedTuple.hpp>
#include <rfl/Tuple.hpp>
#include <rfl/internal/exceptions.hpp>
#include <rfl/parsing/schema/Type.hpp>
#include <rfl/parsing/schemaful/tuple_to_named_tuple.hpp>
#include <rfl/parsing/schemaful/tuple_to_named_tuple_t.hpp>
#include <rfl/parsing/schemaful/tuple_to_object.hpp>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

namespace test_r3_161_schemaful_tuple_cap {

namespace schemaful = rfl::parsing::schemaful;
using SchemaType = rfl::parsing::schema::Type;

static_assert(schemaful::to_field_name<0>().string_view() == "f000");
static_assert(schemaful::to_field_name<7>().string_view() == "f007");
static_assert(schemaful::to_field_name<42>().string_view() == "f042");
static_assert(schemaful::to_field_name<999>().string_view() == "f999");

using EmptyRflNT = schemaful::tuple_to_named_tuple_t<rfl::Tuple<>>;
using EmptyStdNT = schemaful::tuple_to_named_tuple_t<std::tuple<>>;
static_assert(std::is_same_v<EmptyRflNT, rfl::NamedTuple<>>);
static_assert(std::is_same_v<EmptyStdNT, rfl::NamedTuple<>>);

using SampleRflNT =
    schemaful::tuple_to_named_tuple_t<rfl::Tuple<int, std::string, bool>>;
using SampleStdNT =
    schemaful::tuple_to_named_tuple_t<std::tuple<int, std::string, bool>>;
using ExpectedSampleNT =
    rfl::NamedTuple<rfl::Field<"f000", int>, rfl::Field<"f001", std::string>,
                    rfl::Field<"f002", bool>>;
static_assert(std::is_same_v<SampleRflNT, ExpectedSampleNT>);
static_assert(std::is_same_v<SampleStdNT, ExpectedSampleNT>);

TEST(r3_161_schemaful_tuple_cap, named_tuple_read_write_contract) {
  const auto rfl_tup = rfl::Tuple<int, std::string, bool>(42, "hi", true);
  const auto rfl_nt = schemaful::tuple_to_named_tuple(rfl_tup);
  EXPECT_EQ(*rfl::get<"f000">(rfl_nt), 42);
  EXPECT_EQ(*rfl::get<"f001">(rfl_nt), "hi");
  EXPECT_TRUE(*rfl::get<"f002">(rfl_nt));

  const auto std_tup = std::make_tuple(7, std::string("ok"), false);
  const auto std_nt = schemaful::tuple_to_named_tuple(std_tup);
  EXPECT_EQ(*rfl::get<"f000">(std_nt), 7);
  EXPECT_EQ(*rfl::get<"f001">(std_nt), "ok");
  EXPECT_FALSE(*rfl::get<"f002">(std_nt));
}

TEST(r3_161_schemaful_tuple_cap, tuple_to_object_empty_and_small) {
  SchemaType::Tuple empty_tup{};
  const auto empty_obj = schemaful::tuple_to_object(empty_tup);
  EXPECT_TRUE(empty_obj.types_.empty());

  SchemaType::Tuple small_tup{};
  small_tup.types_.emplace_back(SchemaType::Int32{});
  small_tup.types_.emplace_back(SchemaType::String{});
  small_tup.types_.emplace_back(SchemaType::Boolean{});
  const auto small_obj = schemaful::tuple_to_object(small_tup);
  ASSERT_EQ(small_obj.types_.size(), 3U);

  auto it = small_obj.types_.begin();
  EXPECT_EQ(it->first, "f000");
  EXPECT_TRUE(rfl::holds_alternative<SchemaType::Int32>(it->second.variant_));
  ++it;
  EXPECT_EQ(it->first, "f001");
  EXPECT_TRUE(rfl::holds_alternative<SchemaType::String>(it->second.variant_));
  ++it;
  EXPECT_EQ(it->first, "f002");
  EXPECT_TRUE(rfl::holds_alternative<SchemaType::Boolean>(it->second.variant_));
}

TEST(r3_161_schemaful_tuple_cap, tuple_to_object_1000_valid_boundary) {
  SchemaType::Tuple tup{};
  tup.types_.reserve(1000U);
  for (std::size_t i = 0; i < 1000U; ++i) {
    if (i == 0U) {
      tup.types_.emplace_back(SchemaType::Boolean{});
    } else if (i == 42U) {
      tup.types_.emplace_back(SchemaType::String{});
    } else if (i == 500U) {
      tup.types_.emplace_back(SchemaType::Double{});
    } else if (i == 999U) {
      tup.types_.emplace_back(SchemaType::Int64{});
    } else {
      tup.types_.emplace_back(SchemaType::Int32{});
    }
  }

  const auto obj = schemaful::tuple_to_object(tup);
  ASSERT_EQ(obj.types_.size(), 1000U);

  std::size_t idx = 0U;
  for (const auto& [name, type] : obj.types_) {
    const std::string expected = {
        'f', static_cast<char>('0' + ((idx / 100U) % 10U)),
        static_cast<char>('0' + ((idx / 10U) % 10U)),
        static_cast<char>('0' + (idx % 10U))};
    ASSERT_EQ(name, expected);
    if (idx == 0U) {
      EXPECT_TRUE(rfl::holds_alternative<SchemaType::Boolean>(type.variant_));
    } else if (idx == 42U) {
      EXPECT_TRUE(rfl::holds_alternative<SchemaType::String>(type.variant_));
    } else if (idx == 500U) {
      EXPECT_TRUE(rfl::holds_alternative<SchemaType::Double>(type.variant_));
    } else if (idx == 999U) {
      EXPECT_TRUE(rfl::holds_alternative<SchemaType::Int64>(type.variant_));
    } else {
      EXPECT_TRUE(rfl::holds_alternative<SchemaType::Int32>(type.variant_));
    }
    ++idx;
  }
  EXPECT_EQ(idx, 1000U);
}

#if RFL_HAS_EXCEPTIONS
TEST(r3_161_schemaful_tuple_cap, tuple_to_object_1001_rejected) {
  SchemaType::Tuple tup{};
  tup.types_.reserve(1001U);
  for (std::size_t i = 0; i < 1001U; ++i) {
    tup.types_.emplace_back(SchemaType::Int32{});
  }
  EXPECT_THROW(
      { (void)schemaful::tuple_to_object(tup); }, std::runtime_error);
}
#endif

}  // namespace test_r3_161_schemaful_tuple_cap
