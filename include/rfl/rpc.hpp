#ifndef RFL_RPC_HPP_
#define RFL_RPC_HPP_

/// Transport-agnostic RPC core for `reflect-cpp`.
///
/// Include one or more wire protocol adapters alongside this header:
/// - `<rfl/rpc/jsonrpc.hpp>`: standard JSON-RPC 2.0 (`rfl::rpc::jsonrpc`)
/// - `<rfl/rpc/effect.hpp>`: Effect v4 `effect/rpc` wire dialects
///   (`rfl::rpc::effect::jsonrpc` and `rfl::rpc::effect::json`)

#include "rpc/Bind.hpp"
#include "rpc/Manifest.hpp"
#include "rpc/Router.hpp"
#include "rpc/Types.hpp"
#include "rpc/Validation.hpp"

#endif
