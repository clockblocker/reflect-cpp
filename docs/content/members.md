# `rfl::members`

`<rfl/members.hpp>` is a lightweight, opt-in header for direct C++ aggregate
reflection without materializing `rfl::NamedTuple`, `std::tuple`, or format
codec headers. It is especially useful when traversing, diffing, or zipping
wide structs (up to 256 members in C++20) where `rfl::to_view` would otherwise
instantiate a large `rfl::NamedTuple`.

## API

```cpp
#include <rfl/members.hpp>

struct Config {
  int port = 8080;
  bool tls = true;
  std::string host = "localhost";
};

static_assert(rfl::member_count_v<Config> == 3);
static_assert(rfl::member_names<Config>()[0] == "port");

void diff_configs(const Config& prev, const Config& cur,
                  std::vector<std::string_view>& changed) {
  constexpr auto names = rfl::member_names<Config>();
  rfl::apply_to_members(prev, [&](const auto&... ps) {
    rfl::apply_to_members(cur, [&](const auto&... cs) {
      std::size_t idx = 0;
      (([&] {
         if (ps != cs) changed.push_back(names[idx]);
         ++idx;
       }()),
       ...);
    });
  });
}
```

- **`rfl::member_count_v<T>`:** compile-time count of direct C++ data members
  on aggregate `T` (after `std::remove_cvref_t<T>`).
- **`rfl::member_names<T>()`:** returns a
  `constexpr std::array<std::string_view, rfl::member_count_v<T>>` containing
  the direct C++ member identifiers in declaration order.
- **`rfl::apply_to_members(obj, fn)`:** invokes `fn(member_ref...)` with direct
  references to every data member of `obj`, preserving constness (`const T&`
  forwards `const Member&...`, mutable `T&` forwards `Member&...`) and
  composing cleanly for nested 2..4-struct zips.

## Direct C++ members vs. wire field names

`<rfl/members.hpp>` deliberately reflects **direct C++ aggregate structure**,
not serialized wire schemas:

- **`rfl::Rename<...>` and naming processors:** `rfl::member_names<T>()`
  always returns the declared C++ member identifier (ignoring `rfl::Rename`,
  wire metadata, and case-transform processors), keeping a strict 1:1 arity
  match with `rfl::member_count_v<T>` and `rfl::apply_to_members`. Use
  `rfl::field_names_t<T>` or `rfl::fields<T>()` when wire-processed names are
  needed.
- **`rfl::Flatten<...>`:** `rfl::member_names<T>()` rejects structs with direct
  `rfl::Flatten<...>` members at compile time so `member_names<T>().size() ==
  member_count_v<T>` never disagrees with `rfl::apply_to_members` arity.
  Non-flattened structs that contain a nested member whose type uses
  `rfl::Flatten` remain supported at the outer aggregate level.
- **Constraints:** non-aggregates, unions, `rfl::NamedTuple`, and structs with
  more than 256 direct members (in C++20) are cleanly constrained out.
