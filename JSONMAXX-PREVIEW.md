# JSONMaxx V3 review preview

This branch combines the frozen D3 R9 reader, the SSOTMaxx Phase 6 layers and an optional CUDA research suite. The combined tip is a review snapshot. Later performance experiments are excluded.

## Start here

Build the C++20 library from the repository root with CMake, Ninja and Clang. The default JSON build uses bundled dependencies and requires no GPU.

```sh
cmake -S . -B build/core -G Ninja -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_CXX_STANDARD=20 -DREFLECTCPP_USE_VCPKG=OFF \
  -DREFLECTCPP_BUILD_TESTS=OFF -DREFLECTCPP_JSON=ON
cmake --build build/core --target reflectcpp
```

For the optional CUDA build and CPU controls, follow the [five-domain instructions](benchmarks/json-gpu/README.md#five-domain-reflection-prototype). The prototype runs selected workloads explicitly. Ordinary calls to `rfl::json::read` stay on the CPU.

## Review by layer

| Revision | What to inspect |
|---|---|
| `68f52af4` | Exact R9 production freeze on `150fce80`. Start with [JSON read](include/rfl/json/read.hpp), [record construction](include/rfl/parsing/RecordSlots.hpp) and [JSON parser operations](include/rfl/json/Parser.hpp). |
| `8592b7c8` | Same core with its companion tests. Use this revision for a standalone core checkout. |
| `6908d5b2` | DTO projections, field presence, Omittable and Readonly. |
| `285fa863` | Wire metadata, introspection, schemas and enums. This integration keeps R9's guarded parsing and shared record counting. Metadata can require ordinary record decoding and dynamic separator handling. |
| `cc9a6846` | [Raw JSON](include/rfl/json/Raw.hpp), [MessagePack transcoding](include/rfl/msgpack/transcode.hpp), [RPC](include/rfl/rpc.hpp) and [Effect](include/rfl/rpc/effect.hpp). Raw and Scanner share a private string helper so each can compile independently. |
| `82f9df46` | All three SSOTMaxx layers with their companion tests. |
| `1fc7d14b` | [Experimental CPU and CUDA runners](benchmarks/json-gpu/plan) and their input generators, checks and reporting tools. |

The R9 production patch has SHA-256 `ea55980305c056093d9541ef76a38d3faf59b2eb5c3e3811b3f29d7c25b4c6ea`. Use `git diff 8592b7c8..82f9df46` to review the integrated SSOTMaxx changes independently of the GPU experiment.

## Verification scope

On Linux under WSL2 with Clang 23 and C++20, the combined checkout built the library, CPU controls and CUDA runners. The focused run passed 22 tests covering field policies, default tags, DTOs, RPC compatibility and Raw JSON transcoding. The domain checks passed 111 CPU assertions and 276 assertions in the CUDA-enabled build on an RTX 3070. Six Python harness tests passed.

This snapshot has only had focused integration checks. Full cross-platform qualification and a new performance comparison remain open. The GPU plan handles restricted layouts and uses a specialized GeoJSON recognizer. Use trusted benchmark fixtures.
