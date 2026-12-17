#ifndef RFL_RPC_JSONRPC_HPP_
#define RFL_RPC_JSONRPC_HPP_

#include <concepts>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../Result.hpp"
#include "../json/Raw.hpp"
#include "../json/read.hpp"
#include "../json/write.hpp"
#include "Router.hpp"
#include "Types.hpp"
#include "internal/JsonFrame.hpp"

namespace rfl::rpc::jsonrpc {

/// Standard JSON-RPC 2.0 error codes.
inline constexpr int kParseError = -32700;
inline constexpr int kInvalidRequest = -32600;
inline constexpr int kMethodNotFound = -32601;
inline constexpr int kInvalidParams = -32602;
inline constexpr int kInternalError = -32603;
inline constexpr int kDefaultAppError = -32000;

/// Standard untagged JSON-RPC 2.0 error (`code`, `message`, optional raw JSON
/// `data`). Can be returned directly from handlers, `Outcome`,
/// `on_decode_error`, `on_exception<Ex>`, `before_dispatch`, or async
/// `respond(...)` without wrapping `data` in a `_tag` object.
using Error = rfl::rpc::RpcError;

/// Decoded JSON-RPC 2.0 `error` object (`{ code, message, data? }`).
struct ErrorObject {
  int code = kInternalError;
  std::string message{};
  std::optional<rfl::json::Raw> data = std::nullopt;

  bool operator==(const ErrorObject&) const = default;
};

/// Creates a standard JSON-RPC 2.0 error `Response` with no `data` member
/// (preserves `code == 0` verbatim).
inline Response error(const int _code, std::string _message) {
  return Response::error(_code, std::move(_message));
}

/// Creates a standard JSON-RPC 2.0 error `Response` with an untagged `data`
/// payload (JSON string, number, object, array, `rfl::json::Raw`, or omitted
/// when `std::nullopt`).
template <class... WirePs, class Data>
Response error(const int _code, std::string _message, const Data& _data) {
  return Response::error(
      _code, std::move(_message),
      rpc::internal::serialize_untagged_data<WirePs...>(_data));
}

/// High-level classification of an incoming JSON-RPC 2.0 frame for
/// bidirectional peers (which both send requests and receive responses).
enum class PeerMessageKind {
  Request,
  Notification,
  Response,
  Batch,
  Invalid,
};

/// Decoded JSON-RPC 2.0 response frame (`result` or `error`).
///
/// `has_result` explicitly distinguishes `"result": null` (`has_result == true`,
/// `result->str() == "null"`) from an error response (`has_result == false`).
struct ParsedResponse {
  RequestId id{};
  std::optional<rfl::json::Raw> result = std::nullopt;
  std::optional<ErrorObject> error = std::nullopt;
  bool has_result = false;

  /// Deserializes `result` into a typed C++ value `T` with optional `WirePs...`.
  template <class T, class... WirePs>
  Result<T> result_as() const {
    if (!has_result || !result.has_value()) {
      return rfl::error("JSON-RPC response does not contain a result");
    }
    return rfl::json::read<T, WirePs...>(result->str());
  }
};

namespace internal {

struct Codec {
  static constexpr bool empty_batch_is_error = true;

  static rpc::internal::ScanStatus parse_scanned(
      const rpc::internal::ScannedObject& _obj,
      rpc::internal::ParsedMessage& _out) {
    using rpc::internal::ParsedMessage;
    using rpc::internal::ScannedValKind;
    using rpc::internal::ScanStatus;

    _out = ParsedMessage{};
    if (!_obj.is_object) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Invalid Request";
      _out.error_code = kInvalidRequest;
      return ScanStatus::Ok;
    }

    if (_obj.id_kind == ScannedValKind::Absent) {
      _out.ctx.is_notification = true;
    } else if (_obj.id_kind == ScannedValKind::String ||
               _obj.id_kind == ScannedValKind::IntNumber ||
               _obj.id_kind == ScannedValKind::Null) {
      _out.ctx.id = RequestId::from_raw(
          rfl::json::Raw::from_trusted_string(_obj.id_raw));
    } else {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message =
          "Invalid Request: id must be string, number, or null";
      _out.error_code = kInvalidRequest;
      return ScanStatus::Ok;
    }

    if (_obj.jsonrpc_kind != ScannedValKind::String ||
        _obj.jsonrpc_str != "2.0") {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Invalid Request: expected jsonrpc \"2.0\"";
      _out.error_code = kInvalidRequest;
      return ScanStatus::Ok;
    }

    if (_obj.method_kind != ScannedValKind::String) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Invalid Request: missing string method";
      _out.error_code = kInvalidRequest;
      return ScanStatus::Ok;
    }

    // JSON-RPC 2.0 §4.2: if present, `params` MUST be a structured value
    // (object or array).
    if (_obj.params_kind != ScannedValKind::Absent) {
      if (_obj.params_kind != ScannedValKind::Object &&
          _obj.params_kind != ScannedValKind::Array) {
        _out.kind = ParsedMessage::Kind::Invalid;
        _out.error_message =
            "Invalid Request: params must be an object or array";
        _out.error_code = kInvalidRequest;
        return ScanStatus::Ok;
      }
      _out.params = _obj.params_raw;
    }

    _out.kind = ParsedMessage::Kind::Request;
    _out.ctx.method = _obj.method_str;
    return ScanStatus::Ok;
  }

  static rpc::internal::ParsedMessage parse_object(
      const rfl::json::internal::JsonDomNode* _val) {
    using rpc::internal::dom_obj_get;
    using rpc::internal::ParsedMessage;
    ParsedMessage out{};
    if (!_val || !_val->is_obj()) {
      out.kind = ParsedMessage::Kind::Invalid;
      out.error_message = "Invalid Request";
      out.error_code = kInvalidRequest;
      return out;
    }

    const auto* id_val = dom_obj_get(_val, "id");
    if (id_val) {
      if (!id_val->is_str() && !id_val->is_num() && !id_val->is_null()) {
        out.kind = ParsedMessage::Kind::Invalid;
        out.error_message =
            "Invalid Request: id must be string, number, or null";
        out.error_code = kInvalidRequest;
        return out;
      }
      out.ctx.id = rpc::internal::extract_request_id(id_val);
    } else {
      out.ctx.is_notification = true;
    }

    const auto ver =
        rpc::internal::extract_string_view(dom_obj_get(_val, "jsonrpc"));
    if (!ver || *ver != "2.0") {
      out.kind = ParsedMessage::Kind::Invalid;
      out.error_message = "Invalid Request: expected jsonrpc \"2.0\"";
      out.error_code = kInvalidRequest;
      return out;
    }

    const auto method =
        rpc::internal::extract_string_view(dom_obj_get(_val, "method"));
    if (!method) {
      out.kind = ParsedMessage::Kind::Invalid;
      out.error_message = "Invalid Request: missing string method";
      out.error_code = kInvalidRequest;
      return out;
    }

    const auto* params_val = dom_obj_get(_val, "params");
    if (params_val) {
      if (!params_val->is_obj() && !params_val->is_arr()) {
        out.kind = ParsedMessage::Kind::Invalid;
        out.error_message =
            "Invalid Request: params must be an object or array";
        out.error_code = kInvalidRequest;
        return out;
      }
      out.params_owned = rpc::internal::extract_raw_json(params_val);
    }

    out.kind = ParsedMessage::Kind::Request;
    out.ctx.method = *method;
    return out;
  }

  static std::string encode_parse_error(const std::string_view _msg) {
    return rpc::internal::write_jsonrpc_error(
        "null", kParseError, "Parse error: " + std::string(_msg), std::nullopt);
  }

  static std::string encode_invalid_message(
      const rpc::internal::ParsedMessage& _msg) {
    const std::string_view id_sv = _msg.ctx.id
                                       ? std::string_view(_msg.ctx.id->str())
                                       : std::string_view("null");
    const std::string_view message =
        _msg.error_message.empty() ? std::string_view("Invalid Request")
                                   : std::string_view(_msg.error_message);
    return rpc::internal::write_jsonrpc_error(id_sv, _msg.error_code, message,
                                              std::nullopt);
  }

  static std::string encode_response(const RequestId& _id,
                                     const Response& _resp) {
    return std::visit(
        [&]<class T>(const T& _body) -> std::string {
          if constexpr (std::same_as<T, Response::Success>) {
            return rpc::internal::write_jsonrpc_result(_id.str(),
                                                       _body.value.str());
          } else if constexpr (std::same_as<T, Response::Failure>) {
            const int code =
                _body.failure.has_code ? _body.failure.code : kDefaultAppError;
            return rpc::internal::write_jsonrpc_error(
                _id.str(), code, _body.failure.message, _body.failure.error);
          } else {
            return rpc::internal::write_jsonrpc_error(
                _id.str(), _body.defect.code, _body.defect.message,
                std::nullopt);
          }
        },
        _resp.body);
  }
};

inline bool is_valid_id_kind(const rpc::internal::ScannedValKind _k) noexcept {
  using rpc::internal::ScannedValKind;
  return _k == ScannedValKind::String || _k == ScannedValKind::IntNumber ||
         _k == ScannedValKind::Null;
}

inline bool is_valid_id_val(
    const rfl::json::internal::JsonDomNode* _v) noexcept {
  return _v && (_v->is_str() || _v->is_num() || _v->is_null());
}

inline PeerMessageKind classify_frame_dom_fallback(
    const std::string_view _frame) {
  using rpc::internal::dom_obj_get;
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  if (!rfl::json::internal::parse_json_dom(_frame, 0, doc, err_msg)) {
    return PeerMessageKind::Invalid;
  }
  const auto* root = doc.root;
  if (!root) return PeerMessageKind::Invalid;
  if (root->is_arr()) {
    return root->arr_size() > 0U ? PeerMessageKind::Batch
                                 : PeerMessageKind::Invalid;
  }
  if (!root->is_obj()) return PeerMessageKind::Invalid;

  const auto ver =
      rpc::internal::extract_string_view(dom_obj_get(root, "jsonrpc"));
  if (!ver || *ver != "2.0") return PeerMessageKind::Invalid;

  const auto* method_val = dom_obj_get(root, "method");
  const auto* result_val = dom_obj_get(root, "result");
  const auto* error_val = dom_obj_get(root, "error");
  const auto* id_val = dom_obj_get(root, "id");

  if (method_val) {
    if (!method_val->is_str() || result_val || error_val) {
      return PeerMessageKind::Invalid;
    }
    const auto* params_val = dom_obj_get(root, "params");
    if (params_val && !params_val->is_obj() && !params_val->is_arr()) {
      return PeerMessageKind::Invalid;
    }
    if (!id_val) return PeerMessageKind::Notification;
    return is_valid_id_val(id_val) ? PeerMessageKind::Request
                                   : PeerMessageKind::Invalid;
  }

  if (!is_valid_id_val(id_val)) return PeerMessageKind::Invalid;
  const bool has_res = (result_val != nullptr);
  const bool has_err = (error_val != nullptr);
  if (has_res == has_err) return PeerMessageKind::Invalid;
  if (has_err && !error_val->is_obj()) return PeerMessageKind::Invalid;
  return PeerMessageKind::Response;
}

inline Result<ParsedResponse> decode_response_dom_fallback(
    const std::string_view _frame) {
  using rpc::internal::dom_obj_get;
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  if (!rfl::json::internal::parse_json_dom(_frame, 0, doc, err_msg)) {
    return rfl::error("Parse error: " +
                      (err_msg.empty() ? std::string("invalid JSON")
                                       : std::move(err_msg)));
  }
  const auto* root = doc.root;
  if (!root || !root->is_obj()) {
    return rfl::error("Invalid JSON-RPC response: expected a JSON object");
  }
  const auto ver =
      rpc::internal::extract_string_view(dom_obj_get(root, "jsonrpc"));
  if (!ver || *ver != "2.0") {
    return rfl::error(
        "Invalid JSON-RPC response: expected jsonrpc \"2.0\"");
  }
  if (dom_obj_get(root, "method")) {
    return rfl::error(
        "Invalid JSON-RPC response: unexpected 'method' field");
  }
  const auto* id_val = dom_obj_get(root, "id");
  if (!is_valid_id_val(id_val)) {
    return rfl::error(
        "Invalid JSON-RPC response: missing or invalid 'id' field");
  }
  auto id_opt = rpc::internal::extract_request_id(id_val);
  if (!id_opt) {
    return rfl::error("Invalid JSON-RPC response: failed to capture 'id'");
  }

  const auto* result_val = dom_obj_get(root, "result");
  const auto* error_val = dom_obj_get(root, "error");
  if (result_val && error_val) {
    return rfl::error(
        "Invalid JSON-RPC response: cannot contain both 'result' and 'error'");
  }
  if (!result_val && !error_val) {
    return rfl::error(
        "Invalid JSON-RPC response: missing 'result' or 'error'");
  }

  ParsedResponse out{};
  out.id = std::move(*id_opt);
  if (result_val) {
    auto raw_res = rpc::internal::extract_raw_json(result_val);
    if (!raw_res) {
      return rfl::error(
          "Invalid JSON-RPC response: failed to serialize 'result'");
    }
    out.has_result = true;
    out.result = rfl::json::Raw::from_trusted_string(std::move(*raw_res));
    return out;
  }

  if (!error_val->is_obj()) {
    return rfl::error(
        "Invalid JSON-RPC response: 'error' must be a JSON object");
  }
  auto err_raw = rpc::internal::extract_raw_json(error_val);
  if (!err_raw) {
    return rfl::error(
        "Invalid JSON-RPC response: failed to serialize 'error'");
  }
  auto decoded_err = rfl::json::read<ErrorObject>(*err_raw);
  if (!decoded_err) {
    return rfl::error("Invalid JSON-RPC response error object: " +
                      decoded_err.error().what());
  }
  out.error = std::move(*decoded_err);
  return out;
}

}  // namespace internal

/// Encodes an RPC `Response` as a JSON-RPC 2.0 response frame in a single pass.
inline std::string encode_response(const RequestId& _id,
                                   const Response& _resp) {
  return internal::Codec::encode_response(_id, _resp);
}

/// Combines pre-encoded JSON-RPC frames into a JSON-RPC 2.0 batch array
/// `[frame1,frame2,...]`.
inline std::string encode_batch(const std::span<const std::string> _frames) {
  std::size_t total = 2;
  for (const auto& f : _frames) {
    total += f.size() + 1;
  }
  std::string out;
  out.reserve(total);
  out.push_back('[');
  for (std::size_t i = 0; i < _frames.size(); ++i) {
    if (i > 0) out.push_back(',');
    out.append(_frames[i]);
  }
  out.push_back(']');
  return out;
}

inline std::string encode_batch(
    const std::initializer_list<std::string_view> _frames) {
  std::size_t total = 2;
  for (const auto f : _frames) {
    total += f.size() + 1;
  }
  std::string out;
  out.reserve(total);
  out.push_back('[');
  std::size_t i = 0;
  for (const auto f : _frames) {
    if (i++ > 0) out.push_back(',');
    out.append(f);
  }
  out.push_back(']');
  return out;
}

/// Handles one JSON-RPC 2.0 frame (single request, notification, or batch
/// array) synchronously and returns the encoded JSON response, or
/// `std::nullopt` if no response is required.
template <class... WirePs>
std::optional<std::string> handle_frame(const std::string_view _frame,
                                        const Router<WirePs...>& _router,
                                        void* const _user_data = nullptr) {
  return rpc::internal::handle_json_frame_single<internal::Codec>(
      _frame, _router, _user_data);
}

/// Handles one JSON-RPC 2.0 frame synchronously and invokes `_emit` for the
/// outgoing JSON response frame, if any.
template <class... WirePs, class EmitFn>
  requires std::invocable<EmitFn&, std::string>
void handle_frame(const std::string_view _frame,
                  const Router<WirePs...>& _router, EmitFn&& _emit,
                  void* const _user_data = nullptr) {
  rpc::internal::handle_json_frame<internal::Codec>(
      _frame, _router, std::forward<EmitFn>(_emit), _user_data);
}

/// Handles one JSON-RPC 2.0 frame asynchronously (supporting single sync,
/// single async, notifications, and mixed sync/async batch arrays with
/// preserved response order). Invokes `_emit` when the response frame is ready
/// and `_on_done` (if provided) once all entries complete.
template <class... WirePs, class EmitFn>
  requires std::invocable<EmitFn&, std::string>
void handle_frame_async(const std::string_view _frame,
                        const Router<WirePs...>& _router, EmitFn&& _emit,
                        std::function<void()> _on_done = {},
                        void* const _user_data = nullptr) {
  rpc::internal::handle_json_frame_async<internal::Codec>(
      _frame, _router, std::forward<EmitFn>(_emit), std::move(_on_done),
      _user_data);
}

/// Encodes an outgoing JSON-RPC 2.0 request without a `params` member.
inline std::string encode_request(const RequestId& _id,
                                  const std::string_view _method) {
  return rpc::internal::write_jsonrpc_request(_id.str(), _method, std::nullopt);
}

/// Encodes an outgoing JSON-RPC 2.0 request. Omits `params` when `Payload` is
/// `rfl::Nothing`.
template <class... WirePs, class Payload>
std::string encode_request(const RequestId& _id, const std::string_view _method,
                           const Payload& _payload) {
  if constexpr (std::same_as<std::remove_cvref_t<Payload>, Nothing>) {
    return rpc::internal::write_jsonrpc_request(_id.str(), _method,
                                                std::nullopt);
  } else {
    return rpc::internal::write_jsonrpc_request_value<WirePs...>(
        _id.str(), _method, _payload);
  }
}

/// Encodes an outgoing JSON-RPC 2.0 notification (no `id`, no `params`).
inline std::string encode_notification(const std::string_view _method) {
  return rpc::internal::write_jsonrpc_request(std::nullopt, _method,
                                              std::nullopt);
}

/// Encodes an outgoing JSON-RPC 2.0 notification (no `id`). Omits `params`
/// when `Payload` is `rfl::Nothing`.
template <class... WirePs, class Payload>
std::string encode_notification(const std::string_view _method,
                                const Payload& _payload) {
  if constexpr (std::same_as<std::remove_cvref_t<Payload>, Nothing>) {
    return rpc::internal::write_jsonrpc_request(std::nullopt, _method,
                                                std::nullopt);
  } else {
    return rpc::internal::write_jsonrpc_request_value<WirePs...>(
        std::nullopt, _method, _payload);
  }
}

/// Classifies an incoming JSON-RPC 2.0 frame for bidirectional peers without
/// building a DOM on the fast path.
inline PeerMessageKind classify_frame(const std::string_view _frame) {
  using rpc::internal::ScannedObject;
  using rpc::internal::ScannedValKind;
  using rpc::internal::ScanStatus;

  ScannedObject obj{};
  bool is_array = false;
  bool empty_array = false;
  if (rpc::internal::scan_single_frame_root(_frame, obj, is_array,
                                            empty_array) != ScanStatus::Ok) {
    return internal::classify_frame_dom_fallback(_frame);
  }
  if (is_array) {
    return empty_array ? PeerMessageKind::Invalid : PeerMessageKind::Batch;
  }
  if (!obj.is_object) return PeerMessageKind::Invalid;
  if (obj.jsonrpc_kind != ScannedValKind::String || obj.jsonrpc_str != "2.0") {
    return PeerMessageKind::Invalid;
  }

  if (obj.method_kind != ScannedValKind::Absent) {
    if (obj.method_kind != ScannedValKind::String ||
        obj.result_kind != ScannedValKind::Absent ||
        obj.error_kind != ScannedValKind::Absent) {
      return PeerMessageKind::Invalid;
    }
    if (obj.params_kind != ScannedValKind::Absent &&
        obj.params_kind != ScannedValKind::Object &&
        obj.params_kind != ScannedValKind::Array) {
      return PeerMessageKind::Invalid;
    }
    if (obj.id_kind == ScannedValKind::Absent) {
      return PeerMessageKind::Notification;
    }
    return internal::is_valid_id_kind(obj.id_kind) ? PeerMessageKind::Request
                                                   : PeerMessageKind::Invalid;
  }

  if (!internal::is_valid_id_kind(obj.id_kind)) {
    return PeerMessageKind::Invalid;
  }
  const bool has_res = (obj.result_kind != ScannedValKind::Absent);
  const bool has_err = (obj.error_kind != ScannedValKind::Absent);
  if (has_res == has_err) return PeerMessageKind::Invalid;
  if (has_err && obj.error_kind != ScannedValKind::Object) {
    return PeerMessageKind::Invalid;
  }
  return PeerMessageKind::Response;
}

/// Decodes a JSON-RPC 2.0 response frame (`result` or `error`), preserving
/// `"result": null` faithfully via `ParsedResponse::has_result`.
inline Result<ParsedResponse> decode_response(const std::string_view _frame) {
  using rpc::internal::ScannedObject;
  using rpc::internal::ScannedValKind;
  using rpc::internal::ScanStatus;

  ScannedObject obj{};
  bool is_array = false;
  bool empty_array = false;
  if (rpc::internal::scan_single_frame_root(_frame, obj, is_array,
                                            empty_array) != ScanStatus::Ok) {
    return internal::decode_response_dom_fallback(_frame);
  }
  if (is_array || !obj.is_object) {
    return rfl::error("Invalid JSON-RPC response: expected a JSON object");
  }
  if (obj.jsonrpc_kind != ScannedValKind::String || obj.jsonrpc_str != "2.0") {
    return rfl::error(
        "Invalid JSON-RPC response: expected jsonrpc \"2.0\"");
  }
  if (obj.method_kind != ScannedValKind::Absent) {
    return rfl::error(
        "Invalid JSON-RPC response: unexpected 'method' field");
  }
  if (!internal::is_valid_id_kind(obj.id_kind)) {
    return rfl::error(
        "Invalid JSON-RPC response: missing or invalid 'id' field");
  }

  const bool has_res = (obj.result_kind != ScannedValKind::Absent);
  const bool has_err = (obj.error_kind != ScannedValKind::Absent);
  if (has_res && has_err) {
    return rfl::error(
        "Invalid JSON-RPC response: cannot contain both 'result' and 'error'");
  }
  if (!has_res && !has_err) {
    return rfl::error(
        "Invalid JSON-RPC response: missing 'result' or 'error'");
  }

  ParsedResponse out{};
  out.id =
      RequestId::from_raw(rfl::json::Raw::from_trusted_string(obj.id_raw));
  if (has_res) {
    out.has_result = true;
    out.result = rfl::json::Raw::from_trusted_string(obj.result_raw);
    return out;
  }

  if (obj.error_kind != ScannedValKind::Object) {
    return rfl::error(
        "Invalid JSON-RPC response: 'error' must be a JSON object");
  }
  auto decoded_err = rfl::json::read<ErrorObject>(obj.error_raw);
  if (!decoded_err) {
    return rfl::error("Invalid JSON-RPC response error object: " +
                      decoded_err.error().what());
  }
  out.error = std::move(*decoded_err);
  return out;
}

}  // namespace rfl::rpc::jsonrpc

#endif
