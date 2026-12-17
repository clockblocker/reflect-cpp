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

