#ifndef RFL_RPC_INTERNAL_EFFECTMSGPACKTYPESCRIPT_HPP_
#define RFL_RPC_INTERNAL_EFFECTMSGPACKTYPESCRIPT_HPP_

#include <string>

namespace rfl::rpc::effect::internal {

// Effect derives the ISO codec inside the Exit envelope. Put the conversion
// on the field declaration so narrow integer tags keep their normal meaning
// everywhere else, including control messages and request IDs.
inline constexpr char bigint_typescript[] =
    R"ts(import { SchemaTransformation } from "effect";

const $int64 = Schema.declare<bigint, bigint | number>(
  (value): value is bigint => typeof value === "bigint",
  {
    toCodecIso: () => Schema.link<bigint>()(
      Schema.Union([Schema.BigInt, Schema.Int]),
      SchemaTransformation.transform<bigint, bigint | number>({
        decode: (value) => globalThis.BigInt(value),
        encode: (value) => value,
      }),
    ),
    toCodecJson: () => Schema.link<bigint>()(
      Schema.String.check(Schema.isStringBigInt()),
      SchemaTransformation.bigintFromString,
    ),
  },
);
)ts";

// Only emitted for TypeScriptOptions::msgpack. Keep the parser independent
// of Node's Buffer so the generated module also works with Uint8Array pipes.
inline std::string msgpack_typescript(bool bigint) {
  const std::string int64_type = bigint ? "bigint" : "number";
  const std::string unpack =
      bigint ? R"ts(const message = reader.unpack(bytes.subarray(0, cursor));
            // Effect envelope IDs are strings or numbers. Never coerce payload fields.
            const key = message?._tag === "Request" ? "id" : "requestId";
            if (typeof message?.[key] === "bigint" &&
                ["Request", "Exit", "Chunk", "Ack", "Interrupt"].includes(message._tag)) {
              const id = Number(message[key]);
              message[key] = Number.isSafeInteger(id) ? id : String(message[key]);
            }
            messages.push(message);)ts"
             : "messages.push(reader.unpack(bytes.subarray(0, cursor)));";
  return R"ts(
/** Standard MessagePack maps. The limit applies to each incoming wire frame. */
export function makeMsgPackSerialization(
  { maxBufferSize = 16 * 1024 * 1024 }: { readonly maxBufferSize?: number } = {},
) {
  if (!Number.isSafeInteger(maxBufferSize) || maxBufferSize < 1) {
    throw new RangeError("maxBufferSize must be a positive safe integer");
  }
  return msgPackSerialization(() => {
    const writer = new Packr({ useRecords: false, encodeUndefinedAsNil: true });
    const reader = new Unpackr({ useRecords: false, copyBuffers: true, int64AsType: ")ts" +
         int64_type + R"ts(" });
    let buffer = new Uint8Array(0);
    let used = 0;
    let cursor = 0;
    let pending = 1;

    function tooLarge(): never {
      throw new RpcSerialization.MaxBufferSizeExceeded({ maxBufferSize });
    }

    // Count values, skipping their bodies. A container adds one value per
    // element (two per map entry). Only a split length prefix needs rescanning.
    function complete(bytes: Uint8Array): boolean {
      while (pending > 0 && cursor < bytes.length) {
        const tag = bytes[cursor]!;
        let end = cursor + 1;
        let children = 0;
        if (tag >= 0x80 && tag <= 0x8f) children = 2 * (tag & 15);
        else if (tag >= 0x90 && tag <= 0x9f) children = tag & 15;
        else if (tag >= 0xa0 && tag <= 0xbf) end += tag & 31;
        else if (tag === 0xc1) throw new TypeError("Reserved MessagePack tag");
        else if (tag >= 0xca && tag <= 0xd3) {
          // Float32/64, unsigned and signed integers.
          end += tag < 0xcc ? (tag === 0xca ? 4 : 8) : 1 << ((tag - 0xcc) % 4);
        } else if (tag >= 0xd4 && tag <= 0xd8) {
          end += 1 + (1 << (tag - 0xd4)); // fixext type and body
        } else if ((tag >= 0xc4 && tag <= 0xc9) || (tag >= 0xd9 && tag <= 0xdf)) {
          // bin, ext, str, array and map lengths are big-endian.
          const width = tag === 0xc4 || tag === 0xc7 || tag === 0xd9 ? 1
            : tag === 0xc5 || tag === 0xc8 || tag === 0xda || tag === 0xdc || tag === 0xde ? 2 : 4;
          if (end + width > bytes.length) return false;
          let size = 0;
          for (let i = 0; i < width; i++) size = size * 256 + bytes[end++]!;
          if (tag >= 0xdc) children = tag >= 0xde ? 2 * size : size;
          else end += size + (tag >= 0xc7 && tag <= 0xc9 ? 1 : 0);
        }
        pending += children - 1;
        cursor = end;
        if (cursor + pending > maxBufferSize) tooLarge();
      }
      return pending === 0 && cursor <= bytes.length;
    }

    function append(chunk: Uint8Array) {
      const size = used + chunk.length;
      if (size > buffer.length) {
        const capacity = Math.min(maxBufferSize, Math.max(size, buffer.length * 2));
        const next = new Uint8Array(capacity);
        next.set(buffer.subarray(0, used));
        buffer = next;
      }
      buffer.set(chunk, used);
      return buffer.subarray(0, size);
    }

    return {
      encode: message => writer.pack(message),
      decode(input) {
        const messages: unknown[] = [];
        try {
          if (typeof input === "string") throw new TypeError("Expected binary MessagePack");
          let offset = 0;
          while (offset < input.length) {
            const chunk = input.subarray(offset, offset + maxBufferSize - used);
            const bytes = used ? append(chunk) : chunk;
            if (!complete(bytes)) {
              if (bytes.length >= maxBufferSize) tooLarge();
              if (!used) append(bytes); // the transport may reuse its storage
              used = bytes.length;
              break;
            }
            )ts" +
         unpack + R"ts(
            offset += cursor - used;
            used = cursor = 0;
            pending = 1;
          }
          return messages;
        } catch (error) {
          used = cursor = 0;
          pending = 1;
          throw error;
        }
      },
    };
  });
}
)ts";
}

}  // namespace rfl::rpc::effect::internal

#endif
