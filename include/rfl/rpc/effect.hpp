#ifndef RFL_RPC_EFFECT_HPP_
#define RFL_RPC_EFFECT_HPP_

#include <concepts>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../Processors.hpp"
#include "../json/Parser.hpp"
#include "../json/Raw.hpp"
#include "../json/Writer.hpp"
#include "../parsing/Parent.hpp"
#include "Router.hpp"
#include "Types.hpp"
#include "internal/JsonFrame.hpp"

namespace rfl::rpc::effect {

namespace internal {

inline constexpr std::string_view kControlPrefix = "@effect/rpc/";

/// Appends the single-element Effect `Cause` reason array (`"data"` in Effect
/// JSON-RPC, `"cause"` in Effect Native JSON) for non-success `Response`
/// variants (`Failure`, `Die`, `Interrupt`).
inline void write_effect_cause_array(
    rfl::json::Writer& _w, const std::string_view _field_name,
    const Response& _resp, rfl::json::Writer::OutputObjectType* _parent) {
  auto cause = _w.add_array_to_object(_field_name, 1U, _parent);
  std::visit(
      [&]<class T>(const T& _body) {
        if constexpr (std::same_as<T, Response::Failure>) {
          const std::string_view err_raw =
              _body.failure.error.has_value()
                  ? rpc::internal::raw_json_or_null(_body.failure.error->str())
                  : std::string_view("null");
          auto reason = _w.add_object_to_array(2U, &cause);
          _w.add_value_to_object("_tag", std::string_view("Fail"), &reason);
          _w.add_raw_json_to_object("error", err_raw, &reason);
          _w.end_object(&reason);
        } else if constexpr (std::same_as<T, Response::Die>) {
          std::string name_scratch;
          std::string msg_scratch;
          const std::string_view safe_name =
              rpc::internal::sanitize_utf8_view(_body.defect.name,
                                                name_scratch);
          const std::string_view safe_msg =
              rpc::internal::sanitize_utf8_view(_body.defect.message,
                                                msg_scratch);
          auto reason = _w.add_object_to_array(2U, &cause);
          _w.add_value_to_object("_tag", std::string_view("Die"), &reason);
          {
            auto defect = _w.add_object_to_object("defect", 2U, &reason);
            _w.add_value_to_object("name", safe_name, &defect);
            _w.add_value_to_object("message", safe_msg, &defect);
            _w.end_object(&defect);
          }
          _w.end_object(&reason);
        } else if constexpr (std::same_as<T, Response::Interrupt>) {
          auto reason = _w.add_object_to_array(
              _body.fiber_id.has_value() ? 2U : 1U, &cause);
          _w.add_value_to_object("_tag", std::string_view("Interrupt"),
                                 &reason);
          if (_body.fiber_id.has_value()) {
            _w.add_value_to_object("fiberId", *_body.fiber_id, &reason);
          }
          _w.end_object(&reason);
        }
      },
      _resp.body);
  _w.end_array(&cause);
}

inline std::string write_effect_control(const std::string_view _method,
                                        const RequestId& _id) {
  rfl::json::Writer w;
  auto root = w.object_as_root(3U);
  w.add_value_to_object("jsonrpc", std::string_view("2.0"), &root);
  w.add_value_to_object("method", _method, &root);
  {
    auto params = w.add_object_to_object("params", 1U, &root);
    w.add_raw_json_to_object(
        "requestId", rpc::internal::raw_json_or_null(_id.str()), &params);
    w.end_object(&params);
  }
  w.end_object(&root);
  return std::move(w).finish();
}

// ---------------------------------------------------------------------------
// Effect JSON-RPC 2.0 dialect (`RpcSerialization.layerJsonRpc` / `layerNdJsonRpc`)
// ---------------------------------------------------------------------------

struct JsonRpcCodec {
  static constexpr bool empty_batch_is_error = false;

  static void parse_scanned(const rpc::internal::ScannedObject& _obj,
                            rpc::internal::ParsedMessage& _out) {
    using rpc::internal::ParsedMessage;
    using rpc::internal::ScannedValKind;

    _out = ParsedMessage{};
    if (!_obj.is_object) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Expected a JSON object";
      return;
    }

    if (_obj.method_kind != ScannedValKind::String) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Expected a request";
      return;
    }

    if (_obj.id_kind == ScannedValKind::Other) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_code = -32600;
      _out.error_message = "Invalid request id";
      return;
    }

    const std::string_view method = _obj.method_str.get();
    const bool has_non_null_id = (_obj.id_kind != ScannedValKind::Absent &&
                                  _obj.id_kind != ScannedValKind::Null);

    if (!has_non_null_id && method.starts_with(kControlPrefix)) {
      const std::string_view ctrl = method.substr(kControlPrefix.size());
      if (ctrl == "Ping") {
        _out.kind = ParsedMessage::Kind::Ping;
        return;
      }
      if (ctrl == "Interrupt" || ctrl == "Ack") {
        if (_obj.params_kind == ScannedValKind::Object) {
          _out.control_request_id =
              rpc::internal::extract_nested_request_id(_obj.params_token);
        }
        _out.kind = (ctrl == "Interrupt") ? ParsedMessage::Kind::Interrupt
                                          : ParsedMessage::Kind::Ack;
        return;
      }
      if (ctrl == "Eof") {
        _out.kind = ParsedMessage::Kind::Eof;
        return;
      }
      _out.kind = ParsedMessage::Kind::Ignored;
      return;
    }

    _out.kind = ParsedMessage::Kind::Request;
    _out.set_method(_obj.method_str);
    if (_obj.id_kind != ScannedValKind::Absent) {
      _out.ctx.id = RequestId::from_raw(
          rfl::json::Raw::from_trusted_string(_obj.id_raw.get()));
    } else {
      _out.ctx.is_notification = true;
    }
    if (_obj.params_kind != ScannedValKind::Absent) {
      _out.params = _obj.params_raw;
      _out.params_token = _obj.params_token;
    }
    rpc::internal::extract_effect_metadata(_obj, _out.ctx);
  }

  static std::string encode_protocol_defect(const std::string_view _message) {
    std::string msg_scratch;
    const std::string_view safe_msg =
        rpc::internal::sanitize_utf8_view(_message, msg_scratch);
    rfl::json::Writer w;
    auto root = w.object_as_root(3U);
    w.add_value_to_object("jsonrpc", std::string_view("2.0"), &root);
    w.add_value_to_object("id", -32603, &root);
    {
      auto err = w.add_object_to_object("error", 4U, &root);
      w.add_value_to_object("_tag", std::string_view("Defect"), &err);
      w.add_value_to_object("code", 1, &err);
      w.add_value_to_object("message", std::string_view("A defect occurred"),
                            &err);
      {
        auto data = w.add_object_to_object("data", 2U, &err);
        w.add_value_to_object("name", std::string_view("Error"), &data);
        w.add_value_to_object("message", safe_msg, &data);
        w.end_object(&data);
      }
      w.end_object(&err);
    }
    w.end_object(&root);
    return std::move(w).finish();
  }

  static std::string encode_parse_error(const std::string_view _msg) {
    return encode_protocol_defect("Unparseable frame: " + std::string(_msg));
  }

  static std::string encode_invalid_message(
      const rpc::internal::ParsedMessage& _msg) {
    return encode_protocol_defect(
        _msg.error_message.empty() ? std::string_view("Invalid message")
                                   : std::string_view(_msg.error_message));
  }

  static std::optional<std::string> encode_pong() {
    return std::string(R"({"jsonrpc":"2.0","method":"@effect/rpc/Pong"})");
  }

  static std::optional<std::string> encode_chunk(
      const RequestId& _id, std::vector<rfl::json::Raw>&& _values) {
    rfl::json::Writer w;
    auto root = w.object_as_root(4U);
    w.add_value_to_object("jsonrpc", std::string_view("2.0"), &root);
    w.add_value_to_object("chunk", true, &root);
    w.add_raw_json_to_object("id", rpc::internal::raw_json_or_null(_id.str()),
                             &root);
    {
      auto res = w.add_array_to_object("result", _values.size(), &root);
      for (const auto& v : _values) {
        w.add_raw_json_to_array(rpc::internal::raw_json_or_null(v.str()), &res);
      }
      w.end_array(&res);
    }
    w.end_object(&root);
    return std::move(w).finish();
  }

  static std::string encode_response(const RequestId& _id,
                                     const Response& _resp) {
    if (const auto* ok = std::get_if<Response::Success>(&_resp.body)) {
      return rpc::internal::write_jsonrpc_result(_id.str(), ok->value.str());
    }
    int code = 0;
    std::string msg_scratch;
    std::string_view safe_msg = "Interrupted";
    if (const auto* fail = std::get_if<Response::Failure>(&_resp.body)) {
      code = fail->failure.code;
      safe_msg = rpc::internal::sanitize_utf8_view(fail->failure.message,
                                                   msg_scratch);
    } else if (const auto* die = std::get_if<Response::Die>(&_resp.body)) {
      safe_msg =
          rpc::internal::sanitize_utf8_view(die->defect.message, msg_scratch);
    }
    rfl::json::Writer w;
    auto root = w.object_as_root(3U);
    w.add_value_to_object("jsonrpc", std::string_view("2.0"), &root);
    w.add_raw_json_to_object("id", rpc::internal::raw_json_or_null(_id.str()),
                             &root);
    {
      auto err = w.add_object_to_object("error", 4U, &root);
      w.add_value_to_object("_tag", std::string_view("Cause"), &err);
      w.add_value_to_object("code", code, &err);
      w.add_value_to_object("message", safe_msg, &err);
      write_effect_cause_array(w, "data", _resp, &err);
      w.end_object(&err);
    }
    w.end_object(&root);
    return std::move(w).finish();
  }
};

// ---------------------------------------------------------------------------
// Effect native JSON dialect (`RpcSerialization.layerJson` / `layerNdjson`)
// ---------------------------------------------------------------------------

struct NativeJsonCodec {
  static constexpr bool empty_batch_is_error = false;

  static void parse_scanned(const rpc::internal::ScannedObject& _obj,
                            rpc::internal::ParsedMessage& _out) {
    using rpc::internal::ParsedMessage;
    using rpc::internal::ScannedValKind;

    _out = ParsedMessage{};
    if (!_obj.is_object) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Expected a JSON object";
      return;
    }

    if (_obj.tag_disc_kind != ScannedValKind::String) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Expected an Effect RPC message with _tag";
      return;
    }

    const std::string_view disc = _obj.tag_disc_str.get();
    if (disc == "Ping") {
      _out.kind = ParsedMessage::Kind::Ping;
      return;
    }
    if (disc == "Ack" || disc == "Interrupt") {
      if (_obj.request_id_kind == ScannedValKind::Other) {
        _out.kind = ParsedMessage::Kind::Invalid;
        _out.error_code = -32600;
        _out.error_message = "Invalid requestId";
        return;
      }
      _out.kind = (disc == "Ack") ? ParsedMessage::Kind::Ack
                                  : ParsedMessage::Kind::Interrupt;
      if (_obj.request_id_kind != ScannedValKind::Absent) {
        _out.control_request_id = RequestId::from_raw(
            rfl::json::Raw::from_trusted_string(_obj.request_id_raw.get()));
      }
      return;
    }
    if (disc == "Eof") {
      _out.kind = ParsedMessage::Kind::Eof;
      return;
    }
    if (disc != "Request") {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message =
          "Unexpected client message _tag: " + std::string(disc);
      return;
    }

    if (_obj.tag_method_kind != ScannedValKind::String) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_message = "Request missing string tag";
      return;
    }

    if (_obj.id_kind == ScannedValKind::Other) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_code = -32600;
      _out.error_message = "Invalid request id";
      return;
    }

    _out.kind = ParsedMessage::Kind::Request;
    _out.set_method(_obj.tag_method_str);
    if (_obj.id_kind != ScannedValKind::Absent) {
      _out.ctx.id = RequestId::from_raw(
          rfl::json::Raw::from_trusted_string(_obj.id_raw.get()));
    }
    if (_obj.is_notif_kind == ScannedValKind::Bool && _obj.is_notif_val) {
      _out.ctx.is_notification = true;
    }
    if (_obj.payload_kind != ScannedValKind::Absent) {
      _out.params = _obj.payload_raw;
      _out.params_token = _obj.payload_token;
    }
    rpc::internal::extract_effect_metadata(_obj, _out.ctx);
  }

  static std::string encode_defect(const std::string_view _message) {
    std::string msg_scratch;
    const std::string_view safe_msg =
        rpc::internal::sanitize_utf8_view(_message, msg_scratch);
    rfl::json::Writer w;
    auto root = w.object_as_root(2U);
    w.add_value_to_object("_tag", std::string_view("Defect"), &root);
    {
      auto defect = w.add_object_to_object("defect", 2U, &root);
      w.add_value_to_object("name", std::string_view("Error"), &defect);
      w.add_value_to_object("message", safe_msg, &defect);
      w.end_object(&defect);
    }
    w.end_object(&root);
    return std::move(w).finish();
  }

  static std::string encode_parse_error(const std::string_view _msg) {
    return encode_defect("Unparseable frame: " + std::string(_msg));
  }

  static std::string encode_invalid_message(
      const rpc::internal::ParsedMessage& _msg) {
    return encode_defect(_msg.error_message.empty()
                             ? std::string_view("Invalid message")
                             : std::string_view(_msg.error_message));
  }

  static std::optional<std::string> encode_pong() {
    return std::string(R"({"_tag":"Pong"})");
  }

  static std::optional<std::string> encode_chunk(
      const RequestId& _id, std::vector<rfl::json::Raw>&& _values) {
    rfl::json::Writer w;
    auto root = w.object_as_root(3U);
    w.add_value_to_object("_tag", std::string_view("Chunk"), &root);
    w.add_raw_json_to_object(
        "requestId", rpc::internal::raw_json_or_null(_id.str()), &root);
    {
      auto vals = w.add_array_to_object("values", _values.size(), &root);
      for (const auto& v : _values) {
        w.add_raw_json_to_array(rpc::internal::raw_json_or_null(v.str()),
                                &vals);
      }
      w.end_array(&vals);
    }
    w.end_object(&root);
    return std::move(w).finish();
  }

  static std::string encode_response(const RequestId& _id,
                                     const Response& _resp) {
    rfl::json::Writer w;
    auto root = w.object_as_root(3U);
    w.add_value_to_object("_tag", std::string_view("Exit"), &root);
    w.add_raw_json_to_object(
        "requestId", rpc::internal::raw_json_or_null(_id.str()), &root);
    if (const auto* ok = std::get_if<Response::Success>(&_resp.body)) {
      auto exit_obj = w.add_object_to_object("exit", 2U, &root);
      w.add_value_to_object("_tag", std::string_view("Success"), &exit_obj);
      w.add_raw_json_to_object(
          "value", rpc::internal::raw_json_or_null(ok->value.str()), &exit_obj);
      w.end_object(&exit_obj);
    } else {
      auto exit_obj = w.add_object_to_object("exit", 2U, &root);
      w.add_value_to_object("_tag", std::string_view("Failure"), &exit_obj);
      write_effect_cause_array(w, "cause", _resp, &exit_obj);
      w.end_object(&exit_obj);
    }
    w.end_object(&root);
    return std::move(w).finish();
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
std::string encode_request(const RequestId& _id, const std::string_view _method,
                           const Payload& _payload) {
  return rpc::internal::write_jsonrpc_request_value<WirePs...>(_id.str(),
                                                               _method,
                                                               _payload);
}

inline std::string encode_ping() {
  return std::string(R"({"jsonrpc":"2.0","method":"@effect/rpc/Ping"})");
}

inline std::string encode_interrupt(const RequestId& _id) {
  return internal::write_effect_control("@effect/rpc/Interrupt", _id);
}

inline std::string encode_ack(const RequestId& _id) {
  return internal::write_effect_control("@effect/rpc/Ack", _id);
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
std::string encode_request(const RequestId& _id, const std::string_view _tag,
                           const Payload& _payload) {
  rfl::json::Writer w;
  auto root = w.object_as_root(5U);
  w.add_value_to_object("_tag", std::string_view("Request"), &root);
  w.add_raw_json_to_object("id", rpc::internal::raw_json_or_null(_id.str()),
                           &root);
  w.add_value_to_object("tag", _tag, &root);
  using T = std::remove_cvref_t<Payload>;
  rfl::json::Parser<T, rfl::Processors<WirePs...>>::write(
      w, _payload,
      rfl::parsing::Parent<rfl::json::Writer>::Object{"payload", &root});
  {
    auto hdrs = w.add_array_to_object("headers", 0U, &root);
    w.end_array(&hdrs);
  }
  w.end_object(&root);
  return std::move(w).finish();
}

inline std::string encode_ping() {
  return std::string(R"({"_tag":"Ping"})");
}

}  // namespace json

}  // namespace rfl::rpc::effect

#endif
