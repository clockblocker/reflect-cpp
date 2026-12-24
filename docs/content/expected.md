# `std::expected`

C++-23 introduced `std::expected` as the standard way of expressing the result of an operation that might fail. Unlike `std::optional`, it holds both the value on success (of type `T`) and the error on failure (of type `E`). reflect-cpp supports `std::expected` out of the box: you can use it as a top-level type, as a field of a struct, or inside containers.

## Availability

`std::expected` is a C++-23 feature. reflect-cpp detects it via the feature-test macro `__cpp_lib_expected`. Note that some standard libraries only expose `<expected>` when compiled in C++-23 mode — for instance, GCC's libstdc++ requires `-std=c++23`. If your standard library does not provide `std::expected`, reflect-cpp will not recognize the type, and attempting to serialize one will result in a compile-time error.

## How `std::expected` is serialized

The wire format matches [`rfl::Result<T, E>`](../result). The `tag` field
selects either `Success` with a `success` value or `Failure` with a `failure`
value. This works even when the value and error have the same shape.

```cpp
#include <expected>
#include <rfl/json.hpp>

const std::expected<int, std::string> ok = 42;
const std::string ok_json = rfl::json::write(ok);
// -> {"tag":"Success","success":42}

const std::expected<int, std::string> err = std::unexpected("Something went wrong.");
const std::string err_json = rfl::json::write(err);
// -> {"tag":"Failure","failure":"Something went wrong."}
```

Reading works in the reverse direction:

```cpp
const auto ok2 = rfl::json::read<std::expected<int, std::string>>(ok_json).value();
const auto err2 = rfl::json::read<std::expected<int, std::string>>(err_json).value();

// ok2.value() == 42
// err2.error() == "Something went wrong."
```

## Inside structs and containers

`std::expected` can be used as a field type and inside containers, just like any other supported type:

```cpp
struct Person {
  std::string name;
  std::expected<int, std::string> age;
};

const Person homer = {.name = "Homer", .age = 42};
const Person maggie = {.name = "Maggie", .age = std::unexpected("too young")};

const std::string homer_json = rfl::json::write(homer);
// -> {"name":"Homer","age":{"tag":"Success","success":42}}

const std::string maggie_json = rfl::json::write(maggie);
// -> {"name":"Maggie","age":{"tag":"Failure","failure":"too young"}}
```

Vectors of `std::expected` work as well:

```cpp
struct Person {
  std::string first_name;
  std::vector<std::expected<int, std::string>> ages;
};

const auto homer =
    Person{.first_name = "Homer",
           .ages = {42, std::unexpected("unknown age")}};

const std::string json = rfl::json::write(homer);
// -> {"first_name":"Homer","ages":[{"tag":"Success","success":42},{"tag":"Failure","failure":"unknown age"}]}
```

## JSON schema

The generated schema uses `oneOf` with a distinct tag for each alternative.
See [migration from the untagged representation](../result/#migration) before
upgrading a protocol that exchanges `std::expected` values.

## Limitations

- `std::expected<void, E>` is not supported.
- Formats that do not support variants (CSV and Parquet) do not support `std::expected` either, since it is serialized as a variant under the hood.

## Relation to `rfl::Result`

With `REFLECTCPP_USE_STD_EXPECTED` enabled, `rfl::Result<T, E>` aliases
`std::expected<T, E>`. The error type defaults to `rfl::Error`. Both
implementations use the same tagged representation.
