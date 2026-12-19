// Stage 2: Exporter-only documentation (`<rfl/DocCatalog.hpp>`) + public
// wire-type introspection (`<rfl/introspect.hpp>`) with ZERO runtime rebuilds
// on prose-only edits.
//
// Key properties demonstrated:
// - Category defaults via `rfl::doc_builder<EndpointMeta>(CategoryDefaults{...})`
//   eliminate repeated `.category = "audio"` and `template <>` specializations.
// - Checked member keys (`rfl::field_key<&T::member>()`) and declaration-site
//   string checks catch typos and duplicate field docs at compile time.
// - Shared DTOs (`ChannelSelector`) are documented once with `type_doc`, while
//   individual procedures attach scoped `rfl::req_overrides(...)`.
// - Extensible host-defined per-field extras (`FieldHints`) are checked at
//   compile time and queried without modifying reflect-cpp.
// - `rfl::WireTypeInfo<T>` / `rfl::FieldInfo::wire_type` map C++ field types to
//   a custom protocol document using public APIs only (no reflection internals).
// - The exact same `DocCatalog` plugs into `rfl::rpc::to_manifest` via
//   `rfl::CatalogDocs<AudioCatalog>`.

#include "02_contracts.hpp"

#include <cstdio>
#include <cstdlib>
#include <rfl.hpp>
#include <rfl/DocCatalog.hpp>
#include <rfl/introspect.hpp>
#include <rfl/json.hpp>
#include <rfl/rpc/Manifest.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace stage2_docs {

using namespace stage2;

// ---------------------------------------------------------------------------
// 1. Host-owned exporter metadata & category defaults (local to exporter TU)
// ---------------------------------------------------------------------------

struct EndpointMeta {
  std::string_view description{};
  std::string_view category{};
  std::string_view since_version{};
  bool deprecated = false;
};

struct CategoryDefaults {
  std::string_view category;
  std::string_view default_since = "1.0.0";

  constexpr EndpointMeta operator()(EndpointMeta _m) const noexcept {
    if (_m.category.empty()) {
      _m.category = category;
    }
    if (_m.since_version.empty()) {
      _m.since_version = default_since;
    }
    return _m;
  }
};

struct FieldHints {
  std::string_view name{};
  std::string_view range_hint{};
};

// ---------------------------------------------------------------------------
// 2. Concise section declaration (zero explicit template specializations!)
// ---------------------------------------------------------------------------

struct AudioDocsSection {
  static constexpr auto d =
      rfl::doc_builder<EndpointMeta, FieldHints>(CategoryDefaults{"audio"});

  static constexpr auto entries = rfl::doc_section(
      // Shared DTO documented once as a type entry:
      d.type<ChannelSelector>(
          "Selects an audio channel by wire name.",
          rfl::fields({
              {rfl::field_key<&ChannelSelector::channel>(),
               "Non-empty channel identifier"},
          })),

      // Procedures inherit category="audio" & since_version="1.0.0" automatically:
      d.proc<GetVolumeProc>(
          {.description = "Gets the current gain and mute state of a channel."},
          rfl::resp_fields({
              {rfl::field_key<&VolumeState::gain_db>(),
               "Current gain in decibels"},
              {rfl::field_key<&VolumeState::muted>(),
               "Whether the channel is muted"},
              {rfl::field_key<&VolumeState::scale>(),
               "Display taper mode for UI meters"},
          })),

      d.proc<SetVolumeProc>(
          {.description = "Updates the gain (and optionally mute state) of a "
                          "channel."},
          rfl::req_fields({
              {"channel", "Channel to update"},
              {"gainDb", "Target gain in decibels"},
              {"muted", "Optional mute state override"},
          }),
          d.req_extras({
              {"gainDb", "-100.0 <= gainDb <= 20.0"},
          })),

      // Reuses shared ChannelSelector with a procedure-scoped override:
      d.proc<MuteChannelProc>(
          {.description = "Mutes an audio channel."},
          rfl::req_overrides({
              {"channel", "Channel to mute immediately"},
          })),

      d.proc<ListChannelsProc>(
          {.description = "Lists all active audio channel names.",
           .since_version = "1.1.0"},
          rfl::resp_fields({
              {"channels", "Ordered list of active channel identifiers"},
          })));
};

struct AudioCatalog : rfl::DocCatalog<AudioDocsSection> {};

// Compile-time safety gates: no duplicate keys, no undocumented procedures.
static_assert(AudioCatalog::validate_unique_keys());
static_assert(AudioCatalog::assert_all_procs_documented<AudioGroup>());

// ---------------------------------------------------------------------------
// 3. Public wire-type mapping for custom protocol exporters (no internals!)
// ---------------------------------------------------------------------------

constexpr std::string_view wire_type_label(
    const rfl::WireTypeSummary& _wt) noexcept {
  switch (_wt.kind) {
    case rfl::WireTypeKind::Boolean:
      return "Boolean";
    case rfl::WireTypeKind::Integer:
      return "Integer";
    case rfl::WireTypeKind::Floating:
      return "Number";
    case rfl::WireTypeKind::String:
    case rfl::WireTypeKind::Literal:
    case rfl::WireTypeKind::Enum:
      return "String";
    case rfl::WireTypeKind::Array:
      return "Array";
    case rfl::WireTypeKind::Struct:
    case rfl::WireTypeKind::Map:
    case rfl::WireTypeKind::Any:
      return "Object";
    default:
      return "Any";
  }
}

struct ExportedField {
  std::string name;
  std::string type;
  bool optional = false;
  std::string description;
  std::string range_hint;
};

template <class Dto>
std::vector<ExportedField> export_dto_fields() {
  std::vector<ExportedField> out;
  rfl::for_each_field<Dto, rfl::CatalogDocs<AudioCatalog>>(
      [&](const rfl::FieldInfo& _info) {
        if (_info.skip_write) {
          return;
        }
        std::string hint;
        if (const auto extra = AudioCatalog::find_field_extra<Dto, FieldHints>(
                _info.name, _info.raw_name)) {
          hint = std::string(extra->range_hint);
        }
        out.push_back(ExportedField{
            .name = std::string(_info.name),
            .type = std::string(wire_type_label(_info.wire_type)),
            .optional = _info.is_optional(),
            .description = std::string(_info.description),
            .range_hint = std::move(hint),
        });
      });
  return out;
}

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "Stage 2 CHECK failed at %s:%d: %s\n", __FILE__,  \
                   __LINE__, #cond);                                         \
      std::abort();                                                          \
    }                                                                        \
  } while (false)

int run() {
  // 1. Runtime TU executes without pulling any doc headers.
  const std::string reply =
      stage2::runtime_handle_get_volume(R"({"channel":"mic"})");
  CHECK(reply == R"({"gainDb":-6.0,"muted":false,"scale":"logarithmic"})");

  // 2. Category defaults & explicit overrides work at compile time and runtime.
  static_assert(AudioCatalog::proc_meta<GetVolumeProc>().category == "audio");
  static_assert(AudioCatalog::proc_meta<GetVolumeProc>().since_version ==
                "1.0.0");
  static_assert(AudioCatalog::proc_meta<ListChannelsProc>().since_version ==
                "1.1.0");
  CHECK(AudioCatalog::req_overrides<MuteChannelProc>().size() == 1U);
  CHECK(AudioCatalog::req_overrides<MuteChannelProc>()[0].description ==
        "Channel to mute immediately");

  // 3. Public WireTypeInfo & FieldInfo::wire_type classify DTO fields cleanly.
  static_assert(rfl::WireTypeInfo<std::vector<std::string>>::kind ==
                rfl::WireTypeKind::Array);
  static_assert(rfl::WireTypeInfo<std::vector<std::string>>::element_kind ==
                rfl::WireTypeKind::String);

  const auto set_fields = export_dto_fields<SetVolumeReq>();
  CHECK(set_fields.size() == 3U);  // internal_debug_cookie skipped
  CHECK(set_fields[0].name == "channel" && set_fields[0].type == "String" &&
        !set_fields[0].optional);
  CHECK(set_fields[1].name == "gainDb" && set_fields[1].type == "Number" &&
        set_fields[1].description == "Target gain in decibels" &&
        set_fields[1].range_hint == "-100.0 <= gainDb <= 20.0");
  CHECK(set_fields[2].name == "muted" && set_fields[2].type == "Boolean" &&
        set_fields[2].optional);

  // 4. Same DocCatalog feeds standard JSON Schema / RPC manifest generation.
  const std::string manifest =
      rfl::rpc::to_manifest<AudioGroup, rfl::CatalogDocs<AudioCatalog>>();
  CHECK(manifest.find("Current gain in decibels") != std::string::npos);
  CHECK(manifest.find("Ordered list of active channel identifiers") !=
        std::string::npos);
  CHECK(manifest.find("internal_debug_cookie") == std::string::npos);

  return 0;
}

}  // namespace stage2_docs

int main() { return stage2_docs::run(); }
