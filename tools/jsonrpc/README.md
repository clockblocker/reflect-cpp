# Lossless JSON-RPC in TypeScript

This source-tree generator reads reflect-cpp v1 RPC manifests or standalone
JSON Schema. It emits one TypeScript file. The plain target needs no runtime
dependencies. The Zod target uses Zod 4.1 or later for bidirectional codecs.

## Export the same contract the router uses

```cpp
#include <cstdint>
#include <fstream>
#include <rfl/Int64AsString.hpp>
#include <rfl/rpc.hpp>

struct Lookup { std::uint64_t id; std::uint32_t page; };
struct Balance { std::int64_t amount; };
using GetBalance = rfl::rpc::Procedure<"GetBalance", Lookup, Balance>;
using Wire = rfl::Int64AsString;

int main() {
  rfl::rpc::Router<Wire> router;
  router.add<GetBalance>([](const Lookup&) { return Balance{-42}; });
  std::ofstream("manifest.json") << rfl::rpc::to_manifest<GetBalance, Wire>();
  std::ofstream("balance.json") << rfl::json::to_schema<Balance, Wire>();
}
```

Generate with Node from the reflect-cpp source tree.

```sh
node tools/jsonrpc/generate.mjs typescript manifest.json api.ts
node tools/jsonrpc/generate.mjs zod manifest.json api-zod.ts
node tools/jsonrpc/generate.mjs zod balance.json balance.ts
```

Use either RPC module with a function that sends a JSON string and returns
the complete response text. The client handles serialization, request IDs,
response matching and conversion in both directions.

```ts
import { makeClient } from "./api.ts"

const client = makeClient(async body => {
  const response = await fetch("/rpc", {
    method: "POST",
    headers: { "content-type": "application/json" },
    body,
  })
  return response.text()
})
const result = await client.GetBalance({ id: 18446744073709551615n, page: 1 })
if (result.ok) console.log(result.value.amount + 1n)
```

The request carries `"id":"18446744073709551615"` in `params`. The client
exposes declared errors as `{ ok: false, error }`. Undeclared JSON-RPC errors
throw `RpcError`. Invalid inputs fail before the transport is called.

The standalone module exports `Root`. Both targets provide
`Root.parse({ amount: "-42" })` and `Root.encode({ amount: -42n })`.
With Zod you can use `z.input<typeof Root>` for the JSON shape and
`z.output<typeof Root>` for application code. Use the original C++ JSON
Schema when publishing the wire contract, since Zod refinements cannot be
fully exported to JSON Schema.

## Scope

- Supports local nonrecursive definitions, objects, arrays, optional and
  nullable fields, string enums, booleans, numbers and decimal strings with
  `int64` or `uint64` format. Only declared fields get converted. Ordinary
  integers are checked with safe-number semantics. Decimal fields also
  enforce their emitted comparison patterns.
- Targets reflect-cpp output. This is a subset of JSON Schema. Recursive
  references, tuples, typed dictionaries and general unions are unsupported.
  Avoid changing the format or pattern by hand. Existing numeric contracts
  require a coordinated wire migration.
- Unary procedures get client methods. Stream procedures export codecs for
  payloads and chunks. Stream framing stays with the transport.
- Use ES2022 or newer. Generate from trusted build artifacts.

## Run the interoperability test

Build reflect-cpp with `REFLECTCPP_NATIVE_MSGPACK=ON`. Provide a
`node_modules` directory with TypeScript, @types/node, Effect 4 and Zod 4.1+
and a Node version with TypeScript stripping. The test generates clients in
a temporary directory and runs them against the C++ JSON-RPC echo process.

```sh
CXX=clang++ tests/int64/run.sh build/libreflectcpp.a /path/to/node_modules
```
