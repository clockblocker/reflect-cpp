#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <optional>
#include <rfl/DocCatalog.hpp>
#include <rfl/Flatten.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/WireMetadata.hpp>
#include <rfl/introspect.hpp>
#include <rfl/json.hpp>
#include <rfl/rpc.hpp>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <vector>

namespace test_doc_catalog {

// ----------------------------------------------------------------------------
// Domain DTOs, selectors, flattened requests, renamed fields, events, procs
// ----------------------------------------------------------------------------

struct InputSelector {
  std::optional<std::string> canvasUuid;
  std::optional<std::string> inputName;
  std::optional<std::string> inputUuid;
};

struct GetInputListRequest {
  std::optional<std::string> inputKind;
};

struct GetInputListResponse {
  std::vector<std::string> inputs;
};

struct CreateInputRequest {
  rfl::Flatten<InputSelector> selector_part;
  std::string inputKind;
  std::optional<bool> sceneItemEnabled;
};

struct CreateInputResponse {
  std::string inputUuid;
  int sceneItemId = 0;
};

struct GetInputMuteResponse {
  bool inputMuted = false;
};

struct KeyModifiers {
  std::optional<bool> shift;
  std::optional<bool> control;
};

struct TriggerHotkeyRequest {
  std::optional<std::string> keyId;
  std::optional<KeyModifiers> keyModifiers;
};

struct AudioTracks {
  bool track1 = true;
  bool track2 = false;
};

struct RuntimeProseDto {
  int count = 0;
};

struct InputCreatedData {
  std::string inputName;
  std::string inputUuid;
};

template <class T>
struct TemplatedDto {
  T payload_value{};
};

struct CustomExtraWithAdl {
  std::string_view col;
  int weight = 0;
};

constexpr std::string_view rfl_doc_extra_field_name(
    const CustomExtraWithAdl& _e) noexcept {
  return _e.col;
}

struct CustomExtraWithExplicitProj {
  std::string_view target_key;
  bool flag = false;
};

// Procedures & Events (OBS-like shapes without any OBS dependency in rfl)
using GetInputListProc =
    rfl::rpc::Procedure<"GetInputList", GetInputListRequest,
                        GetInputListResponse>;
using CreateInputProc =
    rfl::rpc::Procedure<"CreateInput", CreateInputRequest, CreateInputResponse>;
using GetInputMuteProc =
    rfl::rpc::Procedure<"GetInputMute", InputSelector, GetInputMuteResponse>;
using ToggleInputMuteProc =
    rfl::rpc::Procedure<"ToggleInputMute", InputSelector, rfl::Nothing>;
using TriggerHotkeyProc =
    rfl::rpc::Procedure<"TriggerHotkey", TriggerHotkeyRequest, rfl::Nothing>;
using PingProc = rfl::rpc::Procedure<"Ping", rfl::Nothing, rfl::Nothing>;

struct InputCreatedEvent {
  using Data = InputCreatedData;
};

using DemoGroup = rfl::rpc::Group<GetInputListProc, CreateInputProc,
                                  GetInputMuteProc, ToggleInputMuteProc,
                                  TriggerHotkeyProc, PingProc>;

}  // namespace test_doc_catalog

template <>
struct rfl::WireMetadata<test_doc_catalog::AudioTracks> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "track1", .rename = "1"},
      {.name = "track2", .rename = "2"},
  };
};

namespace test_doc_catalog {

using PickedTrackNT = rfl::Pick<AudioTracks, "1">;
using ReadonlyTrackPick = rfl::Readonly<PickedTrackNT>;

// ----------------------------------------------------------------------------
// Consumer-defined extensible contract metadata, category defaults, and extras
// ----------------------------------------------------------------------------

struct ContractMeta {
  std::string_view description{};
  std::string_view category{};
  int complexity = 1;
  std::string_view initialVersion = "5.0.0";
};

struct CategoryDefaults {
  std::string_view category;
  std::string_view initialVersion = {};

  constexpr ContractMeta operator()(ContractMeta _m) const noexcept {
    if (_m.category.empty()) {
      _m.category = category;
    }
    if (!initialVersion.empty() && _m.initialVersion == "5.0.0") {
      _m.initialVersion = initialVersion;
    }
    return _m;
  }
};

struct FieldExtra {
  std::string_view wireName;
  std::string_view optionalBehavior{};
  bool expandNested = false;
  bool hiddenFromCatalog = false;
};

static rfl::DocView runtime_prose_provider() {
  static constexpr rfl::FieldDoc kFields[] = {
      {.name = "count", .description = "Out-of-line runtime count prose"},
  };
  return rfl::DocView{.description = "Out-of-line runtime DTO description",
                      .fields = kFields};
}

// ----------------------------------------------------------------------------
// Compact exporter-only sections (zero Describe/DescribeFields/template<>!)
// ----------------------------------------------------------------------------

struct SharedDocsSection {
  static constexpr auto d = rfl::doc_builder<ContractMeta, FieldExtra>();
  static constexpr auto entries = rfl::doc_section(
      d.type<InputSelector>(
          "Shared input selector",
          rfl::fields({
              {rfl::field_key<&InputSelector::canvasUuid>(),
               "UUID of the canvas"},
              {rfl::field_key<&InputSelector::inputName>(),
               "Name of the input"},
              {rfl::field_key<&InputSelector::inputUuid>(),
               "UUID of the input"},
          }),
          d.extras({
              {.wireName = "canvasUuid", .hiddenFromCatalog = true},
          })),
      d.type<KeyModifiers>(
          "Key modifier flags",
          rfl::fields({
              {"shift", "Press Shift"},
              {"control", "Press CTRL"},
          })),
      d.type<AudioTracks>(
          "Mixer tracks",
          rfl::fields({
              {rfl::field_key<&AudioTracks::track1>(), "Audio track 1"},
              {"2", "Audio track 2"},
          }),
          d.extras({
              {.wireName = "track1", .optionalBehavior = "true"},
          })),
      d.type<PickedTrackNT>(
          rfl::fields({
              {"1", "Picked track 1"},
          }),
          d.extras({
              {.wireName = "1", .optionalBehavior = "picked-default"},
          })),
      d.type<RuntimeProseDto>(rfl::doc_provider(&runtime_prose_provider)));
};

struct InputsDocsSection {
  static constexpr auto d =
      rfl::doc_builder<ContractMeta, FieldExtra>(CategoryDefaults{"inputs"});

  static constexpr auto entries = rfl::doc_section(
      d.proc<GetInputListProc>(
          {.description = "Gets an array of all inputs.", .complexity = 2},
          rfl::req_fields({
              {rfl::field_key<&GetInputListRequest::inputKind>(),
               "Restrict to inputs of this kind"},
          }),
          rfl::resp_fields({
              {rfl::field_key<&GetInputListResponse::inputs>(),
               "Array of inputs"},
          }),
          d.req_extras({
              {.wireName = "inputKind", .optionalBehavior = "All kinds"},
          })),
      d.proc<CreateInputProc>(
          {.description = "Creates a new input.", .complexity = 3},
          // Also verifies flattened field names + out-of-order parts.
          d.req_extras({
              {.wireName = "sceneItemEnabled", .optionalBehavior = "True"},
          }),
          rfl::resp_fields({
              {"inputUuid", "UUID of created input"},
              {"sceneItemId", "ID of created scene item"},
          }),
          rfl::req_fields({
              {"inputName", "Name of the new input"},
              {"inputKind", "Kind of input"},
              {"sceneItemEnabled", "Whether scene item is enabled"},
          })),
      d.proc<GetInputMuteProc>(
          {.description = "Gets mute state of an input.", .complexity = 2},
          rfl::req_overrides({
              {"inputName", "Name of input to query mute state"},
              {"inputUuid", "UUID of input to query mute state"},
          }),
          rfl::hidden_req_fields({"canvasUuid"}),
          rfl::resp_fields({
              {"inputMuted", "Whether input is muted"},
          })),
      d.proc<ToggleInputMuteProc>(
          {.description = "Toggles mute state of an input.", .complexity = 2},
          rfl::req_overrides({
              {"inputName", "Name of input to toggle mute"},
              {"inputUuid", "UUID of input to toggle mute"},
          })),
      d.proc<InputCreatedEvent>(
          {.description = "An input was created.",
           .complexity = 2,
           .initialVersion = "5.1.0"},
          rfl::data_fields({
              {"inputName", "Name of created input"},
              {"inputUuid", "UUID of created input"},
          })));
};

struct GeneralDocsSection {
  static constexpr auto entries = rfl::doc_section(
      CategoryDefaults{"general"},
      rfl::proc_doc<TriggerHotkeyProc>(
          ContractMeta{.description = "Triggers a hotkey.", .complexity = 4},
          rfl::req_fields({
              {"keyId", "Key identifier"},
              {"keyModifiers", "Modifier keys"},
          }),
          rfl::req_extras<FieldExtra>({
              {.wireName = "keyId", .optionalBehavior = "Not pressed"},
              {.wireName = "keyModifiers",
               .optionalBehavior = "Ignored",
               .expandNested = true},
          })),
      // Explicit category override beats section default.
      rfl::proc_doc<PingProc>(ContractMeta{.description = "Health check.",
                                           .category = "system"}),
      // Standalone extras_doc for KeyModifiers defined in another section.
      rfl::extras_doc<KeyModifiers>(rfl::extras<FieldExtra>({
          {.wireName = "shift", .optionalBehavior = "Not pressed"},
          {.wireName = "control", .optionalBehavior = "Not pressed"},
      })));
};

struct DemoCatalog : rfl::DocCatalog<SharedDocsSection, InputsDocsSection,
                                     GeneralDocsSection> {};

using DemoDocs = rfl::CatalogDocs<DemoCatalog>;

// ----------------------------------------------------------------------------
// Compile-time checks: field_key, FieldKey, checked_field_*, DocCatalog
// ----------------------------------------------------------------------------

static_assert(rfl::field_key<&GetInputListRequest::inputKind>() == "inputKind");
static_assert(rfl::field_key<&TemplatedDto<std::string>::payload_value>() ==
              "payload_value");

static_assert(rfl::is_valid_field_doc_name<CreateInputRequest>("inputName"));
static_assert(rfl::is_valid_field_doc_name<CreateInputRequest>("canvasUuid"));
static_assert(rfl::is_valid_field_doc_name<CreateInputRequest>("inputKind"));
static_assert(!rfl::is_valid_field_doc_name<CreateInputRequest>("noSuchField"));
static_assert(rfl::is_valid_field_doc_name<AudioTracks>("track1"));
static_assert(rfl::is_valid_field_doc_name<AudioTracks>("1"));
static_assert(!rfl::is_valid_field_doc_name<AudioTracks>("track9"));

constexpr rfl::FieldKey<CreateInputRequest> kCheckedFlatKey = "canvasUuid";
static_assert(std::string_view(kCheckedFlatKey) == "canvasUuid");

constexpr auto kCheckedHidden =
    rfl::checked_field_names<InputSelector>({"canvasUuid", "inputUuid"});
static_assert(kCheckedHidden.size() == 2u);
static_assert(kCheckedHidden[0] == "canvasUuid");

constexpr auto kCheckedAdl = rfl::checked_field_entries<InputSelector>(
    {CustomExtraWithAdl{.col = "inputName", .weight = 5}});
static_assert(kCheckedAdl.size() == 1u && kCheckedAdl[0].weight == 5);

constexpr auto kCheckedProj = rfl::checked_field_entries<InputSelector>(
    {CustomExtraWithExplicitProj{.target_key = "inputUuid", .flag = true}},
    &CustomExtraWithExplicitProj::target_key);
static_assert(kCheckedProj.size() == 1u && kCheckedProj[0].flag);

static_assert(DemoCatalog::validate_unique_keys());
static_assert(DemoCatalog::section_count == 3u);
static_assert(DemoCatalog::total_proc_count == 7u);
static_assert(DemoCatalog::all_procs_documented<DemoGroup>());
static_assert(DemoCatalog::assert_all_procs_documented<DemoGroup>());
static_assert(
    DemoCatalog::all_procs_documented<std::tuple<InputCreatedEvent>>());

// Verify category defaults & explicit overrides + static .rodata pointers.
static_assert(DemoCatalog::proc_meta<GetInputListProc>().category == "inputs");
static_assert(DemoCatalog::proc_meta<GetInputListProc>().complexity == 2);
static_assert(DemoCatalog::proc_meta<GetInputListProc>().initialVersion ==
              "5.0.0");
static_assert(DemoCatalog::proc_meta<InputCreatedEvent>().category == "inputs");
static_assert(DemoCatalog::proc_meta<InputCreatedEvent>().initialVersion ==
              "5.1.0");
static_assert(DemoCatalog::proc_meta<TriggerHotkeyProc>().category ==
              "general");
static_assert(DemoCatalog::proc_meta<PingProc>().category == "system");
constexpr const ContractMeta* kStaticMetaPtr =
    &DemoCatalog::proc_meta<GetInputListProc>();
static_assert(kStaticMetaPtr->category == "inputs");

// Verify procedure overrides & hidden fields.
static_assert(DemoCatalog::req_overrides<GetInputMuteProc>().size() == 2u);
static_assert(DemoCatalog::req_overrides<GetInputMuteProc>()[0].description ==
              "Name of input to query mute state");
static_assert(DemoCatalog::req_overrides<ToggleInputMuteProc>()[0].description ==
              "Name of input to toggle mute");
static_assert(DemoCatalog::hidden_req_fields<GetInputMuteProc>().size() == 1u);
static_assert(DemoCatalog::hidden_req_fields<GetInputMuteProc>()[0] ==
              "canvasUuid");
static_assert(DemoCatalog::hidden_req_fields<ToggleInputMuteProc>().empty());

// Verify CatalogDocs<DemoCatalog> constexpr_field_doc + Flatten fallback.
static_assert(
    rfl::constexpr_struct_description<KeyModifiers, DemoDocs>() ==
    "Key modifier flags");
static_assert(
    rfl::constexpr_field_doc<GetInputListRequest, DemoDocs>(0, "inputKind")
        ->description == "Restrict to inputs of this kind");
static_assert(
    rfl::constexpr_field_doc<GetInputListResponse, DemoDocs>(0, "inputs")
        ->description == "Array of inputs");
static_assert(
    rfl::constexpr_field_doc<InputCreatedData, DemoDocs>(0, "inputName")
        ->description == "Name of created input");
// CreateInputRequest overrides inputName directly and inherits inputUuid from
// flattened InputSelector!
static_assert(
    rfl::constexpr_field_doc<CreateInputRequest, DemoDocs>(1, "inputName")
        ->description == "Name of the new input");
static_assert(
    rfl::constexpr_field_doc<CreateInputRequest, DemoDocs>(2, "inputUuid")
        ->description == "UUID of the input");

// Verify find_field_extra direct, standalone extras_doc, wire-rename, and
// recursive Flatten fallback (for arbitrary member name `selector_part`!).
static_assert(
    DemoCatalog::find_field_extra<GetInputListRequest, FieldExtra>("inputKind")
        ->optionalBehavior == "All kinds");
static_assert(
    DemoCatalog::find_field_extra<KeyModifiers, FieldExtra>("shift")
        ->optionalBehavior == "Not pressed");
static_assert(
    DemoCatalog::find_field_extra<TriggerHotkeyRequest, FieldExtra>(
        "keyModifiers")
        ->expandNested);
static_assert(
    DemoCatalog::find_field_extra<CreateInputRequest, FieldExtra>("canvasUuid")
        ->hiddenFromCatalog);
static_assert(
    DemoCatalog::find_field_extra<CreateInputRequest, FieldExtra>(
        "sceneItemEnabled")
        ->optionalBehavior == "True");
// Wire-renamed field ("track1" -> "1") lookup by wire name "1"!
static_assert(
    DemoCatalog::find_field_extra<AudioTracks, FieldExtra>("1", "track1")
        ->optionalBehavior == "true");
static_assert(
    DemoCatalog::find_field_extra<ReadonlyTrackPick, FieldExtra>("1")
        ->optionalBehavior == "picked-default");

TEST(json, doc_catalog_interop_with_introspect_schema_manifest_and_provider) {
  // 1. rfl::for_each_field with CatalogDocs<DemoCatalog>
  std::vector<std::pair<std::string, std::string>> create_fields;
  rfl::for_each_field<CreateInputRequest, DemoDocs>([&](const rfl::FieldInfo& _f) {
    create_fields.emplace_back(std::string(_f.name),
                               std::string(_f.description));
  });
  ASSERT_EQ(create_fields.size(), 5u);
  EXPECT_EQ(create_fields[0],
            std::make_pair(std::string("canvasUuid"),
                           std::string("UUID of the canvas")));
  EXPECT_EQ(create_fields[1],
            std::make_pair(std::string("inputName"),
                           std::string("Name of the new input")));
  EXPECT_EQ(create_fields[2],
            std::make_pair(std::string("inputUuid"),
                           std::string("UUID of the input")));
  EXPECT_EQ(create_fields[3],
            std::make_pair(std::string("inputKind"),
                           std::string("Kind of input")));
  EXPECT_EQ(create_fields[4],
            std::make_pair(std::string("sceneItemEnabled"),
                           std::string("Whether scene item is enabled")));

  // 2. Wire-renamed AudioTracks through for_each_field + CatalogDocs
  std::vector<std::pair<std::string, std::string>> track_fields;
  rfl::for_each_field<AudioTracks, DemoDocs>([&](const rfl::FieldInfo& _f) {
    track_fields.emplace_back(std::string(_f.name),
                              std::string(_f.description));
  });
  ASSERT_EQ(track_fields.size(), 2u);
  EXPECT_EQ(track_fields[0],
            std::make_pair(std::string("1"), std::string("Audio track 1")));
  EXPECT_EQ(track_fields[1],
            std::make_pair(std::string("2"), std::string("Audio track 2")));

  // 3. Out-of-line runtime doc_provider inside DocCatalog
  EXPECT_EQ((rfl::struct_doc<RuntimeProseDto, DemoDocs>()),
            "Out-of-line runtime DTO description");
  const auto rt_fields = rfl::field_docs<RuntimeProseDto, DemoDocs>();
  ASSERT_EQ(rt_fields.size(), 1u);
  EXPECT_EQ(rt_fields[0].name, "count");
  EXPECT_EQ(rt_fields[0].description, "Out-of-line runtime count prose");

  // 4. JSON Schema & RPC Manifest generation with CatalogDocs<DemoCatalog>
  const std::string schema =
      rfl::json::to_schema<GetInputListRequest, DemoDocs>();
  EXPECT_NE(schema.find("Restrict to inputs of this kind"), std::string::npos);

  const std::string manifest = rfl::rpc::to_manifest<DemoGroup, DemoDocs>();
  EXPECT_NE(manifest.find("Restrict to inputs of this kind"),
            std::string::npos);
  EXPECT_NE(manifest.find("Array of inputs"), std::string::npos);
  EXPECT_NE(manifest.find("Name of the new input"), std::string::npos);
  EXPECT_NE(manifest.find("Whether input is muted"), std::string::npos);
}

}  // namespace test_doc_catalog
