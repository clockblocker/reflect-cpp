# Composable DTO Utilities (`Pick`, `Omit`, `Extend`, `Partial`, `Required`, `Readonly`)

`reflect-cpp` provides six Zod/TypeScript-style type utilities for deriving wire DTOs directly from existing C++ aggregates or `rfl::NamedTuple`s without modifying or duplicating your domain structs:

- **`rfl::Pick<T, "a", "b">`** — select a subset of fields (in caller-specified order).
- **`rfl::Omit<T, "secret">`** — remove one or more fields (preserving source order).
- **`rfl::Extend<T, rfl::Field<"online", bool>, ...>`** — append additional `rfl::Field`s, `rfl::NamedTuple`s, or reflected structs.
- **`rfl::Partial<T>`** — make every field omittable on the wire without widening non-nullable fields to accept `null`.
- **`rfl::Required<T>`** — restore wire presence on every field independently of nullability.
- **`rfl::Readonly<T>`** — wrap a DTO with strictly `const` field access and `const`-pointer views.

All six compose freely with each other, with `rfl::NamedTuple`, with validators (`rfl::Validator`), with serialization/deserialization across formats (JSON, YAML, etc.), with `rfl::Metadata<T>`, and with JSON Schema generation.

## Quick Example

```cpp
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <optional>
#include <string>

struct Volume {
  int percent;
  bool muted;
  std::optional<std::string> label;
  int hidden;
};

using PublicVolume = rfl::Omit<Volume, "hidden">;
using Selected     = rfl::Pick<Volume, "percent", "muted", "label">;
static_assert(std::is_same_v<PublicVolume, Selected>);

using VolumeStatus = rfl::Extend<PublicVolume, rfl::Field<"online", bool>>;
using VolumePatch  = rfl::Partial<PublicVolume>;
using StrictVolume = rfl::Required<VolumePatch>;
using FrozenStatus = rfl::Readonly<VolumeStatus>;
```

## Compile-Time Validation

`Pick`, `Omit`, and `Extend` validate field names at compile time with clear `static_assert` diagnostics:

- **Unknown field names:** `rfl::Pick<Volume, "typo">` and `rfl::Omit<Volume, "typo">` fail at compile time.
- **Duplicate names:** `rfl::Pick<Volume, "muted", "muted">` and `rfl::Omit<Volume, "hidden", "hidden">` fail at compile time.
- **Collisions in `Extend`:** `rfl::Extend<Volume, rfl::Field<"percent", double>>` fails at compile time. To replace a field's type intentionally, omit it first:

```cpp
using FloatPercent =
    rfl::Extend<rfl::Omit<PublicVolume, "percent">, rfl::Field<"percent", double>>;
```

## Presence vs. Nullability (`Partial`, `Required`, `Omittable`, `Present`)

A naive `std::optional<bool>` partial of a non-nullable `bool` confuses *omitted* with *explicitly `null`*: it accepts `{"muted": null}`, drops it on round-trip (`{}`), and generates `muted?: boolean | null`.

`rfl::Partial<T>` and `rfl::Required<T>` separate **wire presence** from **value nullability** using two orthogonal field wrappers:

| Source field | `rfl::Partial<T>` field | `{}` (omitted) | `{"k": null}` | `{"k": val}` | JSON Schema (`properties[k]` / `required`) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `bool` | `rfl::Omittable<bool>` | Absent (`{}`) | **Rejected** | Present (`val`) | `{"type":"boolean"}`, not in `required` |
| `std::optional<bool>` | `rfl::Omittable<std::optional<bool>>` | Absent (`{}`) | Present `std::nullopt` (round-trips as `{"k":null}`) | Present (`val`) | `{"anyOf":[{"type":"boolean"},{"type":"null"}]}`, not in `required` |
| `rfl::DefaultVal<int>` | `rfl::Omittable<int>` | Absent (`{}`) | **Rejected** | Present (`val`) | `{"type":"integer"}`, not in `required` |

For `rfl::Omittable<std::optional<T>>`, `rfl::omitted` (or `{}`) unambiguously constructs the **absent** state, while `std::nullopt` constructs the **present-null** state (`{"k":null}`):

```cpp
rfl::Omittable<std::optional<std::string>> a = rfl::omitted; // {}
rfl::Omittable<std::optional<std::string>> b = std::nullopt; // {"label":null}
rfl::Omittable<std::optional<std::string>> c = "living-room"; // {"label":"living-room"}
```

Conversely, **`rfl::Required<T>`** restores key presence independently of nullability:

- Non-nullable omittable fields (`rfl::Omittable<bool>`, `rfl::DefaultVal<int>`) unwrap cleanly back to `bool` / `int`. For non-nullable structs, `rfl::Required<rfl::Partial<T>>` is identical to `rfl::named_tuple_t<T>`.
- Nullable fields (`std::optional<T>`, `std::unique_ptr<T>`, `std::shared_ptr<T>`) wrap in **`rfl::Present<...>`**: a missing key is rejected at runtime and listed in JSON Schema `required`, while an explicit `null` is still accepted and emitted (`{"label":null}`).

Algebraic properties:

- `rfl::Partial<rfl::Partial<T>>` == `rfl::Partial<T>`
- `rfl::Required<rfl::Required<T>>` == `rfl::Required<T>`
- `rfl::Required<rfl::Partial<T>>` == `rfl::Required<T>`
- `rfl::Partial<rfl::Required<T>>` == `rfl::Partial<T>`

## Zero-Copy Views and Runtime Helpers

To project or serialize without copying fields (even when unpicked fields are move-only like `std::unique_ptr` or non-serializable handles like `void*`):

```cpp
const Volume vol{.percent = 80, .muted = false, .label = "desk", .hidden = 42};

// Owned projections (copy from lvalue, move from rvalue; untouched fields are skipped)
auto pub    = rfl::omit<"hidden">(vol);
auto sel    = rfl::pick<"percent", "muted">(vol);
auto status = rfl::extend(pub, rfl::make_field<"online">(true));

// Zero-copy pointer views (serialize directly without copying strings or vectors)
auto pub_view = rfl::omit_view<"hidden">(vol);      // const pointers (vol is const)
auto sel_view = rfl::pick_view<"percent">(vol);
auto ro_view  = rfl::to_readonly_view(vol);         // always const pointers
std::string json = rfl::json::write(pub_view);
```

Rvalue overloads of `pick_view`, `omit_view`, and `to_readonly_view` are deleted to prevent dangling views.

## `rfl::Readonly<T>` Semantics

`rfl::Readonly<T>` wraps the normalized `rfl::NamedTuple` for `T` with strictly `const` field access:

- **Const-only accessors:** `.get<...>()`, `rfl::get<...>(ro)`, `.values()`, `.named_tuple()`, and `.apply(...)` expose only `const` references even on a non-const `rfl::Readonly<T>` variable.
- **Const-pointer views:** `ro.to_view()`, `rfl::to_view(ro)`, `rfl::pick_view<...>(ro)`, and `rfl::omit_view<...>(ro)` always return `const T*` pointers.
- **Functional updates:** `ro.replace(...)` and `ro.add(...)` return a new `rfl::Readonly<...>` without mutating `ro`.
- **Deep vs. shallow constness:** Follows standard C++ `const` semantics—value fields (scalars, `std::string`, `std::vector`, nested value structs, `std::optional`, `rfl::Omittable`) propagate `const` deeply, while pointer/indirection handles (`std::shared_ptr<T>`, `std::unique_ptr<T>`, `rfl::Box<T>`, `rfl::Ref<T>`, `T*`) make the handle itself non-rebindable while pointee mutability follows `T`.
- **Wire & JSON Schema parity:** Serializes and generates the exact same JSON Schema as `rfl::named_tuple_t<T>` (it does **not** emit OpenAPI `"readOnly": true`, keeping it safe for both RPC requests and responses).
- **Idempotence & composability:** `rfl::Readonly<rfl::Readonly<T>>` collapses to `rfl::Readonly<T>`, and `Readonly<T>` composes with `Pick`, `Omit`, `Extend`, `Partial`, `Required`, `rfl::to_named_tuple`, and `rfl::as<T>`.

## Interaction with `rfl::Metadata<T>`

- **Wire renames (`FieldMeta::rename`):** `Pick`, `Omit`, `Extend`, `Partial`, `Required`, `Readonly`, and the view helpers resolve field names through `rfl::named_tuple_t<T>`, so out-of-band `rfl::Metadata<T>` wire renames are automatically reflected in the projected field names.
- **Out-of-band schema docs on projected DTOs:** You can specialize `rfl::Metadata<MyDto>` directly on a projected `rfl::NamedTuple` or `rfl::Readonly<...>` alias to attach struct/field descriptions and deprecations to its generated schema. Note that because two `using` aliases resolving to the same `rfl::NamedTuple<...>` name the same C++ type, they share any `rfl::Metadata<...>` specialization on that tuple type.
- **Constrained wrapper comparisons:** `operator==` and `operator<=>` on `rfl::Omittable<T>`, `rfl::Present<T>`, and `rfl::Readonly<T>` are explicitly constrained on underlying field/element comparability so non-comparable types (such as `rfl::Variant`, custom types without `==`/`<=>`, or maps of non-comparable DTOs) instantiate and serialize cleanly without triggering eager comparison errors, while `std::equality_comparable` and `std::three_way_comparable` evaluate cleanly to `false`.
