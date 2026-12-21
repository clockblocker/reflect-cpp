# Incremental Adoption Examples

Buildable, self-verifying examples demonstrating the step-by-step migration of an existing manual-JSON C++ server to `reflect-cpp` as the single source of truth — without a big-bang rewrite.

## Build & Run

```sh
cmake -S . -B build -DREFLECTCPP_BUILD_EXAMPLES=ON
cmake --build build --target \
  rfl_example_01_single_category_dtos \
  rfl_example_02_exporter_only_docs \
  rfl_example_03_typed_handlers_bind_group \
  rfl_example_04_expand_and_retire_adapters \
  rfl_manifest_compat_cli
ctest --test-dir build --output-on-failure
```

You can also run the standalone contract compatibility CLI directly against manifests emitted by Stage 4:

```sh
./build/examples/incremental_adoption/rfl_example_04_expand_and_retire_adapters --manifest > /tmp/v1.json
./build/examples/incremental_adoption/rfl_example_04_expand_and_retire_adapters --manifest-v2-safe > /tmp/v2_safe.json
./build/examples/incremental_adoption/rfl_example_04_expand_and_retire_adapters --manifest-v2-breaking > /tmp/v2_breaking.json

# Exits 0 (backwards compatible)
./build/examples/incremental_adoption/rfl_manifest_compat_cli /tmp/v1.json /tmp/v2_safe.json

# Exits 1 with path-addressed breaking diagnostics
./build/examples/incremental_adoption/rfl_manifest_compat_cli /tmp/v1.json /tmp/v2_breaking.json
```

## Stages

| Target | Files | What It Demonstrates |
| :--- | :--- | :--- |
| `rfl_example_01_single_category_dtos` | `01_single_category_dtos.cpp` | Adopt typed DTOs, validators, and `<rfl/WireMetadata.hpp>` for **one category** alongside untouched legacy handlers. |
| `rfl_example_02_exporter_only_docs` | `02_contracts.hpp`, `02_runtime_tu.cpp`, `02_exporter_only_docs.cpp` | Add exporter-only `<rfl/DocCatalog.hpp>` (with category defaults, checked `field_key<&T::m>()`, shared-DTO `req_overrides`, and extensible field extras) + public `<rfl/introspect.hpp>` `WireTypeInfo` with **zero runtime TU rebuilds** on prose edits. |
| `rfl_example_03_typed_handlers_bind_group` | `03_typed_handlers_bind_group.cpp` | Migrate handlers to `<rfl/rpc/Bind.hpp>` (`bind_group`, direct tagged-union `TypedResult`, lazy `make_context`, infallible direct returns, raw escape hatch, zero-reloc `BindingTable`) while keeping host status/error semantics local. |
| `rfl_example_04_expand_and_retire_adapters` | `04_expand_and_retire_adapters.cpp` | Expand category-by-category (`Group` + `DocCatalog` composition), retire legacy adapters (`bind_router` + JSON-RPC 2.0), and check v1 -> v2 manifest compatibility with `<rfl/rpc/compat.hpp>`. |
| `rfl_manifest_compat_cli` | `manifest_compat_cli.cpp` | Minimal standalone C++ CLI checking two `rfl::rpc::to_manifest()` files using only `<rfl/rpc/compat.hpp>`. |

See [docs/content/incremental_adoption.md](../../docs/content/incremental_adoption.md) for the full migration guide.
