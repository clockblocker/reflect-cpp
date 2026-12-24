import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import { Schema } from "effect";
import { Rules } from "./rules.ts";

test("Effect checks agree with the native reader", () => {
  const cases: { input: string; accepted: boolean }[] =
    JSON.parse(readFileSync(new URL("./cases.json", import.meta.url), "utf8"));
  assert(cases.some((c) => c.accepted) && cases.some((c) => !c.accepted));
  const accepts = Schema.is(Rules);
  const decode = Schema.decodeUnknownSync(Rules);
  const encode = Schema.encodeSync(Rules);
  for (const { input, accepted } of cases) {
    const value = JSON.parse(input);
    assert.equal(accepts(value), accepted, input);
    if (accepted) assert.deepEqual(encode(decode(value)), value);
    else assert.throws(() => decode(value));
  }
});
