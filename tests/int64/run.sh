#!/usr/bin/env bash
# Usage: tests/int64/run.sh libreflectcpp.a node_modules
# Build the library with REFLECTCPP_NATIVE_MSGPACK=ON. See tools/jsonrpc/README.md.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
modules=$(cd "${2:?need node_modules}" && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++20 -DREFLECTCPP_NATIVE_MSGPACK -Wall -Wextra -Werror \
  -I"$root/include" -isystem "$root/include/rfl/thirdparty" "$here/echo.cpp" \
  "${1:?need library}" -o "$out/echo"
cp "$here/clients.test.ts" "$out/"
cd "$out"
ln -s "$modules" node_modules
echo '{"type":"module"}' > package.json
./echo generate
gen="$root/tools/jsonrpc/generate.mjs"
node "$gen" typescript manifest.json plain.ts
node "$gen" zod manifest.json zod.ts
node "$gen" zod schema.json standalone.ts
node "$gen" zod limits.json limits.ts
node "$gen" typescript "$root/tests/int64/names.json" names.ts
node "$gen" zod "$root/tests/int64/names.json" names-zod.ts
node_modules/.bin/tsc --strict --skipLibCheck --noUncheckedIndexedAccess --noEmit \
  --target es2023 --lib es2023 --types node --module nodenext \
  --allowImportingTsExtensions clients.test.ts
node --test clients.test.ts
