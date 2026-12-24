#!/usr/bin/env node
// Emit one self-contained TypeScript module from reflect-cpp JSON Schema or
// a v1 RPC manifest. No dependencies are required to run the generator.
import { readFileSync, writeFileSync } from "node:fs"

const [target, input, output] = process.argv.slice(2)
if (!["typescript", "zod"].includes(target) || !input || !output)
  throw new Error("Usage: node generate.mjs typescript|zod input.json output.ts")
const zod = target === "zod"
const template = name => readFileSync(new URL(name + ".ts", import.meta.url), "utf8")
const quote = JSON.stringify
const doc = JSON.parse(readFileSync(input, "utf8"), (_, v) => {
  if (Number.isInteger(v) && !Number.isSafeInteger(v))
    throw new Error("Unsafe JSON integer in schema. Generate with rfl::Int64AsString.")
  return v
})
const declarations = []
// C++ DTO names must not shadow globals used by the generated codecs.
const names = new Set([
  "RpcError", "Transport", "Value", "Codec", "Shape", "Fields", "Root",
  "Array", "BigInt", "Boolean", "Error", "Exclude", "JSON", "Number", "Object",
  "Promise", "Record", "RegExp", "ReturnType", "String", "TypeError",
])
const refs = new Map()
const pending = new Set()
const patterns = new Map()

// Each repeated integer format or validator gets one compiled expression.
function pattern(source) {
  if (!patterns.has(source)) {
    const name = "$pattern" + patterns.size
    patterns.set(source, name)
    declarations.push("const " + name + " = new RegExp(" + quote(source) + ")")
  }
  return patterns.get(source)
}

function identifier(raw) {
  const name = raw.replace(/[^A-Za-z0-9_]/g, "_")
  let candidate = /^[A-Z]/.test(name) ? name : "T_" + name
  while (names.has(candidate)) candidate += "_"
  names.add(candidate)
  return candidate
}

function declare(name, expr) {
  declarations.push("export const " + name + " = " + expr +
    "\nexport type " + name + " = Value<typeof " + name + ">\n")
  return name
}

function reference(ref) {
  if (pending.has(ref)) throw new Error("Recursive schema unsupported: " + ref)
  if (refs.has(ref)) return refs.get(ref)
  const key = ref.slice(8).replaceAll("~1", "/").replaceAll("~0", "~")
  if (!ref.startsWith("#/$defs/") || !Object.hasOwn(doc.$defs ?? {}, key))
    throw new Error("Unresolved schema reference " + ref)
  pending.add(ref)
  const name = declare(identifier(key), emit(doc.$defs[key]))
  pending.delete(ref)
  refs.set(ref, name)
  return name
}

function unsupported(s) {
  throw new Error("Unsupported schema: " + quote(s).slice(0, 250))
}

// Preserve nested validator compositions on the wire, before bigint decoding.
function decimalCheck(s, format) {
  for (const op of ["allOf", "anyOf", "oneOf"]) {
    if (!s[op]) continue
    const terms = s[op].map(branch => decimalCheck(branch, format))
    if (op === "oneOf") return "([" + terms.join(", ") + "].filter(Boolean).length === 1)"
    return "(" + terms.join(op === "allOf" ? " && " : " || ") + ")"
  }
  if (s.type !== "string" || s.format !== format) unsupported(s)
  if (!s.pattern) return "true"
  return pattern(s.pattern) + ".test(text)"
}

function decimalFormat(s) {
  if (s.type === "string" && ["int64", "uint64"].includes(s.format)) return s.format
  const children = s.allOf ?? s.anyOf ?? s.oneOf
  if (children?.length) {
    const format = decimalFormat(children[0])
    if (format && children.every(c => decimalFormat(c) === format)) return format
  }
}

function emit(s) {
  if (s === null) s = { type: "null" }
  if (s.$ref) return reference(s.$ref)
  if (s.multipleOf != null || s.uniqueItems || s.contains || s.patternProperties ||
      s.minProperties != null || s.maxProperties != null) unsupported(s)
  if (s.anyOf?.length === 2 && s.anyOf.some(x => x.type === "null")) {
    const inner = emit(s.anyOf.find(x => x.type !== "null"))
    return zod ? inner + ".nullable()" : "nullable(" + inner + ")"
  }
  const format = decimalFormat(s)
  if (format) return "decimal(" + (format === "uint64") + ", text => " +
    decimalCheck(s, format) + ")"
  if (s.allOf || s.anyOf || s.oneOf || s.prefixItems || s.not) unsupported(s)
  if (s.type === "object") {
    const props = Object.entries(s.properties ?? {})
    if (typeof s.additionalProperties === "object") unsupported(s)
    const optional = []
    const fields = props.map(([key, field]) => {
      const opt = !(s.required ?? []).includes(key)
      if (opt) optional.push(key)
      return "  [" + quote(key) + "]: " + emit(field) + (zod && opt ? ".optional()" : "")
    })
    const shape = "{\n" + fields.join(",\n") + "\n}"
    const closed = s.additionalProperties === false
    return zod ? (closed ? "z.strictObject(" : "z.looseObject(") + shape + ")"
      : "object(" + shape + ", " + quote(optional) + ", " + closed + ")"
  }
  if (s.type === "array" && s.items) {
    const item = emit(s.items)
    if (!zod) return "array(" + item + ", " + quote(s.minItems ?? 0) +
      ", " + quote(s.maxItems ?? Number.MAX_SAFE_INTEGER) + ")"
    return "z.array(" + item + ")" +
      (s.minItems == null ? "" : ".min(" + quote(s.minItems) + ")") +
      (s.maxItems == null ? "" : ".max(" + quote(s.maxItems) + ")")
  }
  if (s.type === "null") return zod ? "z.null()" : 'scalar(v => v === null ? v : invalid("null"))'
  if (s.type === "boolean") return zod ? "z.boolean()" :
    'scalar(v => typeof v === "boolean" ? v : invalid("boolean"))'
  if (s.type === "string" || s.enum) {
    if (s.enum || s.const !== undefined) {
      const values = s.enum ?? [s.const]
      if (!values.length || values.some(v => typeof v !== "string")) unsupported(s)
      return zod ? "z.enum(" + quote(values) + ")" :
        "scalar(v => " + values.map(v => "v === " + quote(v) + " ? " + quote(v) + " : ").join("") +
        'invalid("enum member"))'
    }
    const checks = []
    if (s.pattern) checks.push(pattern(s.pattern) + ".test(v)")
    if (s.minLength != null) checks.push("Array.from(v).length >= " + quote(s.minLength))
    if (s.maxLength != null) checks.push("Array.from(v).length <= " + quote(s.maxLength))
    if (zod) return "z.string()" + (checks.length ? ".refine(v => " + checks.join(" && ") + ")" : "")
    return 'scalar(v => typeof v === "string"' + checks.map(x => " && " + x).join("") +
      ' ? v : invalid("string"))'
  }
  if (s.type === "integer" || s.type === "number") {
    const int = s.type === "integer"
    const constraints = [["minimum", ">=", "min"], ["maximum", "<=", "max"],
                         ["exclusiveMinimum", ">", "gt"], ["exclusiveMaximum", "<", "lt"]]
      .filter(([key]) => s[key] != null)
    if (zod) return (int ? "z.int()" : "z.number()") +
      constraints.map(([key,, fn]) => "." + fn + "(" + quote(s[key]) + ")").join("")
    return 'scalar(v => typeof v === "number" && Number.' + (int ? "isSafeInteger" : "isFinite") +
      "(v)" + constraints.map(([key, op]) => " && v " + op + " " + quote(s[key])).join("") +
      ' ? v : invalid("number"))'
  }
  unsupported(s)
}

function procedure(p) {
  let name = identifier(p.name)
  const suffixes = ["Payload", "Success", "Chunk"]
  while (suffixes.some(suffix => names.has(name + suffix))) name += "_"
  for (const suffix of suffixes) names.add(name + suffix)
  const payload = declare(name + "Payload", emit(p.payload))
  const result = declare(name + (p.kind === "stream" ? "Chunk" : "Success"),
                         emit(p.kind === "stream" ? p.chunk : p.success))
  const errors = p.errors.map(e => [e.tag, emit(e.schema)])
  if (p.kind === "stream") return "" // JSON-RPC 2.0 has no stream framing.
  if (p.kind !== "unary") throw new Error("Unsupported procedure kind")
  const args = p.payload ? "args: " + payload : ""
  const wire = p.payload ? payload + ".encode(args)" : "undefined"
  const success = "return { ok: true, value: " + result + ".parse(await call(" +
    quote(p.name) + ", " + wire + ")) } as const"
  const cases = errors.map(([tag, schema]) =>
    "          case " + quote(tag) + ": return { ok: false, error: { ..." + schema +
    ".parse(fields), _tag: " + quote(tag) + " } } as const").join("\n")
  return "    async [" + quote(p.name) + "](" + args + ") {\n" +
    (cases ? `      try {
        ${success}
      } catch (e) {
        if (!(e instanceof RpcError) || !e.data || typeof e.data !== "object") throw e
        const { _tag, ...fields } = e.data as Record<string, unknown>
        switch (_tag) {
${cases}
          default: throw e
        }
      }` : "      " + success) + "\n    },"
}

let client = ""
if (doc.procedures) {
  if (doc.manifestVersion !== 1) throw new Error("Expected manifestVersion 1")
  if (new Set(doc.procedures.map(p => p.name)).size !== doc.procedures.length)
    throw new Error("Duplicate JSON-RPC method")
  const methods = doc.procedures.map(procedure).filter(Boolean)
  if (methods.length) client = template("client") +
    "\nexport function makeClient(send: Transport) {\n  const call = caller(send)\n  return {\n" +
    methods.join("\n") + "\n  }\n}\n"
} else {
  declare("Root", emit(doc))
}
writeFileSync(output, ["// Generated by reflect-cpp. Edit the C++ contract.",
  template(zod ? "zod" : "vanilla"), ...declarations, client].join("\n"))
