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

## Default values with `rfl::DefaultIfMissing`

When you generate a schema with the `rfl::DefaultIfMissing` processor, all fields are omitted from `"required"` and—whenever the struct is default-constructible—each field's default value from `T{}` is emitted as a JSON Schema `"default"` annotation:

```cpp
struct Config {
  int port = 8080;
  std::string host = "localhost";
  bool verbose = true;
  std::optional<std::string> tls_cert;
  std::optional<int> timeout = 30;
};

const std::string json_schema =
    rfl::json::to_schema<Config, rfl::DefaultIfMissing>(rfl::json::pretty);
```

This produces:

```json
{
    "$schema": "https://json-schema.org/draft/2020-12/schema",
    "$ref": "#/$defs/Config",
    "$defs": {
        "Config": {
            "type": "object",
            "properties": {
                "port": {
                    "type": "integer",
                    "default": 8080
                },
                "host": {
                    "type": "string",
                    "default": "localhost"
                },
                "verbose": {
                    "default": true,
                    "type": "boolean"
                },
                "tls_cert": {
                    "anyOf": [
                        {
                            "type": "string"
                        },
                        {
                            "type": "null"
                        }
                    ]
                },
                "timeout": {
                    "default": 30,
                    "anyOf": [
                        {
                            "type": "integer"
                        },
                        {
                            "type": "null"
                        }
                    ]
                }
            },
            "required": []
        }
    }
}
```

A few details to keep in mind:

- Empty nullable fields (`std::optional`, `std::shared_ptr`, `std::unique_ptr` initialized to `std::nullopt` / `nullptr`) do not emit `"default": null`; initialized ones (like `timeout = 30`) emit their default value.
- If a struct is not default-constructible, or if default-constructing it throws an exception (for example, an uninitialized `rfl::Validator` field whose zero value is invalid), schema generation still succeeds and simply omits `"default"` annotations for that struct.
- Without `rfl::DefaultIfMissing`, plain fields do not emit `"default"` annotations (use `rfl::DefaultVal<T>` for per-field defaults).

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

### Lookup rules and limitations

- **Name matching:** Each `rfl::FieldMeta::name` is matched against the processed wire field name first (for example, `firstName` under `rfl::SnakeCaseToCamelCase`), falling back to the pre-processor field name (the C++ member name or explicit `rfl::Rename` name).
- **Silent misses on typos:** Because `rfl::Metadata<T>` keeps field names out of C++ template signatures, a misspelled `FieldMeta::name` is not checked at compile time and is silently ignored when generating the schema.
- **`rfl::Flatten`:** `rfl::Metadata<Inner>` attaches to `Inner`'s own schema definition (`$defs/Inner`). When `Inner` is flattened into `Outer` via `rfl::Flatten<Inner>`, flattened fields are looked up on `rfl::Metadata<Outer>`, not on `rfl::Metadata<Inner>`.
- **Enums:** `rfl::Metadata<MyEnum>` is ignored for enums. Use [`rfl::config::enum_descriptions`](../enum_descriptions/) to document enum values instead.
- **`rfl::TaggedUnion`:** Specializing `rfl::Metadata<Alternative>` on a tagged-union alternative struct is picked up automatically.
