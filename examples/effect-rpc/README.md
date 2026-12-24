# Effect RPC over subprocess pipes

Build the example from this directory with CMake, a C++20 compiler and
Node 26. The C++ server writes a TypeScript module when given a file name.
With no arguments it serves requests on stdin and replies on stdout.

```sh
cmake -S . -B build
cmake --build build
./build/server api.ts
npm install
npm run check
node client.ts ./build/server
```

The client calls a method without a payload, sends and receives bytes,
catches a typed failure and reads a stream. Both builds pass
`{.msgpack = true}` to the generator so the same client can select either
transport. For an NDJSON-only client, omit that option to generate a module
that imports only Effect. All Node dependencies stay local to this example.

## Connect your own server

1. Replace the example contracts in `server.cpp` with your own group and
   pass your router's wire processors to `generate_typescript`.
2. Regenerate `api.ts` when the contract changes.
3. Reuse `pipeProtocol(child, serialization)` from `pipes.ts`. It adapts the
   child's stdout and stdin to Effect's socket protocol. The caller owns the
   child and must keep logs on stderr. The example terminates it in `finally`.

## Native MessagePack

The default build uses NDJSON. To run the same contract over the native
MessagePack router, build a second server from this checkout.

```sh
cmake -S . -B build-binary -DREFLECTCPP_NATIVE_MSGPACK=ON
cmake --build build-binary
./build-binary/server api.ts
node client.ts ./build-binary/server --msgpack
```

The generated factory handles framing and binary values using `msgpackr`.
The client raises the incoming frame limit from 16 MiB to 72 MiB.

```ts
import { Api, makeMsgPackSerialization } from "./api.ts";

const serialization = makeMsgPackSerialization({ maxBufferSize: 72 * 1024 * 1024 });
```

The binary path sends standard
MessagePack maps directly over the pipes, with no Base64 or newline framing.
The example server feeds one byte at a time to exercise partial frames.
Applications can pass entire read buffers to `StreamDecoder`.
