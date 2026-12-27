#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <forward_list>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <rfl/AddStructName.hpp>
#include <rfl/Attribute.hpp>
#include <rfl/Box.hpp>
#include <rfl/Bytestring.hpp>
#include <rfl/Commented.hpp>
#include <rfl/DefaultIfMissing.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/Deprecated.hpp>
#include <rfl/Description.hpp>
#include <rfl/Extend.hpp>
#include <rfl/ExtraFields.hpp>
#include <rfl/Flatten.hpp>
#include <rfl/Generic.hpp>
#include <rfl/Literal.hpp>
#include <rfl/Metadata.hpp>
#include <rfl/NoOptionals.hpp>
#include <rfl/Object.hpp>
#include <rfl/Omit.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Positional.hpp>
#include <rfl/Present.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/Ref.hpp>
#include <rfl/Rename.hpp>
#include <rfl/SchemaName.hpp>
#include <rfl/Short.hpp>
#include <rfl/Size.hpp>
#include <rfl/Skip.hpp>
#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/Timestamp.hpp>
#include <rfl/Validator.hpp>
#include <rfl/Variant.hpp>
#include <rfl/Vectorstring.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/introspect.hpp>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace test_introspect {

// ----------------------------------------------------------------------------
// 1. Safe lifetime fixtures (by-value std::string, nullptr C-strings,
//    borrowed vs owning fields(), Readonly<T> fallback vs direct override)
// ----------------------------------------------------------------------------

struct DynamicStringRecord {
  int value = 0;
};

struct NullPtrRecord {
  int value = 0;
};

struct BorrowedFnRecord {
  int count = 0;
};

struct OwningVecFieldsRecord {
  int value = 0;
};

struct PlainBase {
  int max_clients = 16;
  bool enabled = true;
};

using ReadonlyDirect = rfl::Readonly<rfl::Pick<PlainBase, "max_clients">>;
using UnderlyingPick = rfl::Pick<PlainBase, "enabled">;
using ReadonlyFallback = rfl::Readonly<UnderlyingPick>;

struct RenameSwapRecord {
  int a = 1;
  int b = 2;
};

struct StringPayloadConstraint {
  static rfl::Result<std::string> validate(std::string _v) noexcept {
    return _v;
  }
  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }
};

struct GenericObjConstraint {
  static rfl::Result<rfl::Generic> validate(rfl::Generic _v) noexcept {
    return _v;
  }
  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }
};

struct OuterPassConstraint {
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

using ValidatedStringPayload =
    rfl::Validator<std::string, StringPayloadConstraint>;
using ValidatedGenericObj = rfl::Validator<rfl::Generic, GenericObjConstraint>;
using BoundedPort =
    rfl::Validator<int, rfl::Minimum<1>, rfl::Maximum<65535>>;
using NonEmptyName =
    rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;
using NestedValidatedInt =
    rfl::Validator<rfl::Validator<int, rfl::Minimum<0>>, OuterPassConstraint>;

struct RichDto {
  int required_int = 0;
  std::optional<int> optional_int;
  rfl::Omittable<std::string> omittable_str;
  rfl::Omittable<std::optional<int>> tristate_int;
  rfl::Present<std::optional<ValidatedStringPayload>> present_nullable_raw;
  rfl::DefaultVal<BoundedPort> default_port = BoundedPort(8080);
  rfl::Description<"Inline desc", NonEmptyName> described_name =
      NonEmptyName("app");
  rfl::Deprecated<"Use new_id", "Legacy identifier", int> deprecated_id = 1;
  rfl::SkipSerialization<std::string> secret_token;
  rfl::SkipDeserialization<int> computed_field = 7;
  rfl::Skip<int> ignored_field = 9;
  std::unique_ptr<int> nullable_ptr;
  NestedValidatedInt nested_val = NestedValidatedInt(5);
};

struct MetadataTraitsDto {
  int wire_renamed = 1;
  int default_field = 2;
  int read_skipped = 3;
  int write_skipped = 4;
  rfl::Description<"Inline kept", int> inline_plus_oob_depr = 5;
};

struct StructDefaultDto {
  int alpha = 1;
  std::optional<int> beta;
};

struct FlattenedInner {
  int inner_value = 0;
};

struct FlattenedOuter {
  rfl::Flatten<FlattenedInner> inner;
  std::string outer_label;
};

struct EmptyDto {};

struct WithExtraDto {
  int id = 0;
  rfl::ExtraFields<std::string> extra;
};

}  // namespace test_introspect

template <>
struct rfl::SchemaName<test_introspect::DynamicStringRecord> {
  static std::string value() { return std::string(80, 'S'); }
};

template <>
struct rfl::Metadata<test_introspect::DynamicStringRecord> {
  static std::string description() { return std::string(80, 'D'); }
};

template <>
struct rfl::SchemaName<test_introspect::NullPtrRecord> {
  static constexpr const char* value = nullptr;
};

template <>
struct rfl::Metadata<test_introspect::NullPtrRecord> {
  static const char* description() { return nullptr; }
};

template <>
struct rfl::Metadata<test_introspect::BorrowedFnRecord> {
  static const std::vector<rfl::FieldMeta>& fields() {
    static const std::vector<rfl::FieldMeta> kFields = {
        {.name = "count", .description = "Borrowed count description"},
    };
    return kFields;
  }
};

template <>
struct rfl::Metadata<test_introspect::OwningVecFieldsRecord> {
  static std::vector<rfl::FieldMeta> fields() {
    return {{.name = "value", .description = "would dangle"}};
  }
};

template <>
struct rfl::SchemaName<test_introspect::ReadonlyDirect> {
  static constexpr std::string_view value = "ReadonlyDirectName";
};

template <>
struct rfl::Metadata<test_introspect::ReadonlyDirect> {
  static constexpr std::string_view description = "Direct readonly desc";
  static constexpr std::array<rfl::FieldMeta, 1> fields = {{
      {.name = "max_clients", .description = "Direct readonly field desc"},
  }};
};

template <>
struct rfl::SchemaName<test_introspect::UnderlyingPick> {
  static constexpr std::string_view value = "UnderlyingPickName";
};

template <>
struct rfl::Metadata<test_introspect::UnderlyingPick> {
  static constexpr std::string_view description = "Fallback tuple desc";
  static constexpr bool default_if_missing = true;
  static constexpr std::array<rfl::FieldMeta, 1> fields = {{
      {.name = "enabled", .description = "Fallback tuple field desc"},
  }};
};

template <>
struct rfl::Metadata<test_introspect::RenameSwapRecord> {
  static constexpr std::array<rfl::FieldMeta, 2> fields = {{
      {.name = "a", .description = "Field A (wired as b)", .rename = "b"},
      {.name = "b", .description = "Field B (wired as c)", .rename = "c"},
  }};
};

template <>
struct rfl::Metadata<test_introspect::MetadataTraitsDto> {
  static constexpr std::string_view description = "Metadata wire traits DTO";
  static constexpr std::array<rfl::FieldMeta, 5> fields = {{
      {.name = "wire_renamed",
       .description = "Renamed wire field",
       .rename = "wire-renamed"},
      {.name = "default_field",
       .description = "Has default_if_missing",
       .default_if_missing = true},
      {.name = "read_skipped", .skip_read = true},
      {.name = "write_skipped", .skip_write = true},
      {.name = "inline_plus_oob_depr",
       .description = "",
       .deprecation_message = "OOB deprecated"},
  }};
};

template <>
struct rfl::Metadata<test_introspect::StructDefaultDto> {
  static constexpr bool default_if_missing = true;
};

template <>
struct rfl::Metadata<test_introspect::FlattenedOuter> {
  static constexpr std::array<rfl::FieldMeta, 2> fields = {{
      {.name = "inner_value", .description = "Flattened inner value"},
      {.name = "outer_label", .description = "Outer label"},
  }};
};

namespace test_introspect {

TEST(json, safe_metadata_description_and_schema_name_getters) {
  // By-value std::string providers must return owned std::string (zero UAF).
  static_assert(rfl::has_schema_name_v<DynamicStringRecord>);
  static_assert(rfl::has_struct_description_v<DynamicStringRecord>);
  EXPECT_EQ(rfl::schema_name<DynamicStringRecord>(), std::string(80, 'S'));
  EXPECT_EQ(rfl::struct_description<DynamicStringRecord>(),
            std::string(80, 'D'));

  // Null C-string providers yield empty std::string without UB.
  EXPECT_EQ(rfl::schema_name<NullPtrRecord>(), "");
  EXPECT_EQ(rfl::struct_description<NullPtrRecord>(), "");

  // Borrowed fields() returns valid span; owning by-value fields() is flagged
  // as non-borrowed (and statically rejected if field_metadata() is called).
  static_assert(rfl::has_field_metadata_v<BorrowedFnRecord>);
  static_assert(rfl::has_borrowed_field_metadata_v<BorrowedFnRecord>);
  static_assert(rfl::has_field_metadata_v<OwningVecFieldsRecord>);
  static_assert(!rfl::has_borrowed_field_metadata_v<OwningVecFieldsRecord>);
  const auto borrowed = rfl::field_metadata<BorrowedFnRecord>();
  ASSERT_EQ(borrowed.size(), 1u);
  EXPECT_EQ(borrowed[0].description, "Borrowed count description");

  // Unspecialized types return empty safely.
  static_assert(!rfl::has_schema_name_v<EmptyDto>);
  static_assert(!rfl::has_struct_description_v<EmptyDto>);
  static_assert(!rfl::has_field_metadata_v<EmptyDto>);
  EXPECT_EQ(rfl::schema_name<EmptyDto>(), "");
  EXPECT_EQ(rfl::struct_description<EmptyDto>(), "");
  EXPECT_TRUE(rfl::field_metadata<EmptyDto>().empty());

  // Readonly<T>: direct specialization wins; otherwise falls back to tuple.
  EXPECT_EQ(rfl::schema_name<ReadonlyDirect>(), "ReadonlyDirectName");
  EXPECT_EQ(rfl::struct_description<ReadonlyDirect>(), "Direct readonly desc");
  ASSERT_EQ(rfl::field_metadata<ReadonlyDirect>().size(), 1u);
  EXPECT_EQ(rfl::field_metadata<ReadonlyDirect>()[0].description,
            "Direct readonly field desc");

  EXPECT_EQ(rfl::schema_name<ReadonlyFallback>(), "UnderlyingPickName");
  EXPECT_EQ(rfl::struct_description<ReadonlyFallback>(), "Fallback tuple desc");
  EXPECT_TRUE(rfl::struct_default_if_missing_v<ReadonlyFallback>);
  ASSERT_EQ(rfl::field_metadata<ReadonlyFallback>().size(), 1u);
  EXPECT_EQ(rfl::field_metadata<ReadonlyFallback>()[0].description,
            "Fallback tuple field desc");
}

TEST(json, find_field_metadata_handles_rename_swaps) {
  const auto meta = rfl::field_metadata<RenameSwapRecord>();
  const auto hit_b = rfl::find_field_metadata(meta, "b");
  ASSERT_TRUE(hit_b.has_value());
  EXPECT_EQ(hit_b->name, "a");
  EXPECT_EQ(hit_b->description, "Field A (wired as b)");

  const auto hit_c = rfl::find_field_metadata(meta, "c");
  ASSERT_TRUE(hit_c.has_value());
  EXPECT_EQ(hit_c->name, "b");
  EXPECT_EQ(hit_c->description, "Field B (wired as c)");

  // Wire name "a" does not exist (field a was renamed to b).
  EXPECT_FALSE(rfl::find_field_metadata(meta, "a").has_value());
}

TEST(json, for_each_field_peels_wrappers_presence_nullability_and_constraints) {
  std::vector<std::string> visited_names;

  rfl::for_each_field<RichDto>([&](const auto& _fd) {
    using Desc = std::remove_cvref_t<decltype(_fd)>;
    using ValT = typename Desc::ValueType;
    using ValidatedT = typename Desc::ValidatedType;
    using Constraints = typename Desc::Constraints;

    visited_names.emplace_back(_fd.name);
    EXPECT_EQ(_fd.name, _fd.raw_name);

    if (_fd.name == "required_int") {
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::Required);
      EXPECT_EQ(_fd.index, 0u);
      EXPECT_TRUE(_fd.is_required());
      EXPECT_FALSE(_fd.is_optional());
      EXPECT_FALSE(_fd.nullable);
      EXPECT_FALSE(Desc::field_has_validator);
      EXPECT_FALSE(_fd.has_validator);
      EXPECT_TRUE((std::is_same_v<ValT, int>));
    } else if (_fd.name == "optional_int") {
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::Optional);
      EXPECT_TRUE(_fd.is_optional());
      EXPECT_TRUE(_fd.nullable);
      EXPECT_TRUE((std::is_same_v<ValT, int>));
    } else if (_fd.name == "omittable_str") {
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::Omittable);
      EXPECT_TRUE(_fd.is_optional());
      EXPECT_FALSE(_fd.nullable);
      EXPECT_TRUE((std::is_same_v<ValT, std::string>));
    } else if (_fd.name == "tristate_int") {
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::Omittable);
      EXPECT_TRUE(_fd.is_optional());
      EXPECT_TRUE(_fd.nullable);
      EXPECT_TRUE((std::is_same_v<ValT, int>));
    } else if (_fd.name == "present_nullable_raw") {
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::Required);
      EXPECT_TRUE(_fd.is_required());
      EXPECT_TRUE(_fd.nullable);
      EXPECT_TRUE(Desc::field_has_validator);
      EXPECT_TRUE(_fd.has_validator);
      EXPECT_TRUE((std::is_same_v<ValT, std::string>));
      EXPECT_TRUE((std::is_same_v<ValidatedT, ValidatedStringPayload>));
      EXPECT_TRUE(
          (std::is_same_v<Constraints, std::tuple<StringPayloadConstraint>>));
    } else if (_fd.name == "default_port") {
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::DefaultVal);
      EXPECT_TRUE(_fd.is_optional());
      EXPECT_FALSE(_fd.nullable);
      EXPECT_TRUE(Desc::field_has_validator);
      EXPECT_TRUE(_fd.has_validator);
      EXPECT_TRUE((std::is_same_v<ValT, int>));
      EXPECT_TRUE((std::is_same_v<ValidatedT, BoundedPort>));
      EXPECT_EQ(std::tuple_size_v<Constraints>, 2u);
      int count = 0;
      _fd.for_each_constraint([&](auto) { ++count; });
      EXPECT_EQ(count, 2);
    } else if (_fd.name == "described_name") {
      EXPECT_EQ(_fd.description, "Inline desc");
      EXPECT_FALSE(_fd.is_deprecated());
      EXPECT_TRUE(Desc::field_has_validator);
      EXPECT_TRUE(_fd.has_validator);
      EXPECT_TRUE((std::is_same_v<ValT, std::string>));
      EXPECT_TRUE((std::is_same_v<ValidatedT, NonEmptyName>));
    } else if (_fd.name == "deprecated_id") {
      EXPECT_EQ(_fd.description, "Legacy identifier");
      EXPECT_EQ(_fd.deprecation_message, "Use new_id");
      EXPECT_TRUE(_fd.is_deprecated());
      EXPECT_TRUE((std::is_same_v<ValT, int>));
    } else if (_fd.name == "secret_token") {
      EXPECT_FALSE(_fd.skip_read);
      EXPECT_TRUE(_fd.skip_write);
      EXPECT_TRUE((std::is_same_v<ValT, std::string>));
    } else if (_fd.name == "computed_field") {
      EXPECT_TRUE(_fd.skip_read);
      EXPECT_FALSE(_fd.skip_write);
      EXPECT_TRUE((std::is_same_v<ValT, int>));
    } else if (_fd.name == "ignored_field") {
      EXPECT_TRUE(_fd.skip_read);
      EXPECT_TRUE(_fd.skip_write);
      EXPECT_TRUE((std::is_same_v<ValT, int>));
    } else if (_fd.name == "nullable_ptr") {
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::Optional);
      EXPECT_TRUE(_fd.nullable);
      EXPECT_TRUE((std::is_same_v<ValT, int>));
    } else if (_fd.name == "nested_val") {
      EXPECT_TRUE(Desc::field_has_validator);
      EXPECT_TRUE(_fd.has_validator);
      EXPECT_TRUE((std::is_same_v<ValT, int>));
      EXPECT_TRUE((std::is_same_v<ValidatedT, NestedValidatedInt>));
      EXPECT_TRUE((std::is_same_v<Constraints,
                                  std::tuple<OuterPassConstraint,
                                             rfl::Minimum<0>>>));
    }
  });

  EXPECT_EQ(visited_names.size(), 13u);
}

TEST(json, for_each_field_metadata_wire_traits_and_processors) {
  // Out-of-band Metadata wire traits + SnakeCaseToCamelCase + AddStructName.
  std::vector<std::string> wire_names;
  std::vector<std::string> raw_names;

  rfl::for_each_field<MetadataTraitsDto, rfl::SnakeCaseToCamelCase,
                      rfl::AddStructName<"kind">>([&](const auto& _fd) {
    wire_names.emplace_back(_fd.name);
    raw_names.emplace_back(_fd.raw_name);
    if (_fd.name == "kind") {
      EXPECT_EQ(_fd.raw_name, "kind");
      EXPECT_FALSE(_fd.metadata.has_value());
    } else if (_fd.name == "wire-renamed") {
      EXPECT_EQ(_fd.raw_name, "wire_renamed");
      EXPECT_EQ(_fd.description, "Renamed wire field");
      ASSERT_TRUE(_fd.metadata.has_value());
      EXPECT_EQ(_fd.metadata->rename, "wire-renamed");
    } else if (_fd.name == "defaultField") {
      EXPECT_EQ(_fd.raw_name, "default_field");
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::DefaultVal);
      EXPECT_EQ(_fd.description, "Has default_if_missing");
    } else if (_fd.name == "readSkipped") {
      EXPECT_EQ(_fd.raw_name, "read_skipped");
      EXPECT_TRUE(_fd.skip_read);
      EXPECT_FALSE(_fd.skip_write);
    } else if (_fd.name == "writeSkipped") {
      EXPECT_EQ(_fd.raw_name, "write_skipped");
      EXPECT_FALSE(_fd.skip_read);
      EXPECT_TRUE(_fd.skip_write);
    } else if (_fd.name == "inlinePlusOobDepr") {
      EXPECT_EQ(_fd.raw_name, "inline_plus_oob_depr");
      EXPECT_EQ(_fd.description, "Inline kept");
      EXPECT_EQ(_fd.deprecation_message, "OOB deprecated");
      EXPECT_TRUE(_fd.is_deprecated());
    }
  });

  const std::vector<std::string> kExpectedWire = {
      "kind",         "wire-renamed", "defaultField",
      "readSkipped",  "writeSkipped", "inlinePlusOobDepr",
  };
  const std::vector<std::string> kExpectedRaw = {
      "kind",         "wire_renamed", "default_field",
      "read_skipped", "write_skipped", "inline_plus_oob_depr",
  };
  EXPECT_EQ(wire_names, kExpectedWire);
  EXPECT_EQ(raw_names, kExpectedRaw);

  // Struct-level default_if_missing turns required fields into DefaultVal
  // while leaving Optional fields Optional.
  rfl::for_each_field<StructDefaultDto>([](const auto& _fd) {
    if (_fd.name == "alpha") {
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::DefaultVal);
    } else if (_fd.name == "beta") {
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::Optional);
      EXPECT_TRUE(_fd.nullable);
    }
  });

  // Processor-level rfl::DefaultIfMissing and rfl::NoOptionals.
  rfl::for_each_field<PlainBase, rfl::DefaultIfMissing>([](const auto& _fd) {
    EXPECT_EQ(_fd.presence, rfl::FieldPresence::DefaultVal);
  });
  rfl::for_each_field<RichDto, rfl::NoOptionals>([](const auto& _fd) {
    if (_fd.name == "default_port") {
      // DefaultVal stays DefaultVal under NoOptionals (matches rfl::wire::Rules).
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::DefaultVal);
    } else {
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::Required);
    }
  });
}

TEST(json, for_each_field_handles_readonly_flatten_empty_nothing_and_extra) {
  // Readonly with direct Metadata and fallback Metadata.
  int ro_direct_count = 0;
  rfl::for_each_field<ReadonlyDirect>([&](const auto& _fd) {
    ++ro_direct_count;
    EXPECT_EQ(_fd.name, "max_clients");
    EXPECT_EQ(_fd.description, "Direct readonly field desc");
  });
  EXPECT_EQ(ro_direct_count, 1);

  int ro_fallback_count = 0;
  rfl::for_each_field<ReadonlyFallback>([&](const auto& _fd) {
    ++ro_fallback_count;
    EXPECT_EQ(_fd.name, "enabled");
    EXPECT_EQ(_fd.description, "Fallback tuple field desc");
    EXPECT_EQ(_fd.presence, rfl::FieldPresence::DefaultVal);
  });
  EXPECT_EQ(ro_fallback_count, 1);

  // Flatten + SnakeCaseToCamelCase resolves outer Metadata.
  std::vector<std::pair<std::string, std::string>> flat_fields;
  rfl::for_each_field<FlattenedOuter, rfl::SnakeCaseToCamelCase>(
      [&](const auto& _fd) {
        flat_fields.emplace_back(std::string(_fd.name),
                                 std::string(_fd.description));
      });
  ASSERT_EQ(flat_fields.size(), 2u);
  EXPECT_EQ(flat_fields[0],
            std::make_pair(std::string("innerValue"),
                           std::string("Flattened inner value")));
  EXPECT_EQ(flat_fields[1],
            std::make_pair(std::string("outerLabel"),
                           std::string("Outer label")));

  // Empty struct and rfl::Nothing visit zero fields.
  int empty_count = 0;
  rfl::for_each_field<EmptyDto>([&](const auto&) { ++empty_count; });
  rfl::for_each_field<rfl::Nothing>([&](const auto&) { ++empty_count; });
  EXPECT_EQ(empty_count, 0);

  // ExtraFields is marked with is_extra_fields and not forced Required by
  // NoOptionals.
  int extra_seen = 0;
  rfl::for_each_field<WithExtraDto, rfl::NoOptionals>([&](const auto& _fd) {
    using Desc = std::remove_cvref_t<decltype(_fd)>;
    if constexpr (Desc::field_is_extra_fields) {
      ++extra_seen;
      EXPECT_TRUE(_fd.is_extra_fields);
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::Optional);
    } else {
      EXPECT_FALSE(_fd.is_extra_fields);
      EXPECT_EQ(_fd.name, "id");
      EXPECT_EQ(_fd.presence, rfl::FieldPresence::Required);
    }
  });
  EXPECT_EQ(extra_seen, 1);

  // Verify non-templated rfl::FieldInfo runtime view upcast (no per-field
  // formatter template instantiations required).
  auto format_field_non_templated = [](const rfl::FieldInfo& _info) {
    return std::string(_info.name) + (_info.is_optional() ? "?" : "!");
  };
  std::vector<std::string> summaries;
  rfl::for_each_field<RichDto>([&](const auto& _fd) {
    static_assert(std::is_base_of_v<rfl::FieldInfo,
                                    std::remove_cvref_t<decltype(_fd)>>);
    summaries.push_back(format_field_non_templated(_fd));
  });
  ASSERT_GE(summaries.size(), 5u);
  EXPECT_EQ(summaries[0], "required_int!");
  EXPECT_EQ(summaries[1], "optional_int?");
  EXPECT_EQ(summaries[2], "omittable_str?");
  EXPECT_EQ(summaries[3], "tristate_int?");
  EXPECT_EQ(summaries[4], "present_nullable_raw!");
}

// ----------------------------------------------------------------------------
// 6. WireTypeKind, WireTypeInfo, LiteralInfo, and FieldInfo::wire_type
// ----------------------------------------------------------------------------

enum class SampleScopedEnum { Alpha, Beta };
enum SampleUnscopedEnum { UnscopedZero = 0 };

class CustomStringId {
 public:
  using ReflectionType = std::string;
  explicit CustomStringId(std::string _v = {}) : value_(std::move(_v)) {}
  const std::string& reflection() const noexcept { return value_; }
  auto begin() const { return value_.begin(); }
  auto end() const { return value_.end(); }
  using value_type = char;

 private:
  std::string value_;
};

class ExternalPoint {
 public:
  ExternalPoint(int _x, int _y) : x_(_x), y_(_y) {}
  int x() const noexcept { return x_; }
  int y() const noexcept { return y_; }

 private:
  int x_;
  int y_;
};

class TrulyOpaqueClass {
 public:
  explicit TrulyOpaqueClass(int _x) : x_(_x) {}
  int get() const noexcept { return x_; }

 private:
  int x_;
};

struct CyclicReflB;
struct CyclicReflA {
  using ReflectionType = CyclicReflB;
};
struct CyclicReflB {
  using ReflectionType = CyclicReflA;
};

union SampleUnion {
  int i;
  double d;
};

struct WireShowcaseDto {
  bool flag = false;
  std::int64_t signed_num = 0;
  std::uint32_t unsigned_num = 0;
  double ratio = 0.0;
  std::string label;
  rfl::Bytestring blob;
  SampleScopedEnum mode = SampleScopedEnum::Alpha;
  rfl::Literal<"on", "off"> state;
  std::vector<std::optional<std::string>> opt_names;
  std::vector<PlainBase> items;
  std::array<int, 3> fixed_coords = {1, 2, 3};
  rfl::Object<int> counts;
  rfl::Box<PlainBase> boxed_sub;
  rfl::Ref<std::string> shared_tag;
  ReadonlyFallback ro_view;
  rfl::TaggedUnion<"kind", PlainBase, EmptyDto> choice;
  ValidatedGenericObj raw_obj;
  rfl::Generic dyn_any;
};

}  // namespace test_introspect

template <>
struct rfl::Reflector<test_introspect::ExternalPoint> {
  struct ReflType {
    int x = 0;
    int y = 0;
  };
  static test_introspect::ExternalPoint to(const ReflType& _r) {
    return test_introspect::ExternalPoint(_r.x, _r.y);
  }
  static ReflType from(const test_introspect::ExternalPoint& _p) {
    return ReflType{.x = _p.x(), .y = _p.y()};
  }
};

namespace test_introspect {

// LiteralInfo / is_literal_v
using SingleLit = rfl::Literal<"only">;
using MultiLit = rfl::Literal<"alpha", "beta", "gamma">;

static_assert(rfl::is_literal_v<SingleLit>);
static_assert(rfl::is_literal_v<const MultiLit&>);
static_assert(!rfl::is_literal_v<std::string>);
static_assert(rfl::LiteralInfo<SingleLit>::size == 1u);
static_assert(rfl::LiteralInfo<SingleLit>::is_single);
static_assert(rfl::LiteralInfo<SingleLit>::values[0] == "only");
static_assert(rfl::LiteralInfo<MultiLit>::size == 3u);
static_assert(!rfl::LiteralInfo<MultiLit>::is_single);
static_assert(rfl::LiteralInfo<MultiLit>::names().size() == 3u);
static_assert(rfl::LiteralInfo<MultiLit>::names()[1] == "beta");
static_assert(rfl::LiteralInfo<int>::size == 0u);
static_assert(rfl::LiteralInfo<int>::names().empty());

// Null / Boolean / Numeric / String / Bytes / Enum / Literal
static_assert(rfl::wire_type_kind_v<rfl::Nothing> == rfl::WireTypeKind::Null);
static_assert(rfl::wire_type_kind_v<std::nullptr_t> == rfl::WireTypeKind::Null);
static_assert(rfl::wire_type_kind_v<std::nullopt_t> == rfl::WireTypeKind::Null);
static_assert(!rfl::is_reflected_struct_v<rfl::Nothing>);

static_assert(rfl::WireTypeInfo<bool>::is_boolean);
static_assert(!rfl::WireTypeInfo<bool>::is_number);
static_assert(!rfl::WireTypeInfo<bool>::is_integer);
static_assert(rfl::WireTypeInfo<std::atomic_flag>::is_boolean);

static_assert(rfl::WireTypeInfo<std::int64_t>::is_integer);
static_assert(rfl::WireTypeInfo<std::int64_t>::is_signed_integer);
static_assert(!rfl::WireTypeInfo<std::int64_t>::is_unsigned_integer);
static_assert(rfl::WireTypeInfo<std::int64_t>::is_number);
static_assert(rfl::WireTypeInfo<std::uint32_t>::is_integer);
static_assert(rfl::WireTypeInfo<std::uint32_t>::is_unsigned_integer);
static_assert(!rfl::WireTypeInfo<std::uint32_t>::is_signed_integer);
static_assert(rfl::WireTypeInfo<double>::is_floating);
static_assert(rfl::WireTypeInfo<double>::is_number);
static_assert(!rfl::WireTypeInfo<double>::is_integer);
static_assert(rfl::WireTypeInfo<std::atomic<int>>::is_integer);

static_assert(rfl::WireTypeInfo<std::string>::is_string);
static_assert(rfl::WireTypeInfo<std::string_view>::is_string);
static_assert(rfl::WireTypeInfo<std::wstring>::is_string);
static_assert(rfl::WireTypeInfo<std::filesystem::path>::is_string);
static_assert(rfl::WireTypeInfo<std::chrono::system_clock::time_point>::is_string);
static_assert(rfl::WireTypeInfo<std::bitset<8>>::is_string);
static_assert(rfl::WireTypeInfo<rfl::Timestamp<"%Y-%m-%d">>::is_string);
static_assert(rfl::WireTypeInfo<rfl::Timestamp<"%Y-%m-%d">>::uses_custom_reflection);
static_assert(!rfl::is_reflected_struct_v<rfl::Timestamp<"%Y-%m-%d">>);

static_assert(rfl::WireTypeInfo<rfl::Bytestring>::is_bytes);
static_assert(rfl::WireTypeInfo<rfl::Bytestring>::is_bytestring);
static_assert(!rfl::WireTypeInfo<rfl::Bytestring>::is_array);
static_assert(rfl::WireTypeInfo<rfl::Vectorstring>::is_bytes);
static_assert(rfl::WireTypeInfo<rfl::Vectorstring>::is_vectorstring);
static_assert(!rfl::WireTypeInfo<rfl::Vectorstring>::is_array);
static_assert(rfl::WireTypeInfo<std::vector<std::uint8_t>>::is_array);
static_assert(rfl::WireTypeInfo<std::vector<std::uint8_t>>::element_kind ==
              rfl::WireTypeKind::Integer);

static_assert(rfl::WireTypeInfo<SampleScopedEnum>::is_enum);
static_assert(rfl::WireTypeInfo<SampleUnscopedEnum>::is_enum);
static_assert(rfl::WireTypeInfo<std::byte>::is_unknown);
static_assert(!rfl::WireTypeInfo<std::byte>::is_enum);

static_assert(rfl::WireTypeInfo<MultiLit>::is_literal);
static_assert(!rfl::WireTypeInfo<MultiLit>::is_struct);

// Arrays, fixed arrays, spans, C arrays, and structural sequence containers
static_assert(rfl::is_wire_array_v<std::vector<std::string>>);
static_assert(std::is_same_v<rfl::WireTypeInfo<std::vector<std::string>>::ElementType,
                             std::string>);
static_assert(rfl::WireTypeInfo<std::vector<std::string>>::element_kind ==
              rfl::WireTypeKind::String);
static_assert(rfl::WireTypeInfo<std::vector<bool>>::is_array);
static_assert(rfl::WireTypeInfo<std::vector<bool>>::element_kind ==
              rfl::WireTypeKind::Boolean);
static_assert(
    rfl::WireTypeInfo<std::vector<std::optional<SampleScopedEnum>>>::element_kind ==
    rfl::WireTypeKind::Enum);
static_assert(
    std::is_same_v<
        rfl::WireTypeInfo<std::vector<std::optional<SampleScopedEnum>>>::ElementValueType,
        SampleScopedEnum>);
static_assert(rfl::WireTypeInfo<std::vector<MultiLit>>::element_kind ==
              rfl::WireTypeKind::Literal);
static_assert(rfl::WireTypeInfo<std::vector<ReadonlyFallback>>::element_kind ==
              rfl::WireTypeKind::Struct);
static_assert(rfl::WireTypeInfo<std::vector<std::vector<int>>>::element_kind ==
              rfl::WireTypeKind::Array);

static_assert(rfl::WireTypeInfo<std::array<int, 4>>::is_array);
static_assert(rfl::WireTypeInfo<std::array<int, 4>>::has_fixed_size);
static_assert(rfl::WireTypeInfo<std::array<int, 4>>::fixed_size == 4u);
static_assert(rfl::WireTypeInfo<std::array<int, 4>>::element_kind ==
              rfl::WireTypeKind::Integer);

static_assert(rfl::WireTypeInfo<std::span<const double>>::is_array);
static_assert(!rfl::WireTypeInfo<std::span<const double>>::has_fixed_size);
static_assert(rfl::WireTypeInfo<std::span<const double>>::element_kind ==
              rfl::WireTypeKind::Floating);
static_assert(rfl::WireTypeInfo<std::span<int, 3>>::has_fixed_size);
static_assert(rfl::WireTypeInfo<std::span<int, 3>>::fixed_size == 3u);

static_assert(rfl::WireTypeInfo<int[5]>::is_array);
static_assert(rfl::WireTypeInfo<int[5]>::has_fixed_size);
static_assert(rfl::WireTypeInfo<int[5]>::fixed_size == 5u);
static_assert(rfl::WireTypeInfo<int[5]>::element_kind ==
              rfl::WireTypeKind::Integer);
static_assert(rfl::WireTypeInfo<rfl::internal::Array<int[4]>>::is_array);
static_assert(rfl::WireTypeInfo<rfl::internal::Array<int[4]>>::fixed_size == 4u);
static_assert(rfl::WireTypeInfo<rfl::internal::Array<int[2][3]>>::element_kind ==
              rfl::WireTypeKind::Array);

static_assert(rfl::WireTypeInfo<std::deque<int>>::is_array);
static_assert(rfl::WireTypeInfo<std::deque<int>>::element_kind ==
              rfl::WireTypeKind::Integer);
static_assert(rfl::WireTypeInfo<std::list<std::string>>::is_array);
static_assert(rfl::WireTypeInfo<std::forward_list<double>>::element_kind ==
              rfl::WireTypeKind::Floating);
static_assert(rfl::WireTypeInfo<std::set<std::string>>::element_kind ==
              rfl::WireTypeKind::String);
static_assert(rfl::WireTypeInfo<std::unordered_set<int>>::element_kind ==
              rfl::WireTypeKind::Integer);
// Non-string maps and multimaps serialize as arrays of [key, value] pairs.
static_assert(rfl::WireTypeInfo<std::map<int, std::string>>::is_array);
static_assert(!rfl::WireTypeInfo<std::map<int, std::string>>::is_map);
static_assert(rfl::WireTypeInfo<std::map<int, std::string>>::element_kind ==
              rfl::WireTypeKind::Tuple);
static_assert(rfl::WireTypeInfo<std::unordered_map<int, double>>::is_array);
static_assert(rfl::WireTypeInfo<std::multimap<std::string, int>>::is_array);
static_assert(!rfl::WireTypeInfo<std::multimap<std::string, int>>::is_map);

// Tuples
static_assert(rfl::WireTypeInfo<std::tuple<int, std::string>>::is_tuple);
static_assert(rfl::WireTypeInfo<std::tuple<int, std::string>>::fixed_size == 2u);
static_assert(rfl::WireTypeInfo<rfl::Tuple<int, double, bool>>::is_tuple);
static_assert(rfl::WireTypeInfo<rfl::Tuple<int, double, bool>>::fixed_size == 3u);
static_assert(rfl::WireTypeInfo<std::pair<std::string, int>>::is_tuple);
static_assert(rfl::WireTypeInfo<std::pair<std::string, int>>::fixed_size == 2u);

// String-keyed maps (rfl::Object, rfl::ExtraFields, std::map/unordered_map<string, V>)
static_assert(rfl::is_wire_map_v<rfl::Object<int>>);
static_assert(rfl::is_rfl_object_v<rfl::Object<int>>);
static_assert(rfl::WireTypeInfo<rfl::Object<int>>::is_object_like);
static_assert(!rfl::WireTypeInfo<rfl::Object<int>>::is_struct);
static_assert(std::is_same_v<rfl::WireTypeInfo<rfl::Object<int>>::KeyType,
                             std::string>);
static_assert(rfl::WireTypeInfo<rfl::Object<int>>::element_kind ==
              rfl::WireTypeKind::Integer);

static_assert(rfl::is_wire_map_v<rfl::ExtraFields<std::string>>);
static_assert(rfl::WireTypeInfo<rfl::ExtraFields<std::string>>::is_extra_fields);
static_assert(rfl::WireTypeInfo<rfl::ExtraFields<std::string>>::element_kind ==
              rfl::WireTypeKind::String);

static_assert(rfl::is_wire_map_v<std::map<std::string, double>>);
static_assert(!rfl::is_rfl_object_v<std::map<std::string, double>>);
static_assert(rfl::WireTypeInfo<std::map<std::string, double>>::is_object_like);
static_assert(rfl::WireTypeInfo<std::map<std::string, double>>::element_kind ==
              rfl::WireTypeKind::Floating);
static_assert(rfl::is_wire_map_v<std::unordered_map<std::string, PlainBase>>);
static_assert(
    rfl::WireTypeInfo<std::unordered_map<std::string, PlainBase>>::element_kind ==
    rfl::WireTypeKind::Struct);

// Reflected structs, NamedTuple, Pick/Omit/Extend, Readonly
using SampleOmit = rfl::Omit<PlainBase, "enabled">;
using SampleExtend = rfl::Extend<PlainBase, rfl::Field<"tag", std::string>>;

static_assert(rfl::is_reflected_struct_v<PlainBase>);
static_assert(rfl::is_reflected_struct_v<EmptyDto>);
static_assert(!rfl::is_named_tuple_v<PlainBase>);
static_assert(rfl::is_reflected_struct_v<UnderlyingPick>);
static_assert(rfl::is_named_tuple_v<UnderlyingPick>);
static_assert(rfl::is_reflected_struct_v<SampleOmit>);
static_assert(rfl::is_named_tuple_v<SampleOmit>);
static_assert(rfl::is_reflected_struct_v<SampleExtend>);
static_assert(rfl::is_named_tuple_v<SampleExtend>);
static_assert(rfl::is_reflected_struct_v<ReadonlyFallback>);
static_assert(rfl::is_named_tuple_v<ReadonlyFallback>);
static_assert(rfl::WireTypeInfo<ReadonlyFallback>::is_readonly);
static_assert(!rfl::WireTypeInfo<UnderlyingPick>::is_readonly);
static_assert(rfl::WireTypeInfo<ReadonlyFallback>::is_object_like);

// Variants & Any
static_assert(rfl::WireTypeInfo<std::variant<int, std::string>>::is_variant);
static_assert(!rfl::WireTypeInfo<std::variant<int, std::string>>::is_tagged_union);
static_assert(rfl::WireTypeInfo<rfl::Variant<int, bool>>::is_variant);
using SampleTagged = rfl::TaggedUnion<"kind", PlainBase, EmptyDto>;
static_assert(rfl::WireTypeInfo<SampleTagged>::is_variant);
static_assert(rfl::WireTypeInfo<SampleTagged>::is_tagged_union);
static_assert(rfl::WireTypeInfo<SampleTagged>::discriminator == "kind");
static_assert(rfl::WireTypeInfo<rfl::Result<int>>::is_variant);

static_assert(rfl::WireTypeInfo<rfl::Generic>::is_any);
static_assert(rfl::WireTypeInfo<rfl::Generic>::is_generic);
static_assert(!rfl::WireTypeInfo<rfl::Generic>::is_struct);
static_assert(rfl::WireTypeInfo<rfl::json::Raw>::is_any);
static_assert(rfl::WireTypeInfo<rfl::json::Raw>::is_raw_json);
static_assert(!rfl::WireTypeInfo<rfl::json::Raw>::is_struct);
static_assert(rfl::WireTypeInfo<ValidatedGenericObj>::is_any);
static_assert(rfl::WireTypeInfo<ValidatedGenericObj>::is_generic);

// Transparent wrapper unwrapping (optional, Omittable, Present, Validator, Box, Ref, reference_wrapper)
static_assert(rfl::WireTypeInfo<std::optional<int>>::is_integer);
static_assert(rfl::WireTypeInfo<rfl::Omittable<std::string>>::is_string);
static_assert(rfl::WireTypeInfo<rfl::Present<std::optional<PlainBase>>>::is_struct);
static_assert(rfl::WireTypeInfo<BoundedPort>::is_integer);
static_assert(rfl::WireTypeInfo<rfl::Box<PlainBase>>::is_struct);
static_assert(
    rfl::WireTypeInfo<rfl::Box<std::string, rfl::Copyability::COPYABLE>>::is_string);
static_assert(rfl::WireTypeInfo<rfl::Ref<std::vector<int>>>::is_array);
static_assert(rfl::WireTypeInfo<std::reference_wrapper<PlainBase>>::is_struct);
static_assert(rfl::FieldTypeInfo<rfl::Box<std::optional<int>>>::nullable);
static_assert(rfl::FieldTypeInfo<rfl::Box<std::optional<int>>>::presence ==
              rfl::FieldPresence::Required);
static_assert(!rfl::FieldTypeInfo<rfl::Box<int>>::nullable);
static_assert(rfl::FieldTypeInfo<rfl::Ref<int>>::presence ==
              rfl::FieldPresence::Required);

// Custom ReflectionType / Reflector vs opaque / unsupported types
static_assert(rfl::WireTypeInfo<CustomStringId>::is_string);
static_assert(rfl::WireTypeInfo<CustomStringId>::uses_custom_reflection);
static_assert(!rfl::is_reflected_struct_v<CustomStringId>);

static_assert(rfl::WireTypeInfo<ExternalPoint>::is_struct);
static_assert(rfl::WireTypeInfo<ExternalPoint>::uses_custom_reflection);
static_assert(
    std::is_same_v<rfl::WireTypeInfo<ExternalPoint>::ReflectedType,
                   rfl::Reflector<ExternalPoint>::ReflType>);

static_assert(rfl::WireTypeInfo<TrulyOpaqueClass>::is_unknown);
static_assert(!rfl::is_reflected_struct_v<TrulyOpaqueClass>);
static_assert(rfl::WireTypeInfo<CyclicReflA>::is_unknown);
static_assert(rfl::WireTypeInfo<SampleUnion>::is_unknown);
static_assert(rfl::WireTypeInfo<std::chrono::milliseconds>::is_unknown);
static_assert(!rfl::is_reflected_struct_v<std::chrono::milliseconds>);
static_assert(rfl::WireTypeInfo<int*>::is_unknown);
static_assert(rfl::WireTypeInfo<void>::is_unknown);

// Simulated protocol catalog value-type mapper built solely on public
// rfl::WireTypeInfo (zero private container/literal/struct trait detectors).
template <class ValidatedT, class ValueT>
constexpr std::string_view format_catalog_value_type() noexcept {
  using V = std::remove_cvref_t<ValidatedT>;
  using W = rfl::WireTypeInfo<ValueT>;
  if constexpr (std::is_same_v<V, ValidatedGenericObj>) {
    return "Object";
  } else if constexpr (W::is_any) {
    return "Any";
  } else if constexpr (W::is_boolean) {
    return "Boolean";
  } else if constexpr (W::is_number) {
    return "Number";
  } else if constexpr (W::is_string || W::is_enum || W::is_literal) {
    return "String";
  } else if constexpr (W::is_array) {
    if constexpr (W::element_kind == rfl::WireTypeKind::String ||
                  W::element_kind == rfl::WireTypeKind::Enum ||
                  W::element_kind == rfl::WireTypeKind::Literal) {
      return "Array<String>";
    } else {
      return "Array<Object>";
    }
  } else if constexpr (W::is_object_like) {
    return "Object";
  } else {
    return "Any";
  }
}

TEST(json, wire_type_info_and_field_info_wire_summary) {
  std::vector<std::pair<std::string, rfl::WireTypeSummary>> recorded;
  std::vector<std::pair<std::string, std::string>> catalog_types;
  int nested_struct_fields = 0;

  rfl::for_each_field<WireShowcaseDto>([&](const auto& _fd) {
    using Desc = std::remove_cvref_t<decltype(_fd)>;
    EXPECT_EQ(_fd.wire_type.kind, Desc::wire_type_kind);
    EXPECT_EQ(_fd.wire_type.element_kind, Desc::element_wire_type_kind);
    recorded.emplace_back(std::string(_fd.name), _fd.wire_type);
    catalog_types.emplace_back(
        std::string(_fd.name),
        std::string(format_catalog_value_type<typename Desc::ValidatedType,
                                              typename Desc::ValueType>()));
    if constexpr (Desc::WireInfo::is_struct) {
      rfl::for_each_field<typename Desc::WireInfo::ReflectedType>(
          [&](const auto&) { ++nested_struct_fields; });
    }
  });

  ASSERT_EQ(recorded.size(), 18u);
  EXPECT_EQ(recorded[0].second.kind, rfl::WireTypeKind::Boolean);
  EXPECT_EQ(recorded[1].second.kind, rfl::WireTypeKind::Integer);
  EXPECT_TRUE(recorded[1].second.is_signed_integer);
  EXPECT_TRUE(recorded[1].second.is_number());
  EXPECT_EQ(recorded[2].second.kind, rfl::WireTypeKind::Integer);
  EXPECT_TRUE(recorded[2].second.is_unsigned_integer);
  EXPECT_EQ(recorded[3].second.kind, rfl::WireTypeKind::Floating);
  EXPECT_TRUE(recorded[3].second.is_number());
  EXPECT_EQ(recorded[4].second.kind, rfl::WireTypeKind::String);
  EXPECT_EQ(recorded[5].second.kind, rfl::WireTypeKind::Bytes);
  EXPECT_EQ(recorded[6].second.kind, rfl::WireTypeKind::Enum);
  EXPECT_EQ(recorded[7].second.kind, rfl::WireTypeKind::Literal);
  EXPECT_EQ(recorded[8].second.kind, rfl::WireTypeKind::Array);
  EXPECT_EQ(recorded[8].second.element_kind, rfl::WireTypeKind::String);
  EXPECT_EQ(recorded[9].second.kind, rfl::WireTypeKind::Array);
  EXPECT_EQ(recorded[9].second.element_kind, rfl::WireTypeKind::Struct);
  EXPECT_EQ(recorded[10].second.kind, rfl::WireTypeKind::Array);
  EXPECT_EQ(recorded[10].second.element_kind, rfl::WireTypeKind::Integer);
  EXPECT_TRUE(recorded[10].second.has_fixed_size);
  EXPECT_EQ(recorded[10].second.fixed_size, 3u);
  EXPECT_EQ(recorded[11].second.kind, rfl::WireTypeKind::Map);
  EXPECT_EQ(recorded[11].second.element_kind, rfl::WireTypeKind::Integer);
  EXPECT_TRUE(recorded[11].second.is_rfl_object);
  EXPECT_TRUE(recorded[11].second.is_object_like());
  EXPECT_EQ(recorded[12].second.kind, rfl::WireTypeKind::Struct);
  EXPECT_EQ(recorded[13].second.kind, rfl::WireTypeKind::String);
  EXPECT_EQ(recorded[14].second.kind, rfl::WireTypeKind::Struct);
  EXPECT_TRUE(recorded[14].second.is_named_tuple);
  EXPECT_TRUE(recorded[14].second.is_readonly);
  EXPECT_EQ(recorded[15].second.kind, rfl::WireTypeKind::Variant);
  EXPECT_TRUE(recorded[15].second.is_tagged_union);
  EXPECT_EQ(recorded[16].second.kind, rfl::WireTypeKind::Any);
  EXPECT_TRUE(recorded[16].second.is_generic);
  EXPECT_EQ(recorded[17].second.kind, rfl::WireTypeKind::Any);
  EXPECT_TRUE(recorded[17].second.is_generic);

  // boxed_sub (PlainBase: 2 fields) + ro_view (UnderlyingPick: 1 field) = 3.
  EXPECT_EQ(nested_struct_fields, 3);

  // Verify catalog value-type mapping (custom exporter with 0 private traits).
  EXPECT_EQ(catalog_types[0], std::make_pair(std::string("flag"), std::string("Boolean")));
  EXPECT_EQ(catalog_types[1], std::make_pair(std::string("signed_num"), std::string("Number")));
  EXPECT_EQ(catalog_types[3], std::make_pair(std::string("ratio"), std::string("Number")));
  EXPECT_EQ(catalog_types[4], std::make_pair(std::string("label"), std::string("String")));
  EXPECT_EQ(catalog_types[6], std::make_pair(std::string("mode"), std::string("String")));
  EXPECT_EQ(catalog_types[7], std::make_pair(std::string("state"), std::string("String")));
  EXPECT_EQ(catalog_types[8], std::make_pair(std::string("opt_names"), std::string("Array<String>")));
  EXPECT_EQ(catalog_types[9], std::make_pair(std::string("items"), std::string("Array<Object>")));
  EXPECT_EQ(catalog_types[11], std::make_pair(std::string("counts"), std::string("Object")));
  EXPECT_EQ(catalog_types[12], std::make_pair(std::string("boxed_sub"), std::string("Object")));
  EXPECT_EQ(catalog_types[14], std::make_pair(std::string("ro_view"), std::string("Object")));
  EXPECT_EQ(catalog_types[16], std::make_pair(std::string("raw_obj"), std::string("Object")));
  EXPECT_EQ(catalog_types[17], std::make_pair(std::string("dyn_any"), std::string("Any")));

  // Verify ExternalPoint's ReflectedType can be traversed with for_each_field.
  int ext_fields = 0;
  rfl::for_each_field<rfl::WireTypeInfo<ExternalPoint>::ReflectedType>(
      [&](const auto& _fd) {
        ++ext_fields;
        EXPECT_EQ(_fd.wire_type.kind, rfl::WireTypeKind::Integer);
      });
  EXPECT_EQ(ext_fields, 2);

  // Verify rfl::internal::Array<int[3]> inside a NamedTuple reports fixed-size
  // Array<Integer>.
  using CArrayNT = rfl::NamedTuple<rfl::Field<"arr", rfl::internal::Array<int[3]>>>;
  rfl::for_each_field<CArrayNT>([](const auto& _fd) {
    EXPECT_EQ(_fd.name, "arr");
    EXPECT_EQ(_fd.wire_type.kind, rfl::WireTypeKind::Array);
    EXPECT_EQ(_fd.wire_type.element_kind, rfl::WireTypeKind::Integer);
    EXPECT_TRUE(_fd.wire_type.has_fixed_size);
    EXPECT_EQ(_fd.wire_type.fixed_size, 3u);
  });
}

}  // namespace test_introspect
