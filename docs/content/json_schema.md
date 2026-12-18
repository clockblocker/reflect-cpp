# JSON schema

JSON schemata are a powerful tool for expressing the expected structure of your input. You can use it to validate your input before you even send it to your C++ backend, which will result in better UX.

It can also be used for code generation. For instance, tools such as https://app.quicktype.io/ allow you to generate code in multiple programming languages from the JSON schema (even though the validations are usually omitted). 

If you are interacting with Python, we warmly recommend https://docs.pydantic.dev/latest/integrations/datamodel_code_generator/. This allows you to generate Pydantic dataclasses, including the validation, from the JSON schema.

Note that this is only supported for JSON, not for other formats.

## Basic idea

Suppose you have a struct like this:

```cpp
struct Person {
  std::string first_name;
  std::string last_name;
  rfl::Email email;
  std::vector<Person> children;
  float salary;
};
```

You can generate a JSON schema like this:

```cpp
const std::string json_schema = rfl::json::to_schema<Person>(rfl::json::pretty);
```

You do not have to pass `rfl::json::pretty`, but for the purposes of this documentation it is better to do so.

This will result in the following JSON schema:

```json
{
    "$schema": "https://json-schema.org/draft/2020-12/schema",
    "$ref": "#/$defs/Person",
    "$defs": {
        "Person": {
            "type": "object",
            "properties": {
                "children": {
                    "type": "array",
                    "items": {
                        "$ref": "#/$defs/Person"
                    }
                },
                "email": {
                    "type": "string",
                    "pattern": "^[a-zA-Z0-9._%+\\-]+@[a-zA-Z0-9.\\-]+\\.[a-zA-Z]{2,}$"
                },
                "first_name": {
                    "type": "string"
                },
                "last_name": {
                    "type": "string"
                },
                "salary": {
                    "type": "number"
                }
            },
            "required": [
                "children",
                "email",
                "first_name",
                "last_name",
                "salary"
            ]
        }
    }
}
```

You can insert this into the tools mentioned above and see the generated code.

## Stable definition names

Specialize `rfl::SchemaName<T>` before the first schema generation for a type
to give its definition and all references a stable name. For example, a plugin
can expose an instantiation of a C++ template as `PluginProperties`.

```cpp
#include <optional>
#include <rfl/SchemaName.hpp>
#include <rfl/json.hpp>

template <class Flag>
struct Properties {
  Flag muted;
};
using PluginProperties = Properties<std::optional<bool>>;

template <>
struct rfl::SchemaName<PluginProperties> {
  static constexpr std::string_view value = "PluginProperties";
};

const auto schema = rfl::json::to_schema<PluginProperties>();
```

The root references `#/$defs/PluginProperties`. The setting affects named
schema definitions across formats, and can also promote `rfl::NamedTuple`
aliases (such as `rfl::Pick`, `rfl::Omit`, `rfl::Partial`, `rfl::Required`,
or `rfl::Readonly`) and plain enums into reusable `$defs` entries. It leaves
JSON field names, values, and union discriminators unchanged. Tagged
alternatives with generated wrappers use the suffix `__tagged` (two tagged
unions with different discriminators wrapping the same named type are rejected
as a collision rather than silently sharing one wrapper schema). A C++ alias
shares its underlying type's name.

You can also provide a static `value()` function returning `std::string`,
`std::string_view`, or `const char*`. Return the same name on every call. An
empty or null name selects the default. Names must start with an ASCII letter,
digit, or underscore, use only ASCII letters, digits, underscores, dots, or
hyphens, and observe any tighter restrictions of the target format. Choose
unique names within each schema, including automatically generated names.
Invalid names and collisions raise `std::invalid_argument` (including when
nested inside structs, tuples, DTOs, or tagged unions) or abort in builds with
exceptions disabled.

## Variants and tagged unions

`rfl::TaggedUnion` becomes `oneOf`: every alternative has a different tag, so a value
matches exactly one of them.

`rfl::Variant` and `std::variant` become `anyOf`, because their alternatives can overlap:
`1` is both an `integer` and a `number`, and `{"width": 1, "height": 2}` matches both
`Square` and `Rectangle` from the example in [variants](../variants_and_tagged_unions).
`oneOf` would reject such values, even though reflect-cpp reads them without problems.

If you know that the alternatives of your variants never overlap, you can pass
`rfl::VariantsAsOneOf` to get `oneOf` for `rfl::Variant` and `std::variant` as well:

```cpp
const std::string json_schema =
    rfl::json::to_schema<rfl::Variant<int, std::string>, rfl::VariantsAsOneOf>();
```

Warning: `oneOf` rejects values that match more than one alternative, so with this
processor the schema rejects `1` for `rfl::Variant<int, double>`. Structs can overlap
as well, for instance when additional properties are allowed (see `rfl::NoExtraFields`).

`std::optional` and `rfl::Generic` stay `anyOf` either way. `std::optional` is not
a variant, and the alternatives of `rfl::Generic` overlap (`1` is both an `integer` and a `number`).

## Adding descriptions

JSON schemata also often contain descriptions. reflect-cpp supports this as well.

```cpp
struct Person {
  std::string first_name;
  std::string last_name;
  rfl::Description<"Must be a proper email in the form xxx@xxx.xxx.",
                   rfl::Email>
      email;
  rfl::Description<
      "The person's children. Pass an empty array for no children.",
      std::vector<Person>>
      children;
  float salary;
};
```

```cpp
const std::string json_schema = rfl::json::to_schema<Person>(rfl::json::pretty);
```

```json
{
    "$schema": "https://json-schema.org/draft/2020-12/schema",
    "$ref": "#/$defs/Person",
    "$defs": {
        "Person": {
            "type": "object",
            "properties": {
                "children": {
                    "type": "array",
                    "description": "The person's children. Pass an empty array for no children.",
                    "items": {
                        "$ref": "#/$defs/Person"
                    }
                },
                "email": {
                    "type": "string",
                    "description": "Must be a proper email in the form xxx@xxx.xxx.",
                    "pattern": "^[a-zA-Z0-9._%+\\-]+@[a-zA-Z0-9.\\-]+\\.[a-zA-Z]{2,}$"
                },
                "first_name": {
                    "type": "string"
                },
                "last_name": {
                    "type": "string"
                },
                "salary": {
                    "type": "number"
                }
            },
            "required": [
                "children",
                "email",
                "first_name",
                "last_name",
                "salary"
            ]
        }
    }
}
```

`rfl::Description` behaves like a thin wrapper around the underlying type. Much like `rfl::Field`, you can access the underlying value using `.get()`, `.value()`, `operator()()`, `operator*()`, or `operator->()` (const and non-const overloads).

You also add a description to the entire JSON schema:

```cpp
const std::string json_schema = rfl::json::to_schema<
    rfl::Description<"JSON schema that describes the required "
                      "attributes for the person class.",
                      Person>>(rfl::json::pretty);
```

```json
{
    "$schema": "https://json-schema.org/draft/2020-12/schema",
    "$ref": "#/$defs/Person",
    "description": "JSON schema that describes the required attributes for the person class.",
    "$defs": {
        "Person": {
            "type": "object",
            "properties": {
                "children": {
                    "type": "array",
                    "description": "The person's children. Pass an empty array for no children.",
                    "items": {
                        "$ref": "#/$defs/Person"
                    }
                },
                "email": {
                    "type": "string",
                    "description": "Must be a proper email in the form xxx@xxx.xxx.",
                    "pattern": "^[a-zA-Z0-9._%+\\-]+@[a-zA-Z0-9.\\-]+\\.[a-zA-Z]{2,}$"
                },
                "first_name": {
                    "type": "string"
                },
                "last_name": {
                    "type": "string"
                },
                "salary": {
                    "type": "number"
                }
            },
            "required": [
                "children",
                "email",
                "first_name",
                "last_name",
                "salary"
            ]
        }
    }
}
```

## Indicating deprecated fields

You can mark fields as deprecated in the JSON schema using `rfl::Deprecated`. This adds `"deprecated": true` and a `"deprecationMessage"` to the generated schema, along with a description.

`rfl::Deprecated` takes three template parameters: a deprecation message, a description, and the underlying type:

```cpp
struct Person {
  rfl::Deprecated<"Use 'full_name' instead.", "The person's first name", std::optional<std::string>>
      first_name;
  rfl::Description<"The person's full name", std::string> full_name;
  float salary;
};
```

```cpp
const std::string json_schema = rfl::json::to_schema<Person>(rfl::json::pretty);
```

```json
{
    "$schema": "https://json-schema.org/draft/2020-12/schema",
    "$ref": "#/$defs/Person",
    "$defs": {
        "Person": {
            "type": "object",
            "properties": {
                "first_name": {
                    "type": "string",
                    "description": "The person's first name",
                    "deprecated": true,
                    "deprecationMessage": "Use 'full_name' instead."
                },
                "full_name": {
                    "type": "string",
                    "description": "The person's full name"
                },
                "salary": {
                    "type": "number"
                }
            },
            "required": [
                "full_name",
                "salary"
            ]
        }
    }
}
```

`rfl::Deprecated` behaves like a thin wrapper around the underlying type, just like `rfl::Description`. You can access the underlying value using `.get()`, `.value()`, `operator()()`, `operator*()`, `operator->()`, or the assignment operator.

## Customizing output for MCP, OpenAI, and flat schemas (`SchemaOptions`)

By default, `rfl::json::to_schema` emits a full JSON Schema Draft 2020-12 document with a top-level `"$schema"`, a root `"$ref"` pointing into `"$defs"`, and `{"anyOf": [<T>, {"type": "null"}]}` for `std::optional<T>`.

Embedded schema consumers such as **MCP (`tools/list` `inputSchema`)** and **OpenAI Structured Outputs (`strict: true`)** require flatter dialects. Pass `rfl::json::SchemaOptions` (or one of the built-in presets) to customize emission without post-processing JSON at runtime:

```cpp
struct SearchArgs {
  rfl::Description<"Search query", std::string> query;
  rfl::Description<"Maximum results", std::optional<rfl::Validator<int, rfl::Minimum<1>>>>
      max_results;
};

// MCP tools/list inputSchema: flat inline acyclic defs, unwrapped optionals,
// no $schema, no empty $defs or required:
const std::string mcp_schema =
    rfl::json::to_schema<SearchArgs, rfl::NoExtraFields>(
        rfl::json::SchemaOptions::mcp(rfl::json::pretty));

// OpenAI Structured Outputs (strict: true): flat inline acyclic defs,
// every property in required, additionalProperties: false on every object,
// nullable type arrays (["integer", "null"]) where unambiguous, no $ref siblings:
const std::string openai_schema =
    rfl::json::to_schema<SearchArgs>(
        rfl::json::SchemaOptions::openai_strict(rfl::json::pretty));
```

Or combine individual options directly:

```cpp
const std::string custom = rfl::json::to_schema<SearchArgs>({
    .write_flags = rfl::json::pretty,
    .omit_schema_keyword = true,
    .omit_empty_defs = true,
    .omit_empty_required = true,
    .inline_defs = rfl::json::InlineDefs::all_acyclic,
    .optional_style = rfl::json::OptionalStyle::unwrapped,
});
```

- **`inline_defs`**: `InlineDefs::none` (default), `InlineDefs::root` (inline root `$ref` only), or `InlineDefs::all_acyclic` (inline root and every non-recursive `$ref`, automatically preserving `$ref` + `$defs` for self-recursive and mutually-recursive types).
- **`optional_style`**: `OptionalStyle::nullable_any_of` (default), `OptionalStyle::unwrapped` (emit `<T>` directly and omit from `required`), or `OptionalStyle::nullable_type_array` (emit `{"type": ["<t>", "null"]}` when unambiguous, falling back to `anyOf` for `$ref`, `enum`/`const`, or combinators).
- **`omit_schema_keyword`**, **`omit_empty_defs`**, **`omit_empty_required`**: trim wrapper keywords when embedding schemas.
- **`all_properties_required`**, **`force_additional_properties_false`**, **`no_ref_siblings`**: enforce OpenAI strict-mode invariants directly during emission.

## Out-of-band metadata (`rfl::Metadata`)

When you have many documented fields or long descriptions, wrapping every field in `rfl::Description<"...", T>` or `rfl::Deprecated<"...">` embeds long string literals into your C++ field types, which can increase compile times and symbol sizes. As an opt-in alternative, you can specialize `rfl::Metadata<T>` to attach struct-level and per-field descriptions and deprecation messages out of band without changing the struct definition:

```cpp
struct Person {
  std::string first_name;
  std::string last_name;
  rfl::Email email;
  std::optional<int> wage;
};

template <>
struct rfl::Metadata<Person> {
  static constexpr std::string_view description =
      "Attributes describing a person.";
  static constexpr std::array<rfl::FieldMeta, 2> fields = {{
      {.name = "email",
       .description = "Must be a proper email in the form xxx@xxx.xxx."},
      {.name = "wage",
       .description = "Wage in dollars",
       .deprecation_message = "Use salary instead."},
  }};
};
```

You can also provide `static std::span<const rfl::FieldMeta> fields()` (or return a `const` lvalue reference to a contiguous container) and `static std::string_view description()`, and define them out-of-line in a `.cpp` file so schema prose is kept out of headers entirely. Returning a container by value (such as `std::vector<rfl::FieldMeta>`) is rejected at compile time to prevent dangling views.

### Out-of-band wire traits (`rename`, `default_if_missing`, `skip_read`, `skip_write`)

When `rfl::Metadata<T>::fields` is usable in a constant expression (`static constexpr`), the same specialization can also configure wire names, defaults, and skip behavior without wrapping fields in `rfl::Rename`, `rfl::DefaultVal`, or `rfl::Skip*` — keeping public domain headers completely free of `reflect-cpp` wrapper types:

```cpp
// Public domain header (zero reflect-cpp includes or wrappers):
struct ProfileOptions {
  bool supportResourceCounts = true;
  bool emitQir = false;
  int maxRetries = 3;
};

struct BackendEntry {
  std::string name;
  bool isDefault = false;
  std::string apiSecret;
  void* runtimeHandle = nullptr;
};

// Private serialization adapter header:
template <>
struct rfl::Metadata<ProfileOptions> {
  // Scoped equivalent of rfl::DefaultIfMissing for ProfileOptions only.
  static constexpr bool default_if_missing = true;
};

template <>
struct rfl::Metadata<BackendEntry> {
  static constexpr std::array<rfl::FieldMeta, 3> fields = {{
      {.name = "isDefault",
       .description = "Whether this backend is selected by default.",
       .rename = "default",
       .default_if_missing = true},
      {.name = "apiSecret", .skip_write = true},
      {.name = "runtimeHandle", .skip_read = true, .skip_write = true},
  }};
};
```

- **Scoped `default_if_missing`:** `static constexpr bool default_if_missing = true` makes all fields of `T` optional with their C++ defaults during deserialization and schema generation without applying globally to enclosing structs.
- **Per-field `default_if_missing`:** Makes a single field optional on input (preserving its C++ in-class initializer when `T` is default-constructible, or value-initializing `FieldType{}` when `T` contains non-default-constructible required fields such as `rfl::Ref` or `rfl::TaggedUnion`).
- **Explicit `rename`:** Overrides the wire name and takes precedence over case-transform processors (such as `rfl::CamelCaseToKebabCase`), matching `rfl::Rename`.
- **`skip_read` / `skip_write`:** Ignores a field during deserialization and/or omits it from serialization and generated schemas. Skipped non-serializable fields (such as raw pointers or runtime handles) are never instantiated in the corresponding parser/writer/schema path.
- **Compile-time typo checking:** Unlike documentation-only entries, any `constexpr` `FieldMeta` entry that sets `rename`, `default_if_missing`, `skip_read`, or `skip_write` is checked at compile time (`static_assert`) against the pre-processor member names of `T`.

### Lookup rules and limitations

- **Name matching:** Each `rfl::FieldMeta::name` is matched against the processed wire field name first (for example, `firstName` under `rfl::SnakeCaseToCamelCase`), falling back to the pre-processor field name (the C++ member name or explicit `rfl::Rename` name). Entries that set wire traits (`rename`, `default_if_missing`, `skip_read`, `skip_write`) must match the pre-processor field name.
- **Documentation-only entries vs wire traits:** Documentation-only entries (including out-of-line runtime `fields()`) keep field names out of C++ template signatures and silently ignore unmatched names; `constexpr` entries with wire traits are checked at compile time.
- **`rfl::Flatten`:** `rfl::Metadata<Inner>` attaches to `Inner`'s own schema definition (`$defs/Inner`) and serialization. When `Inner` is flattened into `Outer` via `rfl::Flatten<Inner>`, documentation on `Outer` takes precedence and falls back to `Inner`'s documentation when `Outer` does not document a flattened field.
- **Enums:** `rfl::Metadata<MyEnum>` is ignored for enums. Use [`rfl::EnumNames`](../enums/) for wire names and [`rfl::config::enum_descriptions`](../enum_descriptions/) for enum descriptions.
- **`rfl::TaggedUnion`:** Specializing `rfl::Metadata<Alternative>` on a tagged-union alternative struct is picked up automatically (while keeping the tagged-union discriminator field required).

## Separating wire traits and documentation (`rfl::WireMetadata` and `rfl::Documentation`)

When a project wants prose edits to regenerate schemas or catalogs **without recompiling runtime codec translation units**, split wire-affecting traits from exporter-only descriptions using two independently includable headers (keeping `<rfl/SchemaName.hpp>` optional):

1. **DTO header (`<rfl/WireMetadata.hpp>`):** minimal header (`<cstddef>`, `<span>`, `<string_view>`, `<type_traits>` only). Specialize `rfl::WireMetadata<T>` alongside `T` for compile-time `rename`, `default_if_missing`, `skip_read`, and `skip_write`. Wire traits apply consistently across JSON (direct and DOM), MessagePack, `rfl::Generic`, projections (`Partial`, `Required`, `Readonly`, `Pick`, `Omit`, `Extend`), schemas, and `rfl::for_each_field`.
2. **Exporter-only header/TU (`<rfl/Documentation.hpp>`):** specialize `rfl::Documentation<T, MyCatalog>` keyed by a catalog tag type defined in the exporter header. Opt in explicitly at schema, manifest, or introspection call sites with `rfl::CatalogDocs<MyCatalog>` (or `rfl::CatalogDocsOnly<MyCatalog>`, or `rfl::NoDocs`).

```cpp
// my_dto.hpp — included by runtime codecs and exporters alike
#include <rfl/WireMetadata.hpp>

struct AudioTracks {
  bool track1 = true;
  bool track2 = false;
};

template <>
struct rfl::WireMetadata<AudioTracks> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "track1", .rename = "1"},
      {.name = "track2", .rename = "2"},
  };
};
```

```cpp
// my_docs.hpp — included ONLY by exporter / documentation TUs
#include <rfl/Documentation.hpp>
#include "my_dto.hpp"

// Concise catalog-owned variable template (stays in your own namespace):
struct MyCatalog {
  template <class T>
  static constexpr auto doc = rfl::no_doc;
};

template <>
inline constexpr auto MyCatalog::doc<AudioTracks> =
    rfl::checked_doc<AudioTracks>("Per-track routing flags.", {
        {"track1", "Audio track 1 enabled."},
        {"track2", "Audio track 2 enabled."},
    });
```

- **Concise declarations and compile-time checking:** Catalogs may attach docs either via `template <> struct rfl::Documentation<T, MyCatalog>` or directly in the catalog's namespace via `MyCatalog::doc<T>` (variable template or `static constexpr auto doc<T>()` function template) using `rfl::doc(...)`, declaration-site-checked `rfl::checked_doc<T>(...)`, or out-of-line `.cpp` `rfl::doc_provider(&fn)` returning `rfl::DocView`. Defining both `rfl::Documentation<T, MyCatalog>` and `MyCatalog::doc<T>` for the same type fails at compile time. All `constexpr` catalog field docs are automatically checked at compile time for empty, unknown, or duplicate field names (including rejecting documenting the same wire-renamed field under both its C++ member name and wire name) when consumed by `to_schema`, `for_each_field`, or `constexpr_field_doc`. Use `rfl::validate_field_docs<T, Policy>()` / `rfl::field_docs_are_valid_v<T, Policy>` for compile-time assertions and `rfl::find_invalid_field_doc<T, Policy>()` for out-of-line runtime prose tests.
- **ODR safety by construction:** Runtime TUs never include `my_docs.hpp` and call `rfl::json::read`, `rfl::json::write`, `rfl::json::to_schema<T>()`, or `rfl::for_each_field<T>(...)` with the default `rfl::MetadataDocs` policy, which never inspects `rfl::Documentation<T, Catalog>` or `Catalog::doc<T>`. Exporter TUs pass `rfl::CatalogDocs<MyCatalog>`, instantiating distinct template specializations and requiring `MyCatalog` to be complete at the point of use.
- **Compile-time catalogs and out-of-line `.cpp` prose:** Both `rfl::Documentation<T, Catalog>` and `Catalog::doc<T>` support `static constexpr` tables (usable in `consteval` via `rfl::wire_metadata<T>()`, `rfl::constexpr_struct_description<T, Policy>()`, `rfl::constexpr_field_docs<T, Policy>()`, `rfl::constexpr_field_doc<T, Policy>(index, wire_name, raw_name)`, and `constexpr rfl::for_each_field<T, Policy>(...)`) as well as out-of-line `.cpp` providers (`description()` / `fields()` or `rfl::doc_provider(&fn)`).
- **Precedence, fallback, and conflict rules:**
  - Wire traits from `rfl::WireMetadata<T>` and legacy `rfl::Metadata<T>` merge per field (`WireMetadata<T>` checked first, falling back to `Metadata<T>`). Conflicting struct `default_if_missing`, conflicting non-empty field `rename`, unknown or duplicate field names in `WireMetadata<T>::fields`, or non-`constexpr` `WireMetadata<T>` fail at compile time with `static_assert`.
  - Documentation policies:
    - `rfl::MetadataDocs` (default): `Metadata<T>` prose > inline `Description`/`Deprecated`.
    - `rfl::CatalogDocs<Catalog>`: `Documentation<T, Catalog>` / `Catalog::doc<T>` > `Metadata<T>` prose > `rfl::Flatten<Sub>` fallback > inline wrappers.
    - `rfl::CatalogDocsOnly<Catalog>`: `Documentation<T, Catalog>` / `Catalog::doc<T>` > `rfl::Flatten<Sub>` fallback > inline wrappers (ignores `Metadata<T>` prose while preserving all wire traits).
    - `rfl::NoDocs`: inline wrappers only (preserves all wire traits).
  - Specifying two different documentation policies in the same processor list fails at compile time with `static_assert`.

## Opt-in unqualified schema names (`rfl::UnqualifiedSchemaNames`)

By default, `rfl::json::to_schema` and `rfl::rpc::to_manifest` emit namespace-qualified sanitized `$defs` keys (such as `my__ns__ExportConfig`) unless `rfl::SchemaName<T>` is specialized explicitly. To infer clean unqualified identifiers (`ExportConfig`) for plain non-template named structs and reflected enums without repeating `rfl::SchemaName<T>` on every DTO, pass the opt-in marker processor `rfl::UnqualifiedSchemaNames` (`<rfl/UnqualifiedSchemaNames.hpp>` / `<rfl/SchemaName.hpp>`):

```cpp
const auto schema = rfl::json::to_schema<my::ns::ExportConfig,
                                         rfl::UnqualifiedSchemaNames>();
const auto manifest = rfl::rpc::to_manifest<MyRpcGroup,
                                            rfl::UnqualifiedSchemaNames,
                                            rfl::CatalogDocs<MyCatalog>>();
```

- **Precedence & safety:** Explicit `rfl::SchemaName<T>` always wins. Inferred names route through private per-type definition keys, so cross-namespace collisions (`ns1::Foo` and `ns2::Foo` in the same schema or manifest) fail loudly with `Duplicate schema name: Foo` until disambiguated with `rfl::SchemaName<T>`, while recursive self-references remain intact.
- **Conservative fallback:** Templates (`Box<int>`), anonymous/local/unnamed types, projected `rfl::NamedTuple` aliases (`Partial`/`Pick`/`Omit`/`Extend`), `rfl::Readonly<T>`, and non-reflected enums do not infer unqualified names and preserve their existing behavior unless `rfl::SchemaName<T>` is specialized explicitly.
- **Zero runtime cost:** `rfl::UnqualifiedSchemaNames` is a marker processor stripped by `Processors`, `DirectJson`, and `DirectMsgPack`.
- **Public queries (`<rfl/SchemaName.hpp>`):** `rfl::inferred_schema_name<T>()` (`constexpr std::string_view`), `rfl::has_inferred_schema_name_v<T>`, and `rfl::resolved_schema_name<T, Ps...>()` (returning the exact `$defs` name published under `Ps...`, or empty for inline-only types without explicit `rfl::SchemaName<T>`).

## Public metadata and field introspection

For custom schema exporters, protocol catalogs, or documentation generators, `reflect-cpp` exposes lifetime-safe public queries and typed field traversal without relying on `rfl::internal` or re-parsing JSON Schema:

- **Wire metadata, documentation, legacy metadata & schema-name getters** (`<rfl/WireMetadata.hpp>`, `<rfl/Documentation.hpp>`, `<rfl/Metadata.hpp>`, `<rfl/SchemaName.hpp>`):
  - `rfl::wire_metadata<T>()` and `rfl::wire_struct_default_if_missing_v<T>` return `constexpr` wire-trait views and struct defaults.
  - `rfl::field_docs<T, Policy>()`, `rfl::constexpr_field_docs<T, Policy>()`, `rfl::constexpr_field_doc<T, Policy>(index, wire_name, raw_name)` (lightweight `consteval` field lookup including `rfl::Flatten<Sub>` inheritance without `FieldDescriptor` instantiation), `rfl::struct_doc<T, Policy>()`, `rfl::constexpr_struct_description<T, Policy>()`, and swap-safe `rfl::find_field_doc(...)` query catalog documentation for both `consteval` tables and out-of-line `.cpp` prose.
  - `rfl::field_metadata<T>()` returns a borrowed `std::span<const rfl::FieldMeta>` (statically rejecting owning by-value `fields()` providers so the view cannot dangle).
  - `rfl::struct_description<T>()`, `rfl::schema_name<T>()`, `rfl::inferred_schema_name<T>()`, and `rfl::resolved_schema_name<T, Ps...>()` query struct descriptions and schema names.
  - `rfl::struct_default_if_missing_v<T>` and `rfl::find_field_metadata(entries, wire_name, raw_name)` query struct defaults and field entries while honoring `FieldWireMeta::rename` / `FieldMeta::rename`.
  - All getters unwrap `rfl::Readonly<T>` automatically when no specialization is defined directly on the readonly wrapper.
- **Typed field traversal** (`<rfl/introspect.hpp>`):
  - `constexpr rfl::for_each_field<T, Ps...>(visitor)` walks every reflected field of a struct, `rfl::NamedTuple`, `rfl::Readonly<T>`, or `rfl::Nothing` after applying processors `Ps...` (including optional documentation policies) and `rfl::WireMetadata<T>` / `rfl::Metadata<T>` wire traits. Usable in `consteval` when documentation providers are `constexpr`.
  - Each invocation receives a `rfl::FieldDescriptor` (which inherits from the non-templated `rfl::FieldInfo` runtime view so formatters can take `const rfl::FieldInfo&` without per-field template instantiations) exposing processed wire `name`, pre-processor `raw_name`, `index`, `presence` (`rfl::FieldPresence::{Required, Optional, Omittable, DefaultVal}`), `nullable`, `skip_read`, `skip_write`, effective `description` and `deprecation_message`, matched `wire_metadata`, `doc`, `metadata`, unwrapped `ValueType`, `ValidatedType`, and validator `Constraints` (plus `for_each_constraint(...)`).

```cpp
#include <rfl/introspect.hpp>
#include <rfl/SnakeCaseToCamelCase.hpp>

rfl::for_each_field<MyRequest, rfl::SnakeCaseToCamelCase,
                    rfl::CatalogDocs<MyCatalog>>([](const auto& fd) {
  using ValueT = typename std::remove_cvref_t<decltype(fd)>::ValueType;
  // fd.name (processed wire name), fd.raw_name, fd.presence, fd.nullable,
  // fd.description, fd.deprecation_message, fd.wire_metadata, fd.doc,
  // fd.for_each_constraint(...)
});
```

## Custom validator schema types and map size bounds

- **Map / object size constraints:** `rfl::Size<rfl::Minimum<N>>`, `rfl::Size<rfl::Maximum<N>>`, and `rfl::Size<rfl::EqualTo<N>>` on `std::map<std::string, T>`, `std::unordered_map<std::string, T>`, `rfl::Object<T>`, or custom validators whose schema type is `Type::StringMap` emit JSON Schema `minProperties` and `maxProperties`.
- **Empty `AllOf` identity:** A custom validator whose `to_schema()` returns an empty `ValidationType::AllOf{}` acts as a schema identity (preserving the underlying schema without emitting invalid `{"allOf":[]}`), and empty `AllOf{}` branches inside multi-validator `rfl::AllOf` stacks are stripped automatically.
- **Custom base schema types (`to_schema_type`):** Custom validators (for example, validated wrappers around `rfl::json::Raw` that restrict values to JSON objects or non-null values) may define a static template `to_schema_type` returning `rfl::parsing::schema::Type` to override the base schema type while still composing `to_schema()` (and single-override multi-validator `rfl::Validator<T, V1, V2, ...>` stacks). Using a dependent `SchemaType` template parameter keeps DTO headers free of `#include <rfl/parsing/schema/Type.hpp>`:

```cpp
struct JsonObjectConstraint {
  static rfl::Result<rfl::json::Raw> validate(rfl::json::Raw _raw) noexcept;

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }

  template <class T, class SchemaType>
  static SchemaType to_schema_type() {
    return SchemaType{typename SchemaType::StringMap{
        rfl::Ref<SchemaType>::make(SchemaType{typename SchemaType::Any{}})}};
  }
};
```
