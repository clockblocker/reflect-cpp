# Incremental Adoption & Migration Guide

You do not need a big-bang rewrite to make C++ DTOs the single source of truth for an existing manual-JSON RPC server or protocol. `reflect-cpp` separates wire contracts, exporter-only documentation, public wire-type introspection, typed procedure binding, and contract compatibility checking into strictly opt-in headers so you can migrate **one category at a time** with zero unused-feature cost.

Every stage in this guide corresponds to a buildable, self-verifying example under `examples/incremental_adoption/`:

```sh
cmake -S . -B build -DREFLECTCPP_BUILD_EXAMPLES=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

## Header Separation at a Glance

Keeping runtime and exporter concerns in distinct headers keeps compile times, peak RSS, and binary size small:

| Header | Include In | Purpose |
| :--- | :--- | :--- |
| `<rfl/WireMetadata.hpp>` | Runtime contract headers | Out-of-band wire renames (`rename`) and `skip_read`/`skip_write` with **zero** prose or schema headers. |
| `<rfl/json/read.hpp>`, `<rfl/json/write.hpp>` | Runtime handler TUs | Direct-codec JSON reading/writing and validation (avoids pulling `json/schema.hpp` from the `<rfl/json.hpp>` umbrella). |
| `<rfl/rpc/Bind.hpp>` | Runtime handler TUs | Typed `bind_group` / `bind_router`, direct tagged-union `TypedResult`, lazy `make_context`, infallible direct returns, and raw escape hatches. |
| `<rfl/DocCatalog.hpp>` | Exporter / docs TU **only** | Compact category-default prose (`doc_builder`, `doc_section`, `DocCatalog`), checked `field_key<&T::m>()`, `req_overrides`, and extensible field extras. |
| `<rfl/introspect.hpp>` | Exporter / tooling TU **only** | Public `WireTypeKind`, `WireTypeInfo<T>`, `LiteralInfo<T>`, and `FieldInfo::wire_type` (zero reflection internals). |
| `<rfl/rpc/Manifest.hpp>` | Exporter / manifest TU **only** | Versioned `rfl::rpc::to_manifest()` JSON Schema / RPC contract export. |
| `<rfl/rpc/compat.hpp>` | CI / compatibility test TU | Opt-in manifest backwards-compatibility checker (`check_manifest_compatibility`) pulling zero `Router` or schema-generation headers. |

---

## Stage 1: Migrate One Category of DTOs (`01_single_category_dtos.cpp`)

Start by leaving your existing server envelope, transport, session layer, and untouched categories completely intact. Pick **one** request category and define plain C++20 structs plus `rfl::rpc::Procedure` / `rfl::rpc::Group`:

```cpp
#include <rfl/WireMetadata.hpp>
#include <rfl/rpc/Types.hpp>

struct SetVolumeReq {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> channel = "default";
  rfl::Validator<double, rfl::Minimum<-100.0>, rfl::Maximum<20.0>> gain_db = 0.0;
  int internal_tag = 0;
};

template <>
struct rfl::WireMetadata<SetVolumeReq> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "gain_db", .rename = "gainDb"},
      {.name = "internal_tag", .skip_read = true, .skip_write = true},
  };
};

using SetVolumeProc = rfl::rpc::Procedure<"SetVolume", SetVolumeReq, EmptyPayload>;
```

Key practices at Stage 1:

- **Use `<rfl/WireMetadata.hpp>` (not `<rfl/Metadata.hpp>`) in runtime headers** so runtime handler TUs never pull prose or schema headers.
- **Keep wire compatibility exact** with `rename`, `skip_read`/`skip_write`, `rfl::Omittable`, `rfl::Present`, and `rfl::Validator` while decoding behind a tiny boundary helper inside your existing handler signature.
- **Do not rewrite unrelated handlers yet** — legacy string-JSON handlers continue running side by side.

---

## Stage 2: Add Exporter-Only Docs & Introspection (`02_exporter_only_docs.cpp`)

Once a category's DTOs live in C++, generate protocol docs and JSON Schemas directly from those types **without touching runtime headers**:

1. Keep `02_contracts.hpp` prose-free (runtime TUs like `02_runtime_tu.cpp` include only `02_contracts.hpp` + `<rfl/json/read.hpp>` / `<rfl/json/write.hpp>`).
2. In your exporter-only TU, define a category builder with defaults and a `rfl::DocCatalog` — zero repeated `.category = ...` lines and zero explicit `template <>` specializations:

```cpp
#include <rfl/DocCatalog.hpp>
#include <rfl/introspect.hpp>

struct AudioDocsSection {
  static constexpr auto d =
      rfl::doc_builder<EndpointMeta, FieldHints>(CategoryDefaults{"audio"});

  static constexpr auto entries = rfl::doc_section(
      d.type<ChannelSelector>(
          "Selects an audio channel by wire name.",
          rfl::fields({{rfl::field_key<&ChannelSelector::channel>(),
                        "Non-empty channel identifier"}})),
      d.proc<SetVolumeProc>(
          {.description = "Updates channel gain."},
          rfl::req_fields({{"channel", "Channel to update"},
                           {"gainDb", "Target gain in decibels"}}),
          d.req_extras({{"gainDb", "-100.0 <= gainDb <= 20.0"}})),
      d.proc<MuteChannelProc>(
          {.description = "Mutes an audio channel."},
          rfl::req_overrides({{"channel", "Channel to mute immediately"}})));
};

struct AudioCatalog : rfl::DocCatalog<AudioDocsSection> {};
static_assert(AudioCatalog::validate_unique_keys());
static_assert(AudioCatalog::assert_all_procs_documented<AudioGroup>());
```

What you get automatically at Stage 2:

- **Zero runtime rebuilds on prose edits:** changing descriptions in the exporter TU never invalidates runtime `.o` files.
- **Compile-time typo, duplicate, and completeness checks:** `rfl::field_key<&T::m>()`, declaration-site field-name checks, `validate_unique_keys()`, and `assert_all_procs_documented<Group>()` catch typos, shared-DTO conflicts, and missing procedure docs at compile time.
- **Shared DTOs stay clean:** document shared selector DTOs once via `d.type<SharedDto>(...)` and attach procedure-specific wording via `rfl::req_overrides(...)` / `rfl::resp_overrides(...)`.
- **Custom protocol exporters use public APIs only:** `rfl::WireTypeInfo<T>` and `rfl::FieldInfo::wire_type` (via `rfl::for_each_field<Dto, rfl::CatalogDocs<AudioCatalog>>`) classify scalars, literals, enums, arrays, maps, reflected structs, `rfl::Generic`, and `rfl::json::Raw` without private reflection internals — while the exact same `AudioCatalog` also feeds `rfl::rpc::to_manifest<AudioGroup, rfl::CatalogDocs<AudioCatalog>>()`.

---

## Stage 3: Migrate Category Handlers with `rfl::rpc::bind_group` (`03_typed_handlers_bind_group.cpp`)

Eliminate per-handler decode/encode boilerplate and manual dispatch registration in one category by defining a small host-local `Adapter` (~40 lines) that keeps host-specific status codes, session/context objects, and resource acquisition strictly local to your application:

```cpp
#include <rfl/rpc/Bind.hpp>

template <class T>
using HostResult = rfl::rpc::TypedResult<T, HostError, EmptyPayload>;

static HostResult<VolumeState> HandleAudio(rfl::rpc::Of<GetVolumeProc>,
                                           const ChannelSelector& _req);
static HostResult<EmptyPayload> HandleAudio(rfl::rpc::Of<SetVolumeProc>,
                                            const SetVolumeReq& _req,
                                            HostContext& _ctx);
static ListChannelsResp HandleAudio(rfl::rpc::Of<ListChannelsProc>);  // infallible
static void HandleAudio(rfl::rpc::Of<ResetAllProc>);                  // infallible empty
static HostRawResult HandleAudio(rfl::rpc::Of<LegacyRawBlobProc>,     // raw escape hatch
                                 const HostRawRequest&,
                                 const HostSession&);

const auto table = rfl::rpc::bind_group<AudioGroupTag, HostAdapter>(
    RFL_RPC_OVERLOAD_SET(HandleAudio));
```

Design properties built into `<rfl/rpc/Bind.hpp>`:

- **Direct tagged-union `TypedResult<T, E, EmptyTag>`:** backed by `union { T value_; E error_; }; bool has_value_;` instead of `std::variant` — zero `std::__do_visit` indirect dispatch tables, zero double-moves (supports `T&&`, `const T&`, and `ok(std::in_place, ...)`), trivial copyability preserved for trivial types, and clean under `-fno-exceptions -fno-rtti`.
- **Lazy `Adapter::make_context`:** called only for handlers whose signature actually takes `Context&`.
- **Optional infallible direct returns:** handlers that cannot fail can return `Success` or `void` directly, dispatching straight to `Adapter::encode_success<Success>` (or falling back to `encode_outcome` if omitted).
- **Raw escape hatches coexist in the same group:** any procedure needing raw framing, legacy untyped JSON, or custom binary payloads can declare `Handle(Of<Proc>, const RawRequest& [, const RawSession&])` right next to typed handlers.
- **Single-error diagnostics & zero-reloc tables:** `bind_group` produces a pure-`.rodata` `BindingTable` (packed wire names with zero per-procedure name-pointer PIE relocations), rejects duplicate wire names across nested groups at compile time, and pinpoints missing handlers, wrong payload/context types, or mismatched return types.

---

## Stage 4: Expand by Category & Retire Legacy Adapters (`04_expand_and_retire_adapters.cpp`)

Repeat Stages 1–3 for each remaining category, keeping each category in its own group (`ScenesGroup`), doc section (`ScenesDocs`), and handler TU:

```cpp
using AllProcs = rfl::rpc::Group<AudioGroup, ScenesGroup>;
struct AllDocs : rfl::DocCatalog<AudioDocs, ScenesDocs> {};

static_assert(!rfl::rpc::has_duplicate_procedure_names_v<AllProcs>);
static_assert(AllDocs::validate_unique_keys());
static_assert(AllDocs::assert_all_procs_documented<AllProcs>());
```

Once all categories are migrated:

- Delete the Stage 1 boundary parse/encode wrappers and legacy string-keyed registration maps.
- For greenfield or standard JSON-RPC 2.0 services, `rfl::rpc::bind_router<AllProcs>(router, service)` registers the entire group onto `rfl::rpc::Router` in one call.

### Ordinary Feature Addition Checklist

After migration, adding a new procedure to an existing category touches **at most 3 files**:

1. **Contract header:** add the request/response DTOs (with `WireMetadata` if wire names differ), declare `using NewProc = rfl::rpc::Procedure<...>;`, and append `NewProc` to the category's `rfl::rpc::Group<...>`.
2. **Handler TU:** implement `Handle(rfl::rpc::Of<NewProc>, ...)`. No manual dispatch table entry or manual codec is needed; forgetting the handler or mistyping its parameters produces a single `static_assert` diagnostic.
3. **Exporter docs section:** add `d.proc<NewProc>({.description = "..."}, ...)` to the category's `doc_section(...)`. Forgetting it fails `assert_all_procs_documented<AllProcs>()`; mistyping a field name fails at the declaration line.

---

## Generic Contract Compatibility Checking (`<rfl/rpc/compat.hpp>`)

Whenever a server evolves its C++ contracts, compare a released `rfl::rpc::to_manifest()` baseline against the candidate manifest before shipping.

### In Pure C++ / CTest (Zero Scripting Runtime Required)

Include the strictly opt-in header `<rfl/rpc/compat.hpp>` (it does not pull `Router.hpp`, `Manifest.hpp`, or JSON Schema codegen):

```cpp
#include <rfl/rpc/compat.hpp>

const auto report =
    rfl::rpc::check_manifest_compatibility(released_manifest_json,
                                           candidate_manifest_json);
if (!report) {
  // Malformed JSON, unsupported manifestVersion, duplicate names, or $ref cycle
  std::fprintf(stderr, "%s\n", report.error().what().c_str());
} else if (!report->ok()) {
  // Path-addressed Breaking or Review issues
  std::fprintf(stderr, "%s\n", report->format().c_str());
}
```

Or build the standalone CLI target `rfl_manifest_compat_cli`:

```sh
./build/examples/incremental_adoption/rfl_manifest_compat_cli released.json candidate.json
```

### What Is Checked (Old Client <-> New Server)

| Change | Result |
| :--- | :--- |
| Prose / description / `title` / `deprecated` / `$comment` edits only | **Safe** (`ok() == true`) |
| Adding a new procedure | **Safe** |
| Adding an optional request field, widening request bounds/enum, or loosening `additionalProperties` on input | **Safe** |
| Narrowing response/chunk/error bounds/enum or tightening `additionalProperties` on output | **Safe** |
| Removing a procedure or switching `unary` <-> `stream` | **Breaking** |
| Making a request field required, tightening request bounds/enum, or removing a field | **Breaking** |
| Dropping a required response field, adding a field to a closed (`additionalProperties: false`) response, widening response/chunk bounds/enum, or adding a new declared error tag | **Breaking** |
| Changing `pattern`, `const`, `multipleOf`, `default`, union branch count, sibling constraints beside `$ref`, or unknown schema keywords | **Review** (`has_breaking() == false`, `ok() == false`) |

`check_manifest_compatibility` compares the generic `manifestVersion: 1` contract surface emitted by `rfl::rpc::to_manifest()`. Application-specific protocol formats (such as custom `protocol.json` layouts, transport envelopes, or handler semantics outside the JSON Schema) should remain in application-local fixture tests.
