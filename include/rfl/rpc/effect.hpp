#ifndef RFL_RPC_EFFECT_HPP_
#define RFL_RPC_EFFECT_HPP_

#include <concepts>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "../Literal.hpp"
#include "../Rename.hpp"
#include "../internal/StringLiteral.hpp"
#include "../json/Raw.hpp"
#include "../json/write.hpp"
#include "Router.hpp"
#include "Types.hpp"
#include "internal/JsonFrame.hpp"

namespace rfl::rpc::effect {

namespace internal {

using Version = rfl::Literal<"2.0">;

template <rfl::internal::StringLiteral Name>
using Tag = rfl::Rename<"_tag", rfl::Literal<Name>>;

/// Effect's encoded `Schema.Defect` payload (`{ name, message }`).
struct EncodedDefect {
  std::string name{"Error"};
  std::string message{};
};

/// Effect's `Cause` reason entries (`Fail`, `Die`, `Interrupt`).
struct FailReason {
  Tag<"Fail"> tag{};
  rfl::json::Raw error{};
};

struct DieReason {
  Tag<"Die"> tag{};
  EncodedDefect defect{};
};

struct InterruptReason {
  Tag<"Interrupt"> tag{};
  std::optional<std::int64_t> fiberId = std::nullopt;
};

// ---------------------------------------------------------------------------
// Effect JSON-RPC 2.0 dialect (`RpcSerialization.layerJsonRpc` / `layerNdJsonRpc`)
// ---------------------------------------------------------------------------

struct JsonRpcResultResponse {
  Version jsonrpc{};
  rfl::json::Raw id{};
  rfl::json::Raw result{};
};

struct JsonRpcChunkResponse {
  Version jsonrpc{};
  bool chunk = true;
  rfl::json::Raw id{};
  std::vector<rfl::json::Raw> result{};
};

template <class Reason>
struct JsonRpcCauseError {
  Tag<"Cause"> tag{};
  int code = 0;
  std::string message{};
  std::vector<Reason> data{};
};

template <class Reason>
struct JsonRpcErrorResponse {
  Version jsonrpc{};
  rfl::json::Raw id{};
  JsonRpcCauseError<Reason> error{};
};

struct JsonRpcProtocolDefect {
  Tag<"Defect"> tag{};
  int code = 1;
  std::string message{"A defect occurred"};
  EncodedDefect data{};
};

struct JsonRpcProtocolDefectResponse {
  Version jsonrpc{};
  int id = -32603;
  JsonRpcProtocolDefect error{};
};

struct JsonRpcControl {
  Version jsonrpc{};
  std::string method{};
};

struct JsonRpcControlWithIdParams {
  rfl::json::Raw requestId{};
};

struct JsonRpcControlWithId {
  Version jsonrpc{};
  std::string method{};
  JsonRpcControlWithIdParams params{};
};

struct JsonRpcRequestEnvelope {
  Version jsonrpc{};
  std::optional<rfl::json::Raw> id = std::nullopt;
  std::string method{};
  rfl::json::Raw params{};
};

inline constexpr std::string_view kControlPrefix = "@effect/rpc/";

struct JsonRpcCodec {
  static constexpr bool empty_batch_is_error = false;

  static rpc::internal::ScanStatus parse_scanned(
      const rpc::internal::ScannedObject& _obj,
      rpc::internal::ParsedMessage& _out) {
    using rpc::internal::ParsedMessage;
    using rpc::internal::ScannedValKind;
    using rpc::internal::ScanStatus;

    _out = ParsedMessage{};
    if (!_obj.is_object) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Expected a JSON object";
      return ScanStatus::Ok;
    }

    if (_obj.method_kind != ScannedValKind::String) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Expected a request";
      return ScanStatus::Ok;
    }

    if (_obj.id_kind == ScannedValKind::Other) {
      return ScanStatus::Fallback;
    }

    const bool has_non_null_id = (_obj.id_kind == ScannedValKind::String ||
                                  _obj.id_kind == ScannedValKind::IntNumber);

    if (!has_non_null_id && _obj.method_str.starts_with(kControlPrefix)) {
      const std::string_view ctrl = _obj.method_str.substr(kControlPrefix.size());
      if (ctrl == "Ping") {
        _out.kind = ParsedMessage::Kind::Ping;
        return ScanStatus::Ok;
      }
      if (ctrl == "Interrupt" || ctrl == "Ack") {
        if (_obj.params_kind == ScannedValKind::Object) {
          if (rpc::internal::extract_nested_request_id(
                  _obj.params_raw, _out.control_request_id) != ScanStatus::Ok) {
            return ScanStatus::Fallback;
          }
        }
        _out.kind = (ctrl == "Interrupt") ? ParsedMessage::Kind::Interrupt
                                          : ParsedMessage::Kind::Ack;
        return ScanStatus::Ok;
      }
      if (ctrl == "Eof") {
        _out.kind = ParsedMessage::Kind::Eof;
        return ScanStatus::Ok;
      }
      _out.kind = ParsedMessage::Kind::Ignored;
      return ScanStatus::Ok;
    }

    _out.kind = ParsedMessage::Kind::Request;
    _out.ctx.method = _obj.method_str;
    if (_obj.id_kind != ScannedValKind::Absent) {
      _out.ctx.id = RequestId::from_raw(
          rfl::json::Raw::from_trusted_string(_obj.id_raw));
    } else {
      _out.ctx.is_notification = true;
    }
    if (_obj.params_kind != ScannedValKind::Absent) {
      _out.params = _obj.params_raw;
    }
    rpc::internal::extract_effect_metadata_scanned(_obj, _out.ctx);
    return ScanStatus::Ok;
  }

  static rpc::internal::ParsedMessage parse_object(
      const rfl::json::internal::JsonDomNode* _val) {
    using rpc::internal::dom_obj_get;
    using rpc::internal::ParsedMessage;
    ParsedMessage out{};
    if (!_val || !_val->is_obj()) {
      out.kind = ParsedMessage::Kind::Invalid;
      out.error_message = "Expected a JSON object";
      return out;
    }

    const auto method =
        rpc::internal::extract_string_view(dom_obj_get(_val, "method"));
    if (!method) {
      out.kind = ParsedMessage::Kind::Invalid;
      out.error_message = "Expected a request";
      return out;
    }

    const auto* id_val = dom_obj_get(_val, "id");
    const bool has_non_null_id = id_val && !id_val->is_null();

    if (!has_non_null_id && method->starts_with(kControlPrefix)) {
      const std::string_view ctrl = method->substr(kControlPrefix.size());
      if (ctrl == "Ping") {
        out.kind = ParsedMessage::Kind::Ping;
        return out;
      }
      const auto* params_val = dom_obj_get(_val, "params");
      const auto* req_id_val = (params_val && params_val->is_obj())
                                   ? dom_obj_get(params_val, "requestId")
                                   : nullptr;
      if (ctrl == "Interrupt") {
        out.kind = ParsedMessage::Kind::Interrupt;
        out.control_request_id = rpc::internal::extract_request_id(req_id_val);
        return out;
      }
      if (ctrl == "Ack") {
        out.kind = ParsedMessage::Kind::Ack;
        out.control_request_id = rpc::internal::extract_request_id(req_id_val);
        return out;
      }
      if (ctrl == "Eof") {
        out.kind = ParsedMessage::Kind::Eof;
        return out;
      }
      out.kind = ParsedMessage::Kind::Ignored;
      return out;
    }

    out.kind = ParsedMessage::Kind::Request;
    out.ctx.method = *method;
    if (id_val) {
      out.ctx.id = rpc::internal::extract_request_id(id_val);
    } else {
      out.ctx.is_notification = true;
    }
    out.params_owned = rpc::internal::extract_raw_json(dom_obj_get(_val, "params"));
    rpc::internal::extract_effect_metadata(_val, out.ctx);
    return out;
  }

  static std::string encode_protocol_defect(std::string _message) {
    return rfl::json::write(JsonRpcProtocolDefectResponse{
        .jsonrpc = Version{},
        .id = -32603,
        .error = JsonRpcProtocolDefect{
            .tag = Tag<"Defect">{},
            .code = 1,
            .message = "A defect occurred",
            .data = EncodedDefect{.name = "Error",
                                  .message = std::move(_message)},
        },
    });
  }

  static std::string encode_parse_error(const std::string_view _msg) {
    return encode_protocol_defect("Unparseable frame: " + std::string(_msg));
  }

  static std::string encode_invalid_message(
      const rpc::internal::ParsedMessage& _msg) {
    return encode_protocol_defect(_msg.error_message.empty()
                                      ? std::string("Invalid message")
                                      : _msg.error_message);
  }

  static std::optional<std::string> encode_pong() {
    return rfl::json::write(JsonRpcControl{
        .jsonrpc = Version{},
        .method = "@effect/rpc/Pong",
    });
  }

  static std::optional<std::string> encode_chunk(
      const RequestId& _id, std::vector<rfl::json::Raw>&& _values) {
    return rfl::json::write(JsonRpcChunkResponse{
        .jsonrpc = Version{},
        .chunk = true,
        .id = _id.raw(),
        .result = std::move(_values),
    });
  }

  static std::string encode_response(const RequestId& _id,
                                     const Response& _resp) {
    return std::visit(
        [&]<class T>(const T& _body) -> std::string {
          if constexpr (std::same_as<T, Response::Success>) {
            return rpc::internal::write_jsonrpc_result(_id.str(),
                                                       _body.value.str());
          } else if constexpr (std::same_as<T, Response::Failure>) {
            return rfl::json::write(JsonRpcErrorResponse<FailReason>{
                .jsonrpc = Version{},
                .id = _id.raw(),
                .error = JsonRpcCauseError<FailReason>{
                    .tag = Tag<"Cause">{},
                    .code = _body.failure.code,
                    .message = _body.failure.message,
                    .data = {FailReason{
                        .tag = Tag<"Fail">{},
                        .error = _body.failure.error.value_or(rfl::json::Raw{}),
                    }},
                },
            });
          } else if constexpr (std::same_as<T, Response::Die>) {
            return rfl::json::write(JsonRpcErrorResponse<DieReason>{
                .jsonrpc = Version{},
                .id = _id.raw(),
                .error = JsonRpcCauseError<DieReason>{
                    .tag = Tag<"Cause">{},
                    .code = 0,
                    .message = _body.defect.message,
                    .data = {DieReason{
                        .tag = Tag<"Die">{},
                        .defect = EncodedDefect{
                            .name = _body.defect.name,
                            .message = _body.defect.message,
                        },
                    }},
                },
            });
          } else {
            return rfl::json::write(JsonRpcErrorResponse<InterruptReason>{
                .jsonrpc = Version{},
                .id = _id.raw(),
                .error = JsonRpcCauseError<InterruptReason>{
                    .tag = Tag<"Cause">{},
                    .code = 0,
                    .message = "Interrupted",
                    .data = {InterruptReason{.tag = Tag<"Interrupt">{},
                                             .fiberId = _body.fiber_id}},
                },
            });
          }
        },
        _resp.body);
  }
};

// ---------------------------------------------------------------------------
// Effect native JSON dialect (`RpcSerialization.layerJson` / `layerNdjson`)
// ---------------------------------------------------------------------------

struct NativeSuccessExit {
  Tag<"Success"> tag{};
  rfl::json::Raw value{};
};

template <class Reason>
struct NativeFailureExit {
  Tag<"Failure"> tag{};
  std::vector<Reason> cause{};
};

template <class ExitT>
struct NativeExitEnvelope {
  Tag<"Exit"> tag{};
  rfl::json::Raw requestId{};
  ExitT exit{};
};

struct NativeChunkEnvelope {
  Tag<"Chunk"> tag{};
  rfl::json::Raw requestId{};
  std::vector<rfl::json::Raw> values{};
};

struct NativeDefectEnvelope {
  Tag<"Defect"> tag{};
  EncodedDefect defect{};
};

struct NativePongEnvelope {
  Tag<"Pong"> tag{};
};

struct NativePingEnvelope {
  Tag<"Ping"> tag{};
};

struct NativeRequestEnvelope {
  Tag<"Request"> tag_field{};
  rfl::json::Raw id{};
  std::string tag{};
  rfl::json::Raw payload{};
  std::vector<std::pair<std::string, std::string>> headers{};
  std::optional<bool> isNotification = std::nullopt;
};

struct NativeJsonCodec {
  static constexpr bool empty_batch_is_error = false;

  static rpc::internal::ScanStatus parse_scanned(
      const rpc::internal::ScannedObject& _obj,
      rpc::internal::ParsedMessage& _out) {
    using rpc::internal::ParsedMessage;
    using rpc::internal::ScannedValKind;
    using rpc::internal::ScanStatus;

    _out = ParsedMessage{};
    if (!_obj.is_object) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Expected a JSON object";
      return ScanStatus::Ok;
    }

    if (_obj.tag_disc_kind != ScannedValKind::String) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Expected an Effect RPC message with _tag";
      return ScanStatus::Ok;
    }

    if (_obj.tag_disc_str == "Ping") {
      _out.kind = ParsedMessage::Kind::Ping;
      return ScanStatus::Ok;
    }
    if (_obj.tag_disc_str == "Ack" || _obj.tag_disc_str == "Interrupt") {
      if (_obj.request_id_kind == ScannedValKind::Other) {
        return ScanStatus::Fallback;
      }
      _out.kind = (_obj.tag_disc_str == "Ack") ? ParsedMessage::Kind::Ack
                                               : ParsedMessage::Kind::Interrupt;
      if (_obj.request_id_kind != ScannedValKind::Absent) {
        _out.control_request_id = RequestId::from_raw(
            rfl::json::Raw::from_trusted_string(_obj.request_id_raw));
      }
      return ScanStatus::Ok;
    }
    if (_obj.tag_disc_str == "Eof") {
      _out.kind = ParsedMessage::Kind::Eof;
      return ScanStatus::Ok;
    }
    if (_obj.tag_disc_str != "Request") {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message =
          "Unexpected client message _tag: " + std::string(_obj.tag_disc_str);
      return ScanStatus::Ok;
    }

    if (_obj.tag_method_kind != ScannedValKind::String) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Request missing string tag";
      return ScanStatus::Ok;
    }
    if (_obj.id_kind == ScannedValKind::Other) {
      return ScanStatus::Fallback;
    }

    _out.kind = ParsedMessage::Kind::Request;
    _out.ctx.method = _obj.tag_method_str;
    if (_obj.id_kind != ScannedValKind::Absent) {
      _out.ctx.id = RequestId::from_raw(
          rfl::json::Raw::from_trusted_string(_obj.id_raw));
    }
    if (_obj.is_notif_kind == ScannedValKind::Bool && _obj.is_notif_val) {
      _out.ctx.is_notification = true;
    }
    if (_obj.payload_kind != ScannedValKind::Absent) {
      _out.params = _obj.payload_raw;
    }
    rpc::internal::extract_effect_metadata_scanned(_obj, _out.ctx);
    return ScanStatus::Ok;
  }

  static rpc::internal::ParsedMessage parse_object(
      const rfl::json::internal::JsonDomNode* _val) {
    using rpc::internal::dom_obj_get;
    using rpc::internal::ParsedMessage;
    ParsedMessage out{};
    if (!_val || !_val->is_obj()) {
      out.kind = ParsedMessage::Kind::Invalid;
      out.error_message = "Expected a JSON object";
      return out;
    }

    const auto msg_tag =
        rpc::internal::extract_string_view(dom_obj_get(_val, "_tag"));
    if (!msg_tag) {
      out.kind = ParsedMessage::Kind::Invalid;
      out.error_message = "Expected an Effect RPC message with _tag";
      return out;
    }

    if (*msg_tag == "Ping") {
      out.kind = ParsedMessage::Kind::Ping;
      return out;
    }
    if (*msg_tag == "Ack") {
      out.kind = ParsedMessage::Kind::Ack;
      out.control_request_id =
          rpc::internal::extract_request_id(dom_obj_get(_val, "requestId"));
      return out;
    }
    if (*msg_tag == "Interrupt") {
      out.kind = ParsedMessage::Kind::Interrupt;
      out.control_request_id =
          rpc::internal::extract_request_id(dom_obj_get(_val, "requestId"));
      return out;
    }
    if (*msg_tag == "Eof") {
      out.kind = ParsedMessage::Kind::Eof;
      return out;
    }
    if (*msg_tag != "Request") {
      out.kind = ParsedMessage::Kind::Invalid;
      out.error_message =
          "Unexpected client message _tag: " + std::string(*msg_tag);
      return out;
    }

    const auto method =
        rpc::internal::extract_string_view(dom_obj_get(_val, "tag"));
    if (!method) {
      out.kind = ParsedMessage::Kind::Invalid;
      out.error_message = "Request missing string tag";
      return out;
    }

    out.kind = ParsedMessage::Kind::Request;
    out.ctx.method = *method;
    if (const auto* id_val = dom_obj_get(_val, "id")) {
      out.ctx.id = rpc::internal::extract_request_id(id_val);
    }
    if (const auto* notif_val = dom_obj_get(_val, "isNotification");
        notif_val && notif_val->is_bool() && notif_val->as_bool()) {
      out.ctx.is_notification = true;
    }
    out.params_owned =
        rpc::internal::extract_raw_json(dom_obj_get(_val, "payload"));
    rpc::internal::extract_effect_metadata(_val, out.ctx);
    return out;
  }

  static std::string encode_defect(std::string _message) {
    return rfl::json::write(NativeDefectEnvelope{
        .tag = Tag<"Defect">{},
        .defect = EncodedDefect{.name = "Error",
                                .message = std::move(_message)},
    });
  }

  static std::string encode_parse_error(const std::string_view _msg) {
    return encode_defect("Unparseable frame: " + std::string(_msg));
  }

  static std::string encode_invalid_message(
      const rpc::internal::ParsedMessage& _msg) {
    return encode_defect(_msg.error_message.empty()
                             ? std::string("Invalid message")
                             : _msg.error_message);
  }

  static std::optional<std::string> encode_pong() {
    return rfl::json::write(NativePongEnvelope{.tag = Tag<"Pong">{}});
  }

  static std::optional<std::string> encode_chunk(
      const RequestId& _id, std::vector<rfl::json::Raw>&& _values) {
    return rfl::json::write(NativeChunkEnvelope{
        .tag = Tag<"Chunk">{},
        .requestId = _id.raw(),
        .values = std::move(_values),
    });
  }

  static std::string encode_response(const RequestId& _id,
                                     const Response& _resp) {
    return std::visit(
        [&]<class T>(const T& _body) -> std::string {
          if constexpr (std::same_as<T, Response::Success>) {
            return rfl::json::write(NativeExitEnvelope<NativeSuccessExit>{
                .tag = Tag<"Exit">{},
                .requestId = _id.raw(),
                .exit = NativeSuccessExit{.tag = Tag<"Success">{},
                                          .value = _body.value},
            });
          } else if constexpr (std::same_as<T, Response::Failure>) {
            return rfl::json::write(
                NativeExitEnvelope<NativeFailureExit<FailReason>>{
                    .tag = Tag<"Exit">{},
                    .requestId = _id.raw(),
                    .exit = NativeFailureExit<FailReason>{
                        .tag = Tag<"Failure">{},
                        .cause = {FailReason{
                            .tag = Tag<"Fail">{},
                            .error =
                                _body.failure.error.value_or(rfl::json::Raw{}),
                        }},
                    },
                });
          } else if constexpr (std::same_as<T, Response::Die>) {
            return rfl::json::write(
                NativeExitEnvelope<NativeFailureExit<DieReason>>{
                    .tag = Tag<"Exit">{},
                    .requestId = _id.raw(),
                    .exit = NativeFailureExit<DieReason>{
                        .tag = Tag<"Failure">{},
                        .cause = {DieReason{
                            .tag = Tag<"Die">{},
                            .defect = EncodedDefect{
                                .name = _body.defect.name,
                                .message = _body.defect.message,
                            },
                        }},
                    },
                });
          } else {
            return rfl::json::write(
                NativeExitEnvelope<NativeFailureExit<InterruptReason>>{
                    .tag = Tag<"Exit">{},
                    .requestId = _id.raw(),
                    .exit = NativeFailureExit<InterruptReason>{
                        .tag = Tag<"Failure">{},
                        .cause = {InterruptReason{
                            .tag = Tag<"Interrupt">{},
                            .fiberId = _body.fiber_id,
                        }},
                    },
                });
          }
        },
        _resp.body);
  }
};

}  // namespace internal

/// Effect v4 JSON-RPC 2.0 wire dialect (`RpcSerialization.layerJsonRpc()` and
/// `RpcSerialization.layerNdJsonRpc()`).
namespace jsonrpc {

template <class... WirePs>
std::optional<std::string> handle_frame(const std::string_view _frame,
                                        const Router<WirePs...>& _router,
                                        void* const _user_data = nullptr) {
  return rpc::internal::handle_json_frame_single<internal::JsonRpcCodec>(
      _frame, _router, _user_data);
}

template <class... WirePs, class EmitFn>
  requires std::invocable<EmitFn&, std::string>
void handle_frame(const std::string_view _frame,
                  const Router<WirePs...>& _router, EmitFn&& _emit,
                  void* const _user_data = nullptr) {
  rpc::internal::handle_json_frame<internal::JsonRpcCodec>(
      _frame, _router, std::forward<EmitFn>(_emit), _user_data);
}

template <class... WirePs, class EmitFn>
  requires std::invocable<EmitFn&, std::string>
void handle_frame_async(const std::string_view _frame,
                        const Router<WirePs...>& _router, EmitFn&& _emit,
                        std::function<void()> _on_done = {},
                        void* const _user_data = nullptr) {
  rpc::internal::handle_json_frame_async<internal::JsonRpcCodec>(
      _frame, _router, std::forward<EmitFn>(_emit), std::move(_on_done),
      _user_data);
}

template <class... WirePs, class Payload>
std::string encode_request(const RequestId& _id, std::string _method,
                           const Payload& _payload) {
  return rfl::json::write(internal::JsonRpcRequestEnvelope{
      .jsonrpc = internal::Version{},
      .id = _id.raw(),
      .method = std::move(_method),
      .params = rfl::json::Raw::from_trusted_string(
          rfl::json::write<WirePs...>(_payload)),
  });
}

inline std::string encode_ping() {
  return rfl::json::write(internal::JsonRpcControl{
      .jsonrpc = internal::Version{},
      .method = "@effect/rpc/Ping",
  });
}

inline std::string encode_interrupt(const RequestId& _id) {
  return rfl::json::write(internal::JsonRpcControlWithId{
      .jsonrpc = internal::Version{},
      .method = "@effect/rpc/Interrupt",
      .params = internal::JsonRpcControlWithIdParams{.requestId = _id.raw()},
  });
}

inline std::string encode_ack(const RequestId& _id) {
  return rfl::json::write(internal::JsonRpcControlWithId{
      .jsonrpc = internal::Version{},
      .method = "@effect/rpc/Ack",
      .params = internal::JsonRpcControlWithIdParams{.requestId = _id.raw()},
  });
}

}  // namespace jsonrpc

/// Effect v4 native tagged JSON wire dialect (`RpcSerialization.layerJson()`
/// and `RpcSerialization.layerNdjson()`).
namespace json {

template <class... WirePs>
std::optional<std::string> handle_frame(const std::string_view _frame,
                                        const Router<WirePs...>& _router,
                                        void* const _user_data = nullptr) {
  return rpc::internal::handle_json_frame_single<internal::NativeJsonCodec>(
      _frame, _router, _user_data);
}

template <class... WirePs, class EmitFn>
  requires std::invocable<EmitFn&, std::string>
void handle_frame(const std::string_view _frame,
                  const Router<WirePs...>& _router, EmitFn&& _emit,
                  void* const _user_data = nullptr) {
  rpc::internal::handle_json_frame<internal::NativeJsonCodec>(
      _frame, _router, std::forward<EmitFn>(_emit), _user_data);
}

template <class... WirePs, class EmitFn>
  requires std::invocable<EmitFn&, std::string>
void handle_frame_async(const std::string_view _frame,
                        const Router<WirePs...>& _router, EmitFn&& _emit,
                        std::function<void()> _on_done = {},
                        void* const _user_data = nullptr) {
  rpc::internal::handle_json_frame_async<internal::NativeJsonCodec>(
      _frame, _router, std::forward<EmitFn>(_emit), std::move(_on_done),
      _user_data);
}

template <class... WirePs, class Payload>
std::string encode_request(const RequestId& _id, std::string _tag,
                           const Payload& _payload) {
  return rfl::json::write(internal::NativeRequestEnvelope{
      .tag_field = internal::Tag<"Request">{},
      .id = _id.raw(),
      .tag = std::move(_tag),
      .payload = rfl::json::Raw::from_trusted_string(
          rfl::json::write<WirePs...>(_payload)),
      .headers = {},
      .isNotification = std::nullopt,
  });
}

inline std::string encode_ping() {
  return rfl::json::write(
      internal::NativePingEnvelope{.tag = internal::Tag<"Ping">{}});
}

}  // namespace json

}  // namespace rfl::rpc::effect

#endif
