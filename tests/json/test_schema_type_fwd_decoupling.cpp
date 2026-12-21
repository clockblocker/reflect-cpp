#include <gtest/gtest.h>

#include <array>
#include <bitset>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

// Phase 1: Include runtime JSON read/write/Raw/CustomParser headers WITHOUT
// <rfl/json/to_schema.hpp> or <rfl/parsing/schema/Type.hpp>.
#include <rfl/DefaultVal.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Present.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/Variant.hpp>
#include <rfl/json/Raw.hpp>
#include <rfl/json/read.hpp>
#include <rfl/json/write.hpp>
#include <rfl/parsing/CustomParser.hpp>

namespace test_schema_type_fwd_decoupling {

template <class T, class Tag, std::size_t = sizeof(T)>
constexpr bool is_complete_at(int) noexcept {
  return true;
}

template <class T, class Tag>
constexpr bool is_complete_at(long) noexcept {
  return false;
}

struct BeforeSchemaInclude {};

// Core invariant: runtime JSON write/read/Raw/CustomParser headers must keep
// rfl::parsing::schema::Type incomplete (forward-declared only).
static_assert(
    !is_complete_at<rfl::parsing::schema::Type, BeforeSchemaInclude>(0),
    "json/write.hpp, json/read.hpp, json/Raw.hpp, and CustomParser.hpp must "
    "not include rfl/parsing/schema/Type.hpp");

enum class Color { red, green, blue };

struct TagA {
  int a = 1;
};

struct TagB {
  std::string b = "hi";
};

class CustomPoint {
 public:
  CustomPoint(int _x = 0, int _y = 0) noexcept : x_(_x), y_(_y) {}
  int x() const noexcept { return x_; }
  int y() const noexcept { return y_; }

 private:
  int x_;
  int y_;
};

struct CustomPointImpl {
  int px = 0;
  int py = 0;

  static CustomPointImpl from_class(const CustomPoint& _p) noexcept {
    return {.px = _p.x(), .py = _p.y()};
  }

  CustomPoint to_class() const noexcept { return CustomPoint(px, py); }
};

struct RuntimePayload {
  Color color = Color::green;
  std::bitset<4> bits{0b1010};
  rfl::DefaultVal<int> count = 7;
  rfl::Omittable<std::string> note = rfl::omitted;
  rfl::Present<std::optional<int>> required_opt = std::nullopt;
  rfl::Variant<int, std::string> var = 42;
  rfl::TaggedUnion<"kind", TagA, TagB> tu = TagA{.a = 9};
  std::map<std::string, int> dict = {{"k", 1}};
  std::array<int, 2> fixed = {3, 4};
  std::tuple<int, std::string> tup = {5, "five"};
  rfl::json::Raw raw;
  CustomPoint pt{10, 20};
};

}  // namespace test_schema_type_fwd_decoupling

namespace rfl::parsing {

template <class ReaderType, class WriterType, class ProcessorsType>
struct Parser<ReaderType, WriterType,
              test_schema_type_fwd_decoupling::CustomPoint, ProcessorsType>
    : public CustomParser<ReaderType, WriterType, ProcessorsType,
                          test_schema_type_fwd_decoupling::CustomPoint,
                          test_schema_type_fwd_decoupling::CustomPointImpl> {};

}  // namespace rfl::parsing

namespace test_schema_type_fwd_decoupling {

// Exercise full JSON write + read while schema::Type is STILL incomplete!
std::string roundtrip_without_schema_header(const RuntimePayload& _p) {
  const std::string s = rfl::json::write(_p);
  const auto back = rfl::json::read<RuntimePayload>(s);
  EXPECT_TRUE(back.has_value());
  return s;
}

}  // namespace test_schema_type_fwd_decoupling

// Phase 2: Now include Validator.hpp (after json/write.hpp!) and to_schema.hpp.
#include <rfl/Validator.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/json/to_schema.hpp>

namespace test_schema_type_fwd_decoupling {

struct AfterSchemaInclude {};

static_assert(
    is_complete_at<rfl::parsing::schema::Type, AfterSchemaInclude>(0),
    "json/to_schema.hpp must make rfl::parsing::schema::Type complete");

using PositiveInt = rfl::Validator<int, rfl::Minimum<1>>;
static_assert(rfl::internal::is_validator_v<PositiveInt>);
static_assert(!rfl::internal::is_validator_v<int>);

// User-defined legacy non-template Parser specialization with the classic
// `static schema::Type to_schema(std::map<std::string, schema::Type>*)`
// signature must continue to compose seamlessly with rfl::json::to_schema.
struct LegacyCustomLeaf {
  int v = 0;
};

}  // namespace test_schema_type_fwd_decoupling

namespace rfl::parsing {

template <class R, class W, class ProcessorsType>
struct Parser<R, W, test_schema_type_fwd_decoupling::LegacyCustomLeaf,
              ProcessorsType> {
  static Result<test_schema_type_fwd_decoupling::LegacyCustomLeaf> read(
      const R& _r, const typename R::InputVarType& _var) noexcept {
    return Parser<R, W, int, ProcessorsType>::read(_r, _var).transform(
        [](int _x) {
          return test_schema_type_fwd_decoupling::LegacyCustomLeaf{.v = _x};
        });
  }

  template <class P>
  static void write(
      const W& _w,
      const test_schema_type_fwd_decoupling::LegacyCustomLeaf& _leaf,
      const P& _parent) {
    Parser<R, W, int, ProcessorsType>::write(_w, _leaf.v, _parent);
  }

  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::Integer{}};
  }
};

}  // namespace rfl::parsing

namespace test_schema_type_fwd_decoupling {

struct SchemaHost {
  RuntimePayload payload;
  PositiveInt positive = 5;
  LegacyCustomLeaf legacy{.v = 3};
  rfl::NamedTuple<rfl::Field<"nx", int>, rfl::Field<"ny", std::string>> nt{
      rfl::make_field<"nx">(1), rfl::make_field<"ny">(std::string{"ok"})};
  rfl::Readonly<TagA> ro{rfl::make_field<"a">(11)};
};

TEST(json, schema_type_fwd_runtime_roundtrip_and_to_schema) {
  RuntimePayload p;
  p.raw = rfl::json::Raw::from_string(R"({"x":1})").value();
  const std::string out = roundtrip_without_schema_header(p);
  EXPECT_NE(out.find(R"("color":"green")"), std::string::npos);
  EXPECT_NE(out.find(R"("bits":"1010")"), std::string::npos);
  EXPECT_NE(out.find(R"("px":10,"py":20)"), std::string::npos);

  const std::string schema_str = rfl::json::to_schema<SchemaHost>();
  EXPECT_NE(schema_str.find(R"("positive")"), std::string::npos);
  EXPECT_NE(schema_str.find(R"("minimum":1)"), std::string::npos);
  EXPECT_NE(schema_str.find(R"("legacy")"), std::string::npos);
  EXPECT_NE(schema_str.find(R"("bits")"), std::string::npos);
  EXPECT_NE(schema_str.find(R"("px")"), std::string::npos);
  EXPECT_NE(schema_str.find(R"("nx")"), std::string::npos);

  // Verify direct Parser::to_schema calls with nullptr default template arg
  // and exact function-pointer compatibility.
  using IntParser =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, int,
                           rfl::Processors<>>;
  const auto basic_schema = IntParser::to_schema(nullptr);
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Int32>(
      basic_schema.variant_));
  rfl::parsing::schema::Type (*fn_ptr)(
      std::map<std::string, rfl::parsing::schema::Type>*) =
      &IntParser::to_schema<>;
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Int32>(
      fn_ptr(nullptr).variant_));

  // Verify NamedTupleParser 1-arg and multi-arg to_schema overloads are both
  // unambiguous and usable.
  using NT = rfl::NamedTuple<rfl::Field<"nx", int>>;
  using NTParser =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, NT,
                           rfl::Processors<>>;
  std::map<std::string, rfl::parsing::schema::Type> defs;
  const auto nt_s1 = NTParser::to_schema(&defs);
  const auto nt_s2 = NTParser::to_schema(&defs, static_cast<void*>(nullptr));
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
      nt_s1.variant_));
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
      nt_s2.variant_));
}

}  // namespace test_schema_type_fwd_decoupling
