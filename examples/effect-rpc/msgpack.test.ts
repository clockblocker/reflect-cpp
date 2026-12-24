import assert from "node:assert/strict";
import { test } from "node:test";
import { Schema } from "effect";
import { ReadFrameSuccess } from "./api.ts";
import { msgpack } from "./msgpack.ts";

test("the MessagePack codec keeps raw bytes, including across pipe reads", () => {
  const codec = msgpack.codecFor(ReadFrameSuccess);
  const terrain = Uint8Array.of(0, 10, 128, 255);
  const encoded = Schema.encodeSync(codec)({ terrain });
  assert.deepEqual(encoded, { terrain });
  const encoder = msgpack.makeUnsafe();
  const first = encoder.encode(encoded);
  const second = encoder.encode({ _tag: "Pong" });
  assert(first instanceof Uint8Array && second instanceof Uint8Array);
  const pair = Buffer.concat([first, second]);
  for (let i = 1; i < pair.length; i++) {
    const parser = msgpack.makeUnsafe();
    const prefix = Buffer.from(pair.subarray(0, i));
    const messages = parser.decode(prefix);
    prefix.fill(0);
    const all = [...messages, ...parser.decode(pair.subarray(i))];
    assert.equal(all.length, 2);
    const frame = Schema.decodeUnknownSync(codec)(all[0]);
    assert.deepEqual([...frame.terrain], [...terrain]);
    assert.deepEqual(all[1], { _tag: "Pong" });
  }
});
