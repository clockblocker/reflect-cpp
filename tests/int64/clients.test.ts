import assert from "node:assert/strict"
import { execFileSync } from "node:child_process"
import test from "node:test"
import { readFileSync } from "node:fs"
import { Schema } from "effect"
import * as effect from "./effect.ts"
import * as plain from "./plain.ts"
import * as zod from "./zod.ts"
import { Root as Names } from "./names.ts"
import { Root as ZodNames } from "./names-zod.ts"
import { Root as Limits } from "./limits.ts"
import { Root } from "./standalone.ts"

const min = -(1n << 63n)
const max = (1n << 63n) - 1n
const umax = (1n << 64n) - 1n
const sample = {
  value: { delta: min, total: umax },
  history: [0n, 1n, 2n ** 53n - 1n, 2n ** 53n, 2n ** 53n + 1n, umax],
  previous: max,
  count: 42,
  high: 9007199254740993n,
  label: "0007",
} satisfies plain.EchoPayload & zod.EchoPayload & typeof effect.EchoPayload.Type

const send = async (input: string) => {
  const request = JSON.parse(input)
  assert.equal(request.params.value.total, String(umax))
  assert.equal(request.params.value.delta, String(min))
  assert.equal(request.params.count, 42)
  assert.equal(request.params.history[0], "0")
  const reply = execFileSync("./echo", { input: input + "\n", encoding: "utf8" })
  assert.equal(JSON.parse(reply).id, request.id)
  return reply
}

for (const api of [plain, zod]) {
  const name = api === plain ? "TypeScript" : "Zod"
  test(name + " sends and receives exact values and typed errors", async () => {
    const client = api.makeClient(send)
    const result = await client.Echo(sample)
    assert.deepEqual(result, { ok: true, value: sample })
    if (result.ok) {
      const total: bigint = result.value.value.total
      assert.equal(total, umax)
    }
    const failure = await client.Echo({ ...sample, label: "deny" })
    assert.deepEqual(failure, { ok: false, error: { _tag: "Denied", id: umax } })
    await assert.rejects(client.Echo({ ...sample, high: 9007199254740992n }))
    await assert.rejects(client.Echo({ ...sample, history: [-1n] }))
    await assert.rejects(client.Echo({ ...sample, history: [umax + 1n] }))
    // @ts-expect-error a JS number is never an i64, irrespective of magnitude
    await assert.rejects(client.Echo({ ...sample, previous: 1 }))
    const missing = { ...sample, previous: undefined }
    const reply = await client.Echo(missing)
    assert(reply.ok && reply.value.previous === undefined)
  })

  test(name + " rejects out-of-range and noncanonical tokens", () => {
    const wire = JSON.parse(JSON.stringify(api.EchoPayload.encode(sample)))
    for (const bad of [String(umax + 1n), "-1", "", "01", "-0", "1.5", "+1", "3e2",
                        " 1", "1\n", 42, true, null, "0x11"]) {
      assert.throws(() => api.EchoSuccess.parse({ ...wire, history: [bad] }))
    }
    for (const bad of [String(min - 1n), String(max + 1n), "-0", "0.5", 1])
      assert.throws(() => api.EchoSuccess.parse({ ...wire, previous: bad }))
    assert.throws(() => api.EchoSuccess.parse({ ...wire, high: "9007199254740992" }))
    assert.deepEqual(api.EchoSuccess.parse({ ...wire, previous: null }),
                     { ...sample, previous: null })
  })
}

test("actual Effect and standalone Zod codecs share the native contract", async () => {
  const payload = Schema.toCodecJson(effect.EchoPayload)
  const success = Schema.toCodecJson(effect.EchoSuccess)
  const params = Schema.encodeSync(payload)(sample)
  assert.deepEqual(Root.parse(params), sample)
  assert.deepEqual(Root.encode(sample), params)
  const raw = await send(JSON.stringify({ jsonrpc: "2.0", method: "Echo", id: 7, params }))
  assert.deepEqual(Schema.decodeUnknownSync(success)(JSON.parse(raw).result), sample)
  assert(params && typeof params === "object")
  const invalid = { ...params, high: "9007199254740992" }
  const rejected = await send(JSON.stringify({ jsonrpc: "2.0", method: "Echo", id: "0007", params: invalid }))
  assert.equal(JSON.parse(rejected).error.code, -32602)
})

test("DTOs named after JavaScript globals keep working", () => {
  for (const codec of [Names, ZodNames]) {
    const data = { total: umax, amount: min }
    assert.deepEqual(codec.parse(codec.encode(data)), data)
  }
})

test("standalone JSON Schema patterns enforce domain bounds without format support", () => {
  const { $defs } = JSON.parse(readFileSync("schema.json", "utf8"))
  for (const [field, lo, hi] of [["delta", min, max], ["total", 0n, umax]] as const) {
    const pattern = new RegExp($defs.Amount.properties[field].pattern)
    const points = [lo, hi, 0n]
    for (let n = 1n; n <= 10n ** 20n; n *= 10n) points.push(n, -n)
    for (const pivot of points) {
      for (const n of [pivot - 1n, pivot, pivot + 1n])
        assert.equal(pattern.test(String(n)), n >= lo && n <= hi, field + " " + n)
    }
    for (const text of ["-0", "+1", "00", "1.0", "0e1", "2\n"])
      assert(!pattern.test(text))
  }
})

test("comparison patterns preserve endpoints and never wrap overflow", () => {
  for (let i = -30n; i <= 30n; ++i)
    assert.equal(Limits.shape.bounded.safeParse(String(i)).success, i >= -21n && i <= 13n)
  for (const n of [min, 0n, max, umax]) {
    const s = String(n)
    assert(!Limits.shape.empty.safeParse(s).success)
    assert(!Limits.shape.impossible.safeParse(s).success)
    assert.equal(Limits.shape.exact.safeParse(s).success, n === umax)
    assert.equal(Limits.shape.other.safeParse(s).success, n > min && n <= max)
  }
})
