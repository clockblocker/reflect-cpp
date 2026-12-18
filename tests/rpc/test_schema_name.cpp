#include <gtest/gtest.h>

#include <array>
#include <rfl/Box.hpp>
#include <rfl/Metadata.hpp>
#include <rfl/Partial.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/SchemaName.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/UnqualifiedSchemaNames.hpp>
#include <rfl/rpc.hpp>
#include <rfl/rpc/jsonrpc.hpp>
#include <stdexcept>
#include <string>
#include <string_view>

namespace rpc_schema_name {
template <class T>
struct Response {
  T value;
};
using Number = Response<int>;
using Other = Response<bool>;

struct ServerConfig {
  int maxClients = 16;
  bool enabled = true;
};
}  // namespace rpc_schema_name

template <>
struct rfl::SchemaName<rpc_schema_name::Number> {
  static constexpr std::string_view value = "PublicNumber";
};

template <>
struct rfl::SchemaName<rpc_schema_name::Other> {
  static constexpr std::string_view value = "PublicNumber";
};

template <>
struct rfl::Metadata<rpc_schema_name::ServerConfig> {
  static constexpr std::array<rfl::FieldMeta, 1> fields = {{
      {.name = "maxClients",
       .description = "Maximum concurrent clients",
       .rename = "max_clients"},
  }};
};

template <>
struct rfl::SchemaName<rpc_schema_name::ServerConfig> {
  static constexpr std::string_view value = "ServerConfig";
};

namespace rpc_schema_name {
using Read = rfl::rpc::Procedure<"read", rfl::Nothing, Number>;
using Write = rfl::rpc::Procedure<"write", Number, rfl::Nothing>;
using Invalid = rfl::rpc::Procedure<"invalid", Other, rfl::Nothing>;

using ServerConfigPatch =
    rfl::Partial<rfl::Pick<ServerConfig, "max_clients", "enabled">>;

using GetServerConfig =
    rfl::rpc::Procedure<"server.getConfig", rfl::Nothing, ServerConfig>;
using PatchServerConfig =
    rfl::rpc::Procedure<"server.patchConfig", ServerConfigPatch, ServerConfig>;

using KindTagged = rfl::TaggedUnion<"kind", Number>;
using TypeTagged = rfl::TaggedUnion<"type", Number>;
using GetKindTagged = rfl::rpc::Procedure<"getKind", rfl::Nothing, KindTagged>;
using GetTypeTagged = rfl::rpc::Procedure<"getType", rfl::Nothing, TypeTagged>;
}  // namespace rpc_schema_name

template <>
struct rfl::SchemaName<rpc_schema_name::ServerConfigPatch> {
  static constexpr std::string_view value = "ServerConfigPatch";
};

namespace rpc_schema_name {
TEST(rpc, schema_name_shared_across_procedures) {
  const auto json = rfl::rpc::to_manifest<rfl::rpc::Group<Read, Write>>();
  EXPECT_NE(json.find(R"("PublicNumber":{)"), std::string::npos);
  EXPECT_NE(json.find(R"("success":{"$ref":"#/$defs/PublicNumber"})"),
            std::string::npos);
  EXPECT_NE(json.find(R"("payload":{"$ref":"#/$defs/PublicNumber"})"),
            std::string::npos);
  EXPECT_EQ(json.find("rpc_schema_name"), std::string::npos);
#if RFL_HAS_EXCEPTIONS
  using Bad = rfl::rpc::Group<Read, Invalid>;
  EXPECT_THROW(rfl::rpc::to_manifest<Bad>(), std::invalid_argument);
  using BadTagged = rfl::rpc::Group<GetKindTagged, GetTypeTagged>;
  EXPECT_THROW(rfl::rpc::to_manifest<BadTagged>(), std::invalid_argument);
#endif
}

TEST(rpc, guarded_direct_processed_t_metadata_and_dto_schema_name) {
  using Api = rfl::rpc::Group<GetServerConfig, PatchServerConfig>;
  const auto manifest = rfl::rpc::to_manifest<Api>();
  EXPECT_NE(manifest.find(R"("ServerConfig":{)"), std::string::npos)
      << manifest;
  EXPECT_NE(manifest.find(R"("ServerConfigPatch":{)"), std::string::npos)
      << manifest;
  EXPECT_NE(manifest.find(R"("max_clients":)"), std::string::npos) << manifest;
  EXPECT_EQ(manifest.find(R"("maxClients")"), std::string::npos) << manifest;

  rfl::rpc::Router router;
  ServerConfig state{.maxClients = 32, .enabled = true};
  router.add<GetServerConfig>([&]() { return state; });
  router.add<PatchServerConfig>([&](const ServerConfigPatch& _patch) {
    if (_patch.get<"max_clients">().has_value()) {
      state.maxClients = *_patch.get<"max_clients">();
    }
    if (_patch.get<"enabled">().has_value()) {
      state.enabled = *_patch.get<"enabled">();
    }
    return state;
  });

  const auto get_resp = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":1,"method":"server.getConfig"})", router);
  ASSERT_TRUE(get_resp.has_value());
  EXPECT_NE(get_resp->find(R"("max_clients":32)"), std::string::npos)
      << *get_resp;
  EXPECT_EQ(get_resp->find(R"("maxClients")"), std::string::npos) << *get_resp;

  const auto patch_resp = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":2,"method":"server.patchConfig","params":{"max_clients":64}})",
      router);
  ASSERT_TRUE(patch_resp.has_value());
  EXPECT_NE(patch_resp->find(R"("max_clients":64)"), std::string::npos)
      << *patch_resp;
  EXPECT_EQ(patch_resp->find(R"("maxClients")"), std::string::npos)
      << *patch_resp;
  EXPECT_EQ(state.maxClients, 64);
  EXPECT_TRUE(state.enabled);
}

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
struct RecursiveTree {
  int id = 0;
  std::optional<rfl::Box<RecursiveTree>> next;
};
template <class T>
struct GenericEnvelope {
  T payload;
};
enum class PublishedMode { Fast, Safe };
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
}  // namespace inferred_ns
}  // namespace rpc_schema_name

template <>
struct rfl::SchemaName<rpc_schema_name::inferred_ns::OverrideWinsDto> {
  static constexpr std::string_view value = "ExplicitCustomName";
};

template <>
struct rfl::SchemaName<rpc_schema_name::inferred_ns::NamedProjection> {
  static constexpr std::string_view value = "NamedProjection";
};

template <>
struct rfl::SchemaName<rpc_schema_name::inferred_ns::PublishedMode> {
  static constexpr std::string_view value = "PublishedMode";
};

template <>
struct rfl::SchemaName<rpc_schema_name::inferred_ns::gamma::DisambiguatedLeaf> {
  static constexpr std::string_view value = "GammaDisambiguatedLeaf";
};

namespace rpc_schema_name {

TEST(rpc, unqualified_schema_names_opt_in_precedence_and_collisions) {
  using namespace inferred_ns;

  // 1. Consteval identifier-only inference & conservative rejections.
  static_assert(rfl::has_inferred_schema_name_v<PlainEndpointReq>);
  static_assert(rfl::inferred_schema_name<PlainEndpointReq>() ==
                "PlainEndpointReq");
  static_assert(rfl::inferred_schema_name<PublishedMode>() == "PublishedMode");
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
  static_assert(rfl::internal::infer_unqualified_schema_name("enum Ns::Mode") ==
                "Mode");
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

  // 2. resolved_schema_name matches exact $defs publishing rules.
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
  EXPECT_TRUE(
      (rfl::resolved_schema_name<InlineMode, rfl::UnqualifiedSchemaNames>()
           .empty()));

  // 3. Default manifest is untouched; opt-in UnqualifiedSchemaNames emits
  //    clean unqualified $defs keys while explicit SchemaName takes precedence.
  using PingProc = rfl::rpc::Procedure<"ping", PlainEndpointReq,
                                       PlainEndpointResp>;
  using OverrideProc =
      rfl::rpc::Procedure<"override", NamedProjection, OverrideWinsDto>;
  using TreeProc = rfl::rpc::Procedure<"tree", rfl::Nothing, RecursiveTree>;
  using EnumProc = rfl::rpc::Procedure<"mode", PublishedMode, InlineMode>;
  using Api = rfl::rpc::Group<PingProc, OverrideProc, TreeProc, EnumProc>;

  const auto default_manifest = rfl::rpc::to_manifest<Api>();
  EXPECT_NE(default_manifest.find("inferred_ns__PlainEndpointReq"),
            std::string::npos)
      << default_manifest;
  EXPECT_NE(default_manifest.find(R"("ExplicitCustomName":{)"),
            std::string::npos)
      << default_manifest;

  const auto unqual_manifest =
      rfl::rpc::to_manifest<Api, rfl::UnqualifiedSchemaNames>();
  EXPECT_EQ(unqual_manifest.find("inferred_ns"), std::string::npos)
      << unqual_manifest;
  EXPECT_NE(unqual_manifest.find(R"("PlainEndpointReq":{)"), std::string::npos)
      << unqual_manifest;
  EXPECT_NE(unqual_manifest.find(R"("PlainEndpointResp":{)"), std::string::npos)
      << unqual_manifest;
  EXPECT_NE(unqual_manifest.find(R"("ExplicitCustomName":{)"),
            std::string::npos)
      << unqual_manifest;
  EXPECT_NE(unqual_manifest.find(R"("NamedProjection":{)"), std::string::npos)
      << unqual_manifest;
  EXPECT_NE(unqual_manifest.find(R"("PublishedMode":{)"), std::string::npos)
      << unqual_manifest;
  EXPECT_NE(unqual_manifest.find(R"("$ref":"#/$defs/RecursiveTree")"),
            std::string::npos)
      << unqual_manifest;

  // 4. Disambiguated pair with explicit SchemaName succeeds cleanly.
  using DisambigApi = rfl::rpc::Group<
      rfl::rpc::Procedure<"b", beta::DisambiguatedLeaf, rfl::Nothing>,
      rfl::rpc::Procedure<"g", gamma::DisambiguatedLeaf, rfl::Nothing>>;
  const auto disambig_manifest =
      rfl::rpc::to_manifest<DisambigApi, rfl::UnqualifiedSchemaNames>();
  EXPECT_NE(disambig_manifest.find(R"("DisambiguatedLeaf":{)"),
            std::string::npos);
  EXPECT_NE(disambig_manifest.find(R"("GammaDisambiguatedLeaf":{)"),
            std::string::npos);

  // 5. Cross-namespace collision under UnqualifiedSchemaNames fails loudly
  //    (both plain structs and TaggedUnion wrappers), while default full names
  //    coexist cleanly.
  using CollideApi = rfl::rpc::Group<
      rfl::rpc::Procedure<"a", alpha::SharedLeaf, rfl::Nothing>,
      rfl::rpc::Procedure<"b", beta::SharedLeaf, rfl::Nothing>>;
  const auto default_collide = rfl::rpc::to_manifest<CollideApi>();
  EXPECT_NE(default_collide.find("alpha__SharedLeaf"), std::string::npos);
  EXPECT_NE(default_collide.find("beta__SharedLeaf"), std::string::npos);
#if RFL_HAS_EXCEPTIONS
  EXPECT_THROW(
      (rfl::rpc::to_manifest<CollideApi, rfl::UnqualifiedSchemaNames>()),
      std::invalid_argument);

  using TaggedCollide =
      rfl::TaggedUnion<"kind", alpha::SharedLeaf, beta::SharedLeaf>;
  EXPECT_THROW(
      (rfl::json::to_schema<TaggedCollide, rfl::UnqualifiedSchemaNames>()),
      std::invalid_argument);
#endif

  // 6. Runtime codecs strip UnqualifiedSchemaNames with zero wire change.
  const auto w_default = rfl::json::write(PlainEndpointReq{"mic"});
  const auto w_unqual =
      rfl::json::write<rfl::UnqualifiedSchemaNames>(PlainEndpointReq{"mic"});
  EXPECT_EQ(w_default, w_unqual);
  const auto r_unqual =
      rfl::json::read<PlainEndpointReq, rfl::UnqualifiedSchemaNames>(w_unqual);
  ASSERT_TRUE(r_unqual.has_value());
  EXPECT_EQ(r_unqual->target, "mic");
}
}  // namespace rpc_schema_name
