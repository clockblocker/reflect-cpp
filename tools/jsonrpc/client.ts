export type Transport = (request: string) => Promise<string>

export class RpcError extends Error {
  readonly code: number
  readonly data: unknown
  constructor(code: number, message: string, data: unknown) {
    super(message)
    this.code = code
    this.data = data
  }
}

function caller(send: Transport) {
  let sequence = 0n
  return async (method: string, params: unknown) => {
    const id = String(++sequence)
    const raw = await send(JSON.stringify({ jsonrpc: "2.0", id, method, params }))
    const reply = JSON.parse(raw)
    if (!reply || reply.jsonrpc !== "2.0" || reply.id !== id ||
        ("result" in reply) === ("error" in reply)) {
      throw new TypeError("Invalid JSON-RPC response for " + method)
    }
    if ("error" in reply) {
      const error = reply.error
      if (!Number.isSafeInteger(error?.code) || typeof error.message !== "string")
        throw new TypeError("Invalid JSON-RPC error")
      throw new RpcError(error.code, error.message, error.data)
    }
    return reply.result as unknown
  }
}
