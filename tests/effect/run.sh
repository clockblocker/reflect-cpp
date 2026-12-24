#!/usr/bin/env bash
# Usage: tests/effect/run.sh /path/to/libreflectcpp.a [path/to/node_modules] [--msgpack]
# Use the dependencies from examples/effect-rpc and Node with TS support.
# Pass --msgpack with a REFLECTCPP_NATIVE_MSGPACK build for the live RPC test.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
modules=$(cd "${2:-$root/examples/effect-rpc/node_modules}" && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
compiler=("${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -I"$root/include"
          -isystem "$root/include/rfl/thirdparty")
"${compiler[@]}" "$here/validators.cpp" "${1:?missing library path}" -o "$out/check"
cp "$here/validators.test.ts" "$out/"
if [[ ${3:-} == --msgpack ]]; then
  "${compiler[@]}" -DREFLECTCPP_NATIVE_MSGPACK "$here/bigint.cpp" "$1" -o "$out/bigint"
  cp "$here/bigint.test.ts" "$root/examples/effect-rpc/pipes.ts" "$out/"
fi
cd "$out"
ln -s "$modules" node_modules
echo '{"type":"module"}' > package.json
./check
if [[ -x ./bigint ]]; then ./bigint generate; fi
node_modules/.bin/tsc --strict --skipLibCheck --noUncheckedIndexedAccess --noEmit \
  --target es2023 --lib es2023 --types node --module nodenext \
  --allowImportingTsExtensions *.test.ts
node --test *.test.ts
