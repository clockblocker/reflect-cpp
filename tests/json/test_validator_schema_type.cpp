#include <rfl/Ref.hpp>
#include <rfl/Result.hpp>
#include <rfl/Validator.hpp>

// Prove that defining a header-light validator with a dependent SchemaType
// parameter does NOT require <rfl/parsing/schema/Type.hpp> to be included in
// DTO headers.
namespace rfl::parsing::schema {
struct Type;
}  // namespace rfl::parsing::schema

template <class T>
concept IsCompleteSchemaType = requires { sizeof(T); };

static_assert(!IsCompleteSchemaType<rfl::parsing::schema::Type>,
              "schema::Type must remain incomplete before schema headers.");

namespace test_validator_schema_type {

// Header-light validator: no <rfl/parsing/schema/Type.hpp> needed at definition
// site, works with any T via dependent SchemaType parameter.
struct HeaderLightObjectStringConstraint {
  static rfl::Result<std::string> validate(std::string _s) noexcept {
    if (_s.size() < 2 || _s.front() != '{' || _s.back() != '}') {
      return rfl::error("Expected JSON object text.");
    }
    return _s;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }

  template <class T, class SchemaType = rfl::parsing::schema::Type>
  static SchemaType to_schema_type() {
    return SchemaType{typename SchemaType::StringMap{
        rfl::Ref<SchemaType>::make(SchemaType{typename SchemaType::Any{}})}};
  }
};

// Even lighter: no default template argument or forward declaration needed.
struct UncoupledNoDefaultConstraint {
  static rfl::Result<std::string> validate(std::string _s) noexcept {
    return _s;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }

  template <class T, class SchemaType>
  static SchemaType to_schema_type() {
    return SchemaType{typename SchemaType::String{}};
  }
};

}  // namespace test_validator_schema_type

#include <cstdint>
#include <gtest/gtest.h>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/json/Raw.hpp>
#include <string>

namespace test_validator_schema_type {

namespace {

struct NoOpConstraint {
  template <class T>
  static rfl::Result<T> validate(T _v) noexcept {
    return _v;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }
};

struct NestedNoOpConstraint {
  template <class T>
  static rfl::Result<T> validate(T _v) noexcept {
    return _v;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    using V = rfl::parsing::schema::ValidationType;
    return V{V::AllOf{.types_ = {V{V::AllOf{}}}}};
  }
};

struct NoOpSizeConstraint {
  template <class T>
  static rfl::Result<T> validate(T _v) noexcept {
    return _v;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    using V = rfl::parsing::schema::ValidationType;
    return V{V::Size{.size_limit_ = rfl::Ref<V>::make(V{V::AllOf{}})}};
  }
};

struct NonNullJsonConstraint {
  static rfl::Result<rfl::json::Raw> validate(rfl::json::Raw _raw) noexcept {
    if (_raw.str() == "null") {
      return rfl::error("Field must not be null.");
    }
    return _raw;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }

  template <class T, class SchemaType = rfl::parsing::schema::Type>
  static SchemaType to_schema_type() {
    auto any =
        rfl::Ref<SchemaType>::make(SchemaType{typename SchemaType::Any{}});
    return SchemaType{typename SchemaType::AnyOf{
        {SchemaType{typename SchemaType::Boolean{}},
         SchemaType{typename SchemaType::Double{}},
         SchemaType{typename SchemaType::String{}},
         SchemaType{typename SchemaType::TypedArray{any}},
         SchemaType{typename SchemaType::StringMap{any}}}}};
  }
};

struct JsonObjectConstraint {
  static rfl::Result<rfl::json::Raw> validate(rfl::json::Raw _raw) noexcept {
    const auto& s = _raw.str();
    if (s.size() < 2 || s.front() != '{' || s.back() != '}') {
      return rfl::error("Expected JSON object.");
    }
    return _raw;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }

  template <class T, class SchemaType = rfl::parsing::schema::Type>
  static SchemaType to_schema_type() {
    return SchemaType{typename SchemaType::StringMap{
        rfl::Ref<SchemaType>::make(SchemaType{typename SchemaType::Any{}})}};
  }
};

// Recommended style: to_schema_type supplies the base StringMap{Any} type and
// to_schema supplies Size{Minimum{1}} without duplication.
struct NonEmptyJsonObjectConstraint {
  static rfl::Result<rfl::json::Raw> validate(rfl::json::Raw _raw) noexcept {
    const auto& s = _raw.str();
    if (s.size() < 2 || s.front() != '{' || s.back() != '}' || s == "{}") {
      return rfl::error("Expected non-empty JSON object.");
    }
    return _raw;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    using V = rfl::parsing::schema::ValidationType;
    return V{V::Size{.size_limit_ = rfl::Ref<V>::make(
                         V{V::Minimum{.value_ = V::BoundValue(1)}})}};
  }

  template <class T, class SchemaType = rfl::parsing::schema::Type>
  static SchemaType to_schema_type() {
    return JsonObjectConstraint::template to_schema_type<T, SchemaType>();
  }
};

// Also verify idempotency if to_schema_type already returns Type::Validated.
struct PreValidatedNonEmptyJsonObjectConstraint {
  static rfl::Result<rfl::json::Raw> validate(rfl::json::Raw _raw) noexcept {
    return NonEmptyJsonObjectConstraint::validate(std::move(_raw));
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return NonEmptyJsonObjectConstraint::template to_schema<T>();
  }

  template <class T, class SchemaType = rfl::parsing::schema::Type>
  static SchemaType to_schema_type() {
    return SchemaType{typename SchemaType::Validated{
        .type_ = rfl::Ref<SchemaType>::make(
            JsonObjectConstraint::template to_schema_type<T, SchemaType>()),
        .validation_ = to_schema<T>()}};
  }
};

template <int N>
struct MinPropsConstraint {
  static rfl::Result<rfl::json::Raw> validate(rfl::json::Raw _raw) noexcept {
    if (_raw.str() == "{}") {
      return rfl::error("Empty object.");
    }
    return _raw;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    using V = rfl::parsing::schema::ValidationType;
    return V{V::Size{.size_limit_ = rfl::Ref<V>::make(
                         V{V::Minimum{.value_ = V::BoundValue(N)}})}};
  }
};

template <int N>
struct MaxPropsConstraint {
  static rfl::Result<rfl::json::Raw> validate(rfl::json::Raw _raw) noexcept {
    return _raw;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    using V = rfl::parsing::schema::ValidationType;
    return V{V::Size{.size_limit_ = rfl::Ref<V>::make(
                         V{V::Maximum{.value_ = V::BoundValue(N)}})}};
  }
};

// Concrete 1-template-argument to_schema_type and definitions-aware overload.
struct ConcreteRefSchemaConstraint {
  static rfl::Result<rfl::json::Raw> validate(rfl::json::Raw _raw) noexcept {
    return _raw;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }

  template <class T>
  static rfl::parsing::schema::Type to_schema_type(
      std::map<std::string, rfl::parsing::schema::Type>* _definitions) {
    using Type = rfl::parsing::schema::Type;
    (*_definitions)["CustomDynamicPayload"] =
        Type{Type::StringMap{rfl::Ref<Type>::make(Type{Type::String{}})}};
    return Type{Type::Reference{"CustomDynamicPayload"}};
  }
};

struct ConcreteOneArgConstraint {
  static rfl::Result<rfl::json::Raw> validate(rfl::json::Raw _raw) noexcept {
    return _raw;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }

  template <class T>
  static rfl::parsing::schema::Type to_schema_type() {
    return rfl::parsing::schema::Type{rfl::parsing::schema::Type::String{}};
  }
};

// Mis-typed to_schema_type must be safely ignored by the concept constraint.
struct NonMatchingSchemaTypeHookConstraint {
  static rfl::Result<int> validate(int _v) noexcept { return _v; }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }

  template <class T>
  static int to_schema_type() {
    return 42;
  }
};

using NonNullRawJson = rfl::Validator<rfl::json::Raw, NonNullJsonConstraint>;
using RawJsonObject = rfl::Validator<rfl::json::Raw, JsonObjectConstraint>;
using NonEmptyRawJsonObject =
    rfl::Validator<rfl::json::Raw, NonEmptyJsonObjectConstraint>;

struct NestedMinProps {
  static rfl::Result<RawJsonObject> validate(RawJsonObject _v) noexcept {
    if (_v.value().str() == "{}") {
      return rfl::error("Empty.");
    }
    return _v;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return MinPropsConstraint<1>::template to_schema<rfl::json::Raw>();
  }
};

struct DynamicEventDto {
  rfl::Description<"Event payload", NonEmptyRawJsonObject> eventData;
  rfl::Omittable<RawJsonObject> extra;
  std::optional<NonNullRawJson> slotValue;
  rfl::Validator<rfl::json::Raw, NoOpConstraint> rawAny;
};

}  // namespace

TEST(json, empty_allof_is_identity_for_ordinary_and_raw_types) {
  EXPECT_EQ(
      (rfl::json::to_schema<rfl::Validator<int, NoOpConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"integer","$defs":{}})");

  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<std::string, NestedNoOpConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"string","$defs":{}})");

  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<std::string, NoOpSizeConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"string","$defs":{}})");

  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<rfl::json::Raw, NoOpConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","$defs":{}})");

  // BoundedInteger with a no-op validator should not emit redundant allOf.
  EXPECT_EQ(
      (rfl::json::to_schema<rfl::Validator<std::uint32_t, NoOpConstraint>,
                            rfl::IntegerBounds>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"integer","minimum":0,"maximum":4294967295,"$defs":{}})");

  // Mis-typed to_schema_type hook is ignored cleanly.
  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<int, NonMatchingSchemaTypeHookConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"integer","$defs":{}})");
}

TEST(json, string_map_supports_min_and_max_properties) {
  using NonEmptyMap =
      rfl::Validator<std::map<std::string, int>, rfl::Size<rfl::Minimum<1>>>;
  EXPECT_EQ(
      rfl::json::to_schema<NonEmptyMap>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{"type":"integer"},"minProperties":1,"$defs":{}})");

  using BoundedObject =
      rfl::Validator<rfl::Object<std::string>, rfl::Size<rfl::Minimum<1>>,
                     rfl::Size<rfl::Maximum<5>>>;
  EXPECT_EQ(
      rfl::json::to_schema<BoundedObject>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","allOf":[{"type":"object","additionalProperties":{"type":"string"},"minProperties":1},{"type":"object","additionalProperties":{"type":"string"},"maxProperties":5}],"$defs":{}})");

  using ExactMap =
      rfl::Validator<std::map<std::string, bool>, rfl::Size<rfl::EqualTo<2>>>;
  EXPECT_EQ(
      rfl::json::to_schema<ExactMap>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{"type":"boolean"},"minProperties":2,"maxProperties":2,"$defs":{}})");
}

TEST(json, validator_to_schema_type_single_and_header_light) {
  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<std::string, HeaderLightObjectStringConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{},"$defs":{}})");

  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<std::string, UncoupledNoDefaultConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"string","$defs":{}})");

  EXPECT_EQ(
      rfl::json::to_schema<RawJsonObject>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{},"$defs":{}})");

  EXPECT_EQ(
      rfl::json::to_schema<NonEmptyRawJsonObject>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{},"minProperties":1,"$defs":{}})");

  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<rfl::json::Raw,
                         PreValidatedNonEmptyJsonObjectConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{},"minProperties":1,"$defs":{}})");

  EXPECT_EQ(
      rfl::json::to_schema<NonNullRawJson>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","anyOf":[{"type":"boolean"},{"type":"number"},{"type":"string"},{"type":"array","items":{}},{"type":"object","additionalProperties":{}}],"$defs":{}})");

  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<rfl::json::Raw, ConcreteOneArgConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"string","$defs":{}})");

  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<rfl::json::Raw, ConcreteRefSchemaConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","$ref":"#/$defs/CustomDynamicPayload","$defs":{"CustomDynamicPayload":{"type":"object","additionalProperties":{"type":"string"}}}})");
}

TEST(json, validator_to_schema_type_composes_in_multi_validator_stacks) {
  // Base type from JsonObjectConstraint + size validation from
  // MinPropsConstraint<1> (no-op AllOf{} filtered out -> clean single schema).
  using StackedNonEmpty =
      rfl::Validator<rfl::json::Raw, JsonObjectConstraint,
                     MinPropsConstraint<1>>;
  EXPECT_EQ(
      rfl::json::to_schema<StackedNonEmpty>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{},"minProperties":1,"$defs":{}})");

  // Order-independent: MinPropsConstraint first, JsonObjectConstraint second.
  using ReversedStacked =
      rfl::Validator<rfl::json::Raw, MinPropsConstraint<1>,
                     JsonObjectConstraint>;
  EXPECT_EQ(
      rfl::json::to_schema<ReversedStacked>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{},"minProperties":1,"$defs":{}})");

  // Multiple active constraints alongside base-type override.
  using StackedMinMax =
      rfl::Validator<rfl::json::Raw, JsonObjectConstraint,
                     MinPropsConstraint<1>, MaxPropsConstraint<4>>;
  EXPECT_EQ(
      rfl::json::to_schema<StackedMinMax>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","allOf":[{"type":"object","additionalProperties":{},"minProperties":1},{"type":"object","additionalProperties":{},"maxProperties":4}],"$defs":{}})");

  // Base-type override + no-op constraint -> still identity over base type.
  using StackedWithNoOp =
      rfl::Validator<rfl::json::Raw, JsonObjectConstraint, NoOpConstraint>;
  EXPECT_EQ(
      rfl::json::to_schema<StackedWithNoOp>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{},"$defs":{}})");

  // Nested Validator wrapping a validated RawJsonObject.
  using NestedValidated = rfl::Validator<RawJsonObject, NestedMinProps>;
  EXPECT_EQ(
      rfl::json::to_schema<NestedValidated>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{},"minProperties":1,"$defs":{}})");
}

TEST(json, dynamic_event_dto_schema_and_runtime_roundtrip) {
  const auto schema = rfl::json::to_schema<DynamicEventDto>();
  EXPECT_EQ(schema.find(R"("allOf":[])"), std::string::npos);
  EXPECT_NE(
      schema.find(
          R"("eventData":{"type":"object","description":"Event payload","additionalProperties":{},"minProperties":1})"),
      std::string::npos);
  EXPECT_NE(
      schema.find(
          R"("extra":{"type":"object","additionalProperties":{}})"),
      std::string::npos);
  EXPECT_NE(
      schema.find(
          R"("slotValue":{"anyOf":[{"type":"boolean"},{"type":"number"},{"type":"string"},{"type":"array","items":{}},{"type":"object","additionalProperties":{}},{"type":"null"}]})"),
      std::string::npos);
  EXPECT_NE(schema.find(R"("rawAny":{})"), std::string::npos);

  const auto parsed = rfl::json::read<DynamicEventDto>(
      R"({"eventData":{"k":1},"extra":{"a":true},"slotValue":"ok","rawAny":null})");
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->eventData.value().value().str(), R"({"k":1})");
  ASSERT_TRUE(parsed->extra.has_value());
  EXPECT_EQ(parsed->extra->value().str(), R"({"a":true})");
  ASSERT_TRUE(parsed->slotValue.has_value());
  EXPECT_EQ(parsed->slotValue->value().str(), R"("ok")");
  EXPECT_EQ(parsed->rawAny.value().str(), "null");

  const auto rejected_empty = rfl::json::read<DynamicEventDto>(
      R"({"eventData":{},"rawAny":1})");
  EXPECT_FALSE(rejected_empty.has_value());
}

}  // namespace test_validator_schema_type
