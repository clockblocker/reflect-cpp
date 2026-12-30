# `rfl::Object` 

`rfl::Object<...>` behaves similarly to `std::map<std::string, ...>` and `std::unordered_map<std::string, ...>`.

It will be represented in JSON or other formats as an object:

```cpp
auto bart = rfl::Object<std::string>();
bart["first_name"] = "Bart";
bart["last_name"] = "Simpson";
bart["town"] = "Springfield";
```

This is results in the following JSON string:

```cpp
{"first_name":"Bart","last_name":"Simpson","town":"Springfield"}
```

It supports almost all of the normal features you would expect from such a container. For instance, 
you can iterate through it just like any other map:

```cpp
for (const auto& [k, v]: bart) {
    std::cout << k << ": " << v << std::endl;
}
```

However, unlike these containers, the order of fields is preserved. It is also possible to have duplicate keys:


```cpp
auto bart = rfl::Object<std::string>();
bart["first_name"] = "Bart";
bart["last_name"] = "Simpson";
bart["town"] = "Springfield";

// Note that you need the .insert(...) method,
// because operator[] would overwrite the
// existing field.
bart.insert("first_name", "Lisa");
```

This results in the following JSON string:

```cpp
{"first_name":"Bart","last_name":"Simpson","town":"Springfield","first_name":"Lisa"}
```

There are three different ways of inserting fields:

- `operator[...]` creates a new field, if a field of this name doesn't already exist, and then assigns it.
- `.insert(...)` inserts a new field at the end, potentially creating duplicate field names. Much like `std::map`, it supports several types of inputs:
    - `.insert(std::pair(key, value))`
    - `.insert(key, value)`
    - `.insert(begin, end)`, where `begin` and `end` are iterators of a container of key-value-pairs
- `.emplace(...)` is an alias for `.insert` that exists primarily for reasons of compatability with standard containers.

There are four ways of looking up fields by key:

- `operator[...]` returns the first matching entry in insertion order, or inserts a default-constructed entry at the end if the key does not exist.
- `.at(...)` returns the first matching entry in insertion order, or throws `std::runtime_error` if the key does not exist.
- `.get(...)` returns an `rfl::Result` copying the first matching entry in insertion order, or an `rfl::Error` if the key does not exist.
- `.try_get(...)` borrows a pointer to the first matching entry in insertion order, or returns `nullptr` if the key does not exist (`.contains(...)` checks presence and `.erase(...)` removes all matching entries).

Key searches scan linearly from the beginning without updating an internal
lookup cursor, so repeated lookups always resolve to the same first matching
entry (even when duplicate keys are present). Concurrent `const` lookups on an
unchanged object perform no writes to `Object`, making them safe for concurrent
use provided key conversions and mapped-value operations (such as copying `T`
in `get()`) are themselves thread-safe. Note that `operator[]` inserts missing
keys and `erase()` modifies the object.

Because key lookup is O(N) (making N sequential key lookups O(N^2)), prefer
range-for iteration (`for (const auto& [k, v] : obj)`) when visiting all
entries in insertion order (O(N) total). When performing many lookups against a
large unchanged object, build a temporary caller-side index with `try_emplace`
(so the first duplicate wins, matching `at()`), e.g.
`std::unordered_map<std::string_view, const T*>`, keeping the `Object` alive
and unmodified for the index's lifetime.

Two objects can be compared for equality using `operator==`. Because `rfl::Object`
preserves insertion order and may contain duplicate keys, the comparison is
*positional*: two objects are equal if and only if they contain the same
key-value pairs in the same order.

```cpp
auto a = rfl::Object<std::string>();
a["first_name"] = "Bart";
a["last_name"] = "Simpson";

auto b = rfl::Object<std::string>();
b["last_name"] = "Simpson";
b["first_name"] = "Bart";

// false: a and b contain the same pairs, but in a different order.
const bool equal = (a == b);
```
