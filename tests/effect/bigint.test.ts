import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import test from "node:test";
import { Effect, Schema } from "effect";
import { RpcClient } from "effect/rpc";
import { Api, EchoPayload, makeMsgPackSerialization } from "./api.ts";
import { Numbers } from "./numbers.ts";
import { pipeProtocol } from "./pipes.ts";

const boundary = 2n ** 53n;
const min = -(2n ** 63n);
const max = 2n ** 63n - 1n;
const umax = 2n ** 64n - 1n;
const sample: typeof Numbers.Type = {
  delta: min, total: umax, high: boundary + 1n, low: -boundary - 1n,
  count: 4294967295, ratio: 1.25, bytes: Uint8Array.of(0, 255),
};

test("exact domain bounds and declared validators apply in both generators", () => {
  for (const schema of [Numbers, EchoPayload]) {
    const accepts = Schema.is(schema);
    assert(accepts(sample));
    assert(accepts({ ...sample, delta: max, total: 0n, high: umax, low: min }));
    for (const invalid of [
      { delta: min - 1n }, { delta: max + 1n }, { total: -1n }, { total: umax + 1n },
      { high: boundary }, { low: -boundary }, { count: 1n }, { delta: 1 },
    ]) assert(!accepts({ ...sample, ...invalid }));
    const json = Schema.toCodecJson(schema);
    const encoded = Schema.encodeSync(json)(sample);
    assert(encoded && typeof encoded === "object" && "delta" in encoded && "total" in encoded);
    assert.equal(encoded.delta, min.toString());
    assert.equal(encoded.total, umax.toString());
    const decode = Schema.decodeUnknownSync(json);
    assert.deepEqual(decode(encoded), sample);
    const padded = decode({ ...encoded, delta: "-0001", total: "-0" });
    assert.equal(padded.delta, -1n);
    assert.equal(padded.total, 0n);
    for (const total of [1, Number(umax), "-1", String(umax + 1n), "+1", "0x10", "1.5"])
      assert.throws(() => decode({ ...encoded, total }));
  }
});

test("the ISO codec widens compact integer tags and rejects unsafe numbers", () => {
  const codec = Schema.toCodecIso(EchoPayload);
  const decode = Schema.decodeUnknownSync(codec);
  assert.deepEqual(decode({ ...sample, delta: -1, total: 7 }), { ...sample, delta: -1n, total: 7n });
  for (const delta of [Number(boundary), -Number(boundary), 1.5, "1", max + 1n])
    assert.throws(() => decode({ ...sample, delta }));
  assert.throws(() => Schema.encodeSync(codec)({ ...sample, total: umax + 1n }));
});

test("MessagePack preserves payload precision and keeps RPC IDs as numbers or strings", () => {
  const parser = makeMsgPackSerialization().makeUnsafe();
  const envelope = { _tag: "Request", id: "42", payload: { count: 10, delta: min, total: umax } };
  const frame = parser.encode(envelope);
  assert(frame instanceof Uint8Array);
  assert.deepEqual(parser.decode(frame.subarray(0, -1)), []);
  assert.deepEqual(parser.decode(frame.subarray(-1)), [envelope]);
  for (const [requestId, expected] of [[2n ** 40n, 2 ** 40], [umax, umax.toString()]] as const) {
    const message = { _tag: "Exit", requestId, exit: { _tag: "Success", value: { requestId } } };
    const bytes = parser.encode(message);
    assert(bytes instanceof Uint8Array);
    assert.deepEqual(parser.decode(bytes), [{ ...message, requestId: expected }]);
  }
});

test("native MessagePack echo preserves wide values in requests and exits", async () => {
  const child = spawn("./bigint", [], { stdio: ["pipe", "pipe", "inherit"] });
  try {
    await Effect.runPromise(Effect.scoped(Effect.gen(function* () {
      const client = yield* RpcClient.make(Api);
      for (const delta of [min, -boundary - 1n, -boundary, -boundary + 1n, -32769n, -33n,
        -1n, 0n, 1n, 128n, 256n, 65536n, boundary - 1n, boundary, boundary + 1n, max]) {
        const input = { ...sample, delta, total: delta < 0n ? umax : delta };
        const output: typeof Numbers.Type = yield* client.Echo(input);
        assert(output.bytes instanceof Uint8Array);
        assert.deepEqual({ ...output, bytes: Uint8Array.from(output.bytes) }, input);
      }
    })).pipe(
      Effect.provide(pipeProtocol(child, makeMsgPackSerialization())),
      Effect.timeout("10 seconds"),
    ));
  } finally {
    child.kill();
  }
});
