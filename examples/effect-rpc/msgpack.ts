import { RpcSerialization } from "effect/rpc";
import { Packr, Unpackr } from "msgpackr";
import { msgPackSerialization } from "./api.ts";

export const msgpack = msgPackSerialization(() => {
  const writer = new Packr({ useRecords: false, encodeUndefinedAsNil: true });
  const reader = new Unpackr({ useRecords: false, copyBuffers: true, int64AsType: "number" });
  const maxBufferSize = 16 * 1024 * 1024;
  let tail: Uint8Array | undefined;
  return {
    encode: (message) => writer.pack(message),
    decode(input) {
      if (typeof input === "string") throw new TypeError("Expected binary input");
      if (input.length === 0) return [];
      const bytes = tail ? Buffer.concat([tail, input]) : input;
      tail = undefined;
      const messages: unknown[] = [];
      try {
        reader.unpackMultiple(bytes, (message, start, end) => {
          if (start === undefined || end === undefined || end - start > maxBufferSize) {
            throw new RpcSerialization.MaxBufferSizeExceeded({ maxBufferSize });
          }
          messages.push(message);
        });
      } catch (error) {
        // A pipe read can contain complete frames followed by part of another.
        // Copy only the unfinished suffix. Never replay a completed message.
        const partial = error as { incomplete?: boolean; lastPosition?: number };
        if (!partial.incomplete || partial.lastPosition === undefined) throw error;
        if (bytes.length - partial.lastPosition > maxBufferSize) {
          throw new RpcSerialization.MaxBufferSizeExceeded({ maxBufferSize });
        }
        tail = new Uint8Array(bytes.subarray(partial.lastPosition));
      }
      return messages;
    },
  };
});
