#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <rfl/DefaultIfMissing.hpp>
#include <rfl/Flatten.hpp>
#include <rfl/Literal.hpp>
#include <rfl/NoFieldNames.hpp>
#include <rfl/Skip.hpp>
#include <rfl/json.hpp>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "test_json_dom.hpp"

namespace test_direct_json_positional {

using rfl::NoFieldNames;

struct Item {
  std::string name;
  std::optional<std::string> note;
};

struct List {
  std::vector<Item> items;
  std::vector<std::tuple<double, double>> points;
};

struct GeoProperty {
  std::string name;
};

struct GeoGeometry {
  rfl::Literal<"Polygon"> type;
  std::vector<std::vector<std::tuple<double, double>>> coordinates;
};

struct GeoFeature {
  rfl::Literal<"Feature"> type;
  GeoProperty properties;
  GeoGeometry geometry;
};

struct GeoCollection {
  rfl::Literal<"FeatureCollection"> type;
  std::vector<GeoFeature> features;
};

struct FixedAgg {
  std::array<int, 3> triple;
  std::pair<std::string, bool> flag;
  std::tuple<int, std::optional<int>> opt_tail;
};

struct WithDefaults {
  int count = 7;
  std::optional<int> maybe = 99;
  std::string label = "default";
};

struct Person {
  std::string name = "unknown";
  std::vector<Person> children;
};

struct Empty {};

struct WithSkip {
  int x;
  rfl::Skip<int> skipped;
};

struct FlatInner {
  int a;
};

struct WithFlatten {
  rfl::Flatten<FlatInner> inner;
  int b;
};

struct Custom {
  int value;
  static inline int calls = 0;
};

struct Outer {
  std::vector<Custom> nested;
  int tail;
};

struct Reflected {
  int value;
  static inline int calls = 0;
};

struct OuterReflected {
  std::vector<Reflected> nested;
  int tail;
};

struct TrackedDtor {
  int value = 0;
  static inline int dtor_calls = 0;
  ~TrackedDtor() { ++dtor_calls; }
};

struct TrackedStrDtor {
  std::string name;
  static inline int dtor_calls = 0;
  ~TrackedStrDtor() { ++dtor_calls; }
};

}  // namespace test_direct_json_positional

namespace rfl::parsing {
template <>
struct Parser<json::Reader, json::Writer, test_direct_json_positional::Custom,
              Processors<NoFieldNames>> {
  using Custom = test_direct_json_positional::Custom;
  static Result<Custom> read(const json::Reader&,
                             const json::Reader::InputVarType&) {
    ++Custom::calls;
    return Custom{42};
  }
};
}  // namespace rfl::parsing

namespace rfl {
template <>
struct Reflector<test_direct_json_positional::Reflected> {
  struct ReflType {
    int v;
  };
  static test_direct_json_positional::Reflected to(const ReflType& _r) {
    ++test_direct_json_positional::Reflected::calls;
    return {_r.v + 1};
  }
  static ReflType from(const test_direct_json_positional::Reflected& _r) {
    return {_r.value - 1};
  }
};
}  // namespace rfl

namespace test_direct_json_positional {

// Fast-path eligibility regression guards (compile-time).
static_assert(rfl::json::internal::supports_positional_read<List>());
static_assert(rfl::json::internal::supports_positional_read<GeoCollection>());
static_assert(rfl::json::internal::supports_positional_read<FixedAgg>());
static_assert(rfl::json::internal::supports_positional_read<WithDefaults>());
static_assert(rfl::json::internal::supports_positional_read<Person>());
static_assert(rfl::json::internal::supports_positional_read<
              std::optional<Item>>());

// Unsupported / side-effectful graphs must fall back to DOM cleanly.
static_assert(!rfl::json::internal::supports_positional_read<Outer>());
static_assert(!rfl::json::internal::supports_positional_read<OuterReflected>());
static_assert(!rfl::json::internal::supports_positional_read<
              std::vector<TrackedDtor>>());
static_assert(!rfl::json::internal::supports_positional_read<
              std::vector<TrackedStrDtor>>());
static_assert(!rfl::json::internal::supports_positional_read<Empty>());
static_assert(!rfl::json::internal::supports_positional_read<WithSkip>());
static_assert(!rfl::json::internal::supports_positional_read<WithFlatten>());

TEST(json, positional_nested_arrays_and_fast_path_guard) {
  const std::string_view input =
      R"([ [ ["A",null], ["B","a\nb"] ], [ [1.25,-2], [0,3.5] ] ])";
  const auto list = rfl::json::read<List, NoFieldNames>(input);
  ASSERT_TRUE(list) << list.error().what();
  ASSERT_EQ(list->items.size(), 2u);
  EXPECT_EQ(list->items[0].name, "A");
  EXPECT_FALSE(list->items[0].note);
  EXPECT_EQ(list->items[1].note, "a\nb");
  ASSERT_EQ(list->points.size(), 2u);
  EXPECT_EQ(list->points[0], std::make_tuple(1.25, -2.0));
  EXPECT_EQ(list->points[1], std::make_tuple(0.0, 3.5));

  // Verify direct positional reader succeeds without DOM fallback.
  std::optional<List> direct_out;
  std::optional<rfl::internal::Error> fast_err;
  ASSERT_TRUE((rfl::json::internal::DirectJsonReader<rfl::Processors<>, true>::
                   template try_read_str<List>(input, direct_out, fast_err)));
  EXPECT_FALSE(fast_err.has_value());
  ASSERT_TRUE(direct_out.has_value());
  EXPECT_EQ(rfl::json::write(*direct_out), rfl::json::write(*list));
}

TEST(json, positional_geojson_literal_and_fixed_containers) {
  const std::string_view geo_in =
      R"(["FeatureCollection",[["Feature",["Canada"],["Polygon",[[[-65.613616999999977,43.420273000000009],[-65.625,43.421379000000059]]]]]]])";
  const auto geo = rfl::json::read<GeoCollection, NoFieldNames>(geo_in);
  ASSERT_TRUE(geo) << geo.error().what();
  ASSERT_EQ(geo->features.size(), 1u);
  EXPECT_EQ(geo->features[0].properties.name, "Canada");
  ASSERT_EQ(geo->features[0].geometry.coordinates.size(), 1u);
  ASSERT_EQ(geo->features[0].geometry.coordinates[0].size(), 2u);
  EXPECT_DOUBLE_EQ(std::get<0>(geo->features[0].geometry.coordinates[0][0]),
                   -65.613616999999977);

  const std::string_view fixed_in = R"([[1,2,3],["ok",true],[5,null]])";
  const auto fixed = rfl::json::read<FixedAgg, NoFieldNames>(fixed_in);
  ASSERT_TRUE(fixed) << fixed.error().what();
  EXPECT_EQ(fixed->triple, (std::array<int, 3>{1, 2, 3}));
  EXPECT_EQ(fixed->flag, (std::pair<std::string, bool>{"ok", true}));
  EXPECT_EQ(std::get<0>(fixed->opt_tail), 5);
  EXPECT_FALSE(std::get<1>(fixed->opt_tail).has_value());

  // Short tuple with optional tail falls back cleanly to DOM.
  const auto short_tup =
      rfl::json::read<FixedAgg, NoFieldNames>(R"([[1,2,3],["ok",false],[9]])");
  ASSERT_TRUE(short_tup) << short_tup.error().what();
  EXPECT_EQ(std::get<0>(short_tup->opt_tail), 9);
  EXPECT_FALSE(std::get<1>(short_tup->opt_tail).has_value());
}

TEST(json, positional_recursive_structs) {
  const std::string_view input = R"(["parent",[["child",[]]]])";
  const auto person = rfl::json::read<Person, NoFieldNames>(input);
  ASSERT_TRUE(person) << person.error().what();
  ASSERT_EQ(person->children.size(), 1u);
  EXPECT_EQ(person->children.front().name, "child");
  EXPECT_TRUE(person->children.front().children.empty());

  std::optional<Person> direct_out;
  std::optional<rfl::internal::Error> fast_err;
  ASSERT_TRUE((rfl::json::internal::DirectJsonReader<rfl::Processors<>, true>::
                   template try_read_str<Person>(input, direct_out, fast_err)));
  EXPECT_FALSE(fast_err.has_value());
  ASSERT_TRUE(direct_out.has_value());
  EXPECT_EQ(rfl::json::write(*direct_out), rfl::json::write(*person));
}

TEST(json, positional_defaults_nulls_flags_and_processor_packs) {
  // Explicit null must clear a non-empty default-initialized optional, matching
  // the DOM parser.
  const auto nulled =
      rfl::json::read<WithDefaults, NoFieldNames>(R"([1,null,"set"])");
  const auto nulled_ref =
      test_json_dom::read_via_dom<WithDefaults, NoFieldNames>(
          R"([1,null,"set"])");
  ASSERT_TRUE(nulled) << nulled.error().what();
  ASSERT_TRUE(nulled_ref);
  EXPECT_EQ(nulled->count, 1);
  EXPECT_FALSE(nulled->maybe.has_value());
  EXPECT_EQ(nulled->label, "set");
  EXPECT_EQ(nulled->maybe.has_value(), nulled_ref->maybe.has_value());

  // Short row with DefaultIfMissing uses DOM fallback cleanly.
  const auto with_def =
      rfl::json::read<WithDefaults, NoFieldNames, rfl::DefaultIfMissing>(
          R"([12])");
  ASSERT_TRUE(with_def) << with_def.error().what();
  EXPECT_EQ(with_def->count, 12);
  EXPECT_EQ(with_def->maybe, 99);
  EXPECT_EQ(with_def->label, "default");

  // Non-zero read flags use DOM fallback cleanly.
  const auto with_comments = rfl::json::read<Item, NoFieldNames>(
      R"(["A", /* comment */ "B"])", rfl::json::allow_comments);
  ASSERT_TRUE(with_comments) << with_comments.error().what();
  EXPECT_EQ(with_comments->name, "A");
  EXPECT_EQ(with_comments->note, "B");

  // Root optional struct with null and valid array.
  const auto opt_null =
      rfl::json::read<std::optional<Item>, NoFieldNames>("null");
  ASSERT_TRUE(opt_null);
  EXPECT_FALSE(opt_null->has_value());
  const auto opt_val =
      rfl::json::read<std::optional<Item>, NoFieldNames>(R"(["X",null])");
  ASSERT_TRUE(opt_val);
  ASSERT_TRUE(opt_val->has_value());
  EXPECT_EQ((*opt_val)->name, "X");
  EXPECT_FALSE((*opt_val)->note.has_value());
}

TEST(json, positional_omitted_optional_and_invalid_rows) {
  const auto short_row = rfl::json::read<Item, NoFieldNames>(R"(["A"])");
  ASSERT_TRUE(short_row);
  EXPECT_FALSE(short_row->note);

  for (const auto* input : {R"([[["ok",null],[]],[]])",
                            R"([[["ok",null,1]],[]])",
                            R"([[[false,3]],[]])", R"([[["A",]],[]])",
                            R"([[["A",null]],[[1,2])", R"([[],[]] true)",
                            R"({"items":[],"points":[]})"}) {
    SCOPED_TRACE(input);
    const auto result = rfl::json::read<List, NoFieldNames>(input);
    const auto reference =
        test_json_dom::read_via_dom<List, NoFieldNames>(input);
    ASSERT_FALSE(reference);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().what(), reference.error().what());
  }
}

TEST(json, positional_nested_custom_parser_reflector_and_dtor_run_once) {
  Custom::calls = 0;
  const auto result = rfl::json::read<Outer, NoFieldNames>("[[[1]],2]");
  ASSERT_TRUE(result);
  ASSERT_EQ(result->nested.size(), 1u);
  EXPECT_EQ(result->nested.front().value, 42);
  EXPECT_EQ(Custom::calls, 1);

  Custom::calls = 0;
  const auto invalid = rfl::json::read<Outer, NoFieldNames>("[[[1]],false]");
  EXPECT_FALSE(invalid);
  EXPECT_EQ(Custom::calls, 1);

  Reflected::calls = 0;
  const auto refl_ok =
      rfl::json::read<OuterReflected, NoFieldNames>("[[[10]],2]");
  ASSERT_TRUE(refl_ok);
  ASSERT_EQ(refl_ok->nested.size(), 1u);
  EXPECT_EQ(refl_ok->nested.front().value, 11);
  EXPECT_EQ(Reflected::calls, 1);

  Reflected::calls = 0;
  const auto refl_bad =
      rfl::json::read<OuterReflected, NoFieldNames>("[[[10]],false]");
  EXPECT_FALSE(refl_bad);
  EXPECT_EQ(Reflected::calls, 1);

  // User-defined destructors must not run extra times from a failed direct pass
  // followed by a DOM retry.
  TrackedDtor::dtor_calls = 0;
  {
    const auto r =
        rfl::json::read<std::vector<TrackedDtor>, NoFieldNames>("[[1],[2],3]");
    EXPECT_FALSE(r);
  }
  const int direct_dtors = TrackedDtor::dtor_calls;
  TrackedDtor::dtor_calls = 0;
  {
    const auto r =
        test_json_dom::read_via_dom<std::vector<TrackedDtor>, NoFieldNames>(
            "[[1],[2],3]");
    EXPECT_FALSE(r);
  }
  EXPECT_EQ(direct_dtors, TrackedDtor::dtor_calls);

  TrackedStrDtor::dtor_calls = 0;
  {
    const auto r = rfl::json::read<std::vector<TrackedStrDtor>, NoFieldNames>(
        R"([["a"],["b"],3])");
    EXPECT_FALSE(r);
  }
  const int direct_str_dtors = TrackedStrDtor::dtor_calls;
  TrackedStrDtor::dtor_calls = 0;
  {
    const auto r =
        test_json_dom::read_via_dom<std::vector<TrackedStrDtor>, NoFieldNames>(
            R"([["a"],["b"],3])");
    EXPECT_FALSE(r);
  }
  EXPECT_EQ(direct_str_dtors, TrackedStrDtor::dtor_calls);
}

}  // namespace test_direct_json_positional
