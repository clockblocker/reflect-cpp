---
breadcrumbs: true
---

# Effect v4 schemas

Generate a TypeScript module directly from the types your C++ program reads
and writes. The generated module imports only `Schema` from `effect`.

```cpp
#include <rfl/effect.hpp>
#include <string>
#include <vector>

struct Item { std::string name; };
struct Catalog { std::vector<Item> items; };

int main() {
  return rfl::effect::generate_typescript<Catalog>("catalog.ts") ? 0 : 1;
}
```

```ts
import { Schema } from "effect";
import { Catalog, Item } from "./catalog";

type ItemDto = Schema.Schema.Type<typeof Item>;
const decode = Schema.decodeUnknownSync(Catalog);
const first = (input: unknown): ItemDto | undefined => decode(input).items[0];
```

Each object has a named schema. Infer TypeScript types in the consumer.
Dependencies are emitted once, before use. For multiple roots or in-memory
generation, use `rfl::effect::to_typescript<Catalog, Other>()`. Pass
`rfl::Processors<rfl::SnakeCaseToCamelCase>{}` as the last argument to match
the processors used by your reader and writer.

The generator uses unqualified schema names. Use `rfl::SchemaName<T>` to
resolve collisions. It escapes punctuation, leading digits and reserved
bindings. Recursive graphs and unsupported shapes return an error before
opening the output file. Domain validators still run in C++. JavaScript
numbers cannot represent every 64-bit integer exactly.

For procedures, groups and MessagePack, see [Effect RPC](../rpc/).
