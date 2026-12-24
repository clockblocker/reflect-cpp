---
breadcrumbs: true
---

# rfl::rpc — Transport-Agnostic JSON-RPC 2.0 & Effect RPC

`<rfl/rpc.hpp>` provides a header-only, transport-agnostic RPC router and wire
protocol adapters for **JSON-RPC 2.0** (`<rfl/rpc/jsonrpc.hpp>`) and **Effect v4
`effect/rpc`** (`<rfl/rpc/effect.hpp>`).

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
#include <rfl/rpc/effect.hpp>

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

### Handling frames across wire protocols

The same `Router` serves all three JSON wire dialects:

```cpp
// Standard JSON-RPC 2.0
auto r1 = rfl::rpc::jsonrpc::handle_frame(frame, router);

// Effect v4 JSON-RPC 2.0 (RpcSerialization.layerJsonRpc / layerNdJsonRpc)
auto r2 = rfl::rpc::effect::jsonrpc::handle_frame(frame, router);

// Effect v4 native JSON (RpcSerialization.layerJson / layerNdjson)
auto r3 = rfl::rpc::effect::json::handle_frame(frame, router);
```

For streaming RPCs (`add_stream` + `ChunkSink`), use the emit-callback overload
to write each `Chunk` frame immediately as it is emitted:

```cpp
rfl::rpc::effect::json::handle_frame(frame, router, [&](const std::string& out) {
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
  `jsonrpc::Error`, `Defect`, `Interrupted`, or any domain error struct `E`
  (auto-wrapped via `Router::fail`).
- **`router.on_exception<Ex>(fn)`**: Composable typed exception mappers tried
  in registration order. Return a domain error `E`, `std::optional<E>`,
  `jsonrpc::Error`, `std::optional<jsonrpc::Error>`, `Response`,
  `std::optional<Response>`, `Defect`, or `Interrupted`. Returning
  `std::nullopt` falls through to the next mapper or default `Die`.
- **`router.add<Procedure>(check, act)`**: Two-stage handler for cross-field or
  filesystem preconditions: decodes `Request`, runs `check` returning
  `rfl::Result<Checked>` (routing failures through `on_decode_error`), then
  invokes `act(const Checked&)`.
- **`router.on_interrupt` / `on_ack` / `on_eof`**: Hooks for Effect RPC control
  frames (`Ping` is answered automatically with `Pong`).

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
  `Response`, `jsonrpc::Error`, `Defect`, `Interrupted`, or `rfl::Nothing`.
- `handle_frame_async` is available in `rfl::rpc::jsonrpc`,
  `rfl::rpc::effect::jsonrpc`, and `rfl::rpc::effect::json`. It supports single
  sync/async requests, notifications, and **mixed sync + async batch arrays**,
  preserving exact input batch order even when handlers complete out of order.
- Synchronous `handle_frame` remains completely lock-free with zero heap
  overhead on the sync path; invoking a deferred async handler through sync
  `handle_frame` returns a `-32603` defect unless the handler completes before
  returning.

## Outgoing frames & bidirectional JSON-RPC 2.0 peers

`rfl::rpc::jsonrpc` provides zero-DOM helpers for clients and bidirectional
peers that both send requests and receive responses on the same connection
(stdio plugins, LSP/MCP peers, WebSocket/TCP full-duplex links):

- **Encoding:** `encode_request(id, method[, payload])`,
  `encode_notification(method[, payload])`, typed contract overloads
  `encode_request<Proc, WirePs...>(id[, payload])` &
  `encode_notification<Proc, WirePs...>([payload])` (automatically omitting
  `"params"` when `Payload` is `rfl::Nothing`), plus `encode_response` and
  `encode_batch`.
- **Single-pass decoding:**
  - `classify_frame(frame) -> PeerMessageKind` (`Request`, `Notification`,
    `Response`, `Batch`, `Invalid`).
  - `decode_message(frame) -> rfl::Result<PeerMessage>` (`std::variant<
    ParsedRequest, ParsedNotification, ParsedResponse>`).
  - `decode_response(frame) -> rfl::Result<ParsedResponse>` and
    `decode_responses(frame) -> rfl::Result<std::vector<ParsedResponse>>`
    (handles both single responses and response batch arrays).
  - `ParsedResponse` preserves `"result": null` faithfully via `has_result`,
    and offers `is_ok()`, `is_error()`, `result_as<T, WirePs...>()`,
    `error_data_as<E, WirePs...>()`, and
    `decode_outcome<Proc, WirePs...>()` (decoding `Success`, tagged domain
    `Errors...`, or lossless `RpcError` directly into `Proc::OutcomeType`).
- **Transport-agnostic `Client` & `Peer<WirePs...>`:**
  - `Client` manages monotonic `RequestId` allocation, thread-safe pending
    request correlation (`prepare_request`, `prepare_call<Proc>`,
    `send_request`, `call<Proc>`, `notify`), single & batch response matching
    (`handle_response`, `handle_response_frame`), per-request cancellation /
    timeouts (`cancel`, `fail_pending`), and disconnect cleanup
    (`fail_all_pending`). Internal mutexes are always released before invoking
    user callbacks.
  - `Peer<WirePs...>` pairs a `Client` with an optional `Router<WirePs...>` (or
    raw `on_request` / `on_notification` callbacks) to demux incoming
    requests, notifications, responses, response batches, and mixed
    request+response batches over `handle_frame` / `on_frame` and
    `handle_frame_async` / `on_frame_async`:

```cpp
rfl::rpc::jsonrpc::Peer<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields> peer(
    router, [&](std::string frame) { transport.send(std::move(frame)); });

// Outgoing typed call using the exact same Procedure contract as the server:
peer.call<AddProc>(AddRequest{.left_val = 2, .right_val = 3},
                   [](rfl::Result<AddProc::OutcomeType> outcome) {
                     // Handles AddSuccess, OverflowError, or untagged RpcError
                   });

// Incoming wire frame (request, notification, response, or mixed batch):
peer.on_frame(incoming_line);

// On EOF / disconnect:
peer.fail_all_pending({rfl::rpc::jsonrpc::kInternalError, "Disconnected"});
```

### Strict JSON-RPC 2.0 §4.2 `params` handling (`params: null` migration)

Per [JSON-RPC 2.0 §4.2](https://www.jsonrpc.org/specification#parameter_structures),
`"params"` may be omitted, and when present **must** be a structured JSON value
(Object or Array). Accordingly, `rfl::rpc::jsonrpc` strictly rejects primitive
values including `"params": null` with `-32600 Invalid Request`.

- New clients and `rfl::rpc::jsonrpc::encode_request` / `encode_notification`
  omit `"params"` for parameterless (`rfl::Nothing`) procedures automatically.
- When migrating an existing server that must keep accepting legacy clients
  sending `"params": null` for parameterless methods, keep strict core framing
  intact and strip `"params": null` at your transport boundary **only** for an
  explicit allowlist of parameterless methods before calling `handle_frame` /
  `handle_frame_async`.

### Custom `rfl::json::Raw` wrappers & `rfl::DefaultVal` in schemas

When wrapping `rfl::json::Raw` inside a custom struct (for example, an optional
object-only `arguments` wrapper with a custom `from_json_obj` or `Parser`
specialization that defaults to `{}`), expose `ReflectionType` and
`reflection()`:

```cpp
struct RawArgsObject {
  using ReflectionType = rfl::json::Raw;
  const ReflectionType& reflection() const { return raw; }
  rfl::json::Raw raw = rfl::json::Raw::from_trusted_string("{}");
  static rfl::Result<RawArgsObject> from_json_obj(
      const rfl::json::Reader::InputVarType& var) noexcept;
};
```

Without `ReflectionType` + `reflection()`, `rfl::DefaultVal<RawArgsObject>`
falls back to normal struct reflection and emits `"default": {"raw": {}}` in
generated JSON Schemas instead of `"default": {}`.

### Interop with untagged JSON-RPC & MCP `result.isError` servers

- **Untagged JSON-RPC 2.0 errors:** Servers that emit `{ code, message, data }`
  without a `_tag` discriminator should be mapped at the client adapter
  boundary (falling back to a raw protocol defect for unrecognized codes so
  unknown errors and `data` are never lost or guessed).
- **MCP `tools/call` `result.isError`:** MCP returns tool execution errors
  inside a successful JSON-RPC `result` with `isError: true`. Typed field paths
  can only be recovered automatically when the server emits machine-readable
  `issues` (e.g. via `rfl::rpc::InvalidParams` or `structuredContent.issues`);
  when a server embeds paths only in prose text, clients can validate inputs
  locally before dispatch but must treat the server reply as opaque error text.

## Router introspection & startup verification

Verify at startup that every procedure in a contract `rfl::rpc::Group<...>` has
a registered handler:

```cpp
using UsersGroup = rfl::rpc::Group<AddProc>;
using StreamsGroup = rfl::rpc::Group<CountStream>;

// Nested groups flatten automatically in Group<...> and MergeGroups<...>:
using Api = rfl::rpc::Group<UsersGroup, StreamsGroup>;

auto names = router.methods();                 // sorted registered method names
bool ok = router.has_method("Add");            // O(1) lookup
bool complete = router.has_all<Api>();         // true iff all procedures exist
auto missing = router.missing_methods<Api>();  // static-lifetime string_views

// Compile-time traits and procedure iteration:
static_assert(rfl::rpc::ProcedureTraits<AddProc>::name() == "Add");
static_assert(!rfl::rpc::ProcedureTraits<AddProc>::is_stream);
rfl::rpc::for_each_procedure<Api>([](auto proc_tag) {
  using Traits = typename decltype(proc_tag)::Traits;
  const rfl::rpc::ProcedureInfo info = proc_tag;  // non-templated runtime view
  // Traits::Payload, Traits::Success, Traits::Chunk, Traits::Errors
});
```

## Structured validation & compile-time field paths (`<rfl/rpc/Validation.hpp>`)

Declare `rfl::rpc::InvalidParams` in a procedure's error list to turn JSON
decode, `rfl::Validator`, `rfl::NoExtraFields`, and two-stage `check` failures
into typed field-pointed issues (`[{ "message": "...", "path": ["files", 2,
"inputFile"] }]`, matching Standard Schema v1's `{ message, path }` shape)
automatically—carrying JSON-RPC code `-32602` with `_tag: "InvalidParams"` in
`error.data` (or Effect `Cause::Fail`):

```cpp
using Copy = rfl::rpc::Procedure<"Copy", CopyRequest, CopySuccess,
                                 rfl::rpc::InvalidParams, PermissionDenied>;

using WireRouter =
    rfl::rpc::Router<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>;
WireRouter router;
router.add<Copy>([](const CopyRequest& req) -> Copy::OutcomeType {
  auto issues = WireRouter::field_issues<CopyRequest>();
  for (std::size_t i = 0; i < req.files.size(); ++i) {
    if (req.files[i].input_file == "forbidden.txt") {
      issues.at<"files">(i).add<"input_file">("File is forbidden.");
    }
  }
  if (!issues.empty()) return std::move(issues).to_invalid_params();
  return CopySuccess{.count = static_cast<int>(req.files.size())};
});
```

- `rfl::rpc::wire_name<Struct, "field", WirePs...>()` and
  `rfl::rpc::FieldIssues<Struct, WirePs...>` resolve C++ member names through
  `WirePs...` at compile time (failing to compile on typos) and support
  arbitrarily nested `.at<"sub">()` and `.at<"array">(index)` paths.
- Use `.to_invalid_params()` from a `Procedure::OutcomeType` handler or
  `.to_error()` from a two-stage `check` callback returning `rfl::Result<T>`.
- Calling `router.on_decode_error(...)` always overrides the automatic
  `InvalidParams` mapping.

## Generating an Effect v4 client contract

Include `<rfl/rpc/effect_typescript.hpp>` in a code generation tool or a
server's export command. Give the generator the same wire processors as
the router. By default the generated module imports only `effect` and
`effect/rpc`.

```cpp
#include <rfl/Bytestring.hpp>
#include <rfl/rpc/effect_typescript.hpp>
#include <iostream>

struct Request { int id; };
struct Frame { rfl::Bytestring terrain; };
struct MissingFrame { int id; };

using ReadFrame = rfl::rpc::Procedure<"ReadFrame", Request, Frame, MissingFrame>;
using GetStatus = rfl::rpc::Procedure<"GetStatus", rfl::Nothing, bool>;
using API = rfl::rpc::Group<ReadFrame, GetStatus>;

int main() {
  const auto result = rfl::rpc::effect::generate_typescript<API>("api.ts");
  if (!result) {
    std::cerr << result.error().what() << '\n';
    return 1;
  }
}
```

The file exports schemas such as `ReadFramePayload`, `ReadFrameSuccess`
and `ReadFrameError`, the individual `ReadFrameRpc` and `GetStatusRpc`
declarations, and their `Api` group. Use it with Effect's own client.

```ts
import { Effect } from "effect";
import { RpcClient } from "effect/rpc";
import { Api } from "./api.ts";

export const read = Effect.scoped(Effect.gen(function* () {
  const client = yield* RpcClient.make(Api);
  if (!(yield* client.GetStatus())) return;
  const frame = yield* client.ReadFrame({ id: 7 });
  return frame.terrain; // Uint8Array
}));
```

Provide a protocol layer when running the effect. The runnable
`examples/effect-rpc` client connects directly to a subprocess. For NDJSON,
use Effect's usual JSON codec.

### Native MessagePack

Install `msgpackr` in the TypeScript application and enable the serializer
when exporting the contract. The same option works with `to_typescript`.
The generator itself requires no JavaScript runtime.

```cpp
const auto result = rfl::rpc::effect::generate_typescript<API>(
    "api.ts", {.msgpack = true});
```

```ts
import { Api, makeMsgPackSerialization } from "./api.ts";

const serialization = makeMsgPackSerialization({
  maxBufferSize: 72 * 1024 * 1024,
});
```

Pass `serialization` to the protocol layer (see `pipeProtocol` in the
example). The factory uses standard MessagePack maps and `Schema.toCodecIso`
so bytes stay binary inside requests, chunks and exits. A JSON codec expects
Base64 strings and can report `Expected Exit` when it sees binary data.

For full-range `std::int64_t` and `std::uint64_t` fields, generate with
`{.msgpack = true, .bigint = true}` and pass JavaScript `bigint` values
such as `9007199254740993n`. The serializer preserves 64-bit MessagePack
tags. The generated field codec also converts safe integers from compact
tags to `bigint`, including inside RPC exits. Ordinary numeric fields stay
numbers. For an envelope ID carried in a 64-bit tag, the parser returns a
safe number when possible and a decimal string otherwise. With a custom
parser, preserve 64-bit tags as `bigint` before schema decoding.

For JSON and NDJSON, use the same processor for the C++ router and
the exporter. The processor enables [bigint fields](../effect/#lossless-64-bit-integers)
in generated Effect code and preserves the exact range in JSON Schema.

```cpp
using Wire = rfl::Int64AsString;
rfl::rpc::Router<Wire> router;
const auto manifest = rfl::rpc::to_manifest<Api, Wire>();
const auto generated = rfl::rpc::effect::generate_typescript<Api, Wire>("api.ts");
```

Use the same processor with `jsonrpc::encode_request<Wire>` when sending
typed C++ requests. JSON-RPC envelope IDs and error codes keep their protocol
types. The default JSON router continues to use numeric tokens.

For plain TypeScript or Zod, save the manifest and run
`node tools/jsonrpc/generate.mjs typescript manifest.json api.ts` or
`node tools/jsonrpc/generate.mjs zod manifest.json api.ts` from the source
tree. See `tools/jsonrpc/README.md` for the supported schema subset and an
example transport.

Each connection has its own decoder. It accepts fragmented frames and
multiple frames per read. `maxBufferSize` is a positive safe integer in bytes
and defaults to 16 MiB per incoming frame, including the RPC envelope.
Oversized frames raise `RpcSerialization.MaxBufferSizeExceeded`. This setting
does not change the C++ receiver's `StreamOptions::max_buffer_size`.

If you already have a parser, `msgPackSerialization(makeUnsafe)` remains
available with either generation setting. It supplies the same binary codec
and calls your parser factory for each connection.

### Contract mapping

- `to_typescript<API, WirePs...>()` returns the source as an
  `rfl::Result<std::string>` for builds that manage their own files.
- Methods retain their wire names. In exported identifiers, characters such
  as a dot are escaped as a dollar sign and two hex digits per byte.
  Streaming procedures export a `Chunk` schema and set `stream: true`.
  Declared domain errors become a union discriminated by `_tag`.
- By default the generated schemas check wire structure and the C++ router
  handles validators, allowing it to return typed `InvalidParams` errors.
  Use `rfl::rpc::effect::to_typescript<API>({.validators = true})` to also
  emit [field checks](../effect/#field-validators) on the client. A failed
  client check can prevent the request from reaching the router.
- JavaScript integer fields use safe numbers by default. Enable `.bigint`
  for full-range 64-bit fields. This is independent of `.validators`.
- Use `rfl::Bytestring` for binary data. An ordinary vector of integers is
  an array. Recursive schemas, typed extra fields, non-object errors and
  duplicate method names fail generation before the output file is opened.

## Exporting schemas and RPC manifests

Group your procedure contracts into `rfl::rpc::Group<...>` and export either:

- **`rfl::rpc::to_manifest<Api, WirePs...>(flag)`** — a versioned JSON RPC
  manifest (`{ "manifestVersion": 1, "jsonSchemaDialect":
  "https://json-schema.org/draft/2020-12/schema", "procedures": [{ "name",
  "kind", "payload", "success" | "chunk", "errors": [{ "tag", "schema" }] }],
  "$defs": { ... } }`) where success, chunk, and error schemas are untagged
  Draft 2020-12 JSON Schemas in `$defs` and every error's wire `_tag` is
  declared explicitly (no `__tagged` reverse-engineering in downstream
  generators).
- **`rfl::rpc::to_schema<Api, WirePs...>(flag)`** — a standard Draft 2020-12
  tuple JSON Schema of the group.

```cpp
using Api = rfl::rpc::Group<AddProc, CountStream>;

// Structured RPC manifest for other code generators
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
  `skip_json_value_fast` bounds and RFC-8259/UTF-8 validates `"params"` /
  `"payload"` and slices it as a zero-copy `std::string_view`, which `Router`
  then passes directly into `rfl::json::read<Request, WirePs...>`
  (`DirectJsonReader`). The `"params"` / `"payload"` bytes are therefore
  touched twice in L1 cache (once to validate/slice the full frame before
  dispatching any batch entry and once to deserialize into C++ fields) in
  exchange for zero DOM allocations, atomic whole-batch syntax checking, and
  keeping `Router.hpp` completely decoupled from JSON DOM parsing.
- **Cold native `JsonDom` fallback**: Any syntax error, invalid UTF-8, escaped
  or non-ASCII envelope key/control string, duplicate envelope key, extreme
  numeric literal, or non-canonical numeric ID falls back cleanly to a cold
  native `parse_json_dom` path so RFC `-32700 Parse error` and `-32600 Invalid
  Request` diagnostics remain exact.
- **Single-pass JSON-RPC 2.0 writes**: `encode_response`, `encode_request`, and
  `encode_notification` write compact envelopes directly into a stack-backed
  `DirectJsonBuf` in a single pass with no intermediate DOM (streaming typed
  request/notification payloads directly into the same buffer).

## Replaceable Serialization & Native MessagePack (`<rfl/rpc/msgpack.hpp>`, `<rfl/rpc/effect_msgpack.hpp>`)

`rfl::rpc::BasicRouter<Format, WirePs...>` decouples procedure contracts,
middleware, validation, and dispatch from the wire encoding (`rfl::rpc::Router<WirePs...>`
is an alias for `BasicRouter<rfl::rpc::JsonFormat, WirePs...>`).

To serve the exact same `Procedure` / `StreamProcedure` / `Outcome` handlers
over binary MessagePack without any JSON text round-trip or external
`msgpack-c` dependency (`REFLECTCPP_MSGPACK=OFF`), opt in with
`<rfl/rpc/msgpack.hpp>` and `<rfl/rpc/effect_msgpack.hpp>`:

```cpp
#include <rfl/rpc.hpp>
#include <rfl/rpc/msgpack.hpp>
#include <rfl/rpc/effect_msgpack.hpp>

template <class RouterT>
RouterT make_router() {
  RouterT router;
  router.template add<AddProc>([](const AddRequest& req) -> AddProc::OutcomeType {
    return AddSuccess{.sum = req.left + req.right};
  });
  return router;
}

using BinaryRouter =
    rfl::rpc::MsgPackRouter<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>;
const auto router = make_router<BinaryRouter>();

rfl::rpc::effect::msgpack::StreamDecoder decoder;
auto frames = decoder.feed_and_dispatch(
    incoming_bytes, router, [](const std::vector<std::byte>& reply_frame) {
      socket.write(reply_frame);
    });
```

- **Incremental streaming framing (`StreamDecoder`):** handles arbitrarily
  split chunks (including 1-byte reads across multi-byte UTF-8 and record
  headers) and coalesced multi-frame buffers, bounding per-frame and retained
  pending bytes via `StreamOptions::max_buffer_size` and nesting depth via
  `StreamOptions::max_depth`.
- **Stream backpressure & `Ack` pacing:** `StreamDecoder` handles framing and
  dispatch only—it does not delay or pace outgoing stream chunks (so HTTP and
  non-ACKing peers are never stalled). Full-duplex socket transports serving
  backpressured Effect `RpcClient` streams should wire `router.on_ack(...)` and
  `router.on_interrupt(...)` to pace chunk and terminal `Exit` emission per
  `RequestId`.
- **Standard maps & `msgpackr` record-mode compatibility:**
  `StreamOptions::record_mode` defaults to `RecordMode::Auto`, replying with
  standard RFC MessagePack maps to standard-map peers (`useRecords: false`) and
  with self-contained `msgpackr` record extensions (`0xd4 0x72 0x40`, encoding
  integers `64..127` as `0xcc <u8>`) to record-enabled peers (`useRecords:
  true`, the default of Effect's `RpcSerialization.layerMsgPack`). Use
  `RecordMode::StandardMaps` or `RecordMode::Records` to pin either mode.
- **Lossless dynamic binary payloads:** use `rfl::msgpack::Raw` for dynamic
  MessagePack subtrees alongside `rfl::msgpack::native::read` / `write`.

