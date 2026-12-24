# `rfl::Result`

In this documentation, we have, on several occasions, read a JSON string like this:

```cpp
const auto homer = rfl::json::read<Person>(json_string).value();
```

However, so far we have not elaborated on why `.value()` is necessary. Why can't we just do this?

```cpp
const auto homer = rfl::json::read<Person>(json_string);
```

The reason is that parsing a JSON string is something that might fail. We do not know much about
the string that put into there. It might not be a valid JSON. And even if it is a valid JSON, then it
might not conform to the assumptions that we have made about it and laid out in the type system
in the form of various structs and containers.

`rfl::json::read` handles this by returning an `rfl::Result` type. `rfl::Result` is a way of error
handling without exceptions. This is needed for two reasons:

1) Exceptions are controversial, because they add another, hidden control
path to your program that it hard to follow or predict. For this reasons, and others, the Google
C++ style guide [disallows exceptions altogether](https://google.github.io/styleguide/cppguide.html#Exceptions).
Modern programming languages like Go and Rust don't even support them in the first place. The C++
standards committee has recognized this and introduced [std::expected](https://en.cppreference.com/w/cpp/utility/expected)
in C++-23. However, reflect-cpp is a library for C++-20 and until that changes, we need to implement our own result type.

2) Applications can return a typed failure as data and require callers to handle it explicitly.

If you do not care about these objections to exceptions, you can just call `rfl::json::read<...>(json_string).value()`,
which throws an exception, if the result type contains an error and be done with it.

**Note**: If you want to use `std::expected` instead of our own Result type, you can pass `-DREFLECTCPP_USE_STD_EXPECTED` during compilation.
This requires C++-23 support and may not be supported on all C++ compilers.

## What is `rfl::Result`?

`rfl::Result<T, E>` holds a success of type `T` or a failure of type `E`.
The error type defaults to `rfl::Error`. Ordinary `rfl::json::read<T>(...)`
still reads a plain `T` and returns `rfl::Result<T>` to report parsing errors.
For the built-in C++20 implementation, assignment requires an error type
with a nonthrowing move constructor.

## Serializing a result as data

When the value being serialized **is itself a result**, the `tag` field
selects the branch. A successful object may have an `error` field of its own.

```cpp
struct Reply { std::string error; };
using Outcome = rfl::Result<Reply>;

const Outcome ok = Reply{"denied"};
const Outcome failed = rfl::error("denied");
rfl::json::write(ok);      // {"tag":"Success","success":{"error":"denied"}}
rfl::json::write(failed);  // {"tag":"Failure","failure":"denied"}
```

The default error travels as its message. Use `rfl::Unexpected<E>` for a
domain error whose fields should survive a round trip.

```cpp
struct Rejection { int code; };
using Decision = rfl::Result<int, Rejection>;
const Decision denied = rfl::Unexpected<Rejection>(Rejection{403});
const auto json = rfl::json::write(denied);
// {"tag":"Failure","failure":{"code":403}}

const auto parsed = rfl::json::read<Decision>(json);
if (parsed && !parsed->has_value()) {
  const int code = parsed->error().code;  // 403
}
```

Here the outer result reports whether the envelope was valid. A valid
`Failure` is a successful parse. A missing or unknown tag fails the outer
read. The generated JSON Schema describes both alternatives with `oneOf`.

### Migration

Earlier versions wrote a bare success or an object with an `error` field.
Both examples above involving `Reply` used to produce `{"error":"denied"}`.
Rebuild C++ consumers and update readers and writers together.
Use the original producer or an independent outcome record to migrate stored data. Ambiguous bytes alone cannot identify
the original branch. Existing arrays of plain values should be read as
`std::vector<T>`. A `std::vector<rfl::Result<T>>` now expects tagged entries.

## Monadic operations

From the point of view of category theory, `rfl::Result` is both a functor and a monad (actually, all monads are functors).

This is reflected in its member functions `.transform(...)` and `.and_then(...)`.

`.transform(...)` requires a function `F` of the type `T -> U`. If the `rfl::Result<T>` contains a type `T`,
then `r.transform(f)` *will* return an `rfl::Result<U>` containing a type `U`, otherwise it will return an `rfl::Result<U>`
containing an error.

`.and_then(...)` requires a function `F` of the type `T -> rfl::Result<U>`. If the `rfl::Result<T>` contains a type `T`,
then `r.and_then(f)` *might* return an `rfl::Result<U>` containing a type `U`, depending on whether `f` failed.
If `r` already contained an error, then `r.and_then(f)` will surely return an `rfl::Result<U>` containing an error.

Throughout reflect-cpp's code, these functions are widely used by the parser. For instance, consider how we are reading
`std::unique_ptr<T>` (note that this is somewhat simplified):

```cpp
const auto to_ptr = [](auto&& _t) {
    return std::make_unique<T>(std::move(_t));
};

return Parser<T>::read(_r, _var).transform(to_ptr);
```

This code works as follows: First, we read in a type `T`, which is something that might fail. However, we know 100% that
once we have `T` we can surely wrap it inside a pointer, so we can call `.transform(...)`.

On the other hand, consider the implementation of `rfl::json::load`, which loads a JSON from a file:

```cpp
template <class T>
Result<T> load(const std::string& _fname) {
    return rfl::io::load_string(_fname).and_then(read<T>);
}
```

This code works as follows: First, we read in the text file using `rfl::io::load_string`. This an operation that might fail (maybe
the file doesn't exist, maybe it isn't readable, ...). Then we have to to parse its contents using `rfl::json::read<T>`. Again,
this is an operation that might fail (might not be a proper JSON, might not conform to our requirements, ...). Therefore, we
have to call `.and_then(...)`.

## Retrieving values or errors

If you want the underlying value of type T, you can use `.value(...)`. Note that this throws an exception, if `rfl::Result<T>` contains
an error.

If you are 100% sure that the result does not contain error, you can also call the operator `*`. This will lead to undefined behavior,
if you are wrong.

If you want the underlying value of type T or some kind of default value, you can call `.value_or(your_default_value)`.

Call `.error()` on a failed result to access its error of type `E`.

If you want to check whether the result contains an error, you can just use the bool operator:

```cpp
if (my_result) {
  // my_result cannot contain an error,
  // so it is okay to call operator *.
  auto v = *my_result;
} else {
  // my_result must contain an error.
  auto err = my_result.error();
}
```

## Locating errors

`.what()` returns a message meant to be read by humans. When an error summarizes several failures, for example because more than one field is invalid, the message lists all of them:

```
Found 2 errors:
1) Failed to parse field 'inputFile': Size validation failed: Value expected to be greater than or equal to 5, but got 4.
2) Field named 'outputFile' not found.
```

If your program needs to know where each failure occurred, for instance to show each message next to the right input in a form, use `.details()` instead. It returns a `std::vector<rfl::ErrorDetail>` with one entry per failure:

```cpp
struct ErrorDetail {
  using PathSegment = std::variant<std::string, size_t>;

  // Field names and array indices, starting from the root.
  std::vector<PathSegment> path;

  // The message, without the "Failed to parse field '...': " prefixes.
  std::string message;
};
```

Field names are spelled as they appear in the input, that is, after processors such as `rfl::SnakeCaseToCamelCase` or `rfl::SnakeCaseToKebabCase` (which `rfl::cli::read` uses) have been applied. This means the paths line up with the JSON schema generated by `rfl::json::to_schema`.

```cpp
struct FileSpec {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<5>>> input_file;
  std::string output_file;
};

struct Request {
  std::vector<FileSpec> files;
};

const auto result = rfl::json::read<Request, rfl::SnakeCaseToCamelCase>(
    R"({"files":[{"inputFile":"a.txt","outputFile":"a.out"},{"inputFile":"b"}]})");

for (const auto& detail : result.error().details()) {
  // First iteration:  path = {"files", 1, "inputFile"},
  //                   message = "Size validation failed: ..."
  // Second iteration: path = {"files", 1, "outputFile"},
  //                   message = "Field named 'outputFile' not found."
}
```

An error that does not belong to any particular field, such as a syntax error in the document, is reported as a single detail with an empty path. Untagged variants are also reported as a single detail at the location of the variant, because reflect-cpp cannot know which alternative the input was meant to be. For `rfl::TaggedUnion`, the tag determines the alternative, so the paths extend into the fields of that alternative.

## `rfl::error`

`rfl::error("error message")` is a simple utility function for `rfl::Unexpected<Error>(Error("error message"))`.

## `.or_else(...)`, `.transform_error(...)`

`r.or_else(f)` expects a function `f` for type `Error -> rfl::Result<T>`. It returns `r` if `r` did not contain an error and the results of `f` otherwise.

`r.transform_error(f)` maps a failure of type `E` to a new error type and preserves a successful value.

This is often used to produce better error messages:

```cpp
const auto embellish_error = [&](const Error& _e) -> rfl::Result<T> {
    return rfl::error("Failed to parse field '" + key + "': " + _e.what());
};
return Parser<T>::read(_r, &_var).transform_error(embellish_error);
```

## See also

- [`std::expected`](../expected) - The C++-23 standard result type, which is supported as a serializable data type.
