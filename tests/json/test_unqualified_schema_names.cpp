#include <gtest/gtest.h>

#include <optional>
#include <rfl/Box.hpp>
#include <rfl/Documentation.hpp>
#include <rfl/Partial.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/SchemaName.hpp>
#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/UnqualifiedSchemaNames.hpp>
#include <rfl/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>

namespace test_unqualified_schema_names {

namespace inferred_ns {

struct PlainEndpointReq {
  std::string target;
};

struct PlainEndpointResp {
  bool ok = true;
};

struct OverrideWinsDto {
  int code = 0;
};

struct NullSchemaNameDto {
  int n = 0;
};

struct RecursiveTree {
  int id = 0;
  std::optional<rfl::Box<RecursiveTree>> next;
};

template <class T>
struct GenericEnvelope {
  T payload;
};

enum class PublishedMode { Fast, Safe };
enum class ReflectedMode { Alpha, Beta };
enum class InlineMode { On, Off };

namespace alpha {
struct SharedLeaf {
  int a = 1;
};
}  // namespace alpha

namespace beta {
struct SharedLeaf {
  int b = 2;
};
struct DisambiguatedLeaf {
  int c = 3;
};
}  // namespace beta

namespace gamma {
struct DisambiguatedLeaf {
  int d = 4;
};
}  // namespace gamma

namespace {
struct AnonymousNsDto {
  int x = 0;
};
}  // namespace

using UnregisteredProjection = rfl::Partial<PlainEndpointReq>;
using NamedProjection = rfl::Partial<PlainEndpointResp>;
using ReadonlyResp = rfl::Readonly<PlainEndpointResp>;
using ReadonlyNamedNT = rfl::named_tuple_t<OverrideWinsDto>;
using ReadonlyWithNamedNT = rfl::Readonly<OverrideWinsDto>;

struct BundleEnvelope {
  PlainEndpointReq req;
  PlainEndpointResp resp;
  OverrideWinsDto over;
  NamedProjection proj;
  RecursiveTree tree;
  PublishedMode pub_mode = PublishedMode::Fast;
  ReflectedMode refl_mode = ReflectedMode::Alpha;
  InlineMode inline_mode = InlineMode::On;
  GenericEnvelope<int> generic{42};
};

struct DisambigEnvelope {
  beta::DisambiguatedLeaf b;
  gamma::DisambiguatedLeaf g;
};

struct CollideEnvelope {
  alpha::SharedLeaf a;
  beta::SharedLeaf b;
};

struct DocCatalog {
  template <class T>
  static constexpr auto doc = rfl::no_doc;
};

}  // namespace inferred_ns
}  // namespace test_unqualified_schema_names

template <>
struct rfl::SchemaName<test_unqualified_schema_names::inferred_ns::OverrideWinsDto> {
  static constexpr std::string_view value = "ExplicitCustomName";
};

template <>
struct rfl::SchemaName<test_unqualified_schema_names::inferred_ns::NullSchemaNameDto> {
  static constexpr const char* value = nullptr;
};

template <>
struct rfl::SchemaName<test_unqualified_schema_names::inferred_ns::NamedProjection> {
  static constexpr std::string_view value = "NamedProjection";
};

template <>
struct rfl::SchemaName<test_unqualified_schema_names::inferred_ns::ReadonlyNamedNT> {
  static constexpr std::string_view value = "ReadonlyUnderlyingName";
};

template <>
struct rfl::SchemaName<test_unqualified_schema_names::inferred_ns::PublishedMode> {
  static constexpr std::string_view value = "PublishedMode";
};

template <>
struct rfl::SchemaName<
    test_unqualified_schema_names::inferred_ns::gamma::DisambiguatedLeaf> {
  static constexpr std::string_view value = "GammaDisambiguatedLeaf";
};

template <>
struct rfl::Reflector<test_unqualified_schema_names::inferred_ns::ReflectedMode> {
  using ReflType = std::string;
  static std::string from(
      const test_unqualified_schema_names::inferred_ns::ReflectedMode _v) {
    return _v == test_unqualified_schema_names::inferred_ns::ReflectedMode::Alpha
               ? "alpha"
               : "beta";
  }
  static test_unqualified_schema_names::inferred_ns::ReflectedMode to(
      const std::string& _s) {
    return _s == "beta"
               ? test_unqualified_schema_names::inferred_ns::ReflectedMode::Beta
               : test_unqualified_schema_names::inferred_ns::ReflectedMode::Alpha;
  }
};

template <>
inline constexpr auto test_unqualified_schema_names::inferred_ns::DocCatalog::doc<
    test_unqualified_schema_names::inferred_ns::PlainEndpointReq> =
    rfl::checked_doc<test_unqualified_schema_names::inferred_ns::PlainEndpointReq>(
        "Endpoint request DTO.",
        {
            {"target", "Target resource identifier."},
        });

namespace test_unqualified_schema_names {

TEST(json, unqualified_schema_names_inference_and_queries) {
  using namespace inferred_ns;

  // 1. Consteval identifier-only inference & conservative rejections.
  static_assert(rfl::has_inferred_schema_name_v<PlainEndpointReq>);
  static_assert(rfl::inferred_schema_name<PlainEndpointReq>() ==
                "PlainEndpointReq");
  static_assert(rfl::inferred_schema_name<PublishedMode>() == "PublishedMode");
  static_assert(rfl::inferred_schema_name<ReflectedMode>() == "ReflectedMode");
  static_assert(!rfl::has_inferred_schema_name_v<GenericEnvelope<int>>);
  static_assert(!rfl::has_inferred_schema_name_v<UnregisteredProjection>);
  static_assert(!rfl::has_inferred_schema_name_v<NamedProjection>);
  static_assert(!rfl::has_inferred_schema_name_v<ReadonlyResp>);
  static_assert(!rfl::has_inferred_schema_name_v<AnonymousNsDto>);
  static_assert(!rfl::has_inferred_schema_name_v<int>);

  // Synthetic compiler-format coverage (Clang/GCC/MSVC prefixes & local/anon).
  static_assert(
      rfl::internal::infer_unqualified_schema_name("struct Ns::Foo") == "Foo");
  static_assert(rfl::internal::infer_unqualified_schema_name("class Ns::Bar") ==
                "Bar");
  static_assert(
      rfl::internal::infer_unqualified_schema_name("enum class Ns::Mode") ==
      "Mode");
  static_assert(
      rfl::internal::infer_unqualified_schema_name("enum struct Ns::Mode") ==
      "Mode");
  static_assert(rfl::internal::infer_unqualified_schema_name("enum Ns::Mode") ==
                "Mode");
  static_assert(
      rfl::internal::infer_unqualified_schema_name("::GlobalDto") == "GlobalDto");
  static_assert(rfl::internal::infer_unqualified_schema_name(
                    "(anonymous namespace)::Hidden")
                    .empty());
  static_assert(
      rfl::internal::infer_unqualified_schema_name("{anonymous}::Hidden")
          .empty());
  static_assert(rfl::internal::infer_unqualified_schema_name(
                    "`anonymous-namespace'::Hidden")
                    .empty());
  static_assert(
      rfl::internal::infer_unqualified_schema_name("Ns::Box<int>").empty());
  static_assert(
      rfl::internal::infer_unqualified_schema_name("fn()::Local").empty());

  // 2. Public rfl::has_schema_name_v & rfl::schema_name (incl. Readonly unwrap
  //    and nullable C-string safety).
  static_assert(!rfl::has_schema_name_v<PlainEndpointReq>);
  static_assert(rfl::has_schema_name_v<OverrideWinsDto>);
  static_assert(rfl::has_schema_name_v<ReadonlyWithNamedNT>);
  EXPECT_EQ(rfl::schema_name<PlainEndpointReq>(), "");
  EXPECT_EQ(rfl::schema_name<OverrideWinsDto>(), "ExplicitCustomName");
  EXPECT_EQ(rfl::schema_name<NullSchemaNameDto>(), "");
  EXPECT_EQ(rfl::schema_name<ReadonlyWithNamedNT>(), "ReadonlyUnderlyingName");

  // 3. resolved_schema_name matches exact $defs publishing rules.
  EXPECT_EQ((rfl::resolved_schema_name<PlainEndpointReq,
                                       rfl::UnqualifiedSchemaNames>()),
            "PlainEndpointReq");
  EXPECT_EQ((rfl::resolved_schema_name<
                PlainEndpointReq,
                rfl::Processors<rfl::UnqualifiedSchemaNames>>()),
            "PlainEndpointReq");
  EXPECT_NE(rfl::resolved_schema_name<PlainEndpointReq>().find("inferred_ns"),
            std::string::npos);
  EXPECT_EQ((rfl::resolved_schema_name<OverrideWinsDto,
                                       rfl::UnqualifiedSchemaNames>()),
            "ExplicitCustomName");
  EXPECT_EQ((rfl::resolved_schema_name<NamedProjection,
                                       rfl::UnqualifiedSchemaNames>()),
            "NamedProjection");
  EXPECT_TRUE((rfl::resolved_schema_name<UnregisteredProjection,
                                         rfl::UnqualifiedSchemaNames>()
                   .empty()));
  EXPECT_TRUE(
      (rfl::resolved_schema_name<ReadonlyResp, rfl::UnqualifiedSchemaNames>()
           .empty()));
  EXPECT_EQ((rfl::resolved_schema_name<PublishedMode,
                                       rfl::UnqualifiedSchemaNames>()),
            "PublishedMode");
  EXPECT_EQ((rfl::resolved_schema_name<ReflectedMode,
                                       rfl::UnqualifiedSchemaNames>()),
            "ReflectedMode");
  EXPECT_TRUE(
      (rfl::resolved_schema_name<InlineMode, rfl::UnqualifiedSchemaNames>()
           .empty()));
  EXPECT_TRUE((rfl::resolved_schema_name<int, rfl::UnqualifiedSchemaNames>()
                   .empty()));
}

TEST(json, unqualified_schema_names_to_schema_collisions_and_direct_strip) {
  using namespace inferred_ns;

  // 1. Default schema stays namespace-qualified; opt-in UnqualifiedSchemaNames
  //    emits clean unqualified $defs keys while explicit SchemaName wins and
  //    templates/projections keep conservative behavior.
  const auto default_schema = rfl::json::to_schema<BundleEnvelope>();
  EXPECT_NE(default_schema.find("inferred_ns__PlainEndpointReq"),
            std::string::npos)
      << default_schema;
  EXPECT_NE(default_schema.find(R"("ExplicitCustomName":{)"), std::string::npos)
      << default_schema;

  const auto unqual_schema =
      rfl::json::to_schema<BundleEnvelope, rfl::UnqualifiedSchemaNames,
                           rfl::CatalogDocs<DocCatalog>>();
  EXPECT_NE(unqual_schema.find(R"("BundleEnvelope":{)"), std::string::npos)
      << unqual_schema;
  EXPECT_NE(unqual_schema.find(R"("PlainEndpointReq":{)"), std::string::npos)
      << unqual_schema;
  EXPECT_NE(unqual_schema.find(R"("PlainEndpointResp":{)"), std::string::npos)
      << unqual_schema;
  EXPECT_NE(unqual_schema.find(R"("ExplicitCustomName":{)"), std::string::npos)
      << unqual_schema;
  EXPECT_NE(unqual_schema.find(R"("NamedProjection":{)"), std::string::npos)
      << unqual_schema;
  EXPECT_NE(unqual_schema.find(R"("PublishedMode":{)"), std::string::npos)
      << unqual_schema;
  EXPECT_NE(unqual_schema.find(R"("ReflectedMode":{)"), std::string::npos)
      << unqual_schema;
  EXPECT_NE(unqual_schema.find(R"("$ref":"#/$defs/RecursiveTree")"),
            std::string::npos)
      << unqual_schema;
  // Template still keeps its full sanitized name.
  EXPECT_NE(unqual_schema.find("GenericEnvelope_int_"), std::string::npos)
      << unqual_schema;
  // CatalogDocs composes cleanly alongside UnqualifiedSchemaNames.
  EXPECT_NE(unqual_schema.find("Endpoint request DTO."), std::string::npos)
      << unqual_schema;
  EXPECT_NE(unqual_schema.find("Target resource identifier."),
            std::string::npos)
      << unqual_schema;

  // 2. Disambiguated pair with explicit SchemaName succeeds cleanly.
  const auto disambig_schema =
      rfl::json::to_schema<DisambigEnvelope, rfl::UnqualifiedSchemaNames>();
  EXPECT_NE(disambig_schema.find(R"("DisambiguatedLeaf":{)"), std::string::npos)
      << disambig_schema;
  EXPECT_NE(disambig_schema.find(R"("GammaDisambiguatedLeaf":{)"),
            std::string::npos)
      << disambig_schema;

  // 3. Cross-namespace collisions fail loudly under UnqualifiedSchemaNames
  //    (both plain structs and TaggedUnion wrappers), while default full names
  //    coexist cleanly.
  const auto default_collide = rfl::json::to_schema<CollideEnvelope>();
  EXPECT_NE(default_collide.find("alpha__SharedLeaf"), std::string::npos);
  EXPECT_NE(default_collide.find("beta__SharedLeaf"), std::string::npos);
#if RFL_HAS_EXCEPTIONS
  try {
    (void)rfl::json::to_schema<CollideEnvelope, rfl::UnqualifiedSchemaNames>();
    FAIL() << "Expected std::invalid_argument on cross-namespace collision";
  } catch (const std::invalid_argument& e) {
    EXPECT_NE(std::string_view(e.what()).find("Duplicate schema name: SharedLeaf"),
              std::string_view::npos)
        << e.what();
  }

  using TaggedCollide =
      rfl::TaggedUnion<"kind", alpha::SharedLeaf, beta::SharedLeaf>;
  EXPECT_THROW(
      (rfl::json::to_schema<TaggedCollide, rfl::UnqualifiedSchemaNames>()),
      std::invalid_argument);
#endif

  // 4. DirectJson strips UnqualifiedSchemaNames to the exact canonical fast
  //    path with zero wire or runtime change.
  static_assert(rfl::internal::direct::is_direct_processor_pack_v<
                rfl::Processors<rfl::UnqualifiedSchemaNames>>);
  static_assert(
      std::is_same_v<
          rfl::internal::direct::canonical_direct_reader_processors_t<
              rfl::Processors<rfl::SnakeCaseToCamelCase,
                              rfl::UnqualifiedSchemaNames>>,
          rfl::Processors<rfl::SnakeCaseToCamelCase>>);
  static_assert(
      std::is_same_v<
          rfl::internal::direct::canonical_direct_writer_processors_t<
              rfl::Processors<rfl::SnakeCaseToCamelCase,
                              rfl::UnqualifiedSchemaNames>>,
          rfl::Processors<rfl::SnakeCaseToCamelCase>>);

  const auto w_default = rfl::json::write(PlainEndpointReq{"mic"});
  const auto w_unqual =
      rfl::json::write<rfl::UnqualifiedSchemaNames>(PlainEndpointReq{"mic"});
  EXPECT_EQ(w_default, w_unqual);
  const auto r_unqual =
      rfl::json::read<PlainEndpointReq, rfl::UnqualifiedSchemaNames>(w_unqual);
  ASSERT_TRUE(r_unqual.has_value());
  EXPECT_EQ(r_unqual->target, "mic");
}

}  // namespace test_unqualified_schema_names
