import assert from "node:assert/strict";
import { test } from "node:test";
import { Schema } from "effect";
import { RpcSerialization } from "effect/rpc";
import { ReadFrameSuccess, makeMsgPackSerialization } from "./api.ts";

const msgpack = makeMsgPackSerialization();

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

test("limits apply per frame, even across a split and coalesced read", () => {
  for (const maxBufferSize of [0, -1, 0.5, Infinity, NaN, 2 ** 53]) {
    assert.throws(() => makeMsgPackSerialization({ maxBufferSize }), RangeError);
  }
  const bytes = msgpack.makeUnsafe().encode({ _tag: "Pong" });
  assert(bytes instanceof Uint8Array);
  const parser = makeMsgPackSerialization({ maxBufferSize: bytes.length }).makeUnsafe();
  assert.deepEqual(parser.decode(bytes.subarray(0, 1)), []);
  assert.deepEqual(parser.decode(new Uint8Array()), []);
  assert.deepEqual(parser.decode(Buffer.concat([bytes.subarray(1), bytes, bytes])),
    Array(3).fill({ _tag: "Pong" }));
  const small = makeMsgPackSerialization({ maxBufferSize: bytes.length - 1 }).makeUnsafe();
  assert.throws(() => small.decode(bytes), RpcSerialization.MaxBufferSizeExceeded);
  assert.deepEqual(small.decode(Uint8Array.of(0xc6, 0)), []);
  assert.throws(() => small.decode(Uint8Array.of(0, 1, 0)), RpcSerialization.MaxBufferSizeExceeded);
  assert.deepEqual(small.decode(Uint8Array.of(1)), [1]);
  assert.throws(() => small.decode("text"), TypeError);
  assert.throws(() => small.decode(Uint8Array.of(0xc1)), TypeError);
});

test("connections keep independent partial frames and own their decoded bytes", () => {
  const a = msgpack.makeUnsafe();
  const b = msgpack.makeUnsafe();
  const data = Uint8Array.of(0xc4, 3, 0, 128, 255);
  assert.deepEqual(a.decode(data.subarray(0, 2)), []);
  assert.deepEqual(b.decode(Uint8Array.of(1, 2)), [1, 2]);
  const frames = a.decode(data.subarray(2));
  data.fill(42);
  a.decode(Uint8Array.of(0xc4, 2));
  a.decode(Uint8Array.of(1, 2));
  assert.deepEqual(frames, [Uint8Array.of(0, 128, 255)]);
});

test("large fragmented terrain frames can opt into a larger limit", () => {
  const terrain = new Uint8Array(16 * 1024 * 1024);
  terrain[terrain.length - 1] = 255;
  const bytes = msgpack.makeUnsafe().encode({ terrain });
  assert(bytes instanceof Uint8Array);
  assert.throws(() => msgpack.makeUnsafe().decode(bytes), RpcSerialization.MaxBufferSizeExceeded);
  const parser = makeMsgPackSerialization({ maxBufferSize: 72 * 1024 * 1024 }).makeUnsafe();
  const frames: unknown[] = [];
  for (let i = 0; i < bytes.length; i += 8192) {
    frames.push(...parser.decode(bytes.subarray(i, i + 8192)));
  }
  assert.equal(frames.length, 1);
  assert.deepEqual(Schema.decodeUnknownSync(ReadFrameSuccess)(frames[0]).terrain, terrain);
});

test("nested arrays, numeric widths, strings and binary lengths survive bytewise reads", () => {
  const parser = msgpack.makeUnsafe();
  const value = { items: [null, true, false, 1.5, -12, -200, -65537, 256, 2 ** 32, -(2 ** 32),
    "λ".repeat(150), "z".repeat(65536), new Uint8Array(256), Array(17).fill({ key: 42 })] };
  const bytes = parser.encode(value);
  assert(bytes instanceof Uint8Array);
  const frames: unknown[] = [];
  for (const byte of bytes) frames.push(...parser.decode(Uint8Array.of(byte)));
  assert.deepEqual(frames, [value]);
});
