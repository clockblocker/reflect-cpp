#include <gtest/gtest.h>

#include <array>
#include <rfl/Metadata.hpp>
#include <rfl/Partial.hpp>
#include <rfl/Pick.hpp>
#include <rfl/SchemaName.hpp>
#include <rfl/TaggedUnion.hpp>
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
}  // namespace rpc_schema_name
