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

### Reusing an output `std::string` buffer

In tight serialization loops, you can pass an existing `std::string&` buffer to
overwrite it in place while reusing its heap capacity across calls:

```cpp
std::string buffer;
for (const auto& person : people) {
    rfl::json::write(person, buffer);
    send(buffer);
}
```

The optional formatting flag overload works here as well:

```cpp
rfl::json::write(person, buffer, rfl::json::pretty);
```

On the default compact path (`flag == 0`), `rfl::json::write(obj, buffer)`
writes directly into `buffer`'s existing storage whenever `buffer.size() >= 4096`
and `buffer` does not directly alias `obj`, avoiding both an intermediate
staging copy and repeated reallocations. Smaller payloads, initially empty
buffers, non-zero flags (such as `rfl::json::pretty`), and DOM fallback paths
stage into a stack/thread-local buffer and assign into `buffer`,
preserving `buffer.capacity()` across calls whenever the serialized payload
fits.

- **Aliasing:** Direct self-aliasing (`rfl::json::write(s, s)`), direct member
  subobject aliasing (`rfl::json::write(obj, obj.member)`), and root
  `std::string_view`, `std::span`, `std::reference_wrapper`, `std::optional`,
  transparent `rfl::` wrappers, or root pointer / smart-pointer overlap with
  `buffer` are detected in O(1) and safely staged. Passing a `buffer` that is
  indirectly aliased through heap containers, nested pointers, or nested
  `std::string_view`s inside `obj` (for example,
  `rfl::json::write(vec, vec[0])`, `rfl::json::write(map, map["k"])`, or
  `Holder{std::string_view(buffer)}`) violates the non-aliasing precondition —
  use a distinct output `std::string`.
- **Exception safety:** Basic guarantee — if serialization throws (for example,
  on a non-finite `NaN`/`Inf` float or a throwing `Reflector`), `buffer`
  remains a valid `std::string`. When in-place direct-bound writing had already
  begun (`flag == 0 && buffer.size() >= 4096` with no direct aliasing),
  `buffer` is cleared to empty (its capacity may have grown if a small tail
  resize occurred); on staged paths (`buffer.size() < 4096`, detected aliasing,
  non-zero flags such as `rfl::json::pretty`, or DOM fallback), `buffer`
  retains its prior contents unchanged.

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

## Custom constructors

One of the great things about C++ is that it gives you control over
when and how you code is compiled.

For large and complex systems of structs, it is often a good idea to split up
your code into smaller compilation units. You can do so using custom constructors.

For the JSON format, these must be a static function on your struct or class called
`from_json_obj` that take a `rfl::json::Reader::InputVarType` as input and return
the class or the class wrapped in `rfl::Result`.

In your header file you can write something like this:

```cpp
struct Person {
    rfl::Rename<"firstName", std::string> first_name;
    rfl::Rename<"lastName", std::string> last_name;
    rfl::Timestamp<"%Y-%m-%d"> birthday;

    using JSONVar = typename rfl::json::Reader::InputVarType;
    static rfl::Result<Person> from_json_obj(const JSONVar& _obj);
};
```

And in your source file, you implement `from_json_obj` as follows:

```cpp
rfl::Result<Person> Person::from_json_obj(const JSONVar& _obj) {
    const auto from_nt = [](auto&& _nt) {
        return rfl::from_named_tuple<Person>(std::move(_nt));
    };
    return rfl::json::read<rfl::named_tuple_t<Person>>(_obj)
        .transform(from_nt);
}
```

This will force the compiler to only compile the JSON parsing when the
source file is compiled.

## Raw JSON Passthrough (`rfl::json::Raw`)

Use `rfl::json::Raw` when a struct contains a JSON subtree that you want to
pass through without converting into intermediate C++ types:

```cpp
struct Envelope {
    int id;
    rfl::json::Raw payload;
};

const auto env = rfl::json::read<Envelope>(
    R"({"id":1,"payload":{"nested":[1,2,3]}})").value();
const auto out = rfl::json::write(env);
```

Construct `rfl::json::Raw` from text using the validating factory
`rfl::json::Raw::from_string(...)` (which returns `rfl::Result<rfl::json::Raw>`
after checking strict RFC 8259 JSON). When you already hold validated JSON
(such as output from `rfl::json::write`), `rfl::json::Raw::from_trusted_string(...)`
constructs a `Raw` without re-parsing; compact writing emits the stored JSON
text verbatim via the zero-DOM `DirectJsonWriter` fast path (and applies native
`rfl::json::WriteFlag` formatting when flags such as `rfl::json::pretty` are
requested).

On read, `rfl::json::Raw` captures compact canonical RFC 8259 subtrees directly
on the zero-DOM `DirectJsonReader` fast path and canonicalizes non-canonical
whitespace, string escapes, and floats zero-DOM while preserving arbitrary
RFC 8259 integers up to 300 digits verbatim and strictly rejecting non-standard
values such as `NaN` or `Infinity` even when `rfl::json::allow_inf_and_nan` is
enabled. `rfl::json::Raw` is supported with `rfl::json` (and `rfl::Generic`
conversions / JSON Schema) only.

## Direct codec field limits

For plain aggregate structs, the zero-DOM JSON serializer (`rfl::json::write`)
and deserializer (`rfl::json::read`) have separate flattened field-count
thresholds, with transparent fallback to the generic DOM `NamedTuple` codec
beyond each threshold:

- **Direct JSON writer (`rfl::json::write`):** supports up to **256** flattened
  fields (matching C++20 structured-binding arity, without requiring
  default-constructibility, move-constructibility, or non-const members),
  preserving full `rfl::Rename`, `rfl::WireMetadata`, `rfl::Flatten`, processor,
  and RFC 8259 escaping semantics. Structs with more than 256 flattened fields
  fall back cleanly to the DOM serializer.
- **Direct JSON reader (`rfl::json::read`):** remains capped at **128**
  flattened fields (bounded by 128-bit seen-field masks and compact key-hash
  tables); structs with more than 128 flattened fields fall back cleanly to the
  DOM parser.

