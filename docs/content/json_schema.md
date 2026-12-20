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

## Custom validator schema types and map size bounds

- **Map / object size constraints:** `rfl::Size<rfl::Minimum<N>>`, `rfl::Size<rfl::Maximum<N>>`, and `rfl::Size<rfl::EqualTo<N>>` on `std::map<std::string, T>`, `std::unordered_map<std::string, T>`, `rfl::Object<T>`, or custom validators whose schema type is `Type::StringMap` emit JSON Schema `minProperties` and `maxProperties`.
- **Empty `AllOf` identity:** A custom validator whose `to_schema()` returns an empty `ValidationType::AllOf{}` acts as a schema identity (preserving the underlying schema without emitting invalid `{"allOf":[]}`), and empty `AllOf{}` branches inside multi-validator `rfl::AllOf` stacks are stripped automatically.
- **Custom base schema types (`to_schema_type`):** Custom validators (for example, validated wrappers around encoded JSON strings or dynamic payloads that restrict values to JSON objects or specific schema unions) may define a static template `to_schema_type` returning `rfl::parsing::schema::Type` to override the base schema type while still composing `to_schema()` (and single-override multi-validator `rfl::Validator<T, V1, V2, ...>` stacks). Using a dependent `SchemaType` template parameter keeps DTO headers free of `#include <rfl/parsing/schema/Type.hpp>`:

```cpp
struct StringMapPayloadConstraint {
  static rfl::Result<std::string> validate(std::string _v) noexcept;

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }

  template <class T, class SchemaType>
  static SchemaType to_schema_type() {
    return SchemaType{typename SchemaType::StringMap{
        rfl::Ref<SchemaType>::make(SchemaType{typename SchemaType::String{}})}};
  }
};
```
