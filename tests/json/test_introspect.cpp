#include <gtest/gtest.h>

#include <array>
#include <memory>
#include <optional>
#include <rfl/AddStructName.hpp>
#include <rfl/Attribute.hpp>
#include <rfl/Commented.hpp>
#include <rfl/DefaultIfMissing.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/Deprecated.hpp>
#include <rfl/Description.hpp>
#include <rfl/ExtraFields.hpp>
#include <rfl/Flatten.hpp>
#include <rfl/Metadata.hpp>
#include <rfl/NoOptionals.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Positional.hpp>
#include <rfl/Present.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/Rename.hpp>
#include <rfl/SchemaName.hpp>
#include <rfl/Short.hpp>
#include <rfl/Size.hpp>
#include <rfl/Skip.hpp>
#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/Validator.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/introspect.hpp>
#include <rfl/json/Raw.hpp>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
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

struct RawObjConstraint {
  static rfl::Result<rfl::json::Raw> validate(rfl::json::Raw _raw) noexcept {
    return _raw;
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

using ValidatedRawObj = rfl::Validator<rfl::json::Raw, RawObjConstraint>;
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
  rfl::Present<std::optional<ValidatedRawObj>> present_nullable_raw;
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
      EXPECT_TRUE((std::is_same_v<ValT, rfl::json::Raw>));
      EXPECT_TRUE((std::is_same_v<ValidatedT, ValidatedRawObj>));
      EXPECT_TRUE((std::is_same_v<Constraints, std::tuple<RawObjConstraint>>));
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
    EXPECT_EQ(_fd.presence, rfl::FieldPresence::Required);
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

}  // namespace test_introspect
