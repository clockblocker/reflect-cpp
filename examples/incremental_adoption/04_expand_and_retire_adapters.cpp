// Stage 4: Expand category by category, compose `Group` + `DocCatalog`, retire
// legacy adapters (including optional `bind_router` JSON-RPC 2.0), and check
// contract compatibility across versions with `<rfl/rpc/compat.hpp>`.
//
// CLI flags (optional):
//   --manifest              Print v1 manifest JSON to stdout and exit 0
//   --manifest-v2-safe      Print backwards-compatible v2 manifest JSON
//   --manifest-v2-breaking  Print breaking v2 manifest JSON

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <rfl.hpp>
#include <rfl/DocCatalog.hpp>
#include <rfl/WireMetadata.hpp>
#include <rfl/json.hpp>
#include <rfl/rpc.hpp>
#include <rfl/rpc/Bind.hpp>
#include <rfl/rpc/Manifest.hpp>
#include <rfl/rpc/compat.hpp>
#include <rfl/rpc/jsonrpc.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace stage4 {

// ---------------------------------------------------------------------------
// Category 1: Audio
// ---------------------------------------------------------------------------

struct GetVolumeReq {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>,
                 rfl::Size<rfl::Maximum<64>>>
      channel;
};

struct GetVolumeResp {
  rfl::Validator<double, rfl::Minimum<-100.0>, rfl::Maximum<20.0>> gain_db;
  bool muted = false;
};

struct ChannelNotFound {
  std::string channel;
};

using GetVolumeProc = rfl::rpc::Procedure<"audio.getVolume", GetVolumeReq,
                                          GetVolumeResp, ChannelNotFound>;
using AudioGroup = rfl::rpc::Group<GetVolumeProc>;

// ---------------------------------------------------------------------------
// Category 2: Scenes (added incrementally in its own group & doc section)
// ---------------------------------------------------------------------------

struct ListScenesResp {
  std::string current_scene;
  std::vector<std::string> scenes;
};

struct SetSceneReq {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> scene_name;
};

struct SceneNotFound {
  std::string scene_name;
};

using ListScenesProc =
    rfl::rpc::Procedure<"scenes.list", rfl::Nothing, ListScenesResp>;
using SetSceneProc = rfl::rpc::Procedure<"scenes.setCurrent", SetSceneReq,
                                         rfl::Nothing, SceneNotFound>;
using ScenesGroup = rfl::rpc::Group<ListScenesProc, SetSceneProc>;

// Composed server contract (flat across all migrated categories; duplicate
// procedure names across categories are rejected at compile time).
using AllProcsV1 = rfl::rpc::Group<AudioGroup, ScenesGroup>;
static_assert(!rfl::rpc::has_duplicate_procedure_names_v<AllProcsV1>);

// ---------------------------------------------------------------------------
// Composed exporter-only documentation catalog across categories
// ---------------------------------------------------------------------------

struct EndpointMeta {
  std::string_view description{};
  std::string_view category{};
};

struct CategoryDefaults {
  std::string_view category;
  constexpr EndpointMeta operator()(EndpointMeta _m) const noexcept {
    if (_m.category.empty()) {
      _m.category = category;
    }
    return _m;
  }
};

struct AudioDocs {
  static constexpr auto d =
      rfl::doc_builder<EndpointMeta>(CategoryDefaults{"audio"});
  static constexpr auto entries = rfl::doc_section(
      d.proc<GetVolumeProc>(
          {.description = "Returns the current gain and mute state."},
          rfl::req_fields({{rfl::field_key<&GetVolumeReq::channel>(),
                            "Target audio channel"}}),
          rfl::resp_fields({{rfl::field_key<&GetVolumeResp::gain_db>(),
                             "Gain in decibels"},
                            {rfl::field_key<&GetVolumeResp::muted>(),
                             "True when muted"}})));
};

struct ScenesDocs {
  static constexpr auto d =
      rfl::doc_builder<EndpointMeta>(CategoryDefaults{"scenes"});
  static constexpr auto entries = rfl::doc_section(
      d.proc<ListScenesProc>(
          {.description = "Lists available scenes and the active scene."},
          rfl::resp_fields({{"current_scene", "Currently active scene"},
                            {"scenes", "All configured scene names"}})),
      d.proc<SetSceneProc>(
          {.description = "Switches the active scene."},
          rfl::req_fields({{"scene_name", "Name of the scene to activate"}})));
};

struct AllDocs : rfl::DocCatalog<AudioDocs, ScenesDocs> {};
static_assert(AllDocs::validate_unique_keys());
static_assert(AllDocs::assert_all_procs_documented<AllProcsV1>());

// ---------------------------------------------------------------------------
// Simulated v2 contract evolutions for compatibility checking
// ---------------------------------------------------------------------------

struct GetVolumeReqV2Safe {
  // Wider max length + optional field -> backwards compatible!
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>,
                 rfl::Size<rfl::Maximum<128>>>
      channel;
  std::optional<bool> include_peak;
};

struct GetVolumeRespV2Safe {
  // Narrower output range -> backwards compatible!
  rfl::Validator<double, rfl::Minimum<-60.0>, rfl::Maximum<12.0>> gain_db;
  bool muted = false;
};

using GetVolumeV2Safe =
    rfl::rpc::Procedure<"audio.getVolume", GetVolumeReqV2Safe,
                        GetVolumeRespV2Safe, ChannelNotFound>;
using AllProcsV2Safe =
    rfl::rpc::Group<rfl::rpc::Group<GetVolumeV2Safe>, ScenesGroup>;

struct GetVolumeReqV2Breaking {
  // Tighter bound + newly required field -> breaking!
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<4>>,
                 rfl::Size<rfl::Maximum<32>>>
      channel;
  bool required_token = false;
};

using GetVolumeV2Breaking =
    rfl::rpc::Procedure<"audio.getVolume", GetVolumeReqV2Breaking,
                        GetVolumeResp, ChannelNotFound>;
// Also drops `scenes.setCurrent` -> breaking!
using AllProcsV2Breaking =
    rfl::rpc::Group<GetVolumeV2Breaking, ListScenesProc>;

// ---------------------------------------------------------------------------
// Unified service registered onto rfl::rpc::Router via `bind_router`
// (legacy manual JSON adapters fully retired)
// ---------------------------------------------------------------------------

struct MixerService {
  std::string* current_scene = nullptr;

  GetVolumeProc::OutcomeType operator()(rfl::rpc::Of<GetVolumeProc>,
                                        const GetVolumeReq& _req) const {
    if (_req.channel.value() != "mic") {
      return ChannelNotFound{.channel = _req.channel.value()};
    }
    return GetVolumeResp{.gain_db = -3.0, .muted = false};
  }

  ListScenesResp operator()(rfl::rpc::Of<ListScenesProc>) const {
    return ListScenesResp{.current_scene = *current_scene,
                          .scenes = {"Intro", "Main", "Outro"}};
  }

  SetSceneProc::OutcomeType operator()(rfl::rpc::Of<SetSceneProc>,
                                       const SetSceneReq& _req) const {
    if (_req.scene_name.value() != "Intro" &&
        _req.scene_name.value() != "Main" &&
        _req.scene_name.value() != "Outro") {
      return SceneNotFound{.scene_name = _req.scene_name.value()};
    }
    *current_scene = _req.scene_name.value();
    return rfl::Nothing{};
  }
};

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "Stage 4 CHECK failed at %s:%d: %s\n", __FILE__,  \
                   __LINE__, #cond);                                         \
      std::abort();                                                          \
    }                                                                        \
  } while (false)

int run(const int _argc, char** _argv) {
  const std::string v1_manifest =
      rfl::rpc::to_manifest<AllProcsV1, rfl::CatalogDocs<AllDocs>>();
  const std::string v2_safe_manifest = rfl::rpc::to_manifest<AllProcsV2Safe>();
  const std::string v2_break_manifest =
      rfl::rpc::to_manifest<AllProcsV2Breaking>();

  if (_argc > 1) {
    const std::string_view arg(_argv[1]);
    if (arg == "--manifest") {
      std::fwrite(v1_manifest.data(), 1, v1_manifest.size(), stdout);
      std::fputc('\n', stdout);
      return 0;
    }
    if (arg == "--manifest-v2-safe") {
      std::fwrite(v2_safe_manifest.data(), 1, v2_safe_manifest.size(), stdout);
      std::fputc('\n', stdout);
      return 0;
    }
    if (arg == "--manifest-v2-breaking") {
      std::fwrite(v2_break_manifest.data(), 1, v2_break_manifest.size(), stdout);
      std::fputc('\n', stdout);
      return 0;
    }
  }

  // 1. Register all categories onto Router in ONE call (0 manual adapters!).
  std::string active_scene = "Intro";
  rfl::rpc::Router<> router;
  rfl::rpc::bind_router<AllProcsV1>(router, MixerService{&active_scene});
  CHECK(router.has_all<AllProcsV1>());

  // 2. Live JSON-RPC 2.0 dispatch across both categories.
  const auto r1 = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":1,"method":"audio.getVolume","params":{"channel":"mic"}})",
      router);
  CHECK(r1.has_value() && r1->find(R"("gain_db":-3.0)") != std::string::npos);

  const auto r2 = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":2,"method":"scenes.setCurrent","params":{"scene_name":"Main"}})",
      router);
  CHECK(r2.has_value() && active_scene == "Main");

  const auto r3 = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":3,"method":"scenes.list"})", router);
  CHECK(r3.has_value() &&
        r3->find(R"("current_scene":"Main")") != std::string::npos);

  // 3. Generic contract compatibility verification via `<rfl/rpc/compat.hpp>`.
  const auto safe =
      rfl::rpc::check_manifest_compatibility(v1_manifest, v2_safe_manifest);
  CHECK(safe.has_value() && safe->ok());

  const auto broken =
      rfl::rpc::check_manifest_compatibility(v1_manifest, v2_break_manifest);
  CHECK(broken.has_value() && !broken->ok() && broken->has_breaking());
  const std::string report = broken->format();
  CHECK(report.find("audio.getVolume.payload.required_token: now required") !=
        std::string::npos);
  CHECK(report.find("scenes.setCurrent: removed") != std::string::npos);

  return 0;
}

}  // namespace stage4

int main(int argc, char** argv) { return stage4::run(argc, argv); }
