---
breadcrumbs: true
---

# rfl::rpc — Transport-Agnostic JSON-RPC 2.0

`<rfl/rpc.hpp>` provides a header-only, transport-agnostic RPC router and
**JSON-RPC 2.0** wire adapter (`<rfl/rpc/jsonrpc.hpp>`).

It contains no sockets, HTTP server, or event loop: you pass an incoming JSON
frame (`std::string_view`) in and receive outgoing JSON frame(s) out, over
stdio/pipes, Unix/TCP sockets, WebSockets, or FFI buffers. Incoming envelopes
are scanned on a zero-DOM hot path and handed directly to `DirectJsonReader`,
while JSON-RPC 2.0 responses are written in a single pass via `DirectJsonBuf`.

## Defining procedures and registering handlers

Register handlers on an `rfl::rpc::Router<WireProcessors...>` using either a
declarative `rfl::rpc::Procedure` contract, a plain `{ payload, output }`
struct, a compile-time method name, or a member function pointer:

```cpp
#include <rfl.hpp>
#include <rfl/rpc.hpp>
#include <rfl/rpc/jsonrpc.hpp>

struct AddRequest {
  int left_val;
  int right_val;
};

struct AddSuccess {
  using Tag = rfl::Literal<"Success">;
  int sum_val;
};

struct OverflowError {
  std::string message;
};

using AddProc = rfl::rpc::Procedure<"Add", AddRequest, AddSuccess, OverflowError>;

rfl::rpc::Router<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields> router;

router.add<AddProc>(
    [](const AddRequest& req) -> rfl::rpc::Outcome<AddSuccess, OverflowError> {
      if (req.left_val > 1000) return OverflowError{.message = "too big"};
      return AddSuccess{.sum_val = req.left_val + req.right_val};
    });
```

### Handling frames

Pass any incoming JSON-RPC 2.0 frame (`std::string_view`) to `handle_frame`:

```cpp
// Returns std::optional<std::string> (std::nullopt for notifications)
auto reply = rfl::rpc::jsonrpc::handle_frame(frame, router);

// Or emit directly to a transport callback:
rfl::rpc::jsonrpc::handle_frame(frame, router, [&](const std::string& out) {
  write_line(fd, out);
});
```

Omitted `"params"` succeeds automatically for `rfl::Nothing`, `std::optional`,
empty structs, and structs whose fields are all optional/defaulted (while
required-field structs still report `-32602`). Under `rfl::rpc::jsonrpc`,
JSON-RPC 2.0 §4.2 is enforced: present `"params"` must be a JSON object or
array (primitives/null are rejected with `-32600 Invalid Request`).

## Per-call `user_data`, `before_dispatch` middleware, and error mapping

Pass a per-connection or per-request `void* user_data` pointer into any
`handle_frame` / `handle_frame_async` / `Router::dispatch` call and read it back
via `ctx.user_data_as<Session>()`. Composable `before_dispatch` hooks run
**after** method lookup (`-32601`) and **before** parameter decoding (`-32602`),
so authentication/authorization failures short-circuit before exposing parameter
validation errors:

```cpp
rfl::rpc::Router<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields> router;
router
    .before_dispatch([](const rfl::rpc::Context& ctx)
                         -> std::optional<rfl::rpc::Response> {
      auto* session = ctx.user_data_as<Session>();
      if (!session || !session->authenticated) {
        return rfl::rpc::jsonrpc::error(401, "Unauthorized");
      }
      return std::nullopt;
    })
    .on_decode_error([](const rfl::rpc::Context& ctx, rfl::Error&& err) {
      return rfl::rpc::jsonrpc::Error::make(
          -32602, "Invalid params for " + std::string(ctx.method), err.what());
    })
    .on_exception<IoFailure>([](const IoFailure& ex) {
      return ex.failed;  // auto-wrapped via Router::fail
    })
    .add<CustomCat>(custom_cat::check, custom_cat::copy)
    .add<CustomWc>(custom_wc::check, custom_wc::count);

auto reply = rfl::rpc::jsonrpc::handle_frame(frame, router, &session);
```

- **`rfl::rpc::jsonrpc::error(code, message[, data])` & `jsonrpc::Error`**:
  First-class standard untagged JSON-RPC 2.0 errors. Omits `"data"` when absent,
  emits untagged raw JSON strings/numbers/objects when provided, preserves
  explicit `code == 0`, and can be returned directly from handlers, `Outcome`,
  `before_dispatch`, `on_decode_error`, `on_exception<Ex>`, and async
  `respond(...)`.
- **`rfl::rpc::ErrorTraits<E>`**: By default, `rfl::rpc` extracts `.message`
  (including wrapped `rfl::Description` / `rfl::Validator`) and integral `.code`
  fields automatically. Specialize `rfl::rpc::ErrorTraits<E>` when an error
  computes its summary message differently.
- **`router.on_decode_error(fn)`**: Accepts `(rfl::Error&&)` or
  `(const Context&, rfl::Error&&)` and translates deserialization / validation
  failures (with full `error.details()` paths) into `Response`,
  `jsonrpc::Error`, `Defect`, or any domain error struct `E`
  (auto-wrapped via `Router::fail`).
- **`router.on_exception<Ex>(fn)`**: Composable typed exception mappers tried
  in registration order. Return a domain error `E`, `std::optional<E>`,
  `jsonrpc::Error`, `std::optional<jsonrpc::Error>`, `Response`,
  `std::optional<Response>`, or `Defect`. Returning `std::nullopt` falls
  through to the next mapper or default `Die`.
- **`router.add<Procedure>(check, act)`**: Two-stage handler for cross-field or
  filesystem preconditions: decodes `Request`, runs `check` returning
  `rfl::Result<Checked>` (routing failures through `on_decode_error`), then
  invokes `act(const Checked&)`.

## Asynchronous / deferred dispatch

Use `router.add_async` with `handle_frame_async` when handlers complete on an
event loop, Boost.Asio strand, or worker pool:

```cpp
router.add_async<AddProc>(
    [&pool](const rfl::rpc::Context& ctx, const AddRequest& req, auto respond) {
      pool.post([req, respond]() {
        if (req.left_val > 1000) {
          respond(OverflowError{.message = "too big"});
          return;
        }
        respond(AddSuccess{.sum_val = req.left_val + req.right_val});
      });
    });

rfl::rpc::jsonrpc::handle_frame_async(
    frame, router,
    [&](std::string out) { transport.send(std::move(out)); },
    [&]() { /* optional on_done callback */ },
    &session);
```

- The `respond` handle is thread-safe, copyable, and delivers at most once. It
  accepts `Success`, procedure-declared `Errors...`, `Outcome`, `Result`,
  `Response`, `jsonrpc::Error`, `Defect`, or `rfl::Nothing`.
- `rfl::rpc::jsonrpc::handle_frame_async` supports single sync/async requests,
  notifications, and **mixed sync + async batch arrays**, preserving exact
  input batch order even when handlers complete out of order.
- Synchronous `handle_frame` remains completely lock-free with zero heap
  overhead on the sync path; invoking a deferred async handler through sync
  `handle_frame` returns a `-32603` defect unless the handler completes before
  returning.

## Outgoing frames & bidirectional JSON-RPC 2.0 peers

`rfl::rpc::jsonrpc` provides helpers for clients and bidirectional peers that
both send requests and receive responses on the same connection:

- **`encode_request(id, method[, payload])`** &
  **`encode_notification(method[, payload])`** (omits `"params"` when omitted or
  when `Payload` is `rfl::Nothing`).
- **`encode_response(id, response)`** & **`encode_batch(frames)`**.
- **`classify_frame(frame) -> PeerMessageKind`** (`Request`, `Notification`,
  `Response`, `Batch`, `Invalid`).
- **`decode_response(frame) -> rfl::Result<ParsedResponse>`** — preserves
  `"result": null` faithfully via `ParsedResponse::has_result` and provides
  `resp->result_as<T, WirePs...>()`.

## Router introspection & startup verification

Verify at startup that every procedure in a contract `rfl::rpc::Group<...>` has
a registered handler:

```cpp
using Api = rfl::rpc::Group<AddProc, PingProc>;

auto names = router.methods();                 // sorted registered method names
bool ok = router.has_method("Add");            // O(1) lookup
bool complete = router.has_all<Api>();         // true iff all procedures exist
auto missing = router.missing_methods<Api>();  // static-lifetime string_views
```

## Exporting schemas & RPC manifests for client codegen

Group your procedure contracts into `rfl::rpc::Group<...>` and export either:

- **`rfl::rpc::to_manifest<Api, WirePs...>(flag)`** — a structured JSON RPC
  manifest (`{ "$schema", "procedures": [{ "name", "kind", "payload",
  "success", "errors": [{ "tag", "schema" }] }], "$defs": { ... } }`)
  where success and error schemas are untagged in `$defs` and every error's
  wire `_tag` is declared explicitly (no `__tagged` reverse-engineering in
  downstream generators).
- **`rfl::rpc::to_schema<Api, WirePs...>(flag)`** — a standard Draft 2020-12
  tuple JSON Schema of the group.

```cpp
using Api = rfl::rpc::Group<AddProc, PingProc>;

// Structured RPC manifest (recommended for TS / client codegen):
const std::string manifest = rfl::rpc::to_manifest<
    Api, rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>(rfl::json::pretty);

// Or plain tuple JSON Schema:
const std::string schema = rfl::rpc::to_schema<
    Api, rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>(rfl::json::pretty);
```

## Performance & Zero-DOM Tradeoffs

- **Zero-DOM incoming envelope scan**: `handle_frame`, `handle_frame_async`,
  `classify_frame`, and `decode_response` scan top-level envelopes in a single
  pass using `DirectJsonPrimitives` (`skip_ws_fast`, `find_json_str_special`,
  `skip_json_value_fast`), eliminating DOM allocation and heap churn for short
  request IDs (which stay in `std::string` SSO).
- **L1-warming `params` pre-scan tradeoff**: During the envelope scan,
  `skip_json_value_fast` bounds and RFC-8259/UTF-8 validates `"params"` and
  slices it as a zero-copy `std::string_view`, which `Router` then passes
  directly into `rfl::json::read<Request, WirePs...>` (`DirectJsonReader`).
  The `"params"` bytes are therefore touched twice in L1 cache (once to
  validate/slice the full frame before dispatching any batch entry and once to
  deserialize into C++ fields) in exchange for zero DOM allocations, atomic
  whole-batch syntax checking, and keeping `Router.hpp` completely decoupled
  from JSON DOM parsing.
- **Cold native `JsonDom` fallback**: Any syntax error, invalid UTF-8, escaped
  or non-ASCII envelope key/control string, duplicate envelope key, extreme
  numeric literal, or non-canonical numeric ID falls back cleanly to a cold
  native `parse_json_dom` path so RFC `-32700 Parse error` and `-32600 Invalid
  Request` diagnostics remain exact.
- **Single-pass JSON-RPC 2.0 writes**: `encode_response`, `encode_request`, and
  `encode_notification` write compact envelopes directly into a stack-backed
  `DirectJsonBuf` in a single pass with no intermediate DOM (streaming typed
  request/notification payloads directly into the same buffer).
