import { z } from "zod"

type Value<C extends z.ZodType> = z.output<C>

function decimal(unsigned: boolean, matches: (text: string) => boolean) {
  const wire = z.string().max(20).regex(/^(0|-?[1-9][0-9]*)$/).refine(matches)
  return z.codec(wire, unsigned ? z.uint64() : z.int64(), {
    decode: text => BigInt(text),
    encode: n => n.toString(),
  })
}
