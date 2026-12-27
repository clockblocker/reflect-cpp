#ifndef RFL_RPC_INTERNAL_JSONFRAME_HPP_
#define RFL_RPC_INTERNAL_JSONFRAME_HPP_

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../../Processors.hpp"
#include "../../internal/exceptions.hpp"
#include "../../json/Parser.hpp"
#include "../../json/Raw.hpp"
#include "../../json/Reader.hpp"
#include "../../json/Writer.hpp"
#include "../../parsing/Parent.hpp"
#include "../Router.hpp"
#include "../Types.hpp"

namespace rfl::rpc::internal {

// ============================================================================
// Native JSONMaxx V3 Zero-DOM Frame Engine
// ============================================================================
//
// Incoming RPC frames (`handle_json_frame`, `handle_json_frame_async`, and
// bidirectional JSON-RPC peer helpers) run on ONE unified zero-DOM path built
// directly on `rfl::json::detail::scan` + `Token` / `ObjectCursor` /
// `ArrayCursor`:
//
// 1. Pass 1 (`rfl::json::detail::scan`) validates the ENTIRE frame's RFC 8259
//    grammar and strict UTF-8 upfront (before dispatching any batch entry) and
//    indexes container boundaries with zero DOM allocation.
// 2. Pass 2 (`ObjectCursor` / `ArrayCursor`) unescapes escaped keys and values
//    natively (while remaining zero-copy for unescaped ASCII/UTF-8), applies
//    first-key-wins semantics on duplicate envelope keys, and skips/slices
//    `"params"`, `"payload"`, `"result"`, and `"error"` subtrees in O(1) via
//    `Token::raw_json_slice()`.
// 3. Outgoing JSON-RPC 2.0 envelopes (`write_jsonrpc_result`,
//    `write_jsonrpc_error`, `write_jsonrpc_request`,
//    `write_jsonrpc_request_value`) stream directly through native
//    `rfl::json::Writer` with zero intermediate DOM or payload string copy.

// ============================================================================
// Single-Pass Native `rfl::json::Writer` Envelope Serializers (JSON-RPC 2.0)
// ============================================================================

inline std::string_view raw_json_or_null(
    const std::string_view _raw) noexcept {
  return _raw.empty() ? std::string_view("null") : _raw;
}

inline std::string_view sanitize_utf8_view(const std::string_view _message,
                                           std::string& _scratch) {
  if (rfl::json::internal::utf8_simd::validate_utf8(_message.data(),
                                                    _message.size())) {
    return _message;
  }
  _scratch.clear();
  _scratch.reserve(_message.size());
  for (const unsigned char ch : _message) {
    _scratch.push_back(ch < 0x80U ? static_cast<char>(ch) : '?');
  }
  return _scratch;
}

inline std::string write_jsonrpc_result(const std::string_view _id_raw,
                                        const std::string_view _result_raw) {
  rfl::json::Writer w;
  auto root = w.object_as_root(3U);
  w.add_value_to_object("jsonrpc", std::string_view("2.0"), &root);
  w.add_raw_json_to_object("id", raw_json_or_null(_id_raw), &root);
  w.add_raw_json_to_object("result", raw_json_or_null(_result_raw), &root);
  w.end_object(&root);
  return std::move(w).finish();
}

inline std::string write_jsonrpc_error(
    const std::string_view _id_raw, const int _code,
    const std::string_view _message,
    const std::optional<json::Raw>& _data = std::nullopt) {
  const std::string_view id_sv = raw_json_or_null(_id_raw);
  std::string sanitized_msg;
  const std::string_view safe_msg = sanitize_utf8_view(_message, sanitized_msg);
  rfl::json::Writer w;
  auto root = w.object_as_root(3U);
  w.add_value_to_object("jsonrpc", std::string_view("2.0"), &root);
  w.add_raw_json_to_object("id", id_sv, &root);
  {
    auto err = w.add_object_to_object("error", _data.has_value() ? 3U : 2U,
                                      &root);
    w.add_value_to_object("code", _code, &err);
    w.add_value_to_object("message", safe_msg, &err);
    if (_data.has_value()) {
      w.add_raw_json_to_object("data", raw_json_or_null(_data->str()), &err);
    }
    w.end_object(&err);
  }
  w.end_object(&root);
  return std::move(w).finish();
}

inline std::string write_jsonrpc_request(
    const std::optional<std::string_view> _id_raw,
    const std::string_view _method,
    const std::optional<std::string_view> _params_raw) {
  rfl::json::Writer w;
  auto root = w.object_as_root(4U);
  w.add_value_to_object("jsonrpc", std::string_view("2.0"), &root);
  if (_id_raw.has_value()) {
    w.add_raw_json_to_object("id", raw_json_or_null(*_id_raw), &root);
  }
  w.add_value_to_object("method", _method, &root);
  if (_params_raw.has_value()) {
    w.add_raw_json_to_object("params", raw_json_or_null(*_params_raw), &root);
  }
  w.end_object(&root);
  return std::move(w).finish();
}

/// Streams a typed payload directly into a single native `rfl::json::Writer`
/// JSON-RPC 2.0 request/notification envelope with zero intermediate payload
/// `std::string` allocation.
template <class... WirePs, class Payload>
inline std::string write_jsonrpc_request_value(
    const std::optional<std::string_view> _id_raw,
    const std::string_view _method, const Payload& _payload) {
  rfl::json::Writer w;
  auto root = w.object_as_root(4U);
  w.add_value_to_object("jsonrpc", std::string_view("2.0"), &root);
  if (_id_raw.has_value()) {
    w.add_raw_json_to_object("id", raw_json_or_null(*_id_raw), &root);
  }
  w.add_value_to_object("method", _method, &root);
  using T = std::remove_cvref_t<Payload>;
  rfl::json::Parser<T, rfl::Processors<WirePs...>>::write(
      w, _payload,
      rfl::parsing::Parent<rfl::json::Writer>::Object{"params", &root});
  w.end_object(&root);
  return std::move(w).finish();
}

// ============================================================================
// Unified Native Zero-DOM Envelope Scanner (over `rfl::json::detail::Token`)
// ============================================================================

enum class ScannedValKind : std::uint8_t {
  Absent = 0,
  String,
  Number,
  Null,
  Bool,
  Object,
  Array,
  Other,
};

/// Move-safe zero-copy string view with owned fallback only when a JSON string
/// contained escape sequences. Safe to move inside `std::vector` without
/// invalidating SSO pointers.
struct ScannedString {
  std::string_view view{};
  std::string owned{};

  std::string_view get() const noexcept {
    return owned.empty() ? view : std::string_view(owned);
  }

  std::string str() const {
    return owned.empty() ? std::string(view) : owned;
  }
};

struct ScannedObject {
  bool is_object = false;

  ScannedValKind jsonrpc_kind = ScannedValKind::Absent;
  ScannedString jsonrpc_str{};

  ScannedValKind id_kind = ScannedValKind::Absent;
  ScannedString id_raw{};

  ScannedValKind method_kind = ScannedValKind::Absent;
  ScannedString method_str{};

  ScannedValKind params_kind = ScannedValKind::Absent;
  std::string_view params_raw{};
  rfl::json::detail::Token params_token{};

  ScannedValKind result_kind = ScannedValKind::Absent;
  std::string_view result_raw{};
  rfl::json::detail::Token result_token{};

  ScannedValKind error_kind = ScannedValKind::Absent;
  std::string_view error_raw{};
  rfl::json::detail::Token error_token{};

  // Effect v4 fields
  ScannedValKind tag_disc_kind = ScannedValKind::Absent;  // "_tag"
  ScannedString tag_disc_str{};

  ScannedValKind tag_method_kind = ScannedValKind::Absent;  // "tag"
  ScannedString tag_method_str{};

  ScannedValKind payload_kind = ScannedValKind::Absent;  // "payload"
  std::string_view payload_raw{};
  rfl::json::detail::Token payload_token{};

  ScannedValKind request_id_kind = ScannedValKind::Absent;  // "requestId"
  ScannedString request_id_raw{};

  ScannedValKind is_notif_kind = ScannedValKind::Absent;  // "isNotification"
  bool is_notif_val = false;

  ScannedValKind headers_kind = ScannedValKind::Absent;  // "headers"
  rfl::json::detail::Token headers_token{};

  ScannedValKind trace_id_kind = ScannedValKind::Absent;  // "traceId"
  ScannedString trace_id_str{};

  ScannedValKind span_id_kind = ScannedValKind::Absent;  // "spanId"
  ScannedString span_id_str{};

  ScannedValKind sampled_kind = ScannedValKind::Absent;  // "sampled"
  bool sampled_val = false;
};

inline ScannedValKind classify_token(
    const rfl::json::detail::Token& _tok) noexcept {
  if (_tok.bytes.empty()) return ScannedValKind::Absent;
  const char c = _tok.bytes.front();
  if (c == '{') return ScannedValKind::Object;
  if (c == '[') return ScannedValKind::Array;
  if (c == '"') return ScannedValKind::String;
  if (c == 'n') return ScannedValKind::Null;
  if (c == 't' || c == 'f') return ScannedValKind::Bool;
  if (c == '-' || (c >= '0' && c <= '9')) return ScannedValKind::Number;
  return ScannedValKind::Other;
}

inline void capture_string_token(const rfl::json::detail::Token& _tok,
                                 ScannedValKind& _kind, ScannedString& _out) {
  if (!_tok.bytes.starts_with('"')) {
    _kind = ScannedValKind::Other;
    return;
  }
  _kind = ScannedValKind::String;
  const std::string_view inner = _tok.bytes.substr(1U, _tok.bytes.size() - 2U);
  if (inner.find('\\') == std::string_view::npos) [[likely]] {
    _out.view = inner;
    _out.owned.clear();
  } else {
    auto decoded = _tok.string();
    if (decoded) {
      _out.owned = std::move(*decoded);
      _out.view = {};
    } else {
      _kind = ScannedValKind::Other;
    }
  }
}

inline void capture_id_token(const rfl::json::detail::Token& _tok,
                             ScannedValKind& _kind, ScannedString& _out) {
  const ScannedValKind k = classify_token(_tok);
  if (k == ScannedValKind::Null) {
    _kind = ScannedValKind::Null;
    _out.view = "null";
    _out.owned.clear();
    return;
  }
  if (k == ScannedValKind::String) {
    _kind = ScannedValKind::String;
    if (_tok.bytes.find('\\') == std::string_view::npos) [[likely]] {
      _out.view = _tok.bytes;
      _out.owned.clear();
    } else {
      auto raw = rfl::json::Raw::from_json_obj(_tok);
      if (raw) {
        _out.owned = raw->str();
        _out.view = {};
      } else {
        _kind = ScannedValKind::Other;
      }
    }
    return;
  }
  if (k == ScannedValKind::Number) {
    _kind = ScannedValKind::Number;
    if (_tok.is_integer() && _tok.bytes != "-0") [[likely]] {
      _out.view = _tok.bytes;
      _out.owned.clear();
    } else {
      auto raw = rfl::json::Raw::from_json_obj(_tok);
      if (raw) {
        _out.owned = raw->str();
        _out.view = {};
      } else {
        _kind = ScannedValKind::Other;
      }
    }
    return;
  }
  _kind = ScannedValKind::Other;
}

inline void capture_bool_token(const rfl::json::detail::Token& _tok,
                               ScannedValKind& _kind, bool& _val) noexcept {
  if (_tok.bytes == "true") {
    _kind = ScannedValKind::Bool;
    _val = true;
  } else if (_tok.bytes == "false") {
    _kind = ScannedValKind::Bool;
    _val = false;
  } else {
    _kind = ScannedValKind::Other;
  }
}

/// Populates a `ScannedObject` from a Pass-1-validated `Token` using
/// first-key-wins semantics on duplicate envelope keys and O(1) subtree
/// slicing on nested payloads.
inline ScannedObject scan_token_object(const rfl::json::detail::Token& _tok) {
  ScannedObject out{};
  if (!_tok.is_object()) {
    out.is_object = false;
    return out;
  }
  out.is_object = true;

  std::uint32_t seen_mask = 0U;
  rfl::json::detail::ObjectCursor cur(_tok);
  std::string_view key;
  rfl::json::detail::Token val;
  while (cur.next(key, val)) {
    switch (key.size()) {
      case 2:
        if (key == "id" && !(seen_mask & (1U << 0))) {
          seen_mask |= (1U << 0);
          capture_id_token(val, out.id_kind, out.id_raw);
        }
        break;
      case 3:
        if (key == "tag" && !(seen_mask & (1U << 1))) {
          seen_mask |= (1U << 1);
          capture_string_token(val, out.tag_method_kind, out.tag_method_str);
        }
        break;
      case 4:
        if (key == "_tag" && !(seen_mask & (1U << 2))) {
          seen_mask |= (1U << 2);
          capture_string_token(val, out.tag_disc_kind, out.tag_disc_str);
        }
        break;
      case 5:
        if (key == "error" && !(seen_mask & (1U << 3))) {
          seen_mask |= (1U << 3);
          out.error_kind = classify_token(val);
          out.error_raw = val.raw_json_slice();
          out.error_token = val;
        }
        break;
      case 6:
        if (key == "method" && !(seen_mask & (1U << 4))) {
          seen_mask |= (1U << 4);
          capture_string_token(val, out.method_kind, out.method_str);
        } else if (key == "params" && !(seen_mask & (1U << 5))) {
          seen_mask |= (1U << 5);
          out.params_kind = classify_token(val);
          out.params_raw = val.raw_json_slice();
          out.params_token = val;
        } else if (key == "result" && !(seen_mask & (1U << 6))) {
          seen_mask |= (1U << 6);
          out.result_kind = classify_token(val);
          out.result_raw = val.raw_json_slice();
          out.result_token = val;
        } else if (key == "spanId" && !(seen_mask & (1U << 7))) {
          seen_mask |= (1U << 7);
          capture_string_token(val, out.span_id_kind, out.span_id_str);
        }
        break;
      case 7:
        if (key == "jsonrpc" && !(seen_mask & (1U << 8))) {
          seen_mask |= (1U << 8);
          capture_string_token(val, out.jsonrpc_kind, out.jsonrpc_str);
        } else if (key == "payload" && !(seen_mask & (1U << 9))) {
          seen_mask |= (1U << 9);
          out.payload_kind = classify_token(val);
          out.payload_raw = val.raw_json_slice();
          out.payload_token = val;
        } else if (key == "headers" && !(seen_mask & (1U << 10))) {
          seen_mask |= (1U << 10);
          out.headers_kind = classify_token(val);
          out.headers_token = val;
        } else if (key == "traceId" && !(seen_mask & (1U << 11))) {
          seen_mask |= (1U << 11);
          capture_string_token(val, out.trace_id_kind, out.trace_id_str);
        } else if (key == "sampled" && !(seen_mask & (1U << 12))) {
          seen_mask |= (1U << 12);
          capture_bool_token(val, out.sampled_kind, out.sampled_val);
        }
        break;
      case 9:
        if (key == "requestId" && !(seen_mask & (1U << 13))) {
          seen_mask |= (1U << 13);
          capture_id_token(val, out.request_id_kind, out.request_id_raw);
        }
        break;
      case 14:
        if (key == "isNotification" && !(seen_mask & (1U << 14))) {
          seen_mask |= (1U << 14);
          capture_bool_token(val, out.is_notif_kind, out.is_notif_val);
        }
        break;
      default:
        break;
    }
  }
  return out;
}

/// Extracts Effect v4 `headers: [[k, v], ...]`, `traceId`, `spanId`, `sampled`
/// directly from a zero-DOM `ScannedObject`.
inline void extract_effect_metadata(const ScannedObject& _obj, Context& _ctx) {
  if (_obj.headers_kind == ScannedValKind::Array &&
      _obj.headers_token.is_array()) {
    rfl::json::detail::ArrayCursor cur(_obj.headers_token);
    rfl::json::detail::Token entry;
    while (cur.next(entry)) {
      if (entry.is_array() && entry.count == 2U) {
        rfl::json::detail::ArrayCursor pair_cur(entry);
        rfl::json::detail::Token k_tok;
        rfl::json::detail::Token v_tok;
        if (pair_cur.next(k_tok) && pair_cur.next(v_tok) &&
            k_tok.bytes.starts_with('"') && v_tok.bytes.starts_with('"')) {
          auto k_str = k_tok.string();
          auto v_str = v_tok.string();
          if (k_str && v_str) {
            _ctx.headers.emplace_back(std::move(*k_str), std::move(*v_str));
          }
        }
      }
    }
  }

  if (_obj.trace_id_kind == ScannedValKind::String ||
      _obj.span_id_kind == ScannedValKind::String ||
      _obj.sampled_kind == ScannedValKind::Bool) {
    TraceContext tc{};
    if (_obj.trace_id_kind == ScannedValKind::String) {
      tc.trace_id = _obj.trace_id_str.str();
    }
    if (_obj.span_id_kind == ScannedValKind::String) {
      tc.span_id = _obj.span_id_str.str();
    }
    if (_obj.sampled_kind == ScannedValKind::Bool) {
      tc.sampled = _obj.sampled_val;
    }
    _ctx.trace = std::move(tc);
  }
}

/// Extracts `requestId` from an Effect control `params` JSON object token.
/// Rejects non-ID JSON values (objects, arrays, booleans) by returning
/// `std::nullopt`.
inline std::optional<RequestId> extract_nested_request_id(
    const rfl::json::detail::Token& _params_tok) {
  if (!_params_tok.is_object()) return std::nullopt;
  rfl::json::detail::ObjectCursor cur(_params_tok);
  std::string_view key;
  rfl::json::detail::Token val;
  while (cur.next(key, val)) {
    if (key == "requestId") {
      ScannedValKind kind = ScannedValKind::Absent;
      ScannedString raw_id{};
      capture_id_token(val, kind, raw_id);
      if (kind == ScannedValKind::String || kind == ScannedValKind::Number ||
          kind == ScannedValKind::Null) {
        return RequestId::from_raw(
            rfl::json::Raw::from_trusted_string(raw_id.get()));
      }
      return std::nullopt;
    }
  }
  return std::nullopt;
}

// ============================================================================
// ParsedMessage & Shared Sync / Async Frame Dispatch Engine
// ============================================================================

/// Protocol-agnostic representation of a single decoded message inside a
/// JSON frame. Produced by a protocol Codec's `parse_scanned`.
struct ParsedMessage {
  enum class Kind {
    Request,
    Ping,
    Ack,
    Interrupt,
    Eof,
    Ignored,
    Invalid,
  };

  Kind kind = Kind::Invalid;
  Context ctx{};
  /// Owned method string when unescaping was needed (kept separate so moving
  /// `ParsedMessage` into a batch vector never invalidates `ctx.method`).
  std::optional<std::string> method_owned = std::nullopt;
  /// Zero-copy slice into the input frame.
  std::optional<std::string_view> params = std::nullopt;
  /// Already-scanned subtree token into the caller's live `BoundaryBuf` so
  /// `Router::decode_params` skips Pass-1 JSON re-scanning.
  std::optional<rfl::json::detail::Token> params_token = std::nullopt;
  std::optional<RequestId> control_request_id = std::nullopt;
  std::string error_message{};
  int error_code = -32600;

  void set_method(const ScannedString& _s) {
    if (_s.owned.empty()) {
      ctx.method = _s.view;
      method_owned = std::nullopt;
    } else {
      method_owned = _s.owned;
      ctx.method = {};
    }
  }

  /// Returns a `Context` whose `method` view points safely to either the
  /// original frame buffer or `method_owned`.
  Context effective_context() const {
    Context c = ctx;
    if (method_owned.has_value()) {
      c.method = *method_owned;
    }
    return c;
  }

  std::optional<std::string_view> params_view() const noexcept {
    return params;
  }

  ScannedParams scanned_params() const noexcept {
    return ScannedParams{
        params,
        params_token.has_value() ? &*params_token : nullptr,
    };
  }
};

/// Friend bridge granting `JsonFrame.hpp` private access to `Router`'s
/// borrowed-token `dispatch_scanned` / `dispatch_async_scanned` methods
/// without exposing lifetime-sensitive `ScannedParams` on `Router`'s public
/// API.
struct JsonFrameAccess {
  template <class... WirePs>
  static Response dispatch_scanned(
      const Router<WirePs...>& _router, const Context& _ctx,
      const ScannedParams& _params,
      const typename Router<WirePs...>::ChunkEmitFn& _emit_chunk = {},
      void* const _user_data = nullptr) {
    return _router.dispatch_scanned(_ctx, _params, _emit_chunk, _user_data);
  }

  template <class... WirePs>
  static void dispatch_async_scanned(
      const Router<WirePs...>& _router, const Context& _ctx,
      const ScannedParams& _params, AsyncResponder _respond,
      const typename Router<WirePs...>::ChunkEmitFn& _emit_chunk = {},
      void* const _user_data = nullptr) {
    _router.dispatch_async_scanned(_ctx, _params, std::move(_respond),
                                   _emit_chunk, _user_data);
  }
};

template <class Codec, class... WirePs, class EmitFn>
std::optional<std::string> dispatch_parsed_sync(
    const ParsedMessage& _msg, const Router<WirePs...>& _router,
    EmitFn&& _emit) {
  switch (_msg.kind) {
    case ParsedMessage::Kind::Invalid:
      return Codec::encode_invalid_message(_msg);
    case ParsedMessage::Kind::Ignored:
      return std::nullopt;
    case ParsedMessage::Kind::Ping:
      return Codec::encode_pong();
    case ParsedMessage::Kind::Ack:
      if (_msg.control_request_id) {
        _router.notify_ack(*_msg.control_request_id);
      }
      return std::nullopt;
    case ParsedMessage::Kind::Interrupt:
      if (_msg.control_request_id) {
        _router.notify_interrupt(*_msg.control_request_id);
      }
      return std::nullopt;
    case ParsedMessage::Kind::Eof:
      _router.notify_eof();
      return std::nullopt;
    case ParsedMessage::Kind::Request: {
      const Context ctx = _msg.effective_context();
      const RequestId effective_id = ctx.id.value_or(RequestId{});
      typename Router<WirePs...>::ChunkEmitFn chunk_cb;
      if (!ctx.is_notification) {
        chunk_cb = [&](std::vector<json::Raw>&& _values) {
          if (_values.empty()) return;
          if (auto encoded =
                  Codec::encode_chunk(effective_id, std::move(_values))) {
            _emit(std::move(*encoded));
          }
        };
      }
      const Response resp = JsonFrameAccess::dispatch_scanned(
          _router, ctx, _msg.scanned_params(), chunk_cb);
      if (ctx.is_notification) {
        return std::nullopt;
      }
      return Codec::encode_response(effective_id, resp);
    }
  }
  return std::nullopt;
}

/// Shared synchronous frame dispatcher used by all JSON-based RPC protocol
/// adapters (`rfl::rpc::jsonrpc`, `rfl::rpc::effect::jsonrpc`,
/// `rfl::rpc::effect::json`).
template <class Codec, class... WirePs, class EmitFn>
void handle_json_frame(const std::string_view _frame,
                       const Router<WirePs...>& _router, EmitFn&& _emit,
                       void* const _user_data = nullptr) {
  rfl::json::detail::BoundaryBuf bounds;
  auto root = rfl::json::detail::scan(_frame, bounds, rfl::json::read_default);
  if (!root) {
    _emit(Codec::encode_parse_error(root.error().what()));
    return;
  }

  if (root->is_array()) {
    if (root->count == 0U) {
      if constexpr (Codec::empty_batch_is_error) {
        ParsedMessage bad{};
        bad.kind = ParsedMessage::Kind::Invalid;
        bad.error_message = "Invalid Request";
        bad.error_code = -32600;
        _emit(Codec::encode_invalid_message(bad));
      }
      return;
    }
    std::string batch;
    rfl::json::detail::ArrayCursor cur(*root);
    rfl::json::detail::Token item;
    while (cur.next(item)) {
      const ScannedObject scanned = scan_token_object(item);
      ParsedMessage msg{};
      Codec::parse_scanned(scanned, msg);
      msg.ctx.user_data = _user_data;
      if (auto response = dispatch_parsed_sync<Codec>(msg, _router, _emit)) {
        batch += batch.empty() ? "[" : ",";
        batch += *response;
      }
    }
    if (!batch.empty()) {
      batch.push_back(']');
      _emit(std::move(batch));
    }
    return;
  }

  const ScannedObject scanned = scan_token_object(*root);
  ParsedMessage msg{};
  Codec::parse_scanned(scanned, msg);
  msg.ctx.user_data = _user_data;
  if (auto response = dispatch_parsed_sync<Codec>(msg, _router, _emit)) {
    _emit(std::move(*response));
  }
}

/// Convenience wrapper returning a single outgoing frame string (or
/// `std::nullopt` for notifications / control frames that need no reply).
/// If a streaming handler emits multiple frames, they are joined by `'\n'`.
template <class Codec, class... WirePs>
std::optional<std::string> handle_json_frame_single(
    const std::string_view _frame, const Router<WirePs...>& _router,
    void* const _user_data = nullptr) {
  std::optional<std::string> out;
  handle_json_frame<Codec>(
      _frame, _router,
      [&](std::string _line) {
        if (!out) {
          out = std::move(_line);
        } else {
          out->push_back('\n');
          out->append(_line);
        }
      },
      _user_data);
  return out;
}

// ============================================================================
// Asynchronous Frame Dispatch Engine (Single + Mixed Sync/Async Batch Arrays)
// ============================================================================

template <class Codec>
inline std::string encode_codec_internal_error(
    const RequestId& _id, const std::string_view _message) {
  std::string scratch;
  const std::string_view safe = sanitize_utf8_view(_message, scratch);
#if RFL_HAS_EXCEPTIONS
  try {
    return Codec::encode_response(_id, Response::die(std::string(safe)));
  } catch (...) {
    ParsedMessage fallback{};
    fallback.kind = ParsedMessage::Kind::Invalid;
    fallback.ctx.id = _id;
    fallback.error_code = -32603;
    fallback.error_message = std::string(safe);
    return Codec::encode_invalid_message(fallback);
  }
#else
  return Codec::encode_response(_id, Response::die(std::string(safe)));
#endif
}

/// Scope guard guaranteeing `on_done` runs strictly once even if `emit_fn`
/// throws, without propagating exceptions out of its `noexcept` destructor
/// (SIMP-110 / SIMP-117(3)).
struct DoneGuard {
  std::function<void()>& fn;
  ~DoneGuard() noexcept {
    if (fn) {
      auto local = std::move(fn);
      fn = {};
#if RFL_HAS_EXCEPTIONS
      try {
        local();
      } catch (...) {
      }
#else
      local();
#endif
    }
  }
};

template <class Codec, class... WirePs, class EmitFn>
void dispatch_parsed_async(const ParsedMessage& _msg,
                           const Router<WirePs...>& _router, EmitFn&& _emit,
                           std::function<void()> _on_done) {
  switch (_msg.kind) {
    case ParsedMessage::Kind::Invalid: {
      DoneGuard done_guard{_on_done};
      _emit(Codec::encode_invalid_message(_msg));
      return;
    }
    case ParsedMessage::Kind::Ignored: {
      DoneGuard done_guard{_on_done};
      return;
    }
    case ParsedMessage::Kind::Ping: {
      DoneGuard done_guard{_on_done};
      if (auto pong = Codec::encode_pong()) {
        _emit(std::move(*pong));
      }
      return;
    }
    case ParsedMessage::Kind::Ack: {
      DoneGuard done_guard{_on_done};
      if (_msg.control_request_id) {
        _router.notify_ack(*_msg.control_request_id);
      }
      return;
    }
    case ParsedMessage::Kind::Interrupt: {
      DoneGuard done_guard{_on_done};
      if (_msg.control_request_id) {
        _router.notify_interrupt(*_msg.control_request_id);
      }
      return;
    }
    case ParsedMessage::Kind::Eof: {
      DoneGuard done_guard{_on_done};
      _router.notify_eof();
      return;
    }
    case ParsedMessage::Kind::Request: {
      struct SingleAsyncState {
        SingleAsyncState(std::decay_t<EmitFn> _e, std::function<void()> _done,
                         RequestId _id, const bool _notif)
            : emit_fn(std::move(_e)),
              on_done(std::move(_done)),
              effective_id(std::move(_id)),
              is_notification(_notif) {}

        std::decay_t<EmitFn> emit_fn;
        std::function<void()> on_done;
        RequestId effective_id;
        bool is_notification;
        std::atomic<bool> completed{false};
        std::mutex emit_mtx{};

        void finish_once(std::optional<std::string> _encoded) {
          if (completed.exchange(true, std::memory_order_acq_rel)) {
            return;
          }
          DoneGuard done_guard{on_done};
          if (_encoded.has_value()) {
            std::lock_guard<std::mutex> lock(emit_mtx);
            emit_fn(std::move(*_encoded));
          }
        }
      };

      DoneGuard done_guard{_on_done};
      const Context ctx = _msg.effective_context();
      auto state = std::make_shared<SingleAsyncState>(
          std::forward<EmitFn>(_emit), std::function<void()>{},
          ctx.id.value_or(RequestId{}), ctx.is_notification);

      typename Router<WirePs...>::ChunkEmitFn chunk_cb;
      if (!state->is_notification) {
        chunk_cb = [state](std::vector<json::Raw>&& _values) {
          if (_values.empty()) return;
          if (auto encoded = Codec::encode_chunk(state->effective_id,
                                                 std::move(_values))) {
            std::lock_guard<std::mutex> lock(state->emit_mtx);
            state->emit_fn(std::move(*encoded));
          }
        };
      }

      AsyncResponder on_resp = [state](Response _resp) {
        if (state->is_notification) {
          state->finish_once(std::nullopt);
        } else {
          std::optional<std::string> encoded;
#if RFL_HAS_EXCEPTIONS
          try {
            encoded = Codec::encode_response(state->effective_id, _resp);
          } catch (const std::exception& _e) {
            encoded = encode_codec_internal_error<Codec>(state->effective_id,
                                                         _e.what());
          } catch (...) {
            encoded = encode_codec_internal_error<Codec>(
                state->effective_id, "Internal error encoding response");
          }
#else
          encoded = Codec::encode_response(state->effective_id, _resp);
#endif
          state->finish_once(std::move(encoded));
        }
      };

      state->on_done = std::exchange(_on_done, {});

#if RFL_HAS_EXCEPTIONS
      try {
        JsonFrameAccess::dispatch_async_scanned(
            _router, ctx, _msg.scanned_params(), std::move(on_resp),
            std::move(chunk_cb));
      } catch (const std::exception& _e) {
        if (state->completed.load(std::memory_order_acquire)) throw;
        if (state->is_notification) {
          state->finish_once(std::nullopt);
        } else {
          state->finish_once(encode_codec_internal_error<Codec>(
              state->effective_id, _e.what()));
        }
      } catch (...) {
        if (state->completed.load(std::memory_order_acquire)) throw;
        if (state->is_notification) {
          state->finish_once(std::nullopt);
        } else {
          state->finish_once(encode_codec_internal_error<Codec>(
              state->effective_id, "Unhandled exception during dispatch"));
        }
      }
#else
      JsonFrameAccess::dispatch_async_scanned(
          _router, ctx, _msg.scanned_params(), std::move(on_resp),
          std::move(chunk_cb));
#endif
      return;
    }
  }
}

template <class Codec, class... WirePs, class EmitFn>
void dispatch_batch_async(const std::vector<ParsedMessage>& _msgs,
                          const Router<WirePs...>& _router, EmitFn&& _emit,
                          std::function<void()> _on_done) {
  DoneGuard init_done_guard{_on_done};
  if (_msgs.empty()) {
    return;
  }
  struct BatchAsyncState {
    BatchAsyncState(std::decay_t<EmitFn> _e, std::function<void()> _done,
                    const std::size_t _count)
        : emit_fn(std::move(_e)),
          on_done(std::move(_done)),
          reply_slots(_count),
          slot_done(std::make_unique<std::atomic<bool>[]>(_count)),
          remaining(_count + 1) {}

    std::decay_t<EmitFn> emit_fn;
    std::function<void()> on_done;
    std::mutex mtx{};
    std::mutex emit_mtx{};
    std::vector<std::optional<std::string>> reply_slots;
    std::unique_ptr<std::atomic<bool>[]> slot_done;
    std::atomic<std::size_t> remaining;

    void finish_slot(const std::size_t _idx,
                     std::optional<std::string> _encoded) {
      if (slot_done[_idx].exchange(true, std::memory_order_acq_rel)) {
        return;
      }
      if (_encoded.has_value()) {
        std::lock_guard<std::mutex> lock(mtx);
        reply_slots[_idx] = std::move(_encoded);
      }
      decrement_and_maybe_finalize();
    }

    void finish_dispatch() { decrement_and_maybe_finalize(); }

    void decrement_and_maybe_finalize() {
      if (remaining.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        DoneGuard done_guard{on_done};
        std::string batch;
        {
          std::lock_guard<std::mutex> lock(mtx);
          for (auto& slot : reply_slots) {
            if (slot.has_value()) {
              batch += batch.empty() ? "[" : ",";
              batch += *slot;
            }
          }
        }
        if (!batch.empty()) {
          batch.push_back(']');
          {
            std::lock_guard<std::mutex> lock(emit_mtx);
            emit_fn(std::move(batch));
          }
        }
      }
    }
  };

  auto state = std::make_shared<BatchAsyncState>(
      std::forward<EmitFn>(_emit), std::function<void()>{}, _msgs.size());
  state->on_done = std::exchange(_on_done, {});

  std::size_t dispatched = 0U;
  struct BatchDispatchGuard {
    std::shared_ptr<BatchAsyncState>& state;
    const std::size_t total;
    std::size_t& dispatched;
    bool completed = false;
    ~BatchDispatchGuard() noexcept {
      if (!completed) {
#if RFL_HAS_EXCEPTIONS
        try {
          for (std::size_t j = dispatched; j < total; ++j) {
            state->finish_slot(j, std::nullopt);
          }
          state->finish_dispatch();
        } catch (...) {
          // Never propagate out of a noexcept destructor (SIMP-104).
        }
#else
        for (std::size_t j = dispatched; j < total; ++j) {
          state->finish_slot(j, std::nullopt);
        }
        state->finish_dispatch();
#endif
      }
    }
  } dispatch_guard{state, _msgs.size(), dispatched, false};

  for (std::size_t i = 0; i < _msgs.size(); ++i) {
    const ParsedMessage& msg = _msgs[i];
    switch (msg.kind) {
      case ParsedMessage::Kind::Invalid:
        state->finish_slot(i, Codec::encode_invalid_message(msg));
        break;
      case ParsedMessage::Kind::Ignored:
        state->finish_slot(i, std::nullopt);
        break;
      case ParsedMessage::Kind::Ping:
        state->finish_slot(i, Codec::encode_pong());
        break;
      case ParsedMessage::Kind::Ack:
        if (msg.control_request_id) {
          _router.notify_ack(*msg.control_request_id);
        }
        state->finish_slot(i, std::nullopt);
        break;
      case ParsedMessage::Kind::Interrupt:
        if (msg.control_request_id) {
          _router.notify_interrupt(*msg.control_request_id);
        }
        state->finish_slot(i, std::nullopt);
        break;
      case ParsedMessage::Kind::Eof:
        _router.notify_eof();
        state->finish_slot(i, std::nullopt);
        break;
      case ParsedMessage::Kind::Request: {
        const Context ctx = msg.effective_context();
        const RequestId effective_id = ctx.id.value_or(RequestId{});
        const bool is_notif = ctx.is_notification;
        typename Router<WirePs...>::ChunkEmitFn chunk_cb;
        if (!is_notif) {
          chunk_cb = [state, effective_id](std::vector<json::Raw>&& _values) {
            if (_values.empty()) return;
            if (auto encoded =
                    Codec::encode_chunk(effective_id, std::move(_values))) {
              std::lock_guard<std::mutex> lock(state->emit_mtx);
              state->emit_fn(std::move(*encoded));
            }
          };
        }
        auto on_resp = [state, i, effective_id, is_notif](Response _resp) {
          if (is_notif) {
            state->finish_slot(i, std::nullopt);
          } else {
            std::optional<std::string> encoded;
#if RFL_HAS_EXCEPTIONS
            try {
              encoded = Codec::encode_response(effective_id, _resp);
            } catch (const std::exception& _e) {
              encoded = encode_codec_internal_error<Codec>(effective_id,
                                                           _e.what());
            } catch (...) {
              encoded = encode_codec_internal_error<Codec>(
                  effective_id, "Internal error encoding response");
            }
#else
            encoded = Codec::encode_response(effective_id, _resp);
#endif
            state->finish_slot(i, std::move(encoded));
          }
        };
#if RFL_HAS_EXCEPTIONS
        try {
          JsonFrameAccess::dispatch_async_scanned(
              _router, ctx, msg.scanned_params(), std::move(on_resp),
              std::move(chunk_cb));
        } catch (const std::exception& _e) {
          if (state->slot_done[i].load(std::memory_order_acquire)) throw;
          if (is_notif) {
            state->finish_slot(i, std::nullopt);
          } else {
            state->finish_slot(
                i, encode_codec_internal_error<Codec>(effective_id, _e.what()));
          }
        } catch (...) {
          if (state->slot_done[i].load(std::memory_order_acquire)) throw;
          if (is_notif) {
            state->finish_slot(i, std::nullopt);
          } else {
            state->finish_slot(
                i, encode_codec_internal_error<Codec>(
                       effective_id, "Unhandled exception during dispatch"));
          }
        }
#else
        JsonFrameAccess::dispatch_async_scanned(
            _router, ctx, msg.scanned_params(), std::move(on_resp),
            std::move(chunk_cb));
#endif
        break;
      }
    }
    dispatched = i + 1U;
  }

  dispatch_guard.completed = true;
  state->finish_dispatch();
}

/// Shared asynchronous frame dispatcher supporting single sync/async requests,
/// notifications, and mixed sync/async batch arrays with preserved response
/// order.
template <class Codec, class... WirePs, class EmitFn>
void handle_json_frame_async(const std::string_view _frame,
                             const Router<WirePs...>& _router, EmitFn&& _emit,
                             std::function<void()> _on_done = {},
                             void* const _user_data = nullptr) {
  rfl::json::detail::BoundaryBuf bounds;
  auto root = rfl::json::detail::scan(_frame, bounds, rfl::json::read_default);
  if (!root) {
    DoneGuard done_guard{_on_done};
    _emit(Codec::encode_parse_error(root.error().what()));
    return;
  }

  if (root->is_array()) {
    if (root->count == 0U) {
      DoneGuard done_guard{_on_done};
      if constexpr (Codec::empty_batch_is_error) {
        ParsedMessage bad{};
        bad.kind = ParsedMessage::Kind::Invalid;
        bad.error_message = "Invalid Request";
        bad.error_code = -32600;
        _emit(Codec::encode_invalid_message(bad));
      }
      return;
    }
    std::vector<ParsedMessage> msgs;
    msgs.reserve(root->count);
    rfl::json::detail::ArrayCursor cur(*root);
    rfl::json::detail::Token item;
    while (cur.next(item)) {
      const ScannedObject scanned = scan_token_object(item);
      ParsedMessage msg{};
      Codec::parse_scanned(scanned, msg);
      msg.ctx.user_data = _user_data;
      msgs.push_back(std::move(msg));
    }
    dispatch_batch_async<Codec>(msgs, _router, std::forward<EmitFn>(_emit),
                                std::move(_on_done));
    return;
  }

  const ScannedObject scanned = scan_token_object(*root);
  ParsedMessage msg{};
  Codec::parse_scanned(scanned, msg);
  msg.ctx.user_data = _user_data;
  dispatch_parsed_async<Codec>(msg, _router, std::forward<EmitFn>(_emit),
                               std::move(_on_done));
}

}  // namespace rfl::rpc::internal

#endif
