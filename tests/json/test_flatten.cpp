#include <cassert>
#include <rfl.hpp>
#include <rfl/Metadata.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/json.hpp>
#include <string>
#include <type_traits>

#include "write_and_read.hpp"

namespace test_flatten {

struct Person {
  rfl::Field<"firstName", std::string> first_name;
  rfl::Field<"lastName", rfl::Box<std::string>> last_name;
  rfl::Field<"age", int> age;
};

struct Employee {
  rfl::Flatten<Person> person;
  rfl::Field<"employer", rfl::Box<std::string>> employer;
  rfl::Field<"salary", float> salary;
};

struct PlainBase {
  int id;
  std::string name;
};

struct PlainFlattened {
  rfl::Flatten<PlainBase> base;
  bool active;
};

struct PlainNestedFlattened {
  rfl::Flatten<PlainFlattened> inner;
  double score;
};

struct MetaWireSub {
  int count;
  int secret;
};

struct FlattenMetaOuter {
  rfl::Flatten<MetaWireSub> sub;
  std::string label;
};

struct FlattenMetaNestedOuter {
  rfl::Flatten<FlattenMetaOuter> outer;
  bool flag;
};

struct FlattenWithOuterMeta {
  rfl::Flatten<PlainBase> base;
  int extra;
};

struct EmptySub {};

struct FlattenEmptyOuter {
  rfl::Flatten<EmptySub> empty;
  int x;
};

struct FlattenReadonlyOuter {
  rfl::Flatten<rfl::Readonly<PlainBase>> base;
  int extra;
};

struct FlattenNamedTupleOuter {
  rfl::Flatten<rfl::NamedTuple<rfl::Field<"k", int>>> nt;
  std::string tag;
};

}  // namespace test_flatten

template <>
struct rfl::Metadata<test_flatten::MetaWireSub> {
  static constexpr rfl::FieldMeta fields[] = {
      {.name = "count", .rename = "wire_count"},
      {.name = "secret", .skip_write = true},
  };
};

template <>
struct rfl::Metadata<test_flatten::FlattenWithOuterMeta> {
  static constexpr rfl::FieldMeta fields[] = {
      {.name = "id", .rename = "wire_id"},
      {.name = "extra", .skip_write = true},
  };
};

namespace test_flatten {

static_assert(
    rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<PlainFlattened>>::ok);
static_assert(
    std::is_same_v<rfl::internal::processed_t<PlainFlattened, rfl::Processors<>>,
                   rfl::NamedTuple<rfl::Field<"id", int>,
                                   rfl::Field<"name", std::string>,
                                   rfl::Field<"active", bool>>>);

static_assert(
    rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<PlainNestedFlattened>>::ok);
static_assert(
    std::is_same_v<
        rfl::internal::processed_t<PlainNestedFlattened, rfl::Processors<>>,
        rfl::NamedTuple<rfl::Field<"id", int>, rfl::Field<"name", std::string>,
                        rfl::Field<"active", bool>,
                        rfl::Field<"score", double>>>);

// Substructs with Metadata wire traits, empty substructs, Readonly, and
// NamedTuple must opt out of direct Flatten expansion and fall back cleanly.
static_assert(
    !rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlattenMetaOuter>>::ok);
static_assert(
    !rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlattenMetaNestedOuter>>::ok);
static_assert(
    std::is_same_v<
        rfl::internal::processed_t<FlattenMetaOuter, rfl::Processors<>>,
        typename rfl::internal::remove_ptrs_nt<
            rfl::internal::ptr_named_tuple_t<FlattenMetaOuter>>::NamedTupleType>);
static_assert(
    !rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlattenEmptyOuter>>::ok);
static_assert(
    !rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlattenReadonlyOuter>>::ok);
static_assert(
    !rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlattenNamedTupleOuter>>::ok);

TEST(json, test_flatten) {
  const auto employee = Employee{
      .person = Person{.first_name = "Homer",
                       .last_name = rfl::make_box<std::string>("Simpson"),
                       .age = 45},
      .employer = rfl::make_box<std::string>("Mr. Burns"),
      .salary = 60000.0};

  write_and_read(
      employee,
      R"({"firstName":"Homer","lastName":"Simpson","age":45,"employer":"Mr. Burns","salary":60000.0})");
}

TEST(json, test_direct_processed_t_flatten_and_metadata_fallback) {
  const PlainFlattened pf{.base = PlainBase{.id = 7, .name = "ok"},
                          .active = true};
  write_and_read(pf, R"({"id":7,"name":"ok","active":true})");

  const PlainNestedFlattened pnf{.inner = pf, .score = 1.5};
  write_and_read(pnf, R"({"id":7,"name":"ok","active":true,"score":1.5})");

  const auto pnf_schema = rfl::json::to_schema<PlainNestedFlattened>();
  EXPECT_NE(pnf_schema.find(R"("id")"), std::string::npos) << pnf_schema;
  EXPECT_NE(pnf_schema.find(R"("score")"), std::string::npos) << pnf_schema;

  // Substruct with Metadata wire traits opts out of direct Flatten expansion
  // and falls back cleanly without breaking serialization.
  const FlattenMetaOuter mo{
      .sub = MetaWireSub{.count = 9, .secret = 12},
      .label = "demo",
  };
  write_and_read(mo, R"({"count":9,"secret":12,"label":"demo"})");

  const FlattenMetaNestedOuter mno{.outer = mo, .flag = true};
  write_and_read(mno, R"({"count":9,"secret":12,"label":"demo","flag":true})");

  // Outer struct with Metadata wire traits on a flattened field falls back to
  // Processors::process and honors rename + skip_write.
  const FlattenWithOuterMeta om{
      .base = PlainBase{.id = 7, .name = "ok"},
      .extra = 99,
  };
  EXPECT_EQ(rfl::json::write(om), R"({"wire_id":7,"name":"ok"})");
  const auto om_parsed = rfl::json::read<FlattenWithOuterMeta>(
      R"({"wire_id":7,"name":"ok","extra":12})");
  ASSERT_TRUE(om_parsed.has_value()) << om_parsed.error().what();
  EXPECT_EQ(om_parsed->base.value_.id, 7);
  EXPECT_EQ(om_parsed->base.value_.name, "ok");
  EXPECT_EQ(om_parsed->extra, 12);

  const auto om_schema = rfl::json::to_schema<FlattenWithOuterMeta>();
  EXPECT_NE(om_schema.find(R"("wire_id")"), std::string::npos) << om_schema;
  EXPECT_EQ(om_schema.find(R"("id")"), std::string::npos) << om_schema;

  // Empty substruct fallback emits the expected processed_t schema cleanly.
  const auto eo_schema = rfl::json::to_schema<FlattenEmptyOuter>();
  EXPECT_NE(eo_schema.find(R"("x")"), std::string::npos) << eo_schema;
}

struct MoveTrackedValue {
  inline static int move_ctor_count = 0;

  using ReflectionType = std::string;

  std::string value;

  explicit MoveTrackedValue(std::string _s) : value(std::move(_s)) {}
  MoveTrackedValue(const MoveTrackedValue& _other) : value(_other.value) {}
  MoveTrackedValue(MoveTrackedValue&& _other) noexcept
      : value(std::move(_other.value)) {
    ++move_ctor_count;
  }
  MoveTrackedValue& operator=(const MoveTrackedValue&) = default;
  MoveTrackedValue& operator=(MoveTrackedValue&&) noexcept = default;

  const std::string& reflection() const { return value; }
};

struct FlatTrackedReq {
  std::optional<MoveTrackedValue> name;
  rfl::Validator<int, rfl::Minimum<0>> id;
  int mode;
};

struct TrackedSelector {
  std::optional<MoveTrackedValue> name;
  rfl::Validator<int, rfl::Minimum<0>> id;
};

struct FlattenedTrackedReq {
  rfl::Flatten<TrackedSelector> selector;
  int mode;
};

struct NestedTrackedSelector {
  rfl::Flatten<TrackedSelector> inner;
};

struct NestedFlattenedTrackedReq {
  rfl::Flatten<NestedTrackedSelector> outer;
  int mode;
};

struct SingleFlattenWrapper {
  rfl::Flatten<TrackedSelector> only;
};

TEST(json, test_flatten_zero_extra_moves_and_triviality) {
  static_assert(std::is_trivially_copyable_v<rfl::Flatten<int>>);
  static_assert(rfl::num_fields<rfl::Flatten<TrackedSelector>> == 1);

  const std::string input = R"({"name":"scene-a","id":7,"mode":2})";

  MoveTrackedValue::move_ctor_count = 0;
  const auto flat = rfl::json::read<FlatTrackedReq>(input);
  ASSERT_TRUE(flat.has_value()) << flat.error().what();
  const int flat_moves = MoveTrackedValue::move_ctor_count;
  EXPECT_EQ(flat->name->value, "scene-a");
  EXPECT_EQ(flat->id.value(), 7);
  EXPECT_EQ(flat->mode, 2);

  MoveTrackedValue::move_ctor_count = 0;
  const auto flattened = rfl::json::read<FlattenedTrackedReq>(input);
  ASSERT_TRUE(flattened.has_value()) << flattened.error().what();
  const int flattened_moves = MoveTrackedValue::move_ctor_count;
  EXPECT_EQ(flattened->selector->name->value, "scene-a");
  EXPECT_EQ(flattened->selector->id.value(), 7);
  EXPECT_EQ(flattened->mode, 2);

  MoveTrackedValue::move_ctor_count = 0;
  const auto nested = rfl::json::read<NestedFlattenedTrackedReq>(input);
  ASSERT_TRUE(nested.has_value()) << nested.error().what();
  const int nested_moves = MoveTrackedValue::move_ctor_count;
  EXPECT_EQ(nested->outer->inner->name->value, "scene-a");
  EXPECT_EQ(nested->outer->inner->id.value(), 7);
  EXPECT_EQ(nested->mode, 2);

  // Flattened and nested-flattened reconstruction must incur zero extra moves
  // compared to an identical flat struct.
  EXPECT_EQ(flattened_moves, flat_moves);
  EXPECT_EQ(nested_moves, flat_moves);

  // Single-field aggregate wrapping rfl::Flatten must reconstruct cleanly too.
  const auto single =
      rfl::json::read<SingleFlattenWrapper>(R"({"name":"solo","id":3})");
  ASSERT_TRUE(single.has_value()) << single.error().what();
  EXPECT_EQ(single->only->name->value, "solo");
  EXPECT_EQ(single->only->id.value(), 3);
}

}  // namespace test_flatten
