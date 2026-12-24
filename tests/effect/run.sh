#!/usr/bin/env bash
# Usage: tests/effect/run.sh /path/to/libreflectcpp.a [path/to/node_modules]
# Use the dependencies from examples/effect-rpc and Node with TS support.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
modules=$(cd "${2:-$root/examples/effect-rpc/node_modules}" && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -I"$root/include" \
  -isystem "$root/include/rfl/thirdparty" "$here/validators.cpp" "${1:?missing library path}" \
  -o "$out/check"
cp "$here/validators.test.ts" "$out/"
cd "$out"
ln -s "$modules" node_modules
echo '{"type":"module"}' > package.json
./check
node_modules/.bin/tsc --strict --skipLibCheck --noEmit --target es2023 \
  --lib es2023 --types node --module nodenext --allowImportingTsExtensions validators.test.ts
node --test validators.test.ts
