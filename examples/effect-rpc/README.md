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
catches a typed failure and reads a stream. The generated module needs only
Effect. The example uses `msgpackr` for its optional binary parser and tests.
All Node dependencies stay local to this example.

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

Both builds generate the same contract. The binary path sends standard
MessagePack maps directly over the pipes, with no Base64 or newline framing.
The example server feeds one byte at a time to exercise partial frames.
Applications can pass entire read buffers to `StreamDecoder`.
