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
#include <rfl/introspect.hpp>
#include <rfl/json.hpp>
#ifdef REFLECTCPP_NATIVE_MSGPACK
#include <rfl/msgpack/native.hpp>
#endif
#include <rfl/rpc.hpp>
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

template <class... Ps>
std::string summarize_shared_here() {
  std::string out;
  rfl::for_each_field<SharedWireDto, Ps...>([&](const auto& fd) {
    out += std::string(fd.name);
    out += "|";
    out += std::string(fd.raw_name);
    out += "|";
    out += std::to_string(static_cast<int>(fd.presence));
    out += "|";
    out += fd.skip_read ? "1" : "0";
    out += fd.skip_write ? "1" : "0";
    out += "|";
    out += std::string(fd.description);
    out += "|";
    out += std::string(fd.deprecation_message);
    out += ";";
  });
  return out;
}

// Genuine C++20 consteval catalog builder proving zero-allocation compile-time
// use of wire_metadata, constexpr_struct_description, constexpr_field_docs,
// and for_each_field (with swap-safe lookup and Flatten<Selector> fallback).
struct ConstexprCatalogRow {
  std::string_view wire_name{};
  std::string_view raw_name{};
  std::string_view description{};
  std::string_view deprecation{};
  rfl::FieldPresence presence = rfl::FieldPresence::Required;
  bool skip_read = false;
  bool skip_write = false;
};

template <class Dto, class... Ps>
consteval auto build_consteval_table() {
  constexpr std::size_t kN = rfl::named_tuple_t<Dto, Ps...>::size();
  std::array<ConstexprCatalogRow, kN> rows{};
  std::size_t idx = 0;
  rfl::for_each_field<Dto, Ps...>([&](const auto& fd) {
    rows[idx++] = ConstexprCatalogRow{
        .wire_name = fd.name,
        .raw_name = fd.raw_name,
        .description = fd.description,
        .deprecation = fd.deprecation_message,
        .presence = fd.presence,
        .skip_read = fd.skip_read,
        .skip_write = fd.skip_write,
    };
  });
  return rows;
}

constexpr auto kSharedRows =
    build_consteval_table<SharedWireDto, rfl::CatalogDocs<FixtureCatalog>>();
static_assert(kSharedRows.size() == 7);
static_assert(kSharedRows[0].wire_name == "maxClients");
static_assert(kSharedRows[0].raw_name == "max_clients");
static_assert(kSharedRows[0].presence == rfl::FieldPresence::DefaultVal);
static_assert(kSharedRows[0].description == "Maximum simultaneous clients.");
static_assert(kSharedRows[1].wire_name == "display_name");
static_assert(kSharedRows[1].description == "Human-readable node label.");
static_assert(kSharedRows[1].deprecation == "Use node_title instead.");
static_assert(kSharedRows[2].skip_write && !kSharedRows[2].skip_read);
static_assert(kSharedRows[3].skip_read && kSharedRows[3].skip_write);

constexpr auto kSwapRows =
    build_consteval_table<SwapRenameDto, rfl::CatalogDocs<FixtureCatalog>>();
static_assert(kSwapRows.size() == 2);
static_assert(kSwapRows[0].wire_name == "b");
static_assert(kSwapRows[0].raw_name == "a");
static_assert(kSwapRows[0].description == "Doc for C++ member a (wire b).");
static_assert(kSwapRows[1].wire_name == "a");
static_assert(kSwapRows[1].raw_name == "b");
static_assert(kSwapRows[1].description == "Doc for C++ member b (wire a).");

constexpr auto kFlatRows = build_consteval_table<
    FlattenedRequestDto, rfl::SnakeCaseToCamelCase,
    rfl::CatalogDocs<FixtureCatalog>>();
static_assert(kFlatRows.size() == 3);
static_assert(kFlatRows[0].wire_name == "inputName");
static_assert(kFlatRows[0].description == "Reusable selector input name.");
static_assert(kFlatRows[1].wire_name == "inputUuid");
static_assert(kFlatRows[1].description == "Reusable selector input UUID.");
static_assert(kFlatRows[2].wire_name == "enabled");
static_assert(kFlatRows[2].description == "Whether the target is enabled.");

constexpr auto kFlatOverrideRows = build_consteval_table<
    FlattenedOverrideDto, rfl::CatalogDocs<FixtureCatalog>>();
static_assert(kFlatOverrideRows[0].description ==
              "Overridden outer input name.");
static_assert(kFlatOverrideRows[1].description ==
              "Reusable selector input UUID.");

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

// DirectJson collapses CatalogDocs markers to the exact same canonical fast
// path as undocumented Processors<>.
static_assert(rfl::internal::direct::is_direct_processor_pack_v<
              rfl::Processors<rfl::CatalogDocs<FixtureCatalog>>>);
static_assert(
    std::is_same_v<
        rfl::internal::direct::canonical_direct_reader_processors_t<
            rfl::Processors<rfl::SnakeCaseToCamelCase,
                            rfl::CatalogDocs<FixtureCatalog>>>,
        rfl::Processors<rfl::SnakeCaseToCamelCase>>);
static_assert(
    std::is_same_v<
        rfl::internal::direct::canonical_direct_writer_processors_t<
            rfl::Processors<rfl::SnakeCaseToCamelCase, rfl::NoDocs>>,
        rfl::Processors<rfl::SnakeCaseToCamelCase>>);

// SchemaName stays optional.
static_assert(!rfl::has_schema_name_v<SharedWireDto>);
static_assert(rfl::has_schema_name_v<OptInSchemaNamedDto>);

}  // namespace

TEST(json, wire_metadata_and_docs_multi_tu_odr_and_include_order) {
  const auto rt = collect_runtime_tu_snapshot();
  EXPECT_TRUE(rt.codecs_and_projections_ok);

  // Runtime TU (without docs header) and Exporter TU (with docs header) MUST
  // produce byte-identical undocumented schemas, JSON, and introspection!
  EXPECT_EQ(rt.shared_json, rfl::json::write(SharedWireDto{}));
  EXPECT_EQ(rt.shared_schema, rfl::json::to_schema<SharedWireDto>());
  EXPECT_EQ(rt.swap_json, rfl::json::write(SwapRenameDto{}));
  EXPECT_EQ(rt.swap_schema, rfl::json::to_schema<SwapRenameDto>());
  EXPECT_EQ(
      rt.flattened_schema,
      (rfl::json::to_schema<FlattenedRequestDto, rfl::SnakeCaseToCamelCase>()));
  EXPECT_EQ(rt.out_of_line_schema, rfl::json::to_schema<OutOfLineProseDto>());
  EXPECT_EQ(rt.shared_introspect_summary, summarize_shared_here());

  // Undocumented schema must have wire renames/skips active and ZERO catalog
  // prose leaked into it!
  EXPECT_NE(rt.shared_schema.find(R"("maxClients")"), std::string::npos);
  EXPECT_EQ(rt.shared_schema.find(R"("max_clients")"), std::string::npos);
  EXPECT_EQ(rt.shared_schema.find(R"("write_secret")"), std::string::npos);
  EXPECT_EQ(rt.shared_schema.find(R"("runtime_counter")"), std::string::npos);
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
  EXPECT_EQ(ord.shared_undoc_introspect, rt.shared_introspect_summary);
  EXPECT_EQ(ord.shared_doc_introspect,
            summarize_shared_here<rfl::CatalogDocs<FixtureCatalog>>());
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

  std::vector<std::pair<std::string, std::string>> ool_fields;
  rfl::for_each_field<OutOfLineProseDto, rfl::CatalogDocs<FixtureCatalog>>(
      [&](const auto& fd) {
        ool_fields.emplace_back(std::string(fd.name),
                                std::string(fd.description));
      });
  ASSERT_EQ(ool_fields.size(), 2u);
  EXPECT_EQ(ool_fields[0].first, "maxItems");
  EXPECT_EQ(ool_fields[0].second, "Out-of-line max items limit.");
  EXPECT_EQ(ool_fields[1].first, "tag");
  EXPECT_EQ(ool_fields[1].second, "Out-of-line tag.");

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

TEST(json, wire_metadata_and_docs_precedence_fallback_mixed_and_rpc) {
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

#ifdef REFLECTCPP_NATIVE_MSGPACK
  // Same wire behavior under Native MessagePack!
  const auto m_mp = rfl::msgpack::native::write(m);
  EXPECT_FALSE(rfl::msgpack::native::read<MixedPrecedenceDto>(m_mp).has_value());
  const auto m_mp_back =
      rfl::msgpack::native::read<MixedPrecedenceDto, rfl::DefaultIfMissing>(
          m_mp);
  ASSERT_TRUE(m_mp_back.has_value()) << m_mp_back.error().what();
  EXPECT_EQ(m_mp_back->alpha.value(), 11);
  EXPECT_EQ(m_mp_back->delta, 4);  // skipped on write -> default on read
#endif

  // Policy: CatalogDocs<LocalCatalog> (Documentation > Metadata > Inline).
  EXPECT_EQ(
      (rfl::struct_doc<MixedPrecedenceDto, rfl::CatalogDocs<LocalCatalog>>()),
      "Catalog struct description.");
  std::vector<rfl::FieldInfo> cat_infos;
  rfl::for_each_field<MixedPrecedenceDto, rfl::CatalogDocs<LocalCatalog>>(
      [&](const auto& fd) { cat_infos.push_back(fd.info()); });
  ASSERT_EQ(cat_infos.size(), 4u);
  EXPECT_EQ(cat_infos[0].name, "alphaWire");
  EXPECT_EQ(cat_infos[0].description, "Catalog alpha desc");  // Catalog wins
  EXPECT_EQ(cat_infos[0].deprecation_message,
            "Legacy alpha dep");  // Per-attribute fallback to Metadata!
  EXPECT_EQ(cat_infos[1].description, "Legacy beta desc");  // Metadata > Inline
  EXPECT_EQ(cat_infos[1].deprecation_message,
            "Catalog beta dep");  // Catalog > Inline
  EXPECT_EQ(cat_infos[2].description, "Legacy gamma desc");
  EXPECT_EQ(cat_infos[2].presence, rfl::FieldPresence::DefaultVal);
  EXPECT_TRUE(cat_infos[3].skip_write);

  // Policy: CatalogDocsOnly<LocalCatalog> (Documentation > Inline; legacy
  // Metadata prose ignored, legacy wire traits preserved!).
  std::vector<rfl::FieldInfo> only_infos;
  rfl::for_each_field<MixedPrecedenceDto, rfl::CatalogDocsOnly<LocalCatalog>>(
      [&](const auto& fd) { only_infos.push_back(fd.info()); });
  ASSERT_EQ(only_infos.size(), 4u);
  EXPECT_EQ(only_infos[0].name, "alphaWire");
  EXPECT_EQ(only_infos[0].description, "Catalog alpha desc");
  EXPECT_EQ(only_infos[0].deprecation_message, "");  // Legacy dep ignored!
  EXPECT_EQ(only_infos[1].description, "Inline beta desc");  // Inline preserved
  EXPECT_EQ(only_infos[1].deprecation_message, "Catalog beta dep");
  EXPECT_EQ(only_infos[2].description, "");  // Legacy gamma prose ignored!
  EXPECT_EQ(only_infos[2].presence,
            rfl::FieldPresence::DefaultVal);  // Legacy wire trait preserved!
  EXPECT_TRUE(only_infos[3].skip_write);

  // Policy: MetadataDocs (default: Metadata > Inline; Documentation ignored!).
  EXPECT_EQ(rfl::struct_doc<MixedPrecedenceDto>(), "Legacy struct description.");
  std::vector<rfl::FieldInfo> meta_infos;
  rfl::for_each_field<MixedPrecedenceDto>(
      [&](const auto& fd) { meta_infos.push_back(fd.info()); });
  ASSERT_EQ(meta_infos.size(), 4u);
  EXPECT_EQ(meta_infos[0].description, "Legacy alpha desc");
  EXPECT_EQ(meta_infos[0].deprecation_message, "Legacy alpha dep");
  EXPECT_EQ(meta_infos[1].description, "Legacy beta desc");
  EXPECT_EQ(meta_infos[1].deprecation_message, "Inline old beta");

  // Policy: NoDocs (inline only; wire traits preserved!).
  EXPECT_EQ((rfl::struct_doc<MixedPrecedenceDto, rfl::NoDocs>()), "");
  std::vector<rfl::FieldInfo> no_infos;
  rfl::for_each_field<MixedPrecedenceDto, rfl::NoDocs>(
      [&](const auto& fd) { no_infos.push_back(fd.info()); });
  ASSERT_EQ(no_infos.size(), 4u);
  EXPECT_EQ(no_infos[0].name, "alphaWire");
  EXPECT_EQ(no_infos[0].description, "Inline alpha desc");
  EXPECT_EQ(no_infos[0].deprecation_message, "");
  EXPECT_EQ(no_infos[1].description, "Inline beta desc");
  EXPECT_EQ(no_infos[1].deprecation_message, "Inline old beta");
  EXPECT_EQ(no_infos[2].description, "");
  EXPECT_EQ(no_infos[2].presence, rfl::FieldPresence::DefaultVal);
  EXPECT_TRUE(no_infos[3].skip_write);

  const auto nodocs_schema =
      rfl::json::to_schema<MixedPrecedenceDto, rfl::NoDocs>();
  EXPECT_EQ(nodocs_schema.find("Legacy struct description"), std::string::npos);
  EXPECT_EQ(nodocs_schema.find("Catalog struct description"),
            std::string::npos);
  EXPECT_NE(nodocs_schema.find("Inline alpha desc"), std::string::npos);
  EXPECT_NE(nodocs_schema.find(R"("alphaWire")"), std::string::npos);
  EXPECT_EQ(nodocs_schema.find(R"("delta")"), std::string::npos);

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

  // 7. RPC to_manifest + wire_name integration with WireMetadata + CatalogDocs.
  using GetNodeProc =
      rfl::rpc::Procedure<"GetNode", FlattenedRequestDto, SharedWireDto>;
  using TestApi = rfl::rpc::Group<GetNodeProc>;
  static_assert(rfl::rpc::wire_name<SharedWireDto, "max_clients">() ==
                "maxClients");
  const auto undoc_manifest =
      rfl::rpc::to_manifest<TestApi, rfl::SnakeCaseToCamelCase>();
  const auto doc_manifest =
      rfl::rpc::to_manifest<TestApi, rfl::SnakeCaseToCamelCase,
                            rfl::CatalogDocs<FixtureCatalog>>();
  EXPECT_EQ(undoc_manifest.find("Fixture catalog description"),
            std::string::npos);
  EXPECT_NE(doc_manifest.find("Fixture catalog description for SharedWireDto."),
            std::string::npos)
      << doc_manifest;
  EXPECT_NE(doc_manifest.find("Reusable selector input name."),
            std::string::npos)
      << doc_manifest;
  EXPECT_NE(doc_manifest.find(R"("maxClients")"), std::string::npos)
      << doc_manifest;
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

  // 4. Schema generation with ConciseCatalog + UnqualifiedSchemaNames.
  const auto flat_schema =
      rfl::json::to_schema<FlattenedOverrideDto, ConcisePolicy,
                           rfl::UnqualifiedSchemaNames>();
  EXPECT_NE(flat_schema.find(R"("FlattenedOverrideDto":{)"), std::string::npos)
      << flat_schema;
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
  EXPECT_TRUE(rt.partial_wire_mp_ok);
  EXPECT_TRUE(ord.partial_wire_mp_ok);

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
