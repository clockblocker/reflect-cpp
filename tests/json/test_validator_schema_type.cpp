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
        rfl::Ref<SchemaType>::make(SchemaType{typename SchemaType::String{}})}};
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

#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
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

struct ScalarUnionConstraint {
  static rfl::Result<std::string> validate(std::string _s) noexcept {
    if (_s.empty()) {
      return rfl::error("Field must not be empty.");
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
    auto str_ref =
        rfl::Ref<SchemaType>::make(SchemaType{typename SchemaType::String{}});
    return SchemaType{typename SchemaType::AnyOf{
        {SchemaType{typename SchemaType::Boolean{}},
         SchemaType{typename SchemaType::Double{}},
         SchemaType{typename SchemaType::String{}},
         SchemaType{typename SchemaType::TypedArray{str_ref}},
         SchemaType{typename SchemaType::StringMap{str_ref}}}}};
  }
};

struct StringMapConstraint {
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
        rfl::Ref<SchemaType>::make(SchemaType{typename SchemaType::String{}})}};
  }
};

// Recommended style: to_schema_type supplies the base StringMap{String} type
// and to_schema supplies Size{Minimum{1}} without duplication.
struct NonEmptyStringMapConstraint {
  static rfl::Result<std::string> validate(std::string _s) noexcept {
    if (_s.size() < 2 || _s.front() != '{' || _s.back() != '}' || _s == "{}") {
      return rfl::error("Expected non-empty JSON object text.");
    }
    return _s;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    using V = rfl::parsing::schema::ValidationType;
    return V{V::Size{.size_limit_ = rfl::Ref<V>::make(
                         V{V::Minimum{.value_ = V::BoundValue(1)}})}};
  }

  template <class T, class SchemaType = rfl::parsing::schema::Type>
  static SchemaType to_schema_type() {
    return StringMapConstraint::template to_schema_type<T, SchemaType>();
  }
};

// Also verify idempotency if to_schema_type already returns Type::Validated.
struct PreValidatedNonEmptyStringMapConstraint {
  static rfl::Result<std::string> validate(std::string _s) noexcept {
    return NonEmptyStringMapConstraint::validate(std::move(_s));
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return NonEmptyStringMapConstraint::template to_schema<T>();
  }

  template <class T, class SchemaType = rfl::parsing::schema::Type>
  static SchemaType to_schema_type() {
    return SchemaType{typename SchemaType::Validated{
        .type_ = rfl::Ref<SchemaType>::make(
            StringMapConstraint::template to_schema_type<T, SchemaType>()),
        .validation_ = to_schema<T>()}};
  }
};

template <int N>
struct MinPropsConstraint {
  static rfl::Result<std::string> validate(std::string _s) noexcept {
    if (_s == "{}") {
      return rfl::error("Empty object.");
    }
    return _s;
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
  static rfl::Result<std::string> validate(std::string _s) noexcept {
    return _s;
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
  static rfl::Result<std::string> validate(std::string _s) noexcept {
    return _s;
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
  static rfl::Result<std::string> validate(std::string _s) noexcept {
    return _s;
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

using ScalarUnionPayload = rfl::Validator<std::string, ScalarUnionConstraint>;
using StringMapPayload = rfl::Validator<std::string, StringMapConstraint>;
using NonEmptyStringMapPayload =
    rfl::Validator<std::string, NonEmptyStringMapConstraint>;

struct NestedMinProps {
  static rfl::Result<StringMapPayload> validate(StringMapPayload _v) noexcept {
    if (_v.value() == "{}") {
      return rfl::error("Empty.");
    }
    return _v;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return MinPropsConstraint<1>::template to_schema<std::string>();
  }
};

struct DynamicEventDto {
  rfl::Description<"Event payload", NonEmptyStringMapPayload> eventData;
  std::optional<StringMapPayload> extra;
  std::optional<ScalarUnionPayload> slotValue;
  rfl::Validator<std::string, NoOpConstraint> note;
};

}  // namespace

TEST(json, empty_allof_is_identity_for_ordinary_and_bounded_types) {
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
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{"type":"string"},"$defs":{}})");

  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<std::string, UncoupledNoDefaultConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"string","$defs":{}})");

  EXPECT_EQ(
      rfl::json::to_schema<StringMapPayload>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{"type":"string"},"$defs":{}})");

  EXPECT_EQ(
      rfl::json::to_schema<NonEmptyStringMapPayload>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{"type":"string"},"minProperties":1,"$defs":{}})");

  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<std::string,
                         PreValidatedNonEmptyStringMapConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{"type":"string"},"minProperties":1,"$defs":{}})");

  EXPECT_EQ(
      rfl::json::to_schema<ScalarUnionPayload>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","anyOf":[{"type":"boolean"},{"type":"number"},{"type":"string"},{"type":"array","items":{"type":"string"}},{"type":"object","additionalProperties":{"type":"string"}}],"$defs":{}})");

  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<std::string, ConcreteOneArgConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"string","$defs":{}})");

  EXPECT_EQ(
      (rfl::json::to_schema<
          rfl::Validator<std::string, ConcreteRefSchemaConstraint>>()),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","$ref":"#/$defs/CustomDynamicPayload","$defs":{"CustomDynamicPayload":{"type":"object","additionalProperties":{"type":"string"}}}})");
}

TEST(json, validator_to_schema_type_composes_in_multi_validator_stacks) {
  // Base type from StringMapConstraint + size validation from
  // MinPropsConstraint<1> (no-op AllOf{} filtered out -> clean single schema).
  using StackedNonEmpty =
      rfl::Validator<std::string, StringMapConstraint, MinPropsConstraint<1>>;
  EXPECT_EQ(
      rfl::json::to_schema<StackedNonEmpty>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{"type":"string"},"minProperties":1,"$defs":{}})");

  // Order-independent: MinPropsConstraint first, StringMapConstraint second.
  using ReversedStacked =
      rfl::Validator<std::string, MinPropsConstraint<1>, StringMapConstraint>;
  EXPECT_EQ(
      rfl::json::to_schema<ReversedStacked>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{"type":"string"},"minProperties":1,"$defs":{}})");

  // Multiple active constraints alongside base-type override.
  using StackedMinMax =
      rfl::Validator<std::string, StringMapConstraint, MinPropsConstraint<1>,
                     MaxPropsConstraint<4>>;
  EXPECT_EQ(
      rfl::json::to_schema<StackedMinMax>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","allOf":[{"type":"object","additionalProperties":{"type":"string"},"minProperties":1},{"type":"object","additionalProperties":{"type":"string"},"maxProperties":4}],"$defs":{}})");

  // Base-type override + no-op constraint -> still identity over base type.
  using StackedWithNoOp =
      rfl::Validator<std::string, StringMapConstraint, NoOpConstraint>;
  EXPECT_EQ(
      rfl::json::to_schema<StackedWithNoOp>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{"type":"string"},"$defs":{}})");

  // Nested Validator wrapping a validated StringMapPayload.
  using NestedValidated = rfl::Validator<StringMapPayload, NestedMinProps>;
  EXPECT_EQ(
      rfl::json::to_schema<NestedValidated>(),
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","type":"object","additionalProperties":{"type":"string"},"minProperties":1,"$defs":{}})");
}

TEST(json, dynamic_event_dto_schema_and_runtime_roundtrip) {
  const auto schema = rfl::json::to_schema<DynamicEventDto>();
  EXPECT_EQ(schema.find(R"("allOf":[])"), std::string::npos);
  EXPECT_NE(
      schema.find(
          R"("eventData":{"type":"object","description":"Event payload","additionalProperties":{"type":"string"},"minProperties":1})"),
      std::string::npos)
      << schema;
  EXPECT_NE(
      schema.find(
          R"("extra":{"anyOf":[{"type":"object","additionalProperties":{"type":"string"}},{"type":"null"}]})"),
      std::string::npos)
      << schema;
  EXPECT_NE(
      schema.find(
          R"("slotValue":{"anyOf":[{"type":"boolean"},{"type":"number"},{"type":"string"},{"type":"array","items":{"type":"string"}},{"type":"object","additionalProperties":{"type":"string"}},{"type":"null"}]})"),
      std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("note":{"type":"string"})"), std::string::npos)
      << schema;

  const auto parsed = rfl::json::read<DynamicEventDto>(
      R"({"eventData":"{\"k\":\"1\"}","extra":"{\"a\":\"b\"}","slotValue":"ok","note":"hi"})");
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->eventData.value().value(), R"({"k":"1"})");
  ASSERT_TRUE(parsed->extra.has_value());
  EXPECT_EQ(parsed->extra->value(), R"({"a":"b"})");
  ASSERT_TRUE(parsed->slotValue.has_value());
  EXPECT_EQ(parsed->slotValue->value(), "ok");
  EXPECT_EQ(parsed->note.value(), "hi");

  const auto rejected_empty = rfl::json::read<DynamicEventDto>(
      R"({"eventData":"{}","note":"hi"})");
  EXPECT_FALSE(rejected_empty.has_value());
}

}  // namespace test_validator_schema_type
