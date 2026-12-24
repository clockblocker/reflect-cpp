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

Infer TypeScript types in the consumer. The generated module gives field maps
and enum member maps private type aliases so editors can display
`Schema.Struct<CatalogFields>` without expanding every nested literal.
You can still inspect `Catalog.fields` and use the exact member values in
`.enums`.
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

## Documentation and value sets

`rfl::Description` supplies the field's JSDoc and Effect description annotation.
A string enum with `rfl::config::enum_descriptions` becomes a documented
`Schema.Enum`. Read the members through `.enums`. Explicitly name an enum with
`rfl::SchemaName` to share one schema across fields.

A catalog can also supply allowed values when the generator runs. Give the
string a distinct C++ type so unrelated strings keep their original meaning.

```cpp
struct Code {
  using ReflectionType = std::string;
  std::string value;
  const std::string& reflection() const { return value; }
};
struct Product {
  rfl::Description<"Stable product code.", Code> code;
};

rfl::effect::StringEnums codes{
    {"Code", {{"Alpha", "a-1", "First release."}, {"Beta", "b-2"}}}};
auto result = rfl::effect::generate_typescript<Product>("products.ts", codes);
```

```ts
import { Code, Product } from "./products";
import { Schema } from "effect";

const product = Schema.decodeUnknownSync(Product)({ code: Code.enums.Alpha });
```

Each member has a completion key, a wire value and optional documentation.
Empty sets, empty keys, duplicate keys or values and unknown or non-string
schema names fail generation. The restriction applies to the generated schema.
The native application validates its catalog when loading it.
