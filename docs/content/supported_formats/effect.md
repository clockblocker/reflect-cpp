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

## Lossless 64-bit integers

By default, integer fields use JavaScript numbers. Enable `.bigint` to
represent `std::int64_t` and `std::uint64_t` with exact signed and unsigned
bounds, including in arrays and declared validators. Smaller integer fields
and collection lengths remain numbers. For other native integer spellings
such as `long long`, pass `rfl::Processors<rfl::IntegerBounds>{}` before the
options so the generator knows the width and signedness.

```cpp
struct Counters {
  std::int64_t delta;
  std::uint64_t total;
};
auto result = rfl::effect::generate_typescript<Counters>(
    "counters.ts", {.bigint = true});
```

```ts
import { Schema } from "effect";
import { Counters } from "./counters.ts";

const value = { delta: -1n, total: 18446744073709551615n };
Schema.is(Counters)(value); // true
Schema.encodeSync(Schema.toCodecJson(Counters))(value);
// { delta: "-1", total: "18446744073709551615" }
```

**JSON requires a matching peer.** Effect's JSON codec writes quoted decimal
strings and accepts decimal digits with an optional leading minus. Leading
zeroes and `"-0"` are accepted. Bounds apply to the decoded integer.
For a matching C++ peer, use `rfl::json::write<rfl::Int64AsString>(value)`
and `rfl::json::read<Counters, rfl::Int64AsString>(text)`. Passing
`rfl::Processors<rfl::Int64AsString>{}` to the standalone generator enables
`bigint` automatically. The C++ reader requires canonical spelling, which
Effect emits. The default C++ JSON writer still emits numeric tokens.

## Field validators

Standalone generation emits the constraints declared by `rfl::Validator` by
default. For example, a native reader and an Effect decoder can enforce the
same level range.

```cpp
#include <cstdint>
#include <rfl/Validator.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/effect.hpp>

using Level = rfl::Validator<std::uint32_t, rfl::Minimum<1>, rfl::Maximum<100>>;
struct Item { Level level; };
auto module = rfl::effect::to_typescript<Item>();
```

The generated field uses this schema.

```ts
Schema.Number.check(Schema.isUint32()).check(
  Schema.isGreaterThanOrEqualTo(1),
  Schema.isLessThanOrEqualTo(100)
)
```

- Numeric checks include inclusive and exclusive bounds, equality and
  inequality. Bounds on number-valued integer fields must fit JavaScript's
  safe integer range. Bigint fields use exact integer literals.
- `rfl::AllOf`, `rfl::AnyOf` and `rfl::OneOf` require all, at least one or
  exactly one constraint to pass. They can be nested.
- `rfl::Size` counts UTF-8 bytes for strings, elements for arrays and binary
  buffers, and keys for string maps. For example, `"é"` occupies two UTF-8
  bytes.
- `rfl::Pattern` matches the entire string. Use the common ASCII syntax
  supported by CTRE and JavaScript, such as `[A-Z]{2}|[0-9]+`. The generator
  rejects non-ASCII pattern source and unsupported constructs such as
  inline flags, backreferences and lookbehind.

Generation uses the constraints in the validator's `to_schema()` result.
Custom C++ logic and transformations cannot be inferred. Give custom
validators an accurate schema representation. An empty constraint group,
an unsupported target or an unrepresentable bound returns an error before
opening the output file. Descriptions remain documentation. Keep relationships
between fields in application code.

To intentionally generate only wire shapes, use
`rfl::effect::to_typescript<Item>({.validators = false})`. When passing a
string enum catalog and processors, pass the options last, as in
`rfl::effect::generate_typescript<Item>("item.ts", enums, rfl::Processors<>{}, {.validators = false})`.
The [RPC generator](../rpc/) keeps these checks opt-in so the router can
return typed validation errors.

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
