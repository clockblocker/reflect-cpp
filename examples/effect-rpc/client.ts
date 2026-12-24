import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { Effect, Stream } from "effect";
import { RpcClient, RpcSerialization } from "effect/rpc";
import { Api, makeMsgPackSerialization } from "./api.ts";
import { pipeProtocol } from "./pipes.ts";

const binary = process.argv[3] === "--msgpack";
const serialization = binary
  ? makeMsgPackSerialization({ maxBufferSize: 72 * 1024 * 1024 })
  : RpcSerialization.ndjson;
const program = Effect.scoped(Effect.gen(function* () {
  const client = yield* RpcClient.make(Api);
  assert.equal(yield* client.GetStatus(), true);
  const mask = Uint8Array.of(0, 10, 128, 255);
  const frame = yield* client.ReadFrame({ frameId: 7, mask });
  assert(frame.terrain instanceof Uint8Array);
  assert.deepEqual([...frame.terrain], [...mask]);
  const missing = yield* client.ReadFrame({ frameId: -1, mask }).pipe(
    Effect.catchTag("MissingFrame", e => Effect.succeed(e.frameId)),
  );
  assert.equal(missing, -1);
  const frames = yield* Stream.runCollect(client.Watch());
  assert.equal(frames.length, 1);
  assert.equal(frames[0]?.label, "last");
  assert.equal(frames[0]?.terrain[0], 255);
}));

const child = spawn(process.argv[2]!, [], { stdio: ["pipe", "pipe", "inherit"] });
try {
  await Effect.runPromise(program.pipe(
    Effect.provide(pipeProtocol(child, serialization)),
    Effect.timeout("10 seconds"),
  ));
  console.log(serialization.contentType, "passed");
} finally {
  child.kill();
}
