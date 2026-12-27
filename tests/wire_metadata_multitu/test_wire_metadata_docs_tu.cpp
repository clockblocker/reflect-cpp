#include <gtest/gtest.h>

#include <array>
#include <rfl/Deprecated.hpp>
#include <rfl/Description.hpp>
#include <rfl/Documentation.hpp>
#include <rfl/EnumNames.hpp>
#include <rfl/Metadata.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/SchemaName.hpp>
#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/WireMetadata.hpp>
#include <rfl/json.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "wire_meta_docs_fixture_docs.hpp"
#include "wire_meta_docs_fixture_dto.hpp"

namespace test_wire_meta_docs {

// Mixed DTO: WireMetadata + legacy Metadata + inline wrappers + Documentation
// + optional SchemaName (and another without SchemaName).
struct MixedPrecedenceDto {
  rfl::Description<"Inline alpha desc", int> alpha = 1;
  rfl::Deprecated<"Inline old beta", "Inline beta desc", int> beta = 2;
  int gamma = 3;
  int delta = 4;
};

struct LegacyWireSwapDto {
  int left = 10;
  int right = 20;
};

struct AgreeingWireAndLegacyDto {
  int port = 4455;
};

struct NullCatalogFallbackDto {
  int x = 1;
};

struct ConstexprOverridesRuntimeLegacyDto {
  int value = 42;
};

struct ReadonlyFallbackTarget {
  int count = 0;
};
using ReadonlyFallbackNT = rfl::named_tuple_t<ReadonlyFallbackTarget>;
using ReadonlyFallbackDto = rfl::Readonly<ReadonlyFallbackTarget>;

struct OptInSchemaNamedDto {
  int code = 200;
};

struct LocalCatalog {};

struct DanglingFieldDocProvider {};

struct NonStaticDocProvider {
  std::string_view description = "ignored non-static";
  rfl::FieldDoc fields[1] = {{"a", "ignored"}};
};

template <class T>
struct PartialLegacyMetaDto {
  T value = {};
  T local = {};
};

enum class PartialOverrideCode { first_item, second_item };

template <class E>
inline constexpr bool is_partial_override_code_v =
    std::is_same_v<E, PartialOverrideCode>;

}  // namespace test_wire_meta_docs

template <>
struct rfl::WireMetadata<test_wire_meta_docs::MixedPrecedenceDto> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "alpha", .rename = "alphaWire"},
      {.name = "delta", .skip_write = true},
  };
};

template <>
struct rfl::Metadata<test_wire_meta_docs::MixedPrecedenceDto> {
  static constexpr std::string_view description = "Legacy struct description.";
  static constexpr std::array<rfl::FieldMeta, 3> fields = {{
      {.name = "alpha",
       .description = "Legacy alpha desc",
       .deprecation_message = "Legacy alpha dep"},
      {.name = "beta", .description = "Legacy beta desc"},
      {.name = "gamma",
       .description = "Legacy gamma desc",
       .default_if_missing = true},
  }};
};

template <>
struct rfl::Documentation<test_wire_meta_docs::MixedPrecedenceDto,
                          test_wire_meta_docs::LocalCatalog> {
  static constexpr std::string_view description = "Catalog struct description.";
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "alpha", .description = "Catalog alpha desc"},
      {.name = "beta", .deprecation_message = "Catalog beta dep"},
  };
};

// Legacy Metadata owns swap renames + old prose; LocalCatalog provides new
// prose under CatalogDocsOnly without touching wire renames.
template <>
struct rfl::Metadata<test_wire_meta_docs::LegacyWireSwapDto> {
  static constexpr std::string_view description = "Legacy swap prose.";
  static constexpr std::array<rfl::FieldMeta, 2> fields = {{
      {.name = "left", .description = "Legacy left", .rename = "right"},
      {.name = "right", .description = "Legacy right", .rename = "left"},
  }};
};

template <>
struct rfl::Documentation<test_wire_meta_docs::LegacyWireSwapDto,
                          test_wire_meta_docs::LocalCatalog> {
  static constexpr std::string_view description = "Catalog swap prose.";
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "left", .description = "Catalog C++ left (wire right)"},
      {.name = "right", .description = "Catalog C++ right (wire left)"},
  };
};

// Agreeing WireMetadata + Metadata (identical rename and identical
// struct default_if_missing) must compile without conflict.
template <>
struct rfl::WireMetadata<test_wire_meta_docs::AgreeingWireAndLegacyDto> {
  static constexpr bool default_if_missing = true;
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "port", .rename = "listenPort"},
  };
};

template <>
struct rfl::Metadata<test_wire_meta_docs::AgreeingWireAndLegacyDto> {
  static constexpr bool default_if_missing = true;
  static constexpr std::array<rfl::FieldMeta, 1> fields = {{
      {.name = "port", .description = "Listen port", .rename = "listenPort"},
  }};
};

// Null catalog description safely falls back to legacy Metadata description.
template <>
struct rfl::Metadata<test_wire_meta_docs::NullCatalogFallbackDto> {
  static constexpr std::string_view description = "Legacy fallback desc";
};

template <>
struct rfl::Documentation<test_wire_meta_docs::NullCatalogFallbackDto,
                          test_wire_meta_docs::LocalCatalog> {
  static constexpr const char* description = nullptr;
};

// Constexpr catalog description overrides runtime-only legacy Metadata
// description cleanly inside consteval without triggering non-constexpr errors.
template <>
struct rfl::Metadata<test_wire_meta_docs::ConstexprOverridesRuntimeLegacyDto> {
  static std::string description() { return "Runtime legacy description"; }
};

template <>
struct rfl::Documentation<
    test_wire_meta_docs::ConstexprOverridesRuntimeLegacyDto,
    test_wire_meta_docs::LocalCatalog> {
  static constexpr std::string_view description =
      "Constexpr catalog overrides runtime legacy";
};

// Readonly fallback: Documentation + SchemaName on underlying NamedTupleType.
template <>
struct rfl::SchemaName<test_wire_meta_docs::ReadonlyFallbackNT> {
  static constexpr std::string_view value = "ReadonlyFallbackNamed";
};

template <>
struct rfl::Documentation<test_wire_meta_docs::ReadonlyFallbackNT,
                          test_wire_meta_docs::LocalCatalog> {
  static constexpr std::string_view description =
      "Fallback NT description for Readonly.";
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "count", .description = "Fallback NT count field."},
  };
};

// Opt-in SchemaName alongside WireMetadata + Documentation.
template <>
struct rfl::SchemaName<test_wire_meta_docs::OptInSchemaNamedDto> {
  static constexpr std::string_view value = "CustomOptInCode";
};

template <>
struct rfl::WireMetadata<test_wire_meta_docs::OptInSchemaNamedDto> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "code", .rename = "statusCode"},
  };
};

template <>
struct rfl::Documentation<test_wire_meta_docs::OptInSchemaNamedDto,
                          test_wire_meta_docs::LocalCatalog> {
  static constexpr std::string_view description = "Status code envelope.";
  static constexpr rfl::FieldDoc fields[] = {
      {.name = "code", .description = "HTTP/RPC numeric status code."},
  };
};

template <>
struct rfl::Documentation<test_wire_meta_docs::DanglingFieldDocProvider,
                          test_wire_meta_docs::LocalCatalog> {
  static std::vector<rfl::FieldDoc> fields() { return {{"a", "dangling"}}; }
};

template <class T>
struct rfl::Metadata<test_wire_meta_docs::PartialLegacyMetaDto<T>> {
  static constexpr rfl::FieldMeta fields[] = {
      {.name = "value",
       .description = "Legacy partial unbounded fields[] desc.",
       .rename = (sizeof(T) == 4U ? "legacyWord" : "legacyWide")},
      {.name = "local", .skip_write = true},
  };
};

template <class E>
  requires test_wire_meta_docs::is_partial_override_code_v<E>
struct rfl::EnumNames<E> {
  static constexpr rfl::EnumOverride<E> overrides[] = {
      {E::first_item, "first-override"},
  };
};

template <>
struct rfl::SchemaName<test_wire_meta_docs::ExternalCharArrayDto> {
  static const char value[];
};

namespace test_wire_meta_docs {

namespace {

// Compile-time checks proving zero-allocation consteval use of wire_metadata,
// constexpr_struct_description, constexpr_field_docs, and constexpr_field_doc
// (with swap-safe lookup and Flatten<Selector> fallback).
constexpr auto kSharedDoc0 =
    rfl::constexpr_field_doc<SharedWireDto, rfl::CatalogDocs<FixtureCatalog>,
                             0>("maxClients", "max_clients");
constexpr auto kSharedDoc1 =
    rfl::constexpr_field_doc<SharedWireDto, rfl::CatalogDocs<FixtureCatalog>,
                             1>("display_name", "display_name");
static_assert(kSharedDoc0.has_value() &&
              kSharedDoc0->description == "Maximum simultaneous clients.");
static_assert(kSharedDoc1.has_value() &&
              kSharedDoc1->description == "Human-readable node label." &&
              kSharedDoc1->deprecation_message == "Use node_title instead.");

constexpr auto kSwapDoc0 =
    rfl::constexpr_field_doc<SwapRenameDto, rfl::CatalogDocs<FixtureCatalog>,
                             0>("b", "a");
constexpr auto kSwapDoc1 =
    rfl::constexpr_field_doc<SwapRenameDto, rfl::CatalogDocs<FixtureCatalog>,
                             1>("a", "b");
static_assert(kSwapDoc0.has_value() &&
              kSwapDoc0->description == "Doc for C++ member a (wire b).");
static_assert(kSwapDoc1.has_value() &&
              kSwapDoc1->description == "Doc for C++ member b (wire a).");

constexpr auto kFlatDoc0 =
    rfl::constexpr_field_doc<FlattenedRequestDto,
                             rfl::CatalogDocs<FixtureCatalog>, 0>("inputName",
                                                                  "input_name");
constexpr auto kFlatDoc1 =
    rfl::constexpr_field_doc<FlattenedRequestDto,
                             rfl::CatalogDocs<FixtureCatalog>, 1>("inputUuid",
                                                                  "input_uuid");
constexpr auto kFlatDoc2 =
    rfl::constexpr_field_doc<FlattenedRequestDto,
                             rfl::CatalogDocs<FixtureCatalog>, 2>("enabled",
                                                                  "enabled");
static_assert(kFlatDoc0.has_value() &&
              kFlatDoc0->description == "Reusable selector input name.");
static_assert(kFlatDoc1.has_value() &&
              kFlatDoc1->description == "Reusable selector input UUID.");
static_assert(kFlatDoc2.has_value() &&
              kFlatDoc2->description == "Whether the target is enabled.");

constexpr auto kFlatOvrDoc0 =
    rfl::constexpr_field_doc<FlattenedOverrideDto,
                             rfl::CatalogDocs<FixtureCatalog>, 0>("input_name",
                                                                  "input_name");
constexpr auto kFlatOvrDoc1 =
    rfl::constexpr_field_doc<FlattenedOverrideDto,
                             rfl::CatalogDocs<FixtureCatalog>, 1>("input_uuid",
                                                                  "input_uuid");
static_assert(kFlatOvrDoc0.has_value() &&
              kFlatOvrDoc0->description == "Overridden outer input name.");
static_assert(kFlatOvrDoc1.has_value() &&
              kFlatOvrDoc1->description == "Reusable selector input UUID.");

static_assert(rfl::has_wire_metadata_v<SharedWireDto>);
static_assert(rfl::wire_metadata<SharedWireDto>().size() == 3);
static_assert(rfl::wire_metadata<SharedWireDto>()[0].rename == "maxClients");
static_assert(rfl::wire_struct_default_if_missing_v<StructDefaultDto>);
static_assert(rfl::struct_default_if_missing_v<StructDefaultDto>);
static_assert(
    rfl::constexpr_struct_description<SharedWireDto,
                                      rfl::CatalogDocs<FixtureCatalog>>() ==
    "Fixture catalog description for SharedWireDto.");
static_assert(
    rfl::constexpr_struct_description<SharedWireDto, rfl::NoDocs>().empty());
static_assert(
    rfl::constexpr_struct_description<SharedWireDto>().empty());
static_assert(
    rfl::constexpr_field_docs<SharedWireDto,
                              rfl::CatalogDocs<FixtureCatalog>>()
        .size() == 3);
static_assert(
    rfl::constexpr_struct_description<NullCatalogFallbackDto,
                                      rfl::CatalogDocs<LocalCatalog>>() ==
    "Legacy fallback desc");
static_assert(
    rfl::constexpr_struct_description<NullCatalogFallbackDto,
                                      rfl::CatalogDocsOnly<LocalCatalog>>()
        .empty());
static_assert(
    rfl::constexpr_struct_description<ConstexprOverridesRuntimeLegacyDto,
                                      rfl::CatalogDocs<LocalCatalog>>() ==
    "Constexpr catalog overrides runtime legacy");

// Concept checks: dangling owning-by-value fields() and non-static members.
static_assert(rfl::has_field_docs_v<DanglingFieldDocProvider,
                                    rfl::CatalogDocs<LocalCatalog>>);
static_assert(!rfl::has_borrowed_field_docs_v<DanglingFieldDocProvider,
                                              rfl::CatalogDocs<LocalCatalog>>);
static_assert(
    !rfl::has_field_docs_v<NonStaticDocProvider,
                           rfl::CatalogDocs<LocalCatalog>>);
static_assert(
    !rfl::has_struct_doc_v<NonStaticDocProvider,
                           rfl::CatalogDocs<LocalCatalog>>);

// CatalogDocs / NoDocs are pure marker processors preserving single-owner
// RecordSlots bindings and identical processed named tuples.
static_assert(
    rfl::Processors<rfl::CatalogDocs<FixtureCatalog>>::preserves_bindings);
static_assert(rfl::Processors<rfl::NoDocs>::preserves_bindings);
static_assert(
    std::is_same_v<
        rfl::internal::processed_t<
            SharedWireDto, rfl::Processors<rfl::SnakeCaseToCamelCase,
                                           rfl::CatalogDocs<FixtureCatalog>>>,
        rfl::internal::processed_t<SharedWireDto,
                                   rfl::Processors<rfl::SnakeCaseToCamelCase>>>);
static_assert(
    std::is_same_v<
        rfl::internal::processed_t<
            SharedWireDto, rfl::Processors<rfl::SnakeCaseToCamelCase,
                                           rfl::NoDocs>>,
        rfl::internal::processed_t<SharedWireDto,
                                   rfl::Processors<rfl::SnakeCaseToCamelCase>>>);

// SchemaName stays optional.
static_assert(!rfl::internal::has_schema_name_v<SharedWireDto>);
static_assert(rfl::internal::has_schema_name_v<OptInSchemaNamedDto>);

}  // namespace

TEST(json, wire_metadata_and_docs_multi_tu_odr_and_include_order) {
  const auto rt = collect_runtime_tu_snapshot();
  EXPECT_TRUE(rt.codecs_and_projections_ok);

  // Runtime TU (without docs header) and Exporter TU (with docs header) MUST
  // produce byte-identical undocumented schemas and JSON!
  EXPECT_EQ(rt.shared_json, rfl::json::write(SharedWireDto{}));
  EXPECT_EQ(rt.shared_schema, rfl::json::to_schema<SharedWireDto>());
  EXPECT_EQ(rt.swap_json, rfl::json::write(SwapRenameDto{}));
  EXPECT_EQ(rt.swap_schema, rfl::json::to_schema<SwapRenameDto>());
  EXPECT_EQ(
      rt.flattened_schema,
      (rfl::json::to_schema<FlattenedRequestDto, rfl::SnakeCaseToCamelCase>()));
  EXPECT_EQ(rt.out_of_line_schema, rfl::json::to_schema<OutOfLineProseDto>());

  // Undocumented input schema keeps write_secret (skip_write-only, required on
  // read), omits runtime_counter (skip_read+skip_write), and leaks ZERO prose!
  EXPECT_NE(rt.shared_schema.find(R"("maxClients")"), std::string::npos);
  EXPECT_EQ(rt.shared_schema.find(R"("max_clients")"), std::string::npos);
  EXPECT_NE(rt.shared_schema.find(R"("write_secret")"), std::string::npos);
  EXPECT_EQ(rt.shared_schema.find(R"("runtime_counter")"), std::string::npos);
  constexpr auto kOutPolicy = rfl::parsing::schema::Policy{
      .direction = rfl::parsing::schema::DirectionMode::output};
  const auto shared_out_schema = rfl::json::to_schema_internal_schema(
      rfl::schema::make_with_policy<kOutPolicy, SharedWireDto>(),
      rfl::json::WriteFlags{});
  EXPECT_EQ(shared_out_schema.find(R"("write_secret")"), std::string::npos);
  EXPECT_EQ(shared_out_schema.find(R"("runtime_counter")"), std::string::npos);
  EXPECT_EQ(rt.shared_schema.find("Fixture catalog description"),
            std::string::npos);
  EXPECT_EQ(rt.shared_schema.find("Maximum simultaneous clients"),
            std::string::npos);

  // Reverse include-order TU must match Exporter TU byte-for-byte for BOTH
  // undocumented and documented outputs!
  const auto ord = collect_reverse_include_order_snapshot();
  EXPECT_EQ(ord.shared_undoc_schema, rt.shared_schema);
  EXPECT_EQ(
      ord.shared_doc_schema,
      (rfl::json::to_schema<SharedWireDto, rfl::CatalogDocs<FixtureCatalog>>()));
  EXPECT_EQ(
      ord.swap_doc_schema,
      (rfl::json::to_schema<SwapRenameDto, rfl::CatalogDocs<FixtureCatalog>>()));
  EXPECT_EQ(ord.out_of_line_doc_schema,
            (rfl::json::to_schema<OutOfLineProseDto,
                                  rfl::CatalogDocs<FixtureCatalog>>()));
}

TEST(json, wire_metadata_and_docs_catalog_out_of_line_swap_and_flatten) {
  // 1. CatalogDocs vs AltCatalog on the same DTO.
  const auto fix_schema =
      rfl::json::to_schema<SharedWireDto, rfl::CatalogDocs<FixtureCatalog>>();
  EXPECT_NE(
      fix_schema.find("Fixture catalog description for SharedWireDto."),
      std::string::npos)
      << fix_schema;
  EXPECT_NE(fix_schema.find("Maximum simultaneous clients."), std::string::npos)
      << fix_schema;
  EXPECT_NE(fix_schema.find("Use node_title instead."), std::string::npos)
      << fix_schema;
  EXPECT_EQ(fix_schema.find("Alt max clients prose."), std::string::npos);

  const auto alt_schema =
      rfl::json::to_schema<SharedWireDto, rfl::CatalogDocs<AltCatalog>>();
  EXPECT_NE(
      alt_schema.find("Alternate catalog description for SharedWireDto."),
      std::string::npos)
      << alt_schema;
  EXPECT_NE(alt_schema.find("Alt max clients prose."), std::string::npos)
      << alt_schema;
  EXPECT_EQ(alt_schema.find("Maximum simultaneous clients."), std::string::npos);

  // 2. SwapRenameDto schema matches C++ member docs to their swapped wire keys!
  const auto swap_schema =
      rfl::json::to_schema<SwapRenameDto, rfl::CatalogDocs<FixtureCatalog>>();
  const auto swap_gen = rfl::json::read<rfl::Generic>(swap_schema);
  ASSERT_TRUE(swap_gen.has_value());
  const auto defs =
      swap_gen->to_object().value().get("$defs").value().to_object().value();
  ASSERT_EQ(defs.size(), 1u);
  const auto swap_props = defs.begin()
                              ->second.to_object()
                              .value()
                              .get("properties")
                              .value()
                              .to_object()
                              .value();
  EXPECT_EQ(swap_props.get("b")
                .value()
                .to_object()
                .value()
                .get("description")
                .value()
                .to_string()
                .value(),
            "Doc for C++ member a (wire b).");
  EXPECT_EQ(swap_props.get("a")
                .value()
                .to_object()
                .value()
                .get("description")
                .value()
                .to_string()
                .value(),
            "Doc for C++ member b (wire a).");

  // 3. Out-of-line `.cpp` prose works seamlessly at runtime in struct_doc,
  //    field_docs, to_schema, and for_each_field.
  EXPECT_EQ((rfl::struct_doc<OutOfLineProseDto,
                             rfl::CatalogDocs<FixtureCatalog>>()),
            "Out-of-line prose description defined in its own .cpp.");
  EXPECT_EQ(
      (rfl::field_docs<OutOfLineProseDto, rfl::CatalogDocs<FixtureCatalog>>()
           .size()),
      2u);

  const auto ool_schema =
      rfl::json::to_schema<OutOfLineProseDto,
                           rfl::CatalogDocs<FixtureCatalog>>();
  EXPECT_NE(ool_schema.find(
                "Out-of-line prose description defined in its own .cpp."),
            std::string::npos)
      << ool_schema;
  EXPECT_NE(ool_schema.find("Out-of-line max items limit."), std::string::npos)
      << ool_schema;
  EXPECT_NE(ool_schema.find("Use version instead."), std::string::npos)
      << ool_schema;
  EXPECT_NE(ool_schema.find(R"("maxItems")"), std::string::npos) << ool_schema;

  // 4. Flattened reusable selector doc inheritance + selective override.
  const auto flat_schema =
      rfl::json::to_schema<FlattenedRequestDto, rfl::SnakeCaseToCamelCase,
                           rfl::CatalogDocs<FixtureCatalog>>();
  EXPECT_NE(flat_schema.find("Reusable selector input name."),
            std::string::npos)
      << flat_schema;
  EXPECT_NE(flat_schema.find("Reusable selector input UUID."),
            std::string::npos)
      << flat_schema;
  EXPECT_NE(flat_schema.find("Whether the target is enabled."),
            std::string::npos)
      << flat_schema;

  const auto flat_ov_schema =
      rfl::json::to_schema<FlattenedOverrideDto,
                           rfl::CatalogDocs<FixtureCatalog>>();
  EXPECT_NE(flat_ov_schema.find("Overridden outer input name."),
            std::string::npos)
      << flat_ov_schema;
  EXPECT_EQ(flat_ov_schema.find("Reusable selector input name."),
            std::string::npos)
      << flat_ov_schema;
  EXPECT_NE(flat_ov_schema.find("Reusable selector input UUID."),
            std::string::npos)
      << flat_ov_schema;
}

TEST(json, wire_metadata_and_docs_precedence_fallback_and_mixed) {
  // 1. Mixed WireMetadata + legacy Metadata + inline + Documentation under all
  //    4 policies (CatalogDocs, CatalogDocsOnly, MetadataDocs, NoDocs).
  // Wire traits remain identical across all policies!
  const MixedPrecedenceDto m{.alpha = 11, .beta = 22, .gamma = 33, .delta = 44};
  EXPECT_EQ(rfl::json::write(m), R"({"alphaWire":11,"beta":22,"gamma":33})");
  // delta has skip_write=true only -> required on read unless supplied or
  // DefaultIfMissing is enabled; gamma defaults via legacy Metadata fallback.
  EXPECT_FALSE(
      rfl::json::read<MixedPrecedenceDto>(R"({"alphaWire":5,"beta":6})")
          .has_value());
  const auto m_read = rfl::json::read<MixedPrecedenceDto>(
      R"({"alphaWire":5,"beta":6,"delta":9})");
  ASSERT_TRUE(m_read.has_value()) << m_read.error().what();
  EXPECT_EQ(m_read->alpha.value(), 5);
  EXPECT_EQ(m_read->beta.value(), 6);
  EXPECT_EQ(m_read->gamma, 3);  // defaulted via legacy Metadata fallback!
  EXPECT_EQ(m_read->delta, 9);

  // Policy: CatalogDocs<LocalCatalog> (Documentation > Metadata > Inline).
  EXPECT_EQ(
      (rfl::struct_doc<MixedPrecedenceDto, rfl::CatalogDocs<LocalCatalog>>()),
      "Catalog struct description.");
  constexpr auto cat_alpha = rfl::constexpr_field_doc<
      MixedPrecedenceDto, rfl::CatalogDocs<LocalCatalog>, 0>("alphaWire",
                                                             "alpha");
  constexpr auto cat_beta = rfl::constexpr_field_doc<
      MixedPrecedenceDto, rfl::CatalogDocs<LocalCatalog>, 1>("beta", "beta");
  constexpr auto cat_gamma = rfl::constexpr_field_doc<
      MixedPrecedenceDto, rfl::CatalogDocs<LocalCatalog>, 2>("gamma", "gamma");
  static_assert(cat_alpha.has_value() &&
                cat_alpha->description == "Catalog alpha desc" &&
                cat_alpha->deprecation_message == "Legacy alpha dep");
  static_assert(cat_beta.has_value() &&
                cat_beta->description == "Legacy beta desc" &&
                cat_beta->deprecation_message == "Catalog beta dep");
  static_assert(cat_gamma.has_value() &&
                cat_gamma->description == "Legacy gamma desc");
  const auto cat_schema =
      rfl::json::to_schema<MixedPrecedenceDto,
                           rfl::CatalogDocs<LocalCatalog>>();
  EXPECT_NE(cat_schema.find("Catalog struct description."), std::string::npos);
  EXPECT_NE(cat_schema.find("Catalog alpha desc"), std::string::npos);
  EXPECT_NE(cat_schema.find("Legacy alpha dep"), std::string::npos);
  EXPECT_NE(cat_schema.find("Legacy beta desc"), std::string::npos);
  EXPECT_NE(cat_schema.find("Catalog beta dep"), std::string::npos);
  EXPECT_NE(cat_schema.find("Legacy gamma desc"), std::string::npos);

  // Policy: CatalogDocsOnly<LocalCatalog> (Documentation > Inline; legacy
  // Metadata prose ignored, legacy wire traits preserved!).
  constexpr auto only_alpha = rfl::constexpr_field_doc<
      MixedPrecedenceDto, rfl::CatalogDocsOnly<LocalCatalog>, 0>("alphaWire",
                                                                 "alpha");
  constexpr auto only_beta = rfl::constexpr_field_doc<
      MixedPrecedenceDto, rfl::CatalogDocsOnly<LocalCatalog>, 1>("beta",
                                                                 "beta");
  constexpr auto only_gamma = rfl::constexpr_field_doc<
      MixedPrecedenceDto, rfl::CatalogDocsOnly<LocalCatalog>, 2>("gamma",
                                                                 "gamma");
  static_assert(only_alpha.has_value() &&
                only_alpha->description == "Catalog alpha desc" &&
                only_alpha->deprecation_message.empty());
  static_assert(only_beta.has_value() && only_beta->description.empty() &&
                only_beta->deprecation_message == "Catalog beta dep");
  static_assert(!only_gamma.has_value());
  const auto only_schema =
      rfl::json::to_schema<MixedPrecedenceDto,
                           rfl::CatalogDocsOnly<LocalCatalog>>();
  EXPECT_NE(only_schema.find("Catalog alpha desc"), std::string::npos);
  EXPECT_EQ(only_schema.find("Legacy alpha dep"), std::string::npos);
  EXPECT_NE(only_schema.find("Inline beta desc"), std::string::npos);
  EXPECT_NE(only_schema.find("Catalog beta dep"), std::string::npos);
  EXPECT_EQ(only_schema.find("Legacy gamma desc"), std::string::npos);
  // delta is skip_write-only -> required in DirectionMode::input schema,
  // omitted in DirectionMode::output schema (A-P1-8).
  EXPECT_NE(only_schema.find(R"("delta")"), std::string::npos);

  // Policy: MetadataDocs (default: Metadata > Inline; Documentation ignored!).
  EXPECT_EQ(rfl::struct_doc<MixedPrecedenceDto>(), "Legacy struct description.");
  constexpr auto meta_alpha =
      rfl::constexpr_field_doc<MixedPrecedenceDto, rfl::MetadataDocs, 0>(
          "alphaWire", "alpha");
  constexpr auto meta_beta =
      rfl::constexpr_field_doc<MixedPrecedenceDto, rfl::MetadataDocs, 1>(
          "beta", "beta");
  static_assert(meta_alpha.has_value() &&
                meta_alpha->description == "Legacy alpha desc" &&
                meta_alpha->deprecation_message == "Legacy alpha dep");
  static_assert(meta_beta.has_value() &&
                meta_beta->description == "Legacy beta desc" &&
                meta_beta->deprecation_message.empty());
  const auto meta_schema =
      rfl::json::to_schema<MixedPrecedenceDto, rfl::MetadataDocs>();
  EXPECT_NE(meta_schema.find("Legacy struct description."), std::string::npos);
  EXPECT_EQ(meta_schema.find("Catalog struct description."), std::string::npos);
  EXPECT_NE(meta_schema.find("Legacy alpha desc"), std::string::npos);
  EXPECT_NE(meta_schema.find("Inline old beta"), std::string::npos);

  // Policy: NoDocs (inline only; wire traits preserved!).
  EXPECT_EQ((rfl::struct_doc<MixedPrecedenceDto, rfl::NoDocs>()), "");
  constexpr auto no_alpha =
      rfl::constexpr_field_doc<MixedPrecedenceDto, rfl::NoDocs, 0>("alphaWire",
                                                                   "alpha");
  static_assert(!no_alpha.has_value());

  const auto nodocs_schema =
      rfl::json::to_schema<MixedPrecedenceDto, rfl::NoDocs>();
  EXPECT_EQ(nodocs_schema.find("Legacy struct description"), std::string::npos);
  EXPECT_EQ(nodocs_schema.find("Catalog struct description"),
            std::string::npos);
  EXPECT_NE(nodocs_schema.find("Inline alpha desc"), std::string::npos);
  EXPECT_NE(nodocs_schema.find(R"("alphaWire")"), std::string::npos);
  EXPECT_NE(nodocs_schema.find(R"("delta")"), std::string::npos);
  constexpr auto kMixedOutPolicy = rfl::parsing::schema::Policy{
      .direction = rfl::parsing::schema::DirectionMode::output};
  const auto mixed_out_schema = rfl::json::to_schema_internal_schema(
      rfl::schema::make_with_policy<kMixedOutPolicy, MixedPrecedenceDto,
                                    rfl::NoDocs>(),
      rfl::json::WriteFlags{});
  EXPECT_EQ(mixed_out_schema.find(R"("delta")"), std::string::npos);

  // 2. Legacy Metadata swap renames + CatalogDocsOnly: swap-safe lookup works
  //    even when legacy Metadata prose is suppressed!
  const auto leg_swap_only =
      rfl::json::to_schema<LegacyWireSwapDto,
                           rfl::CatalogDocsOnly<LocalCatalog>>();
  EXPECT_NE(leg_swap_only.find("Catalog swap prose."), std::string::npos);
  EXPECT_EQ(leg_swap_only.find("Legacy swap prose."), std::string::npos);
  const auto leg_swap_gen = rfl::json::read<rfl::Generic>(leg_swap_only);
  ASSERT_TRUE(leg_swap_gen.has_value());
  const auto leg_defs = leg_swap_gen->to_object()
                            .value()
                            .get("$defs")
                            .value()
                            .to_object()
                            .value();
  const auto leg_props = leg_defs.begin()
                             ->second.to_object()
                             .value()
                             .get("properties")
                             .value()
                             .to_object()
                             .value();
  EXPECT_EQ(leg_props.get("right")
                .value()
                .to_object()
                .value()
                .get("description")
                .value()
                .to_string()
                .value(),
            "Catalog C++ left (wire right)");
  EXPECT_EQ(leg_props.get("left")
                .value()
                .to_object()
                .value()
                .get("description")
                .value()
                .to_string()
                .value(),
            "Catalog C++ right (wire left)");

  // 3. Agreeing WireMetadata + Metadata compiles and works cleanly.
  const auto ag = rfl::json::read<AgreeingWireAndLegacyDto>("{}");
  ASSERT_TRUE(ag.has_value());
  EXPECT_EQ(ag->port, 4455);
  EXPECT_EQ(rfl::json::write(*ag), R"({"listenPort":4455})");

  // 4. Readonly direct Documentation and fallback to underlying NamedTupleType
  //    (preserving SchemaName<ReadonlyFallbackNT>).
  const auto ro_direct_schema =
      rfl::json::to_schema<ReadonlyWireDto, rfl::CatalogDocs<FixtureCatalog>>();
  EXPECT_NE(ro_direct_schema.find("Readonly wire-renamed audio track map."),
            std::string::npos);
  EXPECT_NE(ro_direct_schema.find("Track 1 enabled."), std::string::npos);

  const auto ro_fb_schema =
      rfl::json::to_schema<ReadonlyFallbackDto,
                           rfl::CatalogDocs<LocalCatalog>>();
  EXPECT_NE(ro_fb_schema.find("ReadonlyFallbackNamed"), std::string::npos)
      << ro_fb_schema;
  EXPECT_NE(ro_fb_schema.find("Fallback NT description for Readonly."),
            std::string::npos)
      << ro_fb_schema;
  EXPECT_NE(ro_fb_schema.find("Fallback NT count field."), std::string::npos)
      << ro_fb_schema;
  EXPECT_EQ(
      (rfl::constexpr_struct_description<ReadonlyFallbackDto,
                                         rfl::CatalogDocs<LocalCatalog>>()),
      "Fallback NT description for Readonly.");

  // 5. TaggedUnion alternative with WireMetadata + Documentation.
  using TaggedChoice = rfl::TaggedUnion<"kind", TaggedAltA, TaggedAltB>;
  const auto tagged_schema =
      rfl::json::to_schema<TaggedChoice, rfl::CatalogDocs<FixtureCatalog>>();
  EXPECT_NE(tagged_schema.find("Tagged alternative A."), std::string::npos)
      << tagged_schema;
  EXPECT_NE(tagged_schema.find("Alpha counter."), std::string::npos)
      << tagged_schema;
  EXPECT_NE(tagged_schema.find(R"("alphaCount")"), std::string::npos)
      << tagged_schema;

  // 6. Opt-in SchemaName + WireMetadata + Documentation.
  const auto named_schema =
      rfl::json::to_schema<OptInSchemaNamedDto,
                           rfl::CatalogDocs<LocalCatalog>>();
  EXPECT_NE(named_schema.find(R"("CustomOptInCode")"), std::string::npos)
      << named_schema;
  EXPECT_NE(named_schema.find("Status code envelope."), std::string::npos)
      << named_schema;
  EXPECT_NE(named_schema.find(R"("statusCode")"), std::string::npos)
      << named_schema;
}

struct InvalidRuntimeProviderCatalog {
  template <class T>
  static constexpr auto doc = rfl::no_doc;
};

template <>
inline constexpr auto InvalidRuntimeProviderCatalog::doc<OutOfLineProseDto> =
    rfl::doc_provider(&concise_invalid_out_of_line_docs);

TEST(json, concise_checked_catalog_docs_and_lightweight_constexpr_lookup) {
  using ConcisePolicy = rfl::CatalogDocsOnly<ConciseCatalog>;
  using FnPolicy = rfl::CatalogDocsOnly<FnCatalog>;

  // 1. Compile-time validation predicates pass on all concise & legacy
  //    catalog entries (including flattened overrides and swap-renamed fields).
  static_assert(rfl::validate_field_docs<SharedWireDto, ConcisePolicy>());
  static_assert(rfl::field_docs_are_valid_v<SwapRenameDto, ConcisePolicy>);
  static_assert(
      rfl::field_docs_are_valid_v<FlattenedRequestDto, ConcisePolicy>);
  static_assert(
      rfl::field_docs_are_valid_v<FlattenedOverrideDto, ConcisePolicy>);
  static_assert(rfl::field_docs_are_valid_v<ReusableSelectorDto, FnPolicy>);

  // Fields-only StaticDoc reports has_field_docs_v == true and
  // has_struct_doc_v == false under CatalogDocsOnly.
  static_assert(rfl::has_field_docs_v<ReusableSelectorDto, ConcisePolicy>);
  static_assert(!rfl::has_struct_doc_v<ReusableSelectorDto, ConcisePolicy>);
  static_assert(rfl::has_struct_doc_v<FlattenedRequestDto, ConcisePolicy>);
  static_assert(
      rfl::constexpr_struct_description<FlattenedRequestDto, ConcisePolicy>() ==
      "Concise request reusing ReusableSelectorDto via Flatten.");
  static_assert(
      rfl::constexpr_struct_description<ReusableSelectorDto, FnPolicy>() ==
      "Function-template catalog selector.");

  // 2. Lightweight public constexpr_field_doc (both NTTP Index and value index
  //    overloads) resolves outer docs, wire-renamed fields, and Flatten<Sub>
  //    inheritance + outer overrides purely in consteval without for_each_field.
  constexpr auto kSwap0 = rfl::constexpr_field_doc<SwapRenameDto, ConcisePolicy,
                                                   0>("b", "a");
  constexpr auto kSwap1 = rfl::constexpr_field_doc<SwapRenameDto, ConcisePolicy,
                                                   1>("a", "b");
  static_assert(kSwap0.has_value() &&
                kSwap0->description == "Concise doc for C++ member a (wire b).");
  static_assert(kSwap1.has_value() &&
                kSwap1->description == "Concise doc for C++ member b (wire a).");

  constexpr auto kFlatReq0 =
      rfl::constexpr_field_doc<FlattenedRequestDto, ConcisePolicy, 0>(
          "input_name", "input_name");
  constexpr auto kFlatReq1 =
      rfl::constexpr_field_doc<FlattenedRequestDto, ConcisePolicy>(
          1U, "input_uuid", "input_uuid");
  constexpr auto kFlatReq2 =
      rfl::constexpr_field_doc<FlattenedRequestDto, ConcisePolicy>(
          2U, "enabled", "enabled");
  static_assert(kFlatReq0.has_value() &&
                kFlatReq0->description ==
                    "Concise reusable selector input name.");
  static_assert(kFlatReq1.has_value() &&
                kFlatReq1->description ==
                    "Concise reusable selector input UUID.");
  static_assert(kFlatReq2.has_value() &&
                kFlatReq2->description ==
                    "Concise whether the target is enabled.");

  constexpr auto kFlatOvr0 =
      rfl::constexpr_field_doc<FlattenedOverrideDto, ConcisePolicy>(
          0U, "input_name", "input_name");
  constexpr auto kFlatOvr1 =
      rfl::constexpr_field_doc<FlattenedOverrideDto, ConcisePolicy>(
          1U, "input_uuid", "input_uuid");
  constexpr auto kFlatOvr2 =
      rfl::constexpr_field_doc<FlattenedOverrideDto, ConcisePolicy>(
          2U, "level", "level");
  static_assert(kFlatOvr0.has_value() &&
                kFlatOvr0->description == "Concise overridden outer input name.");
  static_assert(kFlatOvr1.has_value() &&
                kFlatOvr1->description ==
                    "Concise reusable selector input UUID.");
  static_assert(kFlatOvr2.has_value() &&
                kFlatOvr2->description == "Concise configured level.");

  constexpr auto kFn0 =
      rfl::constexpr_field_doc<ReusableSelectorDto, FnPolicy, 0>("input_name",
                                                                 "input_name");
  static_assert(kFn0.has_value() &&
                kFn0->description == "Fn-catalog input name.");

  // 3. Out-of-line DocProvider resolves from separate .cpp TU and supports
  //    runtime field-name validation (catching typos in .cpp tables).
  EXPECT_EQ((rfl::struct_doc<OutOfLineProseDto, ConcisePolicy>()),
            "Concise out-of-line prose from .cpp.");
  EXPECT_FALSE(
      (rfl::find_invalid_field_doc<OutOfLineProseDto, ConcisePolicy>()
           .has_value()));
  const auto invalid =
      rfl::find_invalid_field_doc<OutOfLineProseDto,
                                  rfl::CatalogDocsOnly<
                                      InvalidRuntimeProviderCatalog>>();
  ASSERT_TRUE(invalid.has_value());
  EXPECT_EQ(*invalid, "nonexistent_field");

  const auto ool_schema =
      rfl::json::to_schema<OutOfLineProseDto, ConcisePolicy>();
  EXPECT_NE(ool_schema.find("Concise out-of-line prose from .cpp."),
            std::string::npos)
      << ool_schema;
  EXPECT_NE(ool_schema.find("Concise out-of-line max items."),
            std::string::npos)
      << ool_schema;
  EXPECT_NE(ool_schema.find("Use version instead."), std::string::npos)
      << ool_schema;

  // 4. Schema generation with ConciseCatalog.
  const auto flat_schema =
      rfl::json::to_schema<FlattenedOverrideDto, ConcisePolicy>();
  EXPECT_NE(flat_schema.find("Concise overridden outer input name."),
            std::string::npos)
      << flat_schema;
  EXPECT_NE(flat_schema.find("Concise reusable selector input UUID."),
            std::string::npos)
      << flat_schema;
  EXPECT_NE(flat_schema.find("Concise configured level."), std::string::npos)
      << flat_schema;
}

TEST(json, partial_unbounded_fields_arrays_and_external_char_arrays) {
  // 1. Multi-TU partial WireMetadata<PartialWireDto<T>> with unbounded
  //    `fields[]` must match regardless of whether a TU touched `fields[0]`
  //    beforehand (runtime TU does NOT; order TU DOES).
  const auto rt = collect_runtime_tu_snapshot();
  const auto ord = collect_reverse_include_order_snapshot();
  EXPECT_EQ(rt.partial_wire_meta_count, 2U);
  EXPECT_EQ(ord.partial_wire_meta_count, 2U);
  EXPECT_EQ(rt.partial_wire_json, R"({"word":42})");
  EXPECT_EQ(ord.partial_wire_json, R"({"word":42})");

  // Also test a fresh template instantiation (double) NEVER touched before.
  static_assert(rfl::wire_metadata<PartialWireDto<double>>().size() == 2U);
  EXPECT_EQ(rfl::json::write(PartialWireDto<double>{.value = 3.5, .local = 9.0}),
            R"({"wide":3.5})");

  // 2. Partial Documentation<PartialWireDto<T>, FixtureCatalog> with unbounded
  //    `fields[]` (never touched before).
  using CatPolicy = rfl::CatalogDocs<FixtureCatalog>;
  static_assert(
      rfl::constexpr_field_docs<PartialWireDto<int>, CatPolicy>().size() == 1U);
  static_assert(
      rfl::constexpr_field_docs<PartialWireDto<double>, CatPolicy>().size() ==
      1U);
  const auto partial_doc_schema =
      rfl::json::to_schema<PartialWireDto<double>, CatPolicy>();
  EXPECT_NE(partial_doc_schema.find("Wide partial doc."), std::string::npos)
      << partial_doc_schema;

  // 3. Legacy partial Metadata<PartialLegacyMetaDto<T>> with unbounded
  //    `fields[]` (never touched before).
  EXPECT_EQ(
      rfl::json::write(PartialLegacyMetaDto<int>{.value = 7, .local = 99}),
      R"({"legacyWord":7})");
  const auto legacy_partial_schema =
      rfl::json::to_schema<PartialLegacyMetaDto<double>>();
  EXPECT_NE(legacy_partial_schema.find("legacyWide"), std::string::npos)
      << legacy_partial_schema;
  EXPECT_NE(legacy_partial_schema.find(
                "Legacy partial unbounded fields[] desc."),
            std::string::npos)
      << legacy_partial_schema;

  // 4. Constrained partial EnumNames<E> with unbounded `overrides[]` (never
  //    touched before).
  EXPECT_EQ(rfl::json::write(PartialOverrideCode::first_item),
            R"("first-override")");
  const auto parsed_code =
      rfl::json::read<PartialOverrideCode>(R"("first-override")");
  ASSERT_TRUE(parsed_code.has_value());
  EXPECT_EQ(*parsed_code, PartialOverrideCode::first_item);

  // 5. Out-of-line `static const char ...[];` declarations in headers with
  //    definitions in test_wire_metadata_prose_tu.cpp must keep working across
  //    Metadata::description, Documentation::description, and SchemaName::value.
  EXPECT_EQ(rfl::struct_doc<ExternalCharArrayDto>(),
            "External legacy char array desc.");
  EXPECT_EQ((rfl::struct_doc<ExternalCharArrayDto,
                             rfl::CatalogDocsOnly<FixtureCatalog>>()),
            "External catalog char array desc.");
  const auto ext_schema =
      rfl::json::to_schema<ExternalCharArrayDto,
                           rfl::CatalogDocs<FixtureCatalog>>();
  EXPECT_NE(ext_schema.find("ExternalCharArrayNamed"), std::string::npos)
      << ext_schema;
  EXPECT_NE(ext_schema.find("External catalog char array desc."),
            std::string::npos)
      << ext_schema;
}

}  // namespace test_wire_meta_docs
