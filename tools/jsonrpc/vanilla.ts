// Runtime used by the dependency-free target. Check at both boundaries so
// JavaScript callers cannot pass an already rounded number as a bigint.
type Codec<T> = {
  parse: (input: unknown) => T
  encode: (value: T) => unknown
}
type Value<C extends Codec<any>> = ReturnType<C["parse"]>

function invalid(expected: string): never {
  throw new TypeError("Expected " + expected)
}

function scalar<T>(check: (value: unknown) => T): Codec<T> {
  return { parse: check, encode: check }
}

function decimal(unsigned: boolean, matches: (text: string) => boolean): Codec<bigint> {
  const lo = unsigned ? 0n : -(1n << 63n)
  const hi = (1n << (unsigned ? 64n : 63n)) - 1n
  const name = unsigned ? "uint64" : "int64"
  const validate = (n: bigint) => n >= lo && n <= hi ? n : invalid(name)
  return {
    parse(text) {
      if (typeof text !== "string" || text.length > 20 ||
          !/^(0|-?[1-9][0-9]*)$/.test(text) || !matches(text)) invalid(name)
      return validate(BigInt(text))
    },
    encode(n) {
      if (typeof n !== "bigint") invalid(name)
      const text = validate(n).toString()
      return matches(text) ? text : invalid(name)
    }
  }
}

function array<T>(element: Codec<T>, min: number, max: number): Codec<T[]> {
  function items(value: unknown): unknown[] {
    if (!Array.isArray(value) || value.length < min || value.length > max)
      invalid("array with allowed length")
    return value
  }
  return {
    parse: value => Array.from(items(value), element.parse),
    encode: value => Array.from(items(value), item => element.encode(item as T)),
  }
}

function nullable<T>(inner: Codec<T>): Codec<T | null> {
  return {
    parse: value => value === null ? null : inner.parse(value),
    encode: value => value === null ? null : inner.encode(value),
  }
}

type Shape = Record<string, Codec<any>>
type Fields<S extends Shape, O extends keyof S> =
  { [K in Exclude<keyof S, O>]: Value<S[K]> } &
  { [K in O]?: Value<S[K]> }

function object<S extends Shape, O extends keyof S>(
  fields: S, optional: O[], closed: boolean,
): Codec<Fields<S, O>> {
  function convert(input: unknown, op: "parse" | "encode") {
    if (!input || typeof input !== "object" || Array.isArray(input)) invalid("object")
    const record = input as Record<string, unknown>
    const result = { ...record }
    if (closed && Object.keys(record).some(k => !Object.hasOwn(fields, k)))
      invalid("known fields")
    for (const [k, field] of Object.entries(fields)) {
      if (!Object.hasOwn(record, k) || record[k] === undefined) {
        if (optional.includes(k as O)) continue
        invalid("field " + k)
      }
      try {
        result[k] = field[op](record[k])
      } catch (cause) {
        throw new TypeError("Invalid field " + k, { cause })
      }
    }
    return result
  }
  return {
    parse: input => convert(input, "parse") as Fields<S, O>,
    encode: input => convert(input, "encode"),
  }
}
