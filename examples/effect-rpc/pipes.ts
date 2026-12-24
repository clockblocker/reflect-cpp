import type { ChildProcessByStdio } from "node:child_process";
import { Readable, Writable } from "node:stream";
import { Effect, Layer } from "effect";
import { RpcClient, RpcSerialization } from "effect/rpc";
import { Socket } from "effect/socket";

// The caller owns the child. Keep stderr separate from the protocol.
export function pipeProtocol(
  child: ChildProcessByStdio<Writable, Readable, null>,
  serialization: RpcSerialization.RpcSerialization["Service"],
) {
  const socket = Socket.fromTransformStream(Effect.succeed({
    readable: Readable.toWeb(child.stdout),
    writable: Writable.toWeb(child.stdin),
  }));
  return RpcClient.layerProtocolSocket().pipe(
    Layer.provide(Layer.effect(Socket.Socket)(socket)),
    Layer.provide(Layer.succeed(RpcSerialization.RpcSerialization)(serialization)),
  );
}
