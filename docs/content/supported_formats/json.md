---
breadcrumbs: true
---

# JSON

For JSON support, you must also include the header `<rfl/json.hpp>`.

## Reading and writing

Suppose you have a struct like this:

```cpp
struct Person {
    rfl::Rename<"firstName", std::string> first_name;
    rfl::Rename<"lastName", std::string> last_name;
    rfl::Timestamp<"%Y-%m-%d"> birthday;
    std::vector<Person> children;
};
```

You can parse JSON strings like this:

```cpp
const rfl::Result<Person> result = rfl::json::read<Person>(json_string);
```

A `Person` struct can be serialized like this:

```cpp
const auto person = Person{...};
const std::string json_string = rfl::json::write(person);
```

If you want a "pretty" JSON representation, you can do this:

```cpp
const std::string json_string = rfl::json::write(person, rfl::json::pretty);
```

## Loading and saving

You can also load and save to disc using a very similar syntax:

```cpp
const rfl::Result<Person> result = rfl::json::load<Person>("/path/to/file.json");

const auto person = Person{...};
rfl::json::save("/path/to/file.json", person);
```

`rfl::json::pretty` will work here as well:

```cpp
rfl::json::save("/path/to/file.json", person, rfl::json::pretty);
```

## Reading from and writing into streams

You can also read from and write into any `std::istream` and `std::ostream` respectively.

```cpp
const rfl::Result<Person> result = rfl::json::read<Person>(my_istream);

const auto person = Person{...};
rfl::json::write(person, my_ostream);
```

`rfl::json::pretty` will work here as well:

```cpp
rfl::json::write(person, my_ostream, rfl::json::pretty);
```

Note that `std::cout` is also an ostream, so this works as well:

```cpp
rfl::json::write(person, std::cout) << std::endl;
```

## Migrating custom conversions

Ordinary `read<T>` and `write` operate directly on JSON text. The reader
checks the entire JSON grammar before running conversions, including values
it will skip. For declared fields, the first decoded key wins even if its
conversion fails. `FailFast` stops subsequent field conversions on an error.

Replace a static `from_json_obj` hook with a conversion of one value. For
example, to validate an ID on input and emit a number on output, declare the
specialization before using the type with reflect-cpp.

```cpp
#include <rfl/json.hpp>

struct Id { int value; };

template <>
struct rfl::Reflector<Id> {
    using ReflType = int;
    static rfl::Result<Id> to(int n) {
        if (n < 0) return rfl::error("Negative ID");
        return Id{n};
    }
    static int from(const Id& id) { return id.value; }
};
```

For a record, `ReflType` can be a separate DTO or `rfl::named_tuple_t<T>`.
You can define the functions out of line. If you only need a compilation
boundary, expose a non-template function that calls `read<T>` in a source file.
Code that depends on a yyjson node must request a document explicitly.
A specialization tied to the old reader type, a mutable writer document or
a native parent needs to be ported. Use the actual reader and writer types
in a parser specialization that delegates each child to the shared parser.

An untagged variant can try a converter and then select another alternative.
A later field can also fail after a successful conversion. Keep trial
conversions reversible, use an explicit tag to avoid speculative attempts,
or defer external effects until the whole read succeeds. Use owning types
in conversion inputs. On JSON and Generic reads, `AllowRawPtrs` cannot pass
provisional allocations through a reflector or reflection constructor.
For a successful ordinary raw field, the caller still owns its allocation.

## Documents and flags

Include `<rfl/json/document.hpp>` for explicit tree access. Replace
`read<T>(node)` and the old JSON input aliases with `read_document<T>`.
You can borrow a `yyjson_val*` while its owner is alive or keep a document
for multiple reads.

```cpp
#include <rfl/json/document.hpp>

rfl::Result<int> read_with_comments(std::string_view bytes) {
    auto doc = rfl::json::parse_document(bytes, YYJSON_READ_ALLOW_COMMENTS);
    if (!doc) return rfl::error(doc.error());
    return rfl::json::read_document<int>(*doc);
}
```

Direct reads and loads accept zero flags. For other yyjson read options,
use `parse_document`. It rejects in-situ parsing and stores numbers as
raw tokens so conversion can check their original spelling. When borrowing
a native numeric node, any precision already lost by its creator is gone.
Use yyjson directly if you need a mutable document or native number nodes.

Integer tokens must fit a 64-bit magnitude. Conversions to integer targets
check sign and range, and conversions from integers to floating point require
an exact value. For example, `9007199254740993` fails as a double.
Decimal and exponent spellings use binary64 semantics, so
`9007199254740993.0` rounds to `9007199254740992.0`. Integer `-0` denotes
zero. Use `-0.0` or `-0e0` to preserve a negative floating-point zero.
Generic stores signed 64-bit integers and doubles. Use a typed read for the
full unsigned 64-bit range.

Direct writes support compact output, `rfl::json::pretty` and
`YYJSON_WRITE_PRETTY_TWO_SPACES`. Other write flags throw
`std::invalid_argument`. To replace a string after successful serialization,
use `rfl::json::write_into(value, destination)`. The stream overload also
finishes encoding before writing to the stream. An I/O error can still
leave a partially written stream.
