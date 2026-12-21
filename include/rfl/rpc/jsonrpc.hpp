#ifndef RFL_RPC_JSONRPC_HPP_
#define RFL_RPC_JSONRPC_HPP_

#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../Result.hpp"
#include "../TaggedUnion.hpp"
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
/// `respond(...)` without wrapping `data` in an Effect `_tag` object.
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

namespace internal {

template <class T>
concept ProcedureContract =
    requires { typename T::Payload; } || requires(const T& _t) { _t.payload; };

template <class Output>
struct ExtractProcedureOutput {
  using Success = Output;
  static constexpr rfl::internal::StringLiteral discriminator = "_tag";
};

template <rfl::internal::StringLiteral Disc, class First, class... Rest>
struct ExtractProcedureOutput<TaggedUnion<Disc, First, Rest...>> {
  using Success = First;
  static constexpr rfl::internal::StringLiteral discriminator = Disc;
};

template <class Proc>
struct ProcedureSuccess {
  using type = typename ExtractProcedureOutput<
      std::remove_cvref_t<decltype(Proc::output)>>::Success;
};

template <class Proc>
  requires requires { typename Proc::Success; }
struct ProcedureSuccess<Proc> {
  using type = typename Proc::Success;
};

template <class Proc>
using procedure_success_t = typename ProcedureSuccess<Proc>::type;

template <class Proc>
consteval auto procedure_discriminator() noexcept {
  if constexpr (requires { typename Proc::Output; }) {
    return ExtractProcedureOutput<typename Proc::Output>::discriminator;
  } else if constexpr (requires { Proc::output; }) {
    return ExtractProcedureOutput<
        std::remove_cvref_t<decltype(Proc::output)>>::discriminator;
  } else {
    return rfl::internal::StringLiteral("_tag");
  }
}

template <class Success, class ErrorsTuple>
struct OutcomeForTuple;

template <class Success, class... Es>
struct OutcomeForTuple<Success, std::tuple<Es...>> {
  using type = Outcome<Success, Es...>;
};

template <class Proc>
using procedure_outcome_t =
    typename OutcomeForTuple<procedure_success_t<Proc>,
                             rpc::internal::procedure_errors_t<Proc>>::type;

template <class T, class... WirePs>
Result<T> decode_optional_params(const std::optional<rfl::json::Raw>& _params) {
  using BareT = std::remove_cvref_t<T>;
  if constexpr (std::same_as<BareT, Nothing>) {
    return Nothing{};
  } else if (!_params.has_value()) {
    if constexpr (rpc::internal::is_optional_v<BareT>) {
      return BareT{};
    } else {
      return rfl::json::read<T, WirePs...>(std::string_view{"{}"});
    }
  } else {
    return rfl::json::read<T, WirePs...>(_params->str());
  }
}

template <rfl::internal::StringLiteral Disc, class OutcomeT, class E,
          class... WirePs>
bool try_decode_one_tagged_error(const std::string_view _raw,
                                 std::optional<OutcomeT>& _out) {
  if (_out.has_value()) return true;
  if constexpr (std::same_as<std::remove_cvref_t<E>, RpcError> ||
                std::same_as<std::remove_cvref_t<E>,
                             typename OutcomeT::success_type>) {
    return false;
  } else if constexpr (rpc::internal::is_tagged_union_v<E>) {
    if (auto parsed = rfl::json::read<E, WirePs...>(_raw)) {
      _out.emplace(std::move(*parsed));
      return true;
    }
    return false;
  } else {
    using SingleTagged = TaggedUnion<Disc, E>;
    if (auto parsed = rfl::json::read<SingleTagged, WirePs...>(_raw)) {
      _out.emplace(std::move(rfl::get<E>(parsed->variant())));
      return true;
    }
    return false;
  }
}

template <rfl::internal::StringLiteral Disc, class OutcomeT, class... WirePs,
          class... Es>
std::optional<OutcomeT> try_decode_tagged_errors(std::tuple<Es...>*,
                                                 const std::string_view _raw) {
  std::optional<OutcomeT> out;
  if constexpr (sizeof...(Es) > 0) {
    (void)(try_decode_one_tagged_error<Disc, OutcomeT, Es, WirePs...>(_raw,
                                                                      out) ||
           ...);
  } else {
    (void)_raw;
  }
  return out;
}

}  // namespace internal

/// Decoded JSON-RPC 2.0 incoming request frame (`id`, `method`, optional
/// `params`).
struct ParsedRequest {
  RequestId id{};
  std::string method{};
  std::optional<rfl::json::Raw> params = std::nullopt;

  /// Deserializes `params` into a typed C++ value `T` with optional `WirePs...`
  /// (handling omitted `params` identically to `rfl::rpc::Router`).
  template <class T, class... WirePs>
  Result<T> params_as() const {
    return internal::decode_optional_params<T, WirePs...>(params);
  }
};

/// Decoded JSON-RPC 2.0 incoming notification frame (`method`, optional
/// `params`, no `id`).
struct ParsedNotification {
  std::string method{};
  std::optional<rfl::json::Raw> params = std::nullopt;

  /// Deserializes `params` into a typed C++ value `T` with optional `WirePs...`
  /// (handling omitted `params` identically to `rfl::rpc::Router`).
  template <class T, class... WirePs>
  Result<T> params_as() const {
    return internal::decode_optional_params<T, WirePs...>(params);
  }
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

  bool is_ok() const noexcept { return has_result && !error.has_value(); }
  bool is_error() const noexcept { return error.has_value(); }

  /// Deserializes `result` into a typed C++ value `T` with optional `WirePs...`.
  template <class T, class... WirePs>
  Result<T> result_as() const {
    if (!has_result || !result.has_value()) {
      return rfl::error("JSON-RPC response does not contain a result");
    }
    if constexpr (std::same_as<std::remove_cvref_t<T>, Nothing>) {
      return Nothing{};
    } else {
      return rfl::json::read<T, WirePs...>(result->str());
    }
  }

  /// Deserializes `error.data` into a typed C++ value `E` with optional
  /// `WirePs...`.
  template <class E, class... WirePs>
  Result<E> error_data_as() const {
    if (!error.has_value()) {
      return rfl::error("JSON-RPC response does not contain an error");
    }
    if (!error->data.has_value()) {
      return rfl::error("JSON-RPC error response does not contain 'data'");
    }
    return rfl::json::read<E, WirePs...>(error->data->str());
  }

  /// Decodes this response against a procedure contract `Proc` into
  /// `Outcome<Success, Errors...>`:
  /// - `result` decodes into `Success`,
  /// - `error.data` matching a declared domain error `_tag` decodes into that
  ///   typed error `E`,
  /// - any untagged or unrecognized error falls back losslessly to `RpcError`
  ///   (preserving `code`, `message`, and raw `data`).
  template <class Proc, class... WirePs>
    requires internal::ProcedureContract<Proc>
  Result<internal::procedure_outcome_t<Proc>> decode_outcome() const {
    using OutcomeT = internal::procedure_outcome_t<Proc>;
    using SuccessT = internal::procedure_success_t<Proc>;
    using ErrorsTuple = rpc::internal::procedure_errors_t<Proc>;
    constexpr auto kDisc = internal::procedure_discriminator<Proc>();

    if (is_ok()) {
      auto val = result_as<SuccessT, WirePs...>();
      if (!val) return rfl::error(val.error().what());
      return OutcomeT(std::move(*val));
    }
    if (is_error()) {
      if (error->data.has_value()) {
        if (auto matched =
                internal::try_decode_tagged_errors<kDisc, OutcomeT, WirePs...>(
                    static_cast<ErrorsTuple*>(nullptr), error->data->str())) {
          return std::move(*matched);
        }
      }
      return OutcomeT(RpcError{
          .code = error->code,
          .message = error->message,
          .data = error->data,
      });
    }
    return rfl::error("JSON-RPC response contains neither 'result' nor 'error'");
  }
};

/// Single decoded JSON-RPC 2.0 peer message (incoming request, notification,
/// or response).
using PeerMessage =
    std::variant<ParsedRequest, ParsedNotification, ParsedResponse>;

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

  static std::optional<std::string> encode_pong() { return std::nullopt; }

  static std::optional<std::string> encode_chunk(
      const RequestId&, std::vector<rfl::json::Raw>&&) {
    return std::nullopt;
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
          } else if constexpr (std::same_as<T, Response::Die>) {
            return rpc::internal::write_jsonrpc_error(
                _id.str(), _body.defect.code, _body.defect.message,
                std::nullopt);
          } else {
            return rpc::internal::write_jsonrpc_error(
                _id.str(), kInternalError, "Request interrupted", std::nullopt);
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

inline bool looks_like_response_scanned(
    const rpc::internal::ScannedObject& _obj) noexcept {
  using rpc::internal::ScannedValKind;
  return _obj.is_object && _obj.method_kind == ScannedValKind::Absent &&
         (_obj.result_kind != ScannedValKind::Absent ||
          _obj.error_kind != ScannedValKind::Absent);
}

inline bool looks_like_response_dom(
    const rfl::json::internal::JsonDomNode* _val) noexcept {
  using rpc::internal::dom_obj_get;
  return _val && _val->is_obj() && !dom_obj_get(_val, "method") &&
         (dom_obj_get(_val, "result") || dom_obj_get(_val, "error"));
}

inline Result<ParsedResponse> decode_response_from_scanned(
    const rpc::internal::ScannedObject& _obj) {
  using rpc::internal::ScannedValKind;
  if (!_obj.is_object) {
    return rfl::error("Invalid JSON-RPC response: expected a JSON object");
  }
  if (_obj.jsonrpc_kind != ScannedValKind::String ||
      _obj.jsonrpc_str != "2.0") {
    return rfl::error("Invalid JSON-RPC response: expected jsonrpc \"2.0\"");
  }
  if (_obj.method_kind != ScannedValKind::Absent) {
    return rfl::error("Invalid JSON-RPC response: unexpected 'method' field");
  }
  if (!is_valid_id_kind(_obj.id_kind)) {
    return rfl::error(
        "Invalid JSON-RPC response: missing or invalid 'id' field");
  }

  const bool has_res = (_obj.result_kind != ScannedValKind::Absent);
  const bool has_err = (_obj.error_kind != ScannedValKind::Absent);
  if (has_res && has_err) {
    return rfl::error(
        "Invalid JSON-RPC response: cannot contain both 'result' and 'error'");
  }
  if (!has_res && !has_err) {
    return rfl::error("Invalid JSON-RPC response: missing 'result' or 'error'");
  }

  ParsedResponse out{};
  out.id =
      RequestId::from_raw(rfl::json::Raw::from_trusted_string(_obj.id_raw));
  if (has_res) {
    out.has_result = true;
    out.result = rfl::json::Raw::from_trusted_string(_obj.result_raw);
    return out;
  }

  if (_obj.error_kind != ScannedValKind::Object) {
    return rfl::error(
        "Invalid JSON-RPC response: 'error' must be a JSON object");
  }
  auto decoded_err = rfl::json::read<ErrorObject>(_obj.error_raw);
  if (!decoded_err) {
    return rfl::error("Invalid JSON-RPC response error object: " +
                      decoded_err.error().what());
  }
  out.error = std::move(*decoded_err);
  return out;
}

inline Result<ParsedResponse> decode_response_from_dom(
    const rfl::json::internal::JsonDomNode* _root) {
  using rpc::internal::dom_obj_get;
  if (!_root || !_root->is_obj()) {
    return rfl::error("Invalid JSON-RPC response: expected a JSON object");
  }
  const auto ver =
      rpc::internal::extract_string_view(dom_obj_get(_root, "jsonrpc"));
  if (!ver || *ver != "2.0") {
    return rfl::error("Invalid JSON-RPC response: expected jsonrpc \"2.0\"");
  }
  if (dom_obj_get(_root, "method")) {
    return rfl::error("Invalid JSON-RPC response: unexpected 'method' field");
  }
  const auto* id_val = dom_obj_get(_root, "id");
  if (!is_valid_id_val(id_val)) {
    return rfl::error(
        "Invalid JSON-RPC response: missing or invalid 'id' field");
  }
  auto id_opt = rpc::internal::extract_request_id(id_val);
  if (!id_opt) {
    return rfl::error("Invalid JSON-RPC response: failed to capture 'id'");
  }

  const auto* result_val = dom_obj_get(_root, "result");
  const auto* error_val = dom_obj_get(_root, "error");
  if (result_val && error_val) {
    return rfl::error(
        "Invalid JSON-RPC response: cannot contain both 'result' and 'error'");
  }
  if (!result_val && !error_val) {
    return rfl::error("Invalid JSON-RPC response: missing 'result' or 'error'");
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
    return rfl::error("Invalid JSON-RPC response: failed to serialize 'error'");
  }
  auto decoded_err = rfl::json::read<ErrorObject>(*err_raw);
  if (!decoded_err) {
    return rfl::error("Invalid JSON-RPC response error object: " +
                      decoded_err.error().what());
  }
  out.error = std::move(*decoded_err);
  return out;
}

inline Result<PeerMessage> decode_peer_message_from_scanned(
    const rpc::internal::ScannedObject& _obj) {
  using rpc::internal::ScannedValKind;
  if (!_obj.is_object) {
    return rfl::error("Invalid JSON-RPC message: expected a JSON object");
  }
  if (_obj.jsonrpc_kind != ScannedValKind::String ||
      _obj.jsonrpc_str != "2.0") {
    return rfl::error("Invalid JSON-RPC message: expected jsonrpc \"2.0\"");
  }
  if (_obj.method_kind != ScannedValKind::Absent) {
    if (_obj.method_kind != ScannedValKind::String) {
      return rfl::error("Invalid JSON-RPC request: 'method' must be a string");
    }
    if (_obj.result_kind != ScannedValKind::Absent ||
        _obj.error_kind != ScannedValKind::Absent) {
      return rfl::error(
          "Invalid JSON-RPC message: cannot combine 'method' with 'result' or "
          "'error'");
    }
    std::optional<rfl::json::Raw> params = std::nullopt;
    if (_obj.params_kind != ScannedValKind::Absent) {
      if (_obj.params_kind != ScannedValKind::Object &&
          _obj.params_kind != ScannedValKind::Array) {
        return rfl::error(
            "Invalid JSON-RPC request: 'params' must be an object or array");
      }
      params = rfl::json::Raw::from_trusted_string(_obj.params_raw);
    }
    if (_obj.id_kind == ScannedValKind::Absent) {
      return PeerMessage{ParsedNotification{
          .method = std::string(_obj.method_str),
          .params = std::move(params),
      }};
    }
    if (!is_valid_id_kind(_obj.id_kind)) {
      return rfl::error(
          "Invalid JSON-RPC request: 'id' must be string, number, or null");
    }
    return PeerMessage{ParsedRequest{
        .id = RequestId::from_raw(
            rfl::json::Raw::from_trusted_string(_obj.id_raw)),
        .method = std::string(_obj.method_str),
        .params = std::move(params),
    }};
  }
  auto resp = decode_response_from_scanned(_obj);
  if (!resp) return rfl::error(resp.error().what());
  return PeerMessage{std::move(*resp)};
}

inline Result<PeerMessage> decode_peer_message_from_dom(
    const rfl::json::internal::JsonDomNode* _root) {
  using rpc::internal::dom_obj_get;
  if (!_root || !_root->is_obj()) {
    return rfl::error("Invalid JSON-RPC message: expected a JSON object");
  }
  const auto ver =
      rpc::internal::extract_string_view(dom_obj_get(_root, "jsonrpc"));
  if (!ver || *ver != "2.0") {
    return rfl::error("Invalid JSON-RPC message: expected jsonrpc \"2.0\"");
  }
  const auto* method_val = dom_obj_get(_root, "method");
  if (method_val) {
    if (!method_val->is_str()) {
      return rfl::error("Invalid JSON-RPC request: 'method' must be a string");
    }
    if (dom_obj_get(_root, "result") || dom_obj_get(_root, "error")) {
      return rfl::error(
          "Invalid JSON-RPC message: cannot combine 'method' with 'result' or "
          "'error'");
    }
    std::optional<rfl::json::Raw> params = std::nullopt;
    if (const auto* params_val = dom_obj_get(_root, "params")) {
      if (!params_val->is_obj() && !params_val->is_arr()) {
        return rfl::error(
            "Invalid JSON-RPC request: 'params' must be an object or array");
      }
      auto raw_params = rpc::internal::extract_raw_json(params_val);
      if (!raw_params) {
        return rfl::error(
            "Invalid JSON-RPC request: failed to serialize 'params'");
      }
      params = rfl::json::Raw::from_trusted_string(std::move(*raw_params));
    }
    const auto* id_val = dom_obj_get(_root, "id");
    if (!id_val) {
      return PeerMessage{ParsedNotification{
          .method = std::string(method_val->as_str()),
          .params = std::move(params),
      }};
    }
    if (!is_valid_id_val(id_val)) {
      return rfl::error(
          "Invalid JSON-RPC request: 'id' must be string, number, or null");
    }
    auto id_opt = rpc::internal::extract_request_id(id_val);
    if (!id_opt) {
      return rfl::error("Invalid JSON-RPC request: failed to capture 'id'");
    }
    return PeerMessage{ParsedRequest{
        .id = std::move(*id_opt),
        .method = std::string(method_val->as_str()),
        .params = std::move(params),
    }};
  }
  auto resp = decode_response_from_dom(_root);
  if (!resp) return rfl::error(resp.error().what());
  return PeerMessage{std::move(*resp)};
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
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  if (!rfl::json::internal::parse_json_dom(_frame, 0, doc, err_msg)) {
    return rfl::error("Parse error: " +
                      (err_msg.empty() ? std::string("invalid JSON")
                                       : std::move(err_msg)));
  }
  return decode_response_from_dom(doc.root);
}

inline Result<PeerMessage> decode_message_dom_fallback(
    const std::string_view _frame) {
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  if (!rfl::json::internal::parse_json_dom(_frame, 0, doc, err_msg)) {
    return rfl::error("Parse error: " +
                      (err_msg.empty() ? std::string("invalid JSON")
                                       : std::move(err_msg)));
  }
  if (doc.root && doc.root->is_arr()) {
    return rfl::error(
        "Invalid JSON-RPC message: expected a single JSON object, got a batch "
        "array");
  }
  return decode_peer_message_from_dom(doc.root);
}

inline Result<std::vector<ParsedResponse>> decode_responses_dom_fallback(
    const std::string_view _frame) {
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  if (!rfl::json::internal::parse_json_dom(_frame, 0, doc, err_msg)) {
    return rfl::error("Parse error: " +
                      (err_msg.empty() ? std::string("invalid JSON")
                                       : std::move(err_msg)));
  }
  if (!doc.root) {
    return rfl::error("Invalid JSON-RPC response: empty document");
  }
  if (doc.root->is_arr()) {
    if (doc.root->arr_size() == 0U) {
      return rfl::error("Invalid JSON-RPC batch response: empty array");
    }
    std::vector<ParsedResponse> out;
    out.reserve(doc.root->arr_size());
    for (const auto* it = doc.root->arr_head(); it; it = it->next) {
      auto resp = decode_response_from_dom(it->val);
      if (!resp) return rfl::error(resp.error().what());
      out.push_back(std::move(*resp));
    }
    return out;
  }
  auto resp = decode_response_from_dom(doc.root);
  if (!resp) return rfl::error(resp.error().what());
  std::vector<ParsedResponse> out;
  out.push_back(std::move(*resp));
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

/// Encodes an outgoing JSON-RPC 2.0 request for a parameterless `Procedure`
/// contract (payload is `rfl::Nothing`), omitting `"params"`.
template <class Proc, class... WirePs>
  requires(internal::ProcedureContract<Proc> &&
           std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
std::string encode_request(const RequestId& _id) {
  return encode_request(_id, rpc::internal::procedure_name_view<Proc>());
}

/// Encodes an outgoing JSON-RPC 2.0 request for a typed `Procedure` contract.
template <class Proc, class... WirePs>
  requires(internal::ProcedureContract<Proc> &&
           !std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
std::string encode_request(
    const RequestId& _id,
    const rpc::internal::procedure_payload_t<Proc>& _payload) {
  return encode_request<WirePs...>(
      _id, rpc::internal::procedure_name_view<Proc>(), _payload);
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

/// Encodes an outgoing JSON-RPC 2.0 notification for a parameterless
/// `Procedure` contract (payload is `rfl::Nothing`).
template <class Proc, class... WirePs>
  requires(internal::ProcedureContract<Proc> &&
           std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
std::string encode_notification() {
  return encode_notification(rpc::internal::procedure_name_view<Proc>());
}

/// Encodes an outgoing JSON-RPC 2.0 notification for a typed `Procedure`
/// contract.
template <class Proc, class... WirePs>
  requires(internal::ProcedureContract<Proc> &&
           !std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
std::string encode_notification(
    const rpc::internal::procedure_payload_t<Proc>& _payload) {
  return encode_notification<WirePs...>(
      rpc::internal::procedure_name_view<Proc>(), _payload);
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

/// Decodes a single JSON-RPC 2.0 message (`ParsedRequest`,
/// `ParsedNotification`, or `ParsedResponse`) in a single zero-DOM scan on the
/// hot path, falling back to native `JsonDom` for escaped/exotic inputs.
inline Result<PeerMessage> decode_message(const std::string_view _frame) {
  using rpc::internal::ScannedObject;
  using rpc::internal::ScanStatus;

  ScannedObject obj{};
  bool is_array = false;
  bool empty_array = false;
  if (rpc::internal::scan_single_frame_root(_frame, obj, is_array,
                                            empty_array) != ScanStatus::Ok) {
    return internal::decode_message_dom_fallback(_frame);
  }
  if (is_array) {
    return rfl::error(
        "Invalid JSON-RPC message: expected a single JSON object, got a batch "
        "array");
  }
  return internal::decode_peer_message_from_scanned(obj);
}

/// Decodes a JSON-RPC 2.0 response frame (`result` or `error`), preserving
/// `"result": null` faithfully via `ParsedResponse::has_result`.
inline Result<ParsedResponse> decode_response(const std::string_view _frame) {
  using rpc::internal::ScannedObject;
  using rpc::internal::ScanStatus;

  ScannedObject obj{};
  bool is_array = false;
  bool empty_array = false;
  if (rpc::internal::scan_single_frame_root(_frame, obj, is_array,
                                            empty_array) != ScanStatus::Ok) {
    return internal::decode_response_dom_fallback(_frame);
  }
  if (is_array) {
    return rfl::error("Invalid JSON-RPC response: expected a JSON object");
  }
  return internal::decode_response_from_scanned(obj);
}

/// Decodes either a single JSON-RPC 2.0 response object OR a batch array of
/// JSON-RPC 2.0 responses in a single zero-DOM scan on the hot path.
inline Result<std::vector<ParsedResponse>> decode_responses(
    const std::string_view _frame) {
  using rfl::json::internal::skip_ws_fast;
  using rpc::internal::ScannedObject;
  using rpc::internal::ScanStatus;

  const char* p = _frame.data();
  const char* const end = p + _frame.size();
  p = skip_ws_fast(p, end);
  if (p >= end) {
    return internal::decode_responses_dom_fallback(_frame);
  }
  if (*p == '{') {
    ScannedObject obj{};
    const char* const after = rpc::internal::scan_json_object(p, end, obj);
    if (!after || skip_ws_fast(after, end) != end) {
      return internal::decode_responses_dom_fallback(_frame);
    }
    auto resp = internal::decode_response_from_scanned(obj);
    if (!resp) return rfl::error(resp.error().what());
    std::vector<ParsedResponse> out;
    out.push_back(std::move(*resp));
    return out;
  }
  if (*p == '[') {
    std::vector<ScannedObject> items;
    if (rpc::internal::scan_json_batch(p, end, items) != ScanStatus::Ok) {
      return internal::decode_responses_dom_fallback(_frame);
    }
    if (items.empty()) {
      return rfl::error("Invalid JSON-RPC batch response: empty array");
    }
    std::vector<ParsedResponse> out;
    out.reserve(items.size());
    for (const auto& item : items) {
      auto resp = internal::decode_response_from_scanned(item);
      if (!resp) return rfl::error(resp.error().what());
      out.push_back(std::move(*resp));
    }
    return out;
  }
  return internal::decode_responses_dom_fallback(_frame);
}

/// Encoded outgoing JSON-RPC 2.0 request along with its assigned `RequestId`.
struct OutgoingRequest {
  RequestId id{};
  std::string frame{};
};

/// Transport-agnostic, thread-safe JSON-RPC 2.0 client helper managing request
/// IDs, pending-response correlation, single & batch response dispatch,
/// per-request cancellation/timeout, and disconnect cleanup.
///
/// All user callbacks are invoked after releasing internal mutexes, so
/// callbacks may safely issue follow-up requests, cancel other requests, or
/// query `pending_count()` without deadlocking.
class Client {
 public:
  using SendFn = std::function<void(std::string)>;
  using ResponseCallback = std::function<void(const ParsedResponse&)>;

  explicit Client(SendFn _send = {}, const std::int64_t _initial_id = 1)
      : send_(std::move(_send)), next_id_(_initial_id) {}

  Client(const Client&) = delete;
  Client& operator=(const Client&) = delete;

  /// Installs or replaces the outgoing frame transport used by `send_request`,
  /// `call`, and `notify`.
  void set_sender(SendFn _send) {
    std::lock_guard<std::mutex> lock(send_mutex_);
    send_ = std::move(_send);
  }

  /// Allocates the next monotonic integer `RequestId`.
  RequestId next_id() noexcept {
    return RequestId(next_id_.fetch_add(1, std::memory_order_relaxed));
  }

  /// Registers `_on_response` for `_id` and returns `{id, frame}` without
  /// touching any transport (ideal for custom transports or `encode_batch`).
  OutgoingRequest prepare_request(const RequestId& _id,
                                  const std::string_view _method,
                                  ResponseCallback _on_response) {
    register_pending(_id, std::move(_on_response));
    return OutgoingRequest{.id = _id, .frame = encode_request(_id, _method)};
  }

  OutgoingRequest prepare_request(const std::string_view _method,
                                  ResponseCallback _on_response) {
    return prepare_request(next_id(), _method, std::move(_on_response));
  }

  template <class... WirePs, class Payload>
  OutgoingRequest prepare_request(const RequestId& _id,
                                  const std::string_view _method,
                                  const Payload& _payload,
                                  ResponseCallback _on_response) {
    register_pending(_id, std::move(_on_response));
    return OutgoingRequest{
        .id = _id,
        .frame = encode_request<WirePs...>(_id, _method, _payload),
    };
  }

  template <class... WirePs, class Payload>
  OutgoingRequest prepare_request(const std::string_view _method,
                                  const Payload& _payload,
                                  ResponseCallback _on_response) {
    return prepare_request<WirePs...>(next_id(), _method, _payload,
                                      std::move(_on_response));
  }

  /// Registers a typed procedure callback (`void(Result<Outcome<...>>)`) and
  /// returns `{id, frame}` for a parameterless `Procedure` contract.
  template <class Proc, class... WirePs, class Fn>
    requires(internal::ProcedureContract<Proc> &&
             std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  OutgoingRequest prepare_call(const RequestId& _id, Fn&& _on_outcome) {
    register_pending(
        _id, wrap_procedure_callback<Proc, WirePs...>(
                 std::forward<Fn>(_on_outcome)));
    return OutgoingRequest{
        .id = _id,
        .frame = encode_request<Proc, WirePs...>(_id),
    };
  }

  template <class Proc, class... WirePs, class Fn>
    requires(internal::ProcedureContract<Proc> &&
             std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  OutgoingRequest prepare_call(Fn&& _on_outcome) {
    return prepare_call<Proc, WirePs...>(next_id(),
                                         std::forward<Fn>(_on_outcome));
  }

  /// Registers a typed procedure callback (`void(Result<Outcome<...>>)`) and
  /// returns `{id, frame}` for a `Procedure` contract with payload.
  template <class Proc, class... WirePs, class Fn>
    requires(internal::ProcedureContract<Proc> &&
             !std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  OutgoingRequest prepare_call(
      const RequestId& _id,
      const rpc::internal::procedure_payload_t<Proc>& _payload,
      Fn&& _on_outcome) {
    register_pending(
        _id, wrap_procedure_callback<Proc, WirePs...>(
                 std::forward<Fn>(_on_outcome)));
    return OutgoingRequest{
        .id = _id,
        .frame = encode_request<Proc, WirePs...>(_id, _payload),
    };
  }

  template <class Proc, class... WirePs, class Fn>
    requires(internal::ProcedureContract<Proc> &&
             !std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  OutgoingRequest prepare_call(
      const rpc::internal::procedure_payload_t<Proc>& _payload,
      Fn&& _on_outcome) {
    return prepare_call<Proc, WirePs...>(next_id(), _payload,
                                         std::forward<Fn>(_on_outcome));
  }

  /// Encodes, registers, and sends a parameterless JSON-RPC 2.0 request via
  /// the configured `SendFn`.
  Result<RequestId> send_request(const RequestId& _id,
                                 const std::string_view _method,
                                 ResponseCallback _on_response) {
    auto sender = copy_sender();
    if (!sender) {
      return rfl::error("JSON-RPC Client has no outgoing sender configured");
    }
    auto req = prepare_request(_id, _method, std::move(_on_response));
    sender(std::move(req.frame));
    return req.id;
  }

  Result<RequestId> send_request(const std::string_view _method,
                                 ResponseCallback _on_response) {
    return send_request(next_id(), _method, std::move(_on_response));
  }

  /// Encodes, registers, and sends a JSON-RPC 2.0 request with `_payload` via
  /// the configured `SendFn`.
  template <class... WirePs, class Payload>
  Result<RequestId> send_request(const RequestId& _id,
                                 const std::string_view _method,
                                 const Payload& _payload,
                                 ResponseCallback _on_response) {
    auto sender = copy_sender();
    if (!sender) {
      return rfl::error("JSON-RPC Client has no outgoing sender configured");
    }
    auto req =
        prepare_request<WirePs...>(_id, _method, _payload,
                                   std::move(_on_response));
    sender(std::move(req.frame));
    return req.id;
  }

  template <class... WirePs, class Payload>
  Result<RequestId> send_request(const std::string_view _method,
                                 const Payload& _payload,
                                 ResponseCallback _on_response) {
    return send_request<WirePs...>(next_id(), _method, _payload,
                                   std::move(_on_response));
  }

  /// Typed procedure call over the configured `SendFn` (parameterless `Proc`).
  template <class Proc, class... WirePs, class Fn>
    requires(internal::ProcedureContract<Proc> &&
             std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  Result<RequestId> call(Fn&& _on_outcome) {
    auto sender = copy_sender();
    if (!sender) {
      return rfl::error("JSON-RPC Client has no outgoing sender configured");
    }
    auto req =
        prepare_call<Proc, WirePs...>(next_id(), std::forward<Fn>(_on_outcome));
    sender(std::move(req.frame));
    return req.id;
  }

  /// Typed procedure call over the configured `SendFn` (`Proc` with payload).
  template <class Proc, class... WirePs, class Fn>
    requires(internal::ProcedureContract<Proc> &&
             !std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  Result<RequestId> call(
      const rpc::internal::procedure_payload_t<Proc>& _payload,
      Fn&& _on_outcome) {
    auto sender = copy_sender();
    if (!sender) {
      return rfl::error("JSON-RPC Client has no outgoing sender configured");
    }
    auto req = prepare_call<Proc, WirePs...>(next_id(), _payload,
                                             std::forward<Fn>(_on_outcome));
    sender(std::move(req.frame));
    return req.id;
  }

  /// Encodes and sends a parameterless notification via the configured `SendFn`.
  Result<Nothing> notify(const std::string_view _method) {
    auto sender = copy_sender();
    if (!sender) {
      return rfl::error("JSON-RPC Client has no outgoing sender configured");
    }
    sender(encode_notification(_method));
    return Nothing{};
  }

  /// Encodes and sends a notification with `_payload` via the configured
  /// `SendFn`.
  template <class... WirePs, class Payload>
  Result<Nothing> notify(const std::string_view _method,
                         const Payload& _payload) {
    auto sender = copy_sender();
    if (!sender) {
      return rfl::error("JSON-RPC Client has no outgoing sender configured");
    }
    sender(encode_notification<WirePs...>(_method, _payload));
    return Nothing{};
  }

  /// Encodes and sends a parameterless `Procedure` notification via `SendFn`.
  template <class Proc, class... WirePs>
    requires(internal::ProcedureContract<Proc> &&
             std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  Result<Nothing> notify() {
    return notify(rpc::internal::procedure_name_view<Proc>());
  }

  /// Encodes and sends a typed `Procedure` notification via `SendFn`.
  template <class Proc, class... WirePs>
    requires(internal::ProcedureContract<Proc> &&
             !std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  Result<Nothing> notify(
      const rpc::internal::procedure_payload_t<Proc>& _payload) {
    return notify<WirePs...>(rpc::internal::procedure_name_view<Proc>(),
                             _payload);
  }

  /// Resolves a decoded JSON-RPC 2.0 response against pending callbacks.
  /// Returns `true` if a matching pending request was found and invoked.
  bool handle_response(const ParsedResponse& _resp) {
    ResponseCallback cb;
    {
      std::lock_guard<std::mutex> lock(pending_mutex_);
      const auto it = pending_.find(_resp.id);
      if (it == pending_.end()) return false;
      cb = std::move(it->second);
      pending_.erase(it);
    }
    if (cb) cb(_resp);
    return true;
  }

  /// Decodes a single response frame OR a batch array of responses and invokes
  /// matching pending callbacks. Returns the number of matched callbacks.
  Result<std::size_t> handle_response_frame(const std::string_view _frame) {
    auto responses = decode_responses(_frame);
    if (!responses) return rfl::error(responses.error().what());
    std::size_t matched = 0;
    for (const auto& resp : *responses) {
      if (handle_response(resp)) ++matched;
    }
    return matched;
  }

  /// Removes a pending request without invoking its callback.
  bool cancel(const RequestId& _id) {
    std::lock_guard<std::mutex> lock(pending_mutex_);
    return pending_.erase(_id) > 0U;
  }

  /// Removes a pending request and invokes its callback with a synthetic
  /// error response (e.g. on timeout).
  bool fail_pending(const RequestId& _id, ErrorObject _error) {
    ResponseCallback cb;
    {
      std::lock_guard<std::mutex> lock(pending_mutex_);
      const auto it = pending_.find(_id);
      if (it == pending_.end()) return false;
      cb = std::move(it->second);
      pending_.erase(it);
    }
    if (cb) {
      ParsedResponse resp{};
      resp.id = _id;
      resp.error = std::move(_error);
      resp.has_result = false;
      cb(resp);
    }
    return true;
  }

  /// Drains all pending requests and invokes every callback with a synthetic
  /// error response (e.g. on disconnect, EOF, or child process exit).
  std::size_t fail_all_pending(const ErrorObject& _error) {
    std::map<RequestId, ResponseCallback> drained;
    {
      std::lock_guard<std::mutex> lock(pending_mutex_);
      drained.swap(pending_);
    }
    for (auto& [id, cb] : drained) {
      if (cb) {
        ParsedResponse resp{};
        resp.id = id;
        resp.error = _error;
        resp.has_result = false;
        cb(resp);
      }
    }
    return drained.size();
  }

  std::size_t pending_count() const {
    std::lock_guard<std::mutex> lock(pending_mutex_);
    return pending_.size();
  }

  /// Copies the configured outgoing transport callback (empty if unset).
  SendFn copy_sender() const {
    std::lock_guard<std::mutex> lock(send_mutex_);
    return send_;
  }

 private:
  void register_pending(const RequestId& _id, ResponseCallback _cb) {
    if (!_cb) return;
    std::lock_guard<std::mutex> lock(pending_mutex_);
    pending_[_id] = std::move(_cb);
  }

  template <class Proc, class... WirePs, class Fn>
  static ResponseCallback wrap_procedure_callback(Fn&& _fn) {
    return [fn = std::forward<Fn>(_fn)](const ParsedResponse& _resp) mutable {
      fn(_resp.template decode_outcome<Proc, WirePs...>());
    };
  }

  mutable std::mutex send_mutex_{};
  SendFn send_{};
  std::atomic<std::int64_t> next_id_{1};
  mutable std::mutex pending_mutex_{};
  std::map<RequestId, ResponseCallback> pending_{};
};

/// Transport-agnostic bidirectional JSON-RPC 2.0 endpoint combining an
/// outgoing `Client` (request correlation) with either an attached
/// `rfl::rpc::Router<WirePs...>` (sync/async server dispatch) or raw
/// `on_request` / `on_notification` callbacks (for proxy/plugin bridges).
///
/// Incoming frames are demuxed on the zero-DOM fast path:
/// - `Response` frames resolve matching pending `Client` callbacks (or invoke
///   `on_unmatched_response`).
/// - `Request` and `Notification` frames dispatch to the attached `Router` (or
///   to `on_request` / `on_notification` when no `Router` is attached).
/// - `Batch` frames support pure response batches, pure request/notification
///   batches, and mixed response + request batches while preserving batch reply
///   order.
template <class... WirePs>
class Peer {
 public:
  using RequestCallback = std::function<void(const ParsedRequest&)>;
  using NotificationCallback = std::function<void(const ParsedNotification&)>;
  using InvalidFrameCallback =
      std::function<void(std::string_view, const rfl::Error&)>;

  explicit Peer(Client::SendFn _send = {}, const std::int64_t _initial_id = 1)
      : client_(std::move(_send), _initial_id) {}

  explicit Peer(const Router<WirePs...>& _router, Client::SendFn _send = {},
                const std::int64_t _initial_id = 1)
      : router_(&_router), client_(std::move(_send), _initial_id) {}

  Peer(const Peer&) = delete;
  Peer& operator=(const Peer&) = delete;

  Client& client() noexcept { return client_; }
  const Client& client() const noexcept { return client_; }

  Peer& set_router(const Router<WirePs...>* _router) noexcept {
    router_ = _router;
    return *this;
  }

  Peer& set_sender(Client::SendFn _send) {
    client_.set_sender(std::move(_send));
    return *this;
  }

  /// Callback invoked for incoming requests when no `Router` is attached.
  Peer& on_request(RequestCallback _cb) {
    on_request_ = std::move(_cb);
    return *this;
  }

  /// Callback invoked for incoming notifications when no `Router` is attached.
  Peer& on_notification(NotificationCallback _cb) {
    on_notification_ = std::move(_cb);
    return *this;
  }

  /// Callback invoked when a valid incoming response does not match any
  /// pending outgoing request ID.
  Peer& on_unmatched_response(Client::ResponseCallback _cb) {
    on_unmatched_response_ = std::move(_cb);
    return *this;
  }

  /// Callback invoked when an incoming frame (or batch item) is malformed.
  Peer& on_invalid_frame(InvalidFrameCallback _cb) {
    on_invalid_frame_ = std::move(_cb);
    return *this;
  }

  // ---- Outgoing client forwarding helpers ----

  RequestId next_id() noexcept { return client_.next_id(); }

  OutgoingRequest prepare_request(const RequestId& _id,
                                  const std::string_view _method,
                                  Client::ResponseCallback _on_response) {
    return client_.prepare_request(_id, _method, std::move(_on_response));
  }

  OutgoingRequest prepare_request(const std::string_view _method,
                                  Client::ResponseCallback _on_response) {
    return client_.prepare_request(_method, std::move(_on_response));
  }

  template <class Payload>
  OutgoingRequest prepare_request(const RequestId& _id,
                                  const std::string_view _method,
                                  const Payload& _payload,
                                  Client::ResponseCallback _on_response) {
    return client_.template prepare_request<WirePs...>(
        _id, _method, _payload, std::move(_on_response));
  }

  template <class Payload>
  OutgoingRequest prepare_request(const std::string_view _method,
                                  const Payload& _payload,
                                  Client::ResponseCallback _on_response) {
    return client_.template prepare_request<WirePs...>(
        _method, _payload, std::move(_on_response));
  }

  template <class Proc, class Fn>
    requires(internal::ProcedureContract<Proc> &&
             std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  OutgoingRequest prepare_call(Fn&& _on_outcome) {
    return client_.template prepare_call<Proc, WirePs...>(
        std::forward<Fn>(_on_outcome));
  }

  template <class Proc, class Fn>
    requires(internal::ProcedureContract<Proc> &&
             !std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  OutgoingRequest prepare_call(
      const rpc::internal::procedure_payload_t<Proc>& _payload,
      Fn&& _on_outcome) {
    return client_.template prepare_call<Proc, WirePs...>(
        _payload, std::forward<Fn>(_on_outcome));
  }

  Result<RequestId> send_request(const RequestId& _id,
                                 const std::string_view _method,
                                 Client::ResponseCallback _on_response) {
    return client_.send_request(_id, _method, std::move(_on_response));
  }

  Result<RequestId> send_request(const std::string_view _method,
                                 Client::ResponseCallback _on_response) {
    return client_.send_request(_method, std::move(_on_response));
  }

  template <class Payload>
  Result<RequestId> send_request(const RequestId& _id,
                                 const std::string_view _method,
                                 const Payload& _payload,
                                 Client::ResponseCallback _on_response) {
    return client_.template send_request<WirePs...>(_id, _method, _payload,
                                                    std::move(_on_response));
  }

  template <class Payload>
  Result<RequestId> send_request(const std::string_view _method,
                                 const Payload& _payload,
                                 Client::ResponseCallback _on_response) {
    return client_.template send_request<WirePs...>(_method, _payload,
                                                    std::move(_on_response));
  }

  template <class Proc, class Fn>
    requires(internal::ProcedureContract<Proc> &&
             std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  Result<RequestId> call(Fn&& _on_outcome) {
    return client_.template call<Proc, WirePs...>(
        std::forward<Fn>(_on_outcome));
  }

  template <class Proc, class Fn>
    requires(internal::ProcedureContract<Proc> &&
             !std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  Result<RequestId> call(
      const rpc::internal::procedure_payload_t<Proc>& _payload,
      Fn&& _on_outcome) {
    return client_.template call<Proc, WirePs...>(
        _payload, std::forward<Fn>(_on_outcome));
  }

  Result<Nothing> notify(const std::string_view _method) {
    return client_.notify(_method);
  }

  template <class Payload>
  Result<Nothing> notify(const std::string_view _method,
                         const Payload& _payload) {
    return client_.template notify<WirePs...>(_method, _payload);
  }

  template <class Proc>
    requires(internal::ProcedureContract<Proc> &&
             std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  Result<Nothing> notify() {
    return client_.template notify<Proc, WirePs...>();
  }

  template <class Proc>
    requires(internal::ProcedureContract<Proc> &&
             !std::same_as<rpc::internal::procedure_payload_t<Proc>, Nothing>)
  Result<Nothing> notify(
      const rpc::internal::procedure_payload_t<Proc>& _payload) {
    return client_.template notify<Proc, WirePs...>(_payload);
  }

  bool cancel(const RequestId& _id) { return client_.cancel(_id); }

  bool fail_pending(const RequestId& _id, ErrorObject _error) {
    return client_.fail_pending(_id, std::move(_error));
  }

  std::size_t fail_all_pending(const ErrorObject& _error) {
    return client_.fail_all_pending(_error);
  }

  std::size_t pending_count() const { return client_.pending_count(); }

  // ---- Incoming bidirectional frame handling ----

  /// Handles one incoming frame synchronously and returns any outgoing reply
  /// frame (or `std::nullopt` for responses and notifications).
  std::optional<std::string> handle_frame(const std::string_view _frame,
                                          void* const _user_data = nullptr) {
    std::optional<std::string> reply;
    handle_frame(
        _frame,
        [&](std::string _out) { reply = std::move(_out); },
        _user_data);
    return reply;
  }

  /// Handles one incoming frame synchronously, resolving responses on `client_`
  /// and dispatching incoming requests/notifications to `router_` (emitting
  /// replies via `_emit`) or raw callbacks.
  template <class EmitFn>
    requires std::invocable<EmitFn&, std::string>
  void handle_frame(const std::string_view _frame, EmitFn&& _emit,
                    void* const _user_data = nullptr) {
    const PeerMessageKind kind = classify_frame(_frame);
    if (kind == PeerMessageKind::Response) {
      auto resp = decode_response(_frame);
      if (resp) {
        deliver_response(*resp);
      } else {
        notify_invalid(_frame, resp.error());
      }
      return;
    }

    if (kind == PeerMessageKind::Batch) {
      handle_batch_sync(_frame, std::forward<EmitFn>(_emit), _user_data);
      return;
    }

    if (router_ != nullptr) {
      if (kind == PeerMessageKind::Invalid && on_invalid_frame_) {
        on_invalid_frame_(_frame, rfl::Error("Invalid JSON-RPC 2.0 frame"));
      }
      jsonrpc::handle_frame(_frame, *router_, std::forward<EmitFn>(_emit),
                            _user_data);
      return;
    }

    auto decoded = decode_message(_frame);
    if (!decoded) {
      notify_invalid(_frame, decoded.error());
      return;
    }
    deliver_raw_message(*decoded);
  }

  /// Handles one incoming frame synchronously and automatically sends any
  /// outgoing reply via the `Client`'s configured `SendFn`.
  void on_frame(const std::string_view _frame,
                void* const _user_data = nullptr) {
    handle_frame(
        _frame,
        [this](std::string _out) {
          if (auto sender = client_.copy_sender()) {
            sender(std::move(_out));
          }
        },
        _user_data);
  }

  /// Handles one incoming frame asynchronously (supporting sync/async `Router`
  /// handlers, responses, pure response batches, and mixed batches).
  template <class EmitFn>
    requires std::invocable<EmitFn&, std::string>
  void handle_frame_async(const std::string_view _frame, EmitFn&& _emit,
                          std::function<void()> _on_done = {},
                          void* const _user_data = nullptr) {
    const PeerMessageKind kind = classify_frame(_frame);
    if (kind == PeerMessageKind::Response) {
      auto resp = decode_response(_frame);
      if (resp) {
        deliver_response(*resp);
      } else {
        notify_invalid(_frame, resp.error());
      }
      if (_on_done) _on_done();
      return;
    }

    if (kind == PeerMessageKind::Batch) {
      handle_batch_async(_frame, std::forward<EmitFn>(_emit),
                         std::move(_on_done), _user_data);
      return;
    }

    if (router_ != nullptr) {
      if (kind == PeerMessageKind::Invalid && on_invalid_frame_) {
        on_invalid_frame_(_frame, rfl::Error("Invalid JSON-RPC 2.0 frame"));
      }
      jsonrpc::handle_frame_async(_frame, *router_, std::forward<EmitFn>(_emit),
                                  std::move(_on_done), _user_data);
      return;
    }

    auto decoded = decode_message(_frame);
    if (!decoded) {
      notify_invalid(_frame, decoded.error());
    } else {
      deliver_raw_message(*decoded);
    }
    if (_on_done) _on_done();
  }

  /// Handles one incoming frame asynchronously and automatically sends any
  /// outgoing reply via the `Client`'s configured `SendFn`.
  void on_frame_async(const std::string_view _frame,
                      std::function<void()> _on_done = {},
                      void* const _user_data = nullptr) {
    handle_frame_async(
        _frame,
        [this](std::string _out) {
          if (auto sender = client_.copy_sender()) {
            sender(std::move(_out));
          }
        },
        std::move(_on_done), _user_data);
  }

 private:
  void deliver_response(const ParsedResponse& _resp) {
    if (!client_.handle_response(_resp) && on_unmatched_response_) {
      on_unmatched_response_(_resp);
    }
  }

  void notify_invalid(const std::string_view _frame, const rfl::Error& _err) {
    if (on_invalid_frame_) {
      on_invalid_frame_(_frame, _err);
    }
  }

  void deliver_raw_message(const PeerMessage& _msg) {
    std::visit(
        [this]<class T>(const T& _m) {
          if constexpr (std::same_as<T, ParsedRequest>) {
            if (on_request_) on_request_(_m);
          } else if constexpr (std::same_as<T, ParsedNotification>) {
            if (on_notification_) on_notification_(_m);
          } else {
            deliver_response(_m);
          }
        },
        _msg);
  }

  std::optional<std::string> dispatch_one_sync(
      const rpc::internal::ParsedMessage& _msg) const {
    using rpc::internal::ParsedMessage;
    if (_msg.kind == ParsedMessage::Kind::Invalid) {
      return internal::Codec::encode_invalid_message(_msg);
    }
    if (_msg.kind != ParsedMessage::Kind::Request || router_ == nullptr) {
      return std::nullopt;
    }
    const RequestId effective_id = _msg.ctx.id.value_or(RequestId{});
    const Response resp = router_->dispatch(_msg.ctx, _msg.params_view());
    if (_msg.ctx.is_notification) {
      return std::nullopt;
    }
    return internal::Codec::encode_response(effective_id, resp);
  }

  template <class EmitFn>
  void handle_batch_sync(const std::string_view _frame, EmitFn&& _emit,
                         void* const _user_data) {
    using rfl::json::internal::skip_ws_fast;
    using rpc::internal::ParsedMessage;
    using rpc::internal::ScannedObject;
    using rpc::internal::ScanStatus;

    const char* p = _frame.data();
    const char* const end = p + _frame.size();
    p = skip_ws_fast(p, end);

    std::vector<ScannedObject> items;
    if (p < end && *p == '[' &&
        rpc::internal::scan_json_batch(p, end, items) == ScanStatus::Ok) {
      if (items.empty()) {
        if (router_ != nullptr) {
          jsonrpc::handle_frame(_frame, *router_, std::forward<EmitFn>(_emit),
                                _user_data);
        } else {
          notify_invalid(_frame,
                         rfl::Error("Invalid Request: empty batch array"));
        }
        return;
      }

      bool any_response = false;
      for (const auto& item : items) {
        if (internal::looks_like_response_scanned(item)) {
          any_response = true;
          break;
        }
      }
      if (!any_response && router_ != nullptr) {
        jsonrpc::handle_frame(_frame, *router_, std::forward<EmitFn>(_emit),
                              _user_data);
        return;
      }

      std::vector<std::string> replies;
      for (const auto& item : items) {
        if (internal::looks_like_response_scanned(item)) {
          auto resp = internal::decode_response_from_scanned(item);
          if (resp) {
            deliver_response(*resp);
          } else {
            notify_invalid(_frame, resp.error());
          }
        } else if (router_ != nullptr) {
          ParsedMessage msg{};
          (void)internal::Codec::parse_scanned(item, msg);
          msg.ctx.user_data = _user_data;
          if (auto out = dispatch_one_sync(msg)) {
            replies.push_back(std::move(*out));
          }
        } else {
          auto decoded = internal::decode_peer_message_from_scanned(item);
          if (decoded) {
            deliver_raw_message(*decoded);
          } else {
            notify_invalid(_frame, decoded.error());
          }
        }
      }
      if (!replies.empty()) {
        _emit(encode_batch(replies));
      }
      return;
    }

    handle_batch_sync_dom_fallback(_frame, std::forward<EmitFn>(_emit),
                                   _user_data);
  }

  template <class EmitFn>
  void handle_batch_sync_dom_fallback(const std::string_view _frame,
                                      EmitFn&& _emit, void* const _user_data) {
    rfl::json::internal::JsonDomDoc doc;
    std::string err_msg;
    if (!rfl::json::internal::parse_json_dom(_frame, 0, doc, err_msg) ||
        !doc.root || !doc.root->is_arr()) {
      if (router_ != nullptr) {
        jsonrpc::handle_frame(_frame, *router_, std::forward<EmitFn>(_emit),
                              _user_data);
      } else {
        notify_invalid(_frame,
                       rfl::Error(err_msg.empty() ? "Invalid JSON-RPC batch"
                                                  : err_msg));
      }
      return;
    }

    std::vector<std::string> replies;
    for (const auto* it = doc.root->arr_head(); it; it = it->next) {
      if (internal::looks_like_response_dom(it->val)) {
        auto resp = internal::decode_response_from_dom(it->val);
        if (resp) {
          deliver_response(*resp);
        } else {
          notify_invalid(_frame, resp.error());
        }
      } else if (router_ != nullptr) {
        auto msg = internal::Codec::parse_object(it->val);
        msg.ctx.user_data = _user_data;
        if (auto out = dispatch_one_sync(msg)) {
          replies.push_back(std::move(*out));
        }
      } else {
        auto decoded = internal::decode_peer_message_from_dom(it->val);
        if (decoded) {
          deliver_raw_message(*decoded);
        } else {
          notify_invalid(_frame, decoded.error());
        }
      }
    }
    if (!replies.empty()) {
      _emit(encode_batch(replies));
    }
  }

  template <class EmitFn>
  void handle_batch_async(const std::string_view _frame, EmitFn&& _emit,
                          std::function<void()> _on_done,
                          void* const _user_data) {
    using rfl::json::internal::skip_ws_fast;
    using rpc::internal::ParsedMessage;
    using rpc::internal::ScannedObject;
    using rpc::internal::ScanStatus;

    const char* p = _frame.data();
    const char* const end = p + _frame.size();
    p = skip_ws_fast(p, end);

    std::vector<ScannedObject> items;
    if (p < end && *p == '[' &&
        rpc::internal::scan_json_batch(p, end, items) == ScanStatus::Ok) {
      if (items.empty()) {
        if (router_ != nullptr) {
          jsonrpc::handle_frame_async(_frame, *router_,
                                      std::forward<EmitFn>(_emit),
                                      std::move(_on_done), _user_data);
        } else {
          notify_invalid(_frame,
                         rfl::Error("Invalid Request: empty batch array"));
          if (_on_done) _on_done();
        }
        return;
      }

      bool any_response = false;
      for (const auto& item : items) {
        if (internal::looks_like_response_scanned(item)) {
          any_response = true;
          break;
        }
      }
      if (!any_response && router_ != nullptr) {
        jsonrpc::handle_frame_async(_frame, *router_,
                                    std::forward<EmitFn>(_emit),
                                    std::move(_on_done), _user_data);
        return;
      }

      std::vector<ParsedMessage> router_msgs;
      for (const auto& item : items) {
        if (internal::looks_like_response_scanned(item)) {
          auto resp = internal::decode_response_from_scanned(item);
          if (resp) {
            deliver_response(*resp);
          } else {
            notify_invalid(_frame, resp.error());
          }
        } else if (router_ != nullptr) {
          ParsedMessage msg{};
          (void)internal::Codec::parse_scanned(item, msg);
          msg.ctx.user_data = _user_data;
          router_msgs.push_back(std::move(msg));
        } else {
          auto decoded = internal::decode_peer_message_from_scanned(item);
          if (decoded) {
            deliver_raw_message(*decoded);
          } else {
            notify_invalid(_frame, decoded.error());
          }
        }
      }

      dispatch_mixed_batch_async(std::move(router_msgs),
                                 std::forward<EmitFn>(_emit),
                                 std::move(_on_done));
      return;
    }

    handle_batch_async_dom_fallback(_frame, std::forward<EmitFn>(_emit),
                                    std::move(_on_done), _user_data);
  }

  template <class EmitFn>
  void handle_batch_async_dom_fallback(const std::string_view _frame,
                                       EmitFn&& _emit,
                                       std::function<void()> _on_done,
                                       void* const _user_data) {
    rfl::json::internal::JsonDomDoc doc;
    std::string err_msg;
    if (!rfl::json::internal::parse_json_dom(_frame, 0, doc, err_msg) ||
        !doc.root || !doc.root->is_arr()) {
      if (router_ != nullptr) {
        jsonrpc::handle_frame_async(_frame, *router_,
                                    std::forward<EmitFn>(_emit),
                                    std::move(_on_done), _user_data);
      } else {
        notify_invalid(_frame,
                       rfl::Error(err_msg.empty() ? "Invalid JSON-RPC batch"
                                                  : err_msg));
        if (_on_done) _on_done();
      }
      return;
    }

    std::vector<rpc::internal::ParsedMessage> router_msgs;
    for (const auto* it = doc.root->arr_head(); it; it = it->next) {
      if (internal::looks_like_response_dom(it->val)) {
        auto resp = internal::decode_response_from_dom(it->val);
        if (resp) {
          deliver_response(*resp);
        } else {
          notify_invalid(_frame, resp.error());
        }
      } else if (router_ != nullptr) {
        auto msg = internal::Codec::parse_object(it->val);
        msg.ctx.user_data = _user_data;
        router_msgs.push_back(std::move(msg));
      } else {
        auto decoded = internal::decode_peer_message_from_dom(it->val);
        if (decoded) {
          deliver_raw_message(*decoded);
        } else {
          notify_invalid(_frame, decoded.error());
        }
      }
    }

    dispatch_mixed_batch_async(std::move(router_msgs),
                               std::forward<EmitFn>(_emit),
                               std::move(_on_done));
  }

  template <class EmitFn>
  void dispatch_mixed_batch_async(
      std::vector<rpc::internal::ParsedMessage> _msgs, EmitFn&& _emit,
      std::function<void()> _on_done) {
    using rpc::internal::ParsedMessage;
    if (_msgs.empty() || router_ == nullptr) {
      if (_on_done) _on_done();
      return;
    }

    struct MixedBatchState {
      std::mutex mu{};
      std::vector<std::optional<std::string>> reply_slots;
      std::atomic<std::size_t> remaining;
      std::function<void(std::string)> emit_fn;
      std::function<void()> on_done;

      MixedBatchState(const std::size_t _n,
                      std::function<void(std::string)> _emit_fn,
                      std::function<void()> _done_fn)
          : reply_slots(_n),
            remaining(_n),
            emit_fn(std::move(_emit_fn)),
            on_done(std::move(_done_fn)) {}

      void complete_slot(const std::size_t _idx,
                         std::optional<std::string> _reply) {
        if (_reply.has_value()) {
          std::lock_guard<std::mutex> lock(mu);
          reply_slots[_idx] = std::move(_reply);
        }
        if (remaining.fetch_sub(1, std::memory_order_acq_rel) == 1) {
          std::vector<std::string> replies;
          replies.reserve(reply_slots.size());
          for (auto& s : reply_slots) {
            if (s.has_value()) replies.push_back(std::move(*s));
          }
          if (!replies.empty() && emit_fn) {
            emit_fn(encode_batch(replies));
          }
          if (on_done) on_done();
        }
      }
    };

    auto state = std::make_shared<MixedBatchState>(
        _msgs.size(), std::function<void(std::string)>(std::forward<EmitFn>(_emit)),
        std::move(_on_done));

    for (std::size_t i = 0; i < _msgs.size(); ++i) {
      const auto& msg = _msgs[i];
      if (msg.kind == ParsedMessage::Kind::Invalid) {
        state->complete_slot(i, internal::Codec::encode_invalid_message(msg));
        continue;
      }
      if (msg.kind == ParsedMessage::Kind::Ignored) {
        state->complete_slot(i, std::nullopt);
        continue;
      }
      const RequestId effective_id = msg.ctx.id.value_or(RequestId{});
      const bool is_notif = msg.ctx.is_notification;
      router_->dispatch_async(
          msg.ctx, msg.params_view(),
          [state, i, effective_id, is_notif](Response _resp) {
            if (is_notif) {
              state->complete_slot(i, std::nullopt);
            } else {
              state->complete_slot(
                  i, internal::Codec::encode_response(effective_id, _resp));
            }
          });
    }
  }

  const Router<WirePs...>* router_ = nullptr;
  Client client_;
  RequestCallback on_request_{};
  NotificationCallback on_notification_{};
  Client::ResponseCallback on_unmatched_response_{};
  InvalidFrameCallback on_invalid_frame_{};
};

}  // namespace rfl::rpc::jsonrpc

#endif
