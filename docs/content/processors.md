# Processors

Processors can be used to apply transformations to struct serialization and deserialization.

For instance, C++ [usually](http://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#Rl-camel) uses `snake_case`, but JSON uses `camelCase`. One way to handle this is `rfl::Rename`, but a more automated way would be to use a *processor*:

```cpp
struct Person {
    std::string first_name;
    std::string last_name;
    std::vector<Person> children;
};

const auto homer =
    Person{.first_name = "Homer",
           .last_name = "Simpson",
           .age = 45};

const auto json_string =
  rfl::json::write<rfl::SnakeCaseToCamelCase>(homer);

const auto homer2 =
  rfl::json::read<Person, rfl::SnakeCaseToCamelCase>(json_string).value();
```

The resulting JSON string looks like this:

```json
{"firstName":"Homer","lastName":"Simpson","age":45}
```

## Supported processors

reflect-cpp currently supports the following processors:

- `rfl::AddNullFields`
- `rfl::AddStructName`
- `rfl::AddTagsToVariants`
- `rfl::AddNamespacedTagsToVariants`
- `rfl::AllowRawPtrs`
- `rfl::DefaultIfMissing`
- `rfl::DefaultIfNull`
- `rfl::DefaultTag`
- `rfl::DurationsAsCount`
- `rfl::EnumNamesOnly`
- `rfl::FailFast`
- `rfl::MaxDepth`
- `rfl::NoDuplicateKeys`
- `rfl::NoExtraFields`
- `rfl::NoFieldNames`
- `rfl::NoOptionals`
- `rfl::UnderlyingEnums`
- `rfl::VariantsAsOneOf`
- `rfl::SnakeCaseToCamelCase`
- `rfl::SnakeCaseToPascalCase`

### `rfl::FailFast`

By default, reflect-cpp collects errors from multiple object fields.
`rfl::FailFast` reports the first field error and skips decoding the remaining
fields of that object. It also applies to nested structs and named tuples,
including structs stored in containers, across serialization formats.

```cpp
const auto result = rfl::yas::read<MyStruct, rfl::FailFast>(bytes);
```

This reduces error bookkeeping and can improve successful read performance.
It does not change the serialized representation. Existing calls without the
processor retain aggregated errors. Readers may still traverse input after a
field failure, and document parsing or structural errors can take precedence.
Variant matching and other parsing outside object fields keep their existing
behavior.

### `rfl::AddStructName`

It is also possible to add the struct name as an additional field, like this:

```cpp
const auto json_string =
  rfl::json::write<rfl::AddStructName<"type">>(homer);

const auto homer2 =
  rfl::json::read<Person, rfl::AddStructName<"type">>(json_string).value();
```

The resulting JSON string looks like this:

```json
{"type":"Person","first_name":"Homer","last_name":"Simpson","age":45}
```

### `rfl::AddTagsToVariants`

This processor automatically adds tags to variants. Consider the following example:

```cpp
struct button_pressed_t {};

struct button_released_t {};

struct key_pressed_t {
  char key;
};

using my_event_type_t =
    std::variant<button_pressed_t, button_released_t, key_pressed_t, int>;
```

The problem here is that `button_pressed_t` and `button_released_t` virtually look
indistinguishable when they are serialized. The will both be serialized to `{}`.

But you can add this processor to automatically add tags and avoid the problem:

```cpp
const auto vec = std::vector<my_event_type_t>(
  {button_pressed_t{}, button_released_t{}, key_pressed_t{'c'}, 3});

const auto json_string = rfl::json::write<rfl::AddTagsToVariants>(vec);

rfl::json::write<std::vector<my_event_type_t>, rfl::AddTagsToVariants>(json_string);
```

`vec` will now be serialized as follows:

```json
[{"button_pressed_t":{}},{"button_released_t":{}},{"key_pressed_t":{"key":99}},{"int":3}]
```

You can also set your own custom tags like this:

```cpp
struct key_pressed_t {
  using Tag = rfl::Literal<"your_custom_tag">;
  char key;
};
```

`key_pressed_t` will now be serialized as follows:

```json
{"your_custom_tag":{"key":99}}
```

Note that there are other ways to address problems like this, for instance `rfl::TaggedUnion`.
Please refer to the relevant sections of the documentation.

### `rfl::AddNamespacedTagsToVariants`

This processor is similar to `rfl::AddTagsToVariants`, but instead of using just the struct name as the tag, it uses the full namespaced type name. This is particularly useful when you have:

1. Structs with the same name in different namespaces
2. Structs with `rfl::Generic` fields that would otherwise create naming conflicts

#### Use-case: Structs with the same name in different namespaces

Consider this example where `rfl::AddTagsToVariants` would fail:

```cpp
namespace Result {
  struct Message {
    std::string result;
  };
}

namespace Error {
  struct Message {
    std::string error;
    int error_id;
  };
}

using Messages = std::variant<Result::Message, Error::Message>;

const auto msgs = std::vector<Messages>{
  Result::Message{.result = "success"},
  Error::Message{.error = "failure", .error_id = 404}
};

// This would cause problems with rfl::AddTagsToVariants because both
// structs have the same name "Message"

// But this works perfectly:
const auto json_string = rfl::json::write<rfl::AddNamespacedTagsToVariants>(msgs);
const auto msgs2 = rfl::json::read<std::vector<Messages>, rfl::AddNamespacedTagsToVariants>(json_string);
```

The resulting JSON includes the full namespace path:

```json
[
  {"Result::Message": {"result": "success"}},
  {"Error::Message": {"error": "failure", "error_id": 404}}
]
```

#### Use-case: Structs with `rfl::Generic` fields that would otherwise create naming conflicts

Another use case is with `rfl::Generic` fields, where multiple structs contain generic fields that would otherwise create naming conflicts:

```cpp
struct APIResult {
  rfl::Generic result;  // Could be string, number, object, etc.
};

struct APIError {
  rfl::Generic error;   // Could be string, number, object, etc.
};

using APIResponse = std::variant<APIResult, APIError>;

const auto response = APIResult{.result = std::string("200")};

// Without namespaces, both Generic fields would have the same tag name.
// With namespaces, they get unique identifiers:
const auto json_string = rfl::json::write<rfl::AddNamespacedTagsToVariants>(response);
```

This generates:

```json
{"APIResult": {"result": {"std::string": "200"}}}
```

#### When to use `rfl::AddNamespacedTagsToVariants` vs `rfl::AddTagsToVariants`

- Use `rfl::AddTagsToVariants` when struct names are unique and you want shorter, cleaner tags
- Use `rfl::AddNamespacedTagsToVariants` when you have naming conflicts or need to distinguish between types in different namespaces
- Custom tags (using `Tag = rfl::Literal<"custom_name">`) work with both processors and are not affected by the namespace handling

### `rfl::AllowRawPtrs`

By default, reflect-cpp does not allow *reading into* raw pointers, `std::string_view` or `std::span`.
(*Writing from* raw pointers is never a problem.) This is because reading into raw pointers
means that the library will allocate memory that the user then has to manually delete. This can lead to misunderstandings and memory leaks.

You might want to consider using some alternatives, such as `std::unique_ptr`, `rfl::Box`,
`std::shared_ptr`, `rfl::Ref` or `std::optional`.
But if you absolutely have to use raw pointers, you can pass `rfl::AllowRawPtrs` to `read`:

```cpp
struct Person {
  rfl::Rename<"firstName", std::string> first_name;
  rfl::Rename<"lastName", std::string> last_name = "Simpson";
  std::vector<Person>* children;`
};

const auto person =
  rfl::json::read<Person, rfl::AllowRawPtrs>(json_str);
```

However, you must keep in mind that it is now **YOUR** responsibility
to clean up. Otherwise, there **WILL** be a memory leak.

```cpp
void delete_raw_pointers(const Person& _person) {
    if (!_person.children) {
        return;
    }
    for (const auto& child: _person.children) {
        delete_raw_pointers(child);
    }
    delete _person.children;
}

delete_raw_pointers(person);
```

`std::string_view` and `std::span` must be cleaned up using `delete[]`, like this:

```cpp
delete[] person.string_view.data();

if(!person.span.empty()) {
    delete[] person.span.data();
}
```

### `rfl::DefaultIfMissing`

The `rfl::DefaultIfMissing` processor is only relevant for reading data. For writing data, it will make no difference.

Usually, when fields are missing in the input data, this will lead to an error
(unless they are optional fields).
But if you pass the `rfl::DefaultIfMissing` processor, then missing fields will be
replaced by their default value.

For instance, consider the following struct:

```cpp
struct Person {
  std::string first_name;
  std::string last_name = "Simpson";
  std::string town;
};
```

Suppose you are reading a JSON like this:

```json
{"first_name":"Homer"}
```

```cpp
rfl::json::read<Person, rfl::DefaultIfMissing>(json_string);
```

Then the resulting struct will be equivalent to what you would
have gotten had you read the following JSON string:

```json
{"first_name":"Homer","last_name":"Simpson","town":""}
```

`last_name` and `town` have been replaced by the default values.
Because you have not passed a default value to town, the default value
of the type is used instead.

Note that the struct is default-constructed before it is read. Every field
therefore needs a valid default value, even if the field is in the input.
This is explained in the documentation on `rfl::DefaultVal`.

### `rfl::DefaultIfNull`

The `rfl::DefaultIfNull` processor is only relevant for reading data. For writing data, it will make no difference.

Usually, when a non-nullable value is `null` or empty in the input (for example, an empty or comment-only YAML document, a YAML key with no value such as `tags:` or `logging:`, or a JSON `null`), reading fails with a parse error.
If you pass `rfl::DefaultIfNull`, null/empty values are replaced by the target's default value instead (when the target type is default-constructible):

```cpp
struct Logging {
  std::string level = "info";
};

struct Config {
  int port = 8080;
  std::string host = "localhost";
  std::vector<std::string> tags;
  std::map<std::string, std::string> env;
  Logging logging;
  std::map<std::string, Logging> modules;
};
```

```yaml
port: null
host:
tags:
env:
logging:
modules:
  network:
```

```cpp
const auto cfg = rfl::yaml::read<Config, rfl::DefaultIfNull>(yaml_str).value();
// cfg.port == 8080, cfg.host == "localhost", cfg.tags.empty(), cfg.env.empty(),
// cfg.logging.level == "info", cfg.modules["network"].level == "info"
```

Empty or comment-only YAML documents (and root `null` in JSON) also produce a default-constructed `Config{}`.

Key details:

- **In-class member initializers are preserved:** For default-constructible structs, `port: null` preserves `8080` rather than overwriting it with `0`.
- **Nullable types still decode `null` as empty:** `std::optional<T>`, `std::unique_ptr<T>`, `std::shared_ptr<T>`, raw pointers, and `rfl::Generic` always decode an explicit `null` as `std::nullopt` / `nullptr` / `rfl::Generic::Null` — even if the field has a non-null in-class initializer such as `std::optional<int> x = 5`.
- **Missing fields remain required unless combined with `rfl::DefaultIfMissing`:** `rfl::DefaultIfNull` only applies to null/empty values that are present (or a null root document). Combine `rfl::DefaultIfMissing, rfl::DefaultIfNull` when you want both missing fields and null values to fall back to defaults.
- **Non-default-constructible types:** If a type is not default-constructible, encountering `null` falls back to normal error reporting rather than failing to compile.
- **Default-constructible structs are default-constructed before reading:** To preserve in-class member initializers, default-constructible structs are default-constructed before their fields are read. Every field of such a struct therefore needs a valid default value (for example, a `rfl::Validator` whose default constructor throws will cause reading to return an error, even if the field is present in the input). This is explained in the documentation on `rfl::DefaultVal`.

### `rfl::DurationsAsCount`

By default, `std::chrono::duration` types are written as an object containing
the count and the unit. By passing the processor `rfl::DurationsAsCount`,
they will be written and read as a plain count in the unit of the C++ type:

```cpp
struct MyStruct {
  std::chrono::milliseconds timeout;
};

rfl::json::write<rfl::DurationsAsCount>(
    MyStruct{.timeout = std::chrono::milliseconds(1500)});
```

The resulting JSON string looks like this:

```json
{"timeout":1500}
```

### `rfl::EnumNamesOnly`

By default, when reading an enum from a string, numeric values are accepted
in addition to the declared enumerator names, even when they do not
correspond to a declared enumerator. For instance, given this enum:

```cpp
enum class Color { red = 1, green = 2, blue = 3 };
```

reading `{"color":"2"}` will produce `Color::green`, and even
`{"color":"4"}` will succeed and produce the cast value `4`, although `4`
is not a declared enumerator.

If you want to reject numeric values and only accept the declared
enumerator names, pass the `rfl::EnumNamesOnly` processor to `read`:

```cpp
const auto circle =
  rfl::json::read<Circle, rfl::EnumNamesOnly>(json_str);
```

Now, `{"color":"2"}` will lead to an error:

```
Failed to parse field 'color': Invalid enum value: '2'. Must be one of [red, green, blue].
```

This processor only affects reading. Enum values that cannot be matched to
a declared name are still written as their integer representation.

### `rfl::DefaultTag`

By default, reading an `rfl::TaggedUnion` fails if the discriminator field is
missing from the input object. Pass `rfl::DefaultTag<"_discriminator", "_tag">`
to fall back to a specific tag when that discriminator field is absent:

```cpp
using Schema = rfl::TaggedUnion<"version", ConfigV1, ConfigV2>;

// Unversioned input defaults to ConfigV1 ("1"); explicit "version" still
// dispatches (and rejects invalid/non-string values).
const auto cfg =
    rfl::yaml::read<Schema, rfl::DefaultTag<"version", "1">>(yaml_str);
```

The default tag is validated at compile time against the union's allowed tags.
`DefaultTag` is a read-side fallback: writing always emits the explicit
discriminator field (and `to_schema` keeps it required). Multiple
`rfl::DefaultTag` processors with distinct discriminators may be combined in one
`rfl::Processors<...>` bundle.

### `rfl::MaxDepth`

By default, deserialization does not enforce a nesting depth limit. Pass
`rfl::MaxDepth<N>` to bound container and struct nesting depth and return an
`rfl::Error` instead of overflowing the C++ call stack on deeply nested
untrusted inputs (such as `rfl::Generic` or recursive `rfl::Box<Node>` structs):

```cpp
const auto result =
    rfl::json::read<rfl::Generic, rfl::MaxDepth<64>>(untrusted_json);
```

When `rfl::MaxDepth` is not passed, there is zero runtime overhead. Note that
`MaxDepth` guards reflect-cpp's own parser walk (effective for iterative
readers such as `yyjson`); formats backed by recursive third-party parsers
(`yaml-cpp`, `pugixml`, `toml++`) may still hit stack limits inside the
underlying parser before reflect-cpp walks the DOM.

### `rfl::NoDuplicateKeys`

By default, `rfl::json::read` and `rfl::yaml::read` keep their existing behavior
when an input object or mapping contains repeated keys. Pass
`rfl::NoDuplicateKeys` to reject duplicate keys and report each repeated key as
an error. Works across structs, maps, `rfl::Object`, `rfl::Generic`,
`rfl::FieldVariant`, and `rfl::TaggedUnion`. Passing `rfl::NoDuplicateKeys` to a
reader that does not support duplicate-key detection fails at compile time
(`static_assert`):

```cpp
const auto json_res =
    rfl::json::read<Config, rfl::NoExtraFields, rfl::NoDuplicateKeys>(json_str);
const auto yaml_res =
    rfl::yaml::read<Config, rfl::NoExtraFields, rfl::NoDuplicateKeys>(yaml_str);
```
### `rfl::NoExtraFields`

When reading an object and the object contains a field that cannot be
matched to any of the fields in the struct, that field is simply ignored.

However, when `rfl::NoExtraFields` is added to `read`, then such extra fields
will lead to an error.

This can be overriden by adding `rfl::ExtraFields` to the struct.

Example:

```cpp
struct Person {
  std::string first_name;
  std::string last_name = "Simpson";
};
```

```json
{"first_name":"Homer","last_name":"Simpson","extra_field":0}
```

If you call `rfl::json::read<Person>(json_string)`, then `extra_field` will
simply be ignored.

But if you call `rfl::json::read<Person, rfl::NoExtraFields>(json_string)`,
you will get an error.

However, suppose the struct looked like this:

```cpp
struct Person {
  std::string first_name;
  std::string last_name = "Simpson";
  rfl::ExtraFields<int> extras;
};
```

In this case, `rfl::json::read<Person, rfl::NoExtraFields>(json_string)`
will not fail, because `extra_field` would be included in `extras`.

### `rfl::NoFieldNames`

We can also remove the field names altogether:

```cpp
const auto json_string =
  rfl::json::write<rfl::NoFieldNames>(homer);

const auto homer2 =
  rfl::json::read<Person, rfl::NoFieldNames>(json_string).value();
```

The resulting JSON string looks like this:

```json
["Homer","Simpson",45]
```

This is particularly relevant for binary formats, which do not emphasize readability,
like msgpack or flexbuffers. Removing the field names can reduce the size of the
resulting bytestrings and significantly speed up read and write time,
depending on the dataset.

However, it makes it more difficult to maintain backwards compatability.

Note that `rfl::NoFieldNames` is not supported for BSON, TOML, XML, or YAML, due
to limitations of these formats.

### `rfl::NoOptionals`

As we have seen in the section on optional fields, when a `std::optional` is
`std::nullopt`, it is usually not written at all. But if you want them to be explicitly
written as `null`, you can use this processor. The same thing applies to `std::shared_ptr` and
`std::unique_ptr`.

```cpp
struct Person {
  std::string first_name;
  std::string last_name = "Simpson";
  std::optional<std::string> town = std::nullopt;
};

const auto homer = Person{.first_name = "Homer"};

rfl::json::write<rfl::NoOptionals>(homer);
```

The resulting JSON string looks like this:

```json
{"first_name":"Homer","last_name":"Simpson","town":null}
```

By default, `rfl::json::read` will accept both `"town":null` and just
leaving out the field `town`. However, if you want to require the field
`town` to be included, you can add `rfl::NoOptionals` to `read`:

```
rfl::json::read<Person, rfl::NoOptionals>(json_string);
```

### `rfl::UnderlyingEnums`

By passing the processor `rfl::UnderlyingEnums`, fields of the enum type will be written and read as integers

```cpp
enum class Color { red, green, blue, yellow };

struct Circle {
  float radius;
  Color color;
};

const auto circle = Circle{.radius = 2.0, .color = Color::green};

rfl::json::write<rfl::UnderlyingEnums>(circle);
```

The resulting JSON string looks like this:

```json
{"radius":2.0,"color":1}
```

### `rfl::VariantsAsOneOf`

By default, the JSON schema describes `rfl::Variant` and `std::variant` as `anyOf`.
By passing the processor `rfl::VariantsAsOneOf` to `rfl::json::to_schema`, they
become `oneOf`:

```cpp
rfl::json::to_schema<rfl::Variant<int, std::string>, rfl::VariantsAsOneOf>();
```

It only changes the schema, not reading or writing. Please refer to
the [JSON schema documentation](../json_schema) for details.

### `rfl::SnakeCaseToCamelCase`

Please refer to the example above.

### `rfl::SnakeCaseToPascalCase`

If you want `PascalCase` instead of `camelCase`, you can use the appropriate processor:

```cpp
const auto json_string =
  rfl::json::write<rfl::SnakeCaseToPascalCase>(homer);

const auto homer2 =
  rfl::json::read<Person, rfl::SnakeCaseToPascalCase>(json_string).value();
```

The resulting JSON string looks like this:

```json
{"FirstName":"Homer","LastName":"Simpson","Age":45}
```

## `rfl::Int64AsString`

Passing `rfl::Int64AsString` serializes and deserializes 64-bit (and wider) integer fields (`int64_t`, `uint64_t`, etc.) as base-10 strings while keeping narrower integers (`int32_t`, `uint32_t`, etc.) as numbers. This lets you share one plain C++ struct across binary/columnar formats (CBOR, MsgPack, Parquet, Arrow) and JavaScript/Protobuf-JSON APIs that lose integer precision above `2^53 - 1`.

```cpp
struct Trade {
  int64_t trade_id;
  uint64_t sequence;
  int32_t quantity;
};

const auto json_string = rfl::json::write<rfl::Int64AsString>(
    Trade{.trade_id = 9007199254740993LL, .sequence = 18446744073709551615ULL, .quantity = 5});
// {"trade_id":"9007199254740993","sequence":"18446744073709551615","quantity":5}

const auto trade = rfl::json::read<Trade, rfl::Int64AsString>(json_string).value();
```

`rfl::json::to_schema<Trade, rfl::Int64AsString>()` emits `{"type":"string","format":"int64"}` / `{"type":"string","format":"uint64"}` for 64-bit integer fields and `{"type":"integer"}` for narrower integers.

## Combining several processors

You can combine several processors:

```cpp
const auto json_string =
  rfl::json::write<rfl::SnakeCaseToCamelCase, rfl::AddStructName<"type">>(homer);

const auto homer2 =
  rfl::json::read<Person, rfl::SnakeCaseToCamelCase, rfl::AddStructName<"type">>(json_string).value();
```

The resulting JSON string looks like this:

```json
{"type":"Person","firstName":"Homer","lastName":"Simpson","age":45}
```

When you have several processors, it is probably more convenient to combine them like this:

```cpp
using Processors = rfl::Processors<
    rfl::SnakeCaseToCamelCase, rfl::AddStructName<"type">>;

const auto json_string = rfl::json::write<Processors>(homer);

const auto homer2 = rfl::json::read<Person, Processors>(json_string).value();
```

The resulting JSON string looks like this:

```json
{"type":"Person","firstName":"Homer","lastName":"Simpson","age":45}
```

## `rfl::TransformEnumNames` (`EnumSnakeCaseToKebabCase`, etc.)

Applies a whole-enum wire-name casing transform to enum fields during reading,
writing, and JSON Schema generation. Resolved wire-name tables are cached once
per `(EnumType, EnumNameTransform)` pair.

Built-in aliases:
- `rfl::EnumSnakeCaseToKebabCase`
- `rfl::EnumSnakeCaseToCamelCase`
- `rfl::EnumSnakeCaseToPascalCase`
- `rfl::EnumCamelCaseToSnakeCase`
- `rfl::EnumToLowerCase`
- `rfl::EnumToUpperCase`

```cpp
enum class CostModel { t_count, two_qubit_gate_count, gate_count };
struct Config { CostModel cost_model; };

const auto json_str = rfl::json::write<rfl::EnumSnakeCaseToKebabCase>(
    Config{.cost_model = CostModel::two_qubit_gate_count});
// {"cost_model":"two-qubit-gate-count"}
```

## `rfl::IntegerBounds`

Opt-in schema processor that emits C++ integer width `minimum` and `maximum`
keywords in JSON Schema for signed and unsigned integer types (`int8_t`–`int64_t`,
`uint8_t`–`uint64_t`, etc.), excluding `bool`, character types (`char`, `wchar_t`,
`char8_t`, `char16_t`, `char32_t`), and `rfl::UnderlyingEnums`.

```cpp
struct NetConfig { uint16_t port; };
const auto schema = rfl::json::to_schema<NetConfig, rfl::IntegerBounds>();
// "port": {"type":"integer","minimum":0,"maximum":65535}
```

## Writing your own processors

In principle, writing your own processors is not very difficult. You need to define a struct, which takes has a static method called `process` taking a named tuple as an input and then returning a modified named tuple. The `process` method should accept the type of the original struct as a template parameter.

```cpp
struct MyOwnProcessor {
  template <class StructType>
  static auto process(auto&& _named_tuple) {...}
};
```
