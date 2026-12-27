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

#include "../Processors.hpp"
#include "../Result.hpp"
#include "../TaggedUnion.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/no_field_names_v.hpp"
#include "../json/Parser.hpp"
#include "../json/Raw.hpp"
#include "../json/Reader.hpp"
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

template <class Proc>
using procedure_success_t = rpc::internal::procedure_success_t<Proc>;

template <class Proc>
consteval auto procedure_discriminator() noexcept {
  return rpc::internal::procedure_discriminator_literal<Proc>();
}

template <class Proc>
using procedure_outcome_t = rpc::internal::procedure_outcome_t<Proc>;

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

template <class SuccessT, class E>
inline constexpr bool is_plain_domain_error_v =
    !std::same_as<std::remove_cvref_t<E>, RpcError> &&
    !std::same_as<std::remove_cvref_t<E>, SuccessT> &&
    !rpc::internal::is_tagged_union_v<E>;

template <class SuccessT, class E>
inline constexpr bool is_nested_tu_error_v =
    !std::same_as<std::remove_cvref_t<E>, RpcError> &&
    !std::same_as<std::remove_cvref_t<E>, SuccessT> &&
    rpc::internal::is_tagged_union_v<E>;

template <class SuccessT, class... Es>
struct FilterPlainErrors;

template <class SuccessT>
struct FilterPlainErrors<SuccessT> {
  using type = std::tuple<>;
};

template <class SuccessT, class First, class... Rest>
struct FilterPlainErrors<SuccessT, First, Rest...> {
  using tail = typename FilterPlainErrors<SuccessT, Rest...>::type;
  using type = std::conditional_t<
      is_plain_domain_error_v<SuccessT, First>,
      decltype(std::tuple_cat(std::declval<std::tuple<First>>(),
                              std::declval<tail>())),
      tail>;
};

template <rfl::internal::StringLiteral Disc, class Tuple>
struct DomainErrorsUniqueTags : std::true_type {};

template <rfl::internal::StringLiteral Disc, class... DomainEs>
struct DomainErrorsUniqueTags<Disc, std::tuple<DomainEs...>> {
  static consteval bool compute() noexcept {
    if constexpr (sizeof...(DomainEs) <= 1U) {
      return true;
    } else {
      using PossibleTags =
          rfl::possible_tags_t<rfl::TaggedUnion<Disc, DomainEs...>>;
      return !PossibleTags::has_duplicates();
    }
  }
  static constexpr bool value = compute();
};

template <rfl::internal::StringLiteral Disc, class OutcomeT, class... WirePs,
          class... DomainEs>
std::optional<OutcomeT> try_decode_plain_domain_union(
    std::tuple<DomainEs...>*, const rfl::json::detail::Token& _root) {
  using P = rfl::Processors<WirePs...>;
  using AllDomainTagged = rfl::TaggedUnion<Disc, DomainEs...>;
  if (auto parsed =
          rfl::parsing::read_root<rfl::json::Parser<AllDomainTagged, P>, P>(
              rfl::json::Reader{}, _root)) {
    std::optional<OutcomeT> out;
    parsed->variant().visit([&](auto& _err) { out.emplace(std::move(_err)); });
    return out;
  }
  return std::nullopt;
}

template <rfl::internal::StringLiteral Disc, class OutcomeT, class E,
          class... WirePs>
bool try_decode_one_tagged_error_token(const rfl::json::detail::Token& _root,
                                       std::optional<OutcomeT>& _out) {
  if (_out.has_value()) return true;
  using P = rfl::Processors<WirePs...>;
  if constexpr (std::same_as<std::remove_cvref_t<E>, RpcError> ||
                std::same_as<std::remove_cvref_t<E>,
                             typename OutcomeT::success_type>) {
    return false;
  } else if constexpr (rpc::internal::is_tagged_union_v<E>) {
    if (auto parsed = rfl::parsing::read_root<rfl::json::Parser<E, P>, P>(
            rfl::json::Reader{}, _root)) {
      _out.emplace(std::move(*parsed));
      return true;
    }
    return false;
  } else {
    using SingleTagged = TaggedUnion<Disc, E>;
    if (auto parsed =
            rfl::parsing::read_root<rfl::json::Parser<SingleTagged, P>, P>(
                rfl::json::Reader{}, _root)) {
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
  if constexpr (sizeof...(Es) == 0U) {
    (void)_raw;
    return std::nullopt;
  } else {
    using P = rfl::Processors<WirePs...>;
    using SuccessT = typename OutcomeT::success_type;
    using PlainTuple = typename FilterPlainErrors<SuccessT, Es...>::type;
    constexpr bool kHasNestedTu = (is_nested_tu_error_v<SuccessT, Es> || ...);
    constexpr std::size_t kPlainCount = std::tuple_size_v<PlainTuple>;
    if constexpr (!kHasNestedTu && kPlainCount == 0U) {
      (void)_raw;
      return std::nullopt;
    } else {
      rfl::json::detail::BoundaryBuf bounds;
      rfl::json::detail::Token root;
      rfl::json::detail::ScanErrorInfo scan_err;
      if (!rfl::json::detail::scan_fast(_raw, bounds, rfl::json::read_default,
                                        root, scan_err,
                                        rfl::internal::max_depth_v<P>)) {
        return std::nullopt;
      }
      if constexpr (!rfl::internal::no_field_names_v<P>) {
        if (!root.is_object()) {
          return std::nullopt;
        }
      }
      if constexpr (!kHasNestedTu && !rfl::internal::no_field_names_v<P> &&
                    DomainErrorsUniqueTags<Disc, PlainTuple>::value) {
        return try_decode_plain_domain_union<Disc, OutcomeT, WirePs...>(
            static_cast<PlainTuple*>(nullptr), root);
      } else {
        std::optional<OutcomeT> out;
        (void)(try_decode_one_tagged_error_token<Disc, OutcomeT, Es,
                                                 WirePs...>(root, out) ||
               ...);
        return out;
      }
    }
  }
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

inline bool is_valid_id_kind(const rpc::internal::ScannedValKind _k) noexcept {
  using rpc::internal::ScannedValKind;
  return _k == ScannedValKind::String || _k == ScannedValKind::Number ||
         _k == ScannedValKind::Null;
}

enum class EnvelopeKind : std::uint8_t {
  Invalid = 0,
  Request,
  Notification,
  Response,
};

struct EnvelopeValidation {
  EnvelopeKind kind = EnvelopeKind::Invalid;
  std::string_view error_message{};
};

/// Single source of truth for JSON-RPC 2.0 single-object envelope validation,
/// shared by `Codec::parse_scanned`, `decode_response_from_scanned`,
/// `decode_peer_message_from_scanned`, and `classify_frame`.
inline EnvelopeValidation validate_envelope_scanned(
    const rpc::internal::ScannedObject& _obj) noexcept {
  using rpc::internal::ScannedValKind;

  if (!_obj.is_object) {
    return {EnvelopeKind::Invalid, "Invalid Request"};
  }
  if (_obj.jsonrpc_kind != ScannedValKind::String ||
      _obj.jsonrpc_str.get() != "2.0") {
    return {EnvelopeKind::Invalid,
            "Invalid Request: expected jsonrpc \"2.0\""};
  }

  if (_obj.method_kind != ScannedValKind::Absent) {
    if (_obj.method_kind != ScannedValKind::String) {
      return {EnvelopeKind::Invalid,
              "Invalid Request: 'method' must be a string"};
    }
    if (_obj.result_kind != ScannedValKind::Absent ||
        _obj.error_kind != ScannedValKind::Absent) {
      return {EnvelopeKind::Invalid,
              "Invalid Request: cannot combine 'method' with 'result' or "
              "'error'"};
    }
    // JSON-RPC 2.0 §4.2: if present, `params` MUST be a structured value
    // (object or array).
    if (_obj.params_kind != ScannedValKind::Absent &&
        _obj.params_kind != ScannedValKind::Object &&
        _obj.params_kind != ScannedValKind::Array) {
      return {EnvelopeKind::Invalid,
              "Invalid Request: params must be an object or array"};
    }
    if (_obj.id_kind == ScannedValKind::Absent) {
      return {EnvelopeKind::Notification, {}};
    }
    if (!is_valid_id_kind(_obj.id_kind)) {
      return {EnvelopeKind::Invalid,
              "Invalid Request: id must be string, number, or null"};
    }
    return {EnvelopeKind::Request, {}};
  }

  if (!is_valid_id_kind(_obj.id_kind)) {
    return {EnvelopeKind::Invalid,
            "Invalid JSON-RPC response: missing or invalid 'id' field"};
  }
  const bool has_res = (_obj.result_kind != ScannedValKind::Absent);
  const bool has_err = (_obj.error_kind != ScannedValKind::Absent);
  if (has_res && has_err) {
    return {EnvelopeKind::Invalid,
            "Invalid JSON-RPC response: cannot contain both 'result' and "
            "'error'"};
  }
  if (!has_res && !has_err) {
    return {EnvelopeKind::Invalid,
            "Invalid JSON-RPC response: missing 'result' or 'error'"};
  }
  if (has_err && _obj.error_kind != ScannedValKind::Object) {
    return {EnvelopeKind::Invalid,
            "Invalid JSON-RPC response: 'error' must be a JSON object"};
  }
  return {EnvelopeKind::Response, {}};
}

struct Codec {
  static constexpr bool empty_batch_is_error = true;

  static void parse_scanned(const rpc::internal::ScannedObject& _obj,
                            rpc::internal::ParsedMessage& _out) {
    using rpc::internal::ParsedMessage;
    using rpc::internal::ScannedValKind;

    _out = ParsedMessage{};
    // Preserve valid `id` on Invalid Request responses per JSON-RPC 2.0 §5.
    if (_obj.is_object && is_valid_id_kind(_obj.id_kind)) {
      _out.ctx.id = RequestId::from_raw(
          rfl::json::Raw::from_trusted_string(_obj.id_raw.get()));
    }

    const EnvelopeValidation env = validate_envelope_scanned(_obj);
    if (env.kind != EnvelopeKind::Request &&
        env.kind != EnvelopeKind::Notification) {
      _out.kind = ParsedMessage::Kind::Invalid;
      _out.error_code = kInvalidRequest;
      if (_obj.is_object && _obj.jsonrpc_kind == ScannedValKind::String &&
          _obj.jsonrpc_str.get() == "2.0" &&
          _obj.method_kind == ScannedValKind::Absent) {
        _out.error_message =
            (_obj.id_kind != ScannedValKind::Absent &&
             !is_valid_id_kind(_obj.id_kind))
                ? std::string(
                      "Invalid Request: id must be string, number, or null")
                : std::string("Invalid Request: missing string method");
      } else {
        _out.error_message = std::string(env.error_message);
      }
      return;
    }

    _out.ctx.is_notification = (env.kind == EnvelopeKind::Notification);
    if (_obj.params_kind != ScannedValKind::Absent) {
      _out.params = _obj.params_raw;
      _out.params_token = _obj.params_token;
    }

    _out.kind = ParsedMessage::Kind::Request;
    _out.set_method(_obj.method_str);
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

inline bool looks_like_response_scanned(
    const rpc::internal::ScannedObject& _obj) noexcept {
  using rpc::internal::ScannedValKind;
  return _obj.is_object && _obj.method_kind == ScannedValKind::Absent &&
         (_obj.result_kind != ScannedValKind::Absent ||
          _obj.error_kind != ScannedValKind::Absent);
}

inline Result<ParsedResponse> decode_response_from_scanned(
    const rpc::internal::ScannedObject& _obj) {
  using rpc::internal::ScannedValKind;
  if (!_obj.is_object) {
    return rfl::error("Invalid JSON-RPC response: expected a JSON object");
  }
  const EnvelopeValidation env = validate_envelope_scanned(_obj);
  if (env.kind != EnvelopeKind::Response) {
    if (_obj.method_kind != ScannedValKind::Absent) {
      return rfl::error("Invalid JSON-RPC response: unexpected 'method' field");
    }
    return rfl::error(std::string(env.error_message));
  }

  ParsedResponse out{};
  out.id = RequestId::from_raw(
      rfl::json::Raw::from_trusted_string(_obj.id_raw.get()));
  if (_obj.result_kind != ScannedValKind::Absent) {
    out.has_result = true;
    auto raw_res = rfl::json::Raw::from_json_obj(_obj.result_token);
    if (!raw_res) {
      return rfl::error(
          "Invalid JSON-RPC response: failed to capture 'result'");
    }
    out.result = std::move(*raw_res);
    return out;
  }

  auto decoded_err =
      _obj.error_token.scanned
          ? rfl::parsing::read_root<
                rfl::json::Parser<ErrorObject, rfl::Processors<>>,
                rfl::Processors<>>(rfl::json::Reader{}, _obj.error_token)
          : rfl::json::read<ErrorObject>(_obj.error_raw);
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
  const EnvelopeValidation env = validate_envelope_scanned(_obj);
  if (env.kind == EnvelopeKind::Invalid) {
    return rfl::error(std::string(env.error_message));
  }
  if (env.kind == EnvelopeKind::Response) {
    auto resp = decode_response_from_scanned(_obj);
    if (!resp) return rfl::error(resp.error().what());
    return PeerMessage{std::move(*resp)};
  }
  std::optional<rfl::json::Raw> params = std::nullopt;
  if (_obj.params_kind != ScannedValKind::Absent) {
    params = rfl::json::Raw::from_trusted_string(_obj.params_raw);
  }
  if (env.kind == EnvelopeKind::Notification) {
    return PeerMessage{ParsedNotification{
        .method = _obj.method_str.str(),
        .params = std::move(params),
    }};
  }
  return PeerMessage{ParsedRequest{
      .id = RequestId::from_raw(
          rfl::json::Raw::from_trusted_string(_obj.id_raw.get())),
      .method = _obj.method_str.str(),
      .params = std::move(params),
  }};
}

template <class Range>
inline std::string encode_batch_range(const Range& _frames) {
  std::size_t total = 2U;
  for (const auto& f : _frames) {
    total += f.size() + 1U;
  }
  std::string out;
  out.reserve(total);
  out.push_back('[');
  bool first = true;
  for (const auto& f : _frames) {
    if (!first) out.push_back(',');
    first = false;
    out.append(f);
  }
  out.push_back(']');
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
  return internal::encode_batch_range(_frames);
}

inline std::string encode_batch(
    const std::initializer_list<std::string_view> _frames) {
  return internal::encode_batch_range(_frames);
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
/// building a DOM.
inline PeerMessageKind classify_frame(const std::string_view _frame) {
  rfl::json::detail::BoundaryBuf bounds;
  auto root = rfl::json::detail::scan(_frame, bounds, rfl::json::read_default);
  if (!root) return PeerMessageKind::Invalid;
  if (root->is_array()) {
    return root->count > 0U ? PeerMessageKind::Batch : PeerMessageKind::Invalid;
  }
  const auto env = internal::validate_envelope_scanned(
      rpc::internal::scan_token_object(*root));
  switch (env.kind) {
    case internal::EnvelopeKind::Request:
      return PeerMessageKind::Request;
    case internal::EnvelopeKind::Notification:
      return PeerMessageKind::Notification;
    case internal::EnvelopeKind::Response:
      return PeerMessageKind::Response;
    case internal::EnvelopeKind::Invalid:
      break;
  }
  return PeerMessageKind::Invalid;
}

/// Decodes a single JSON-RPC 2.0 message (`ParsedRequest`,
/// `ParsedNotification`, or `ParsedResponse`) zero-DOM.
inline Result<PeerMessage> decode_message(const std::string_view _frame) {
  rfl::json::detail::BoundaryBuf bounds;
  auto root = rfl::json::detail::scan(_frame, bounds, rfl::json::read_default);
  if (!root) {
    return rfl::error("Parse error: " + root.error().what());
  }
  if (root->is_array()) {
    return rfl::error(
        "Invalid JSON-RPC message: expected a single JSON object, got a batch "
        "array");
  }
  return internal::decode_peer_message_from_scanned(
      rpc::internal::scan_token_object(*root));
}

/// Decodes a JSON-RPC 2.0 response frame (`result` or `error`), preserving
/// `"result": null` faithfully via `ParsedResponse::has_result`.
inline Result<ParsedResponse> decode_response(const std::string_view _frame) {
  rfl::json::detail::BoundaryBuf bounds;
  auto root = rfl::json::detail::scan(_frame, bounds, rfl::json::read_default);
  if (!root) {
    return rfl::error("Parse error: " + root.error().what());
  }
  if (root->is_array()) {
    return rfl::error("Invalid JSON-RPC response: expected a JSON object");
  }
  return internal::decode_response_from_scanned(
      rpc::internal::scan_token_object(*root));
}

/// Decodes either a single JSON-RPC 2.0 response object OR a batch array of
/// JSON-RPC 2.0 responses zero-DOM.
inline Result<std::vector<ParsedResponse>> decode_responses(
    const std::string_view _frame) {
  rfl::json::detail::BoundaryBuf bounds;
  auto root = rfl::json::detail::scan(_frame, bounds, rfl::json::read_default);
  if (!root) {
    return rfl::error("Parse error: " + root.error().what());
  }
  if (root->is_array()) {
    if (root->count == 0U) {
      return rfl::error("Invalid JSON-RPC batch response: empty array");
    }
    std::vector<ParsedResponse> out;
    out.reserve(root->count);
    rfl::json::detail::ArrayCursor cur(*root);
    rfl::json::detail::Token item;
    while (cur.next(item)) {
      auto resp = internal::decode_response_from_scanned(
          rpc::internal::scan_token_object(item));
      if (!resp) return rfl::error(resp.error().what());
      out.push_back(std::move(*resp));
    }
    return out;
  }
  auto resp = internal::decode_response_from_scanned(
      rpc::internal::scan_token_object(*root));
  if (!resp) return rfl::error(resp.error().what());
  std::vector<ParsedResponse> out;
  out.push_back(std::move(*resp));
  return out;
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

  /// Encodes the request frame first, then registers `_on_response` for `_id`
  /// and returns `{id, frame}` without touching any transport (ideal for custom
  /// transports or `encode_batch`). Serialization failures never leave a stale
  /// entry in the pending map.
  OutgoingRequest prepare_request(const RequestId& _id,
                                  const std::string_view _method,
                                  ResponseCallback _on_response) {
    auto frame = encode_request(_id, _method);
    RequestId id_copy = _id;
    register_pending(id_copy, std::move(_on_response));
    return OutgoingRequest{.id = std::move(id_copy), .frame = std::move(frame)};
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
    auto frame = encode_request<WirePs...>(_id, _method, _payload);
    RequestId id_copy = _id;
    register_pending(id_copy, std::move(_on_response));
    return OutgoingRequest{
        .id = std::move(id_copy),
        .frame = std::move(frame),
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
    auto frame = encode_request<Proc, WirePs...>(_id);
    RequestId id_copy = _id;
    auto cb = wrap_procedure_callback<Proc, WirePs...>(
        std::forward<Fn>(_on_outcome));
    register_pending(id_copy, std::move(cb));
    return OutgoingRequest{
        .id = std::move(id_copy),
        .frame = std::move(frame),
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
    auto frame = encode_request<Proc, WirePs...>(_id, _payload);
    RequestId id_copy = _id;
    auto cb = wrap_procedure_callback<Proc, WirePs...>(
        std::forward<Fn>(_on_outcome));
    register_pending(id_copy, std::move(cb));
    return OutgoingRequest{
        .id = std::move(id_copy),
        .frame = std::move(frame),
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
    return dispatch_prepared(sender, std::move(req));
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
    return dispatch_prepared(sender, std::move(req));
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
    return dispatch_prepared(sender, std::move(req));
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
    return dispatch_prepared(sender, std::move(req));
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
  Result<RequestId> dispatch_prepared(SendFn& _sender, OutgoingRequest _req) {
#if RFL_HAS_EXCEPTIONS
    try {
      _sender(std::move(_req.frame));
    } catch (...) {
      cancel(_req.id);
      throw;
    }
#else
    _sender(std::move(_req.frame));
#endif
    return std::move(_req.id);
  }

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
/// Incoming frames are demuxed zero-DOM:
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
  OutgoingRequest prepare_call(const RequestId& _id, Fn&& _on_outcome) {
    return client_.template prepare_call<Proc, WirePs...>(
        _id, std::forward<Fn>(_on_outcome));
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
      const RequestId& _id,
      const rpc::internal::procedure_payload_t<Proc>& _payload,
      Fn&& _on_outcome) {
    return client_.template prepare_call<Proc, WirePs...>(
        _id, _payload, std::forward<Fn>(_on_outcome));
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
        _frame, [&](std::string _out) { reply = std::move(_out); }, _user_data);
    return reply;
  }

  /// Handles one incoming frame synchronously, resolving responses on `client_`
  /// and dispatching incoming requests/notifications to `router_` (emitting
  /// replies via `_emit`) or raw callbacks. Performs exactly ONE Pass-1 JSON
  /// scan across the entire frame (including single requests and batches).
  template <class EmitFn>
    requires std::invocable<EmitFn&, std::string>
  void handle_frame(const std::string_view _frame, EmitFn&& _emit,
                    void* const _user_data = nullptr) {
    std::function<void()> no_done;
    handle_frame_impl<false>(_frame, std::forward<EmitFn>(_emit), no_done,
                             _user_data);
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
  /// handlers, responses, pure response batches, and mixed batches). Performs
  /// exactly ONE Pass-1 JSON scan across the entire frame.
  template <class EmitFn>
    requires std::invocable<EmitFn&, std::string>
  void handle_frame_async(const std::string_view _frame, EmitFn&& _emit,
                          std::function<void()> _on_done = {},
                          void* const _user_data = nullptr) {
    rpc::internal::DoneGuard done_guard{_on_done};
    handle_frame_impl<true>(_frame, std::forward<EmitFn>(_emit), _on_done,
                            _user_data);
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
  static rpc::internal::ParsedMessage make_invalid_request() {
    rpc::internal::ParsedMessage bad{};
    bad.kind = rpc::internal::ParsedMessage::Kind::Invalid;
    bad.error_message = "Invalid Request";
    bad.error_code = kInvalidRequest;
    return bad;
  }

  /// Unified root-frame dispatcher shared by `handle_frame` and
  /// `handle_frame_async`. When `IsAsync` is true, `_on_done` is guarded up
  /// front by the caller's `DoneGuard` and disarmed via `std::exchange` ONLY
  /// when ownership transfers to `dispatch_parsed_async` or
  /// `dispatch_batch_async`.
  template <bool IsAsync, class EmitFn>
  void handle_frame_impl(const std::string_view _frame, EmitFn&& _emit,
                         std::function<void()>& _on_done,
                         void* const _user_data) {
    rfl::json::detail::BoundaryBuf bounds;
    auto root =
        rfl::json::detail::scan(_frame, bounds, rfl::json::read_default);
    if (!root) {
      if (router_ != nullptr) {
        notify_invalid(_frame, rfl::Error("Invalid JSON-RPC 2.0 frame"));
        _emit(internal::Codec::encode_parse_error(root.error().what()));
      } else {
        notify_invalid(_frame,
                       rfl::Error("Parse error: " + root.error().what()));
      }
      return;
    }
    if (root->is_array()) {
      if (root->count == 0U) {
        if (router_ != nullptr) {
          notify_invalid(_frame, rfl::Error("Invalid JSON-RPC 2.0 frame"));
          _emit(internal::Codec::encode_invalid_message(
              make_invalid_request()));
        } else {
          notify_invalid(_frame,
                         rfl::Error("Invalid JSON-RPC batch: empty array"));
        }
        return;
      }
      if constexpr (IsAsync) {
        handle_scanned_batch_async(_frame, *root, std::forward<EmitFn>(_emit),
                                   _on_done, _user_data);
      } else {
        handle_scanned_batch_sync(_frame, *root, std::forward<EmitFn>(_emit),
                                  _user_data);
      }
      return;
    }
    if (!root->is_object()) {
      if (router_ != nullptr) {
        notify_invalid(_frame, rfl::Error("Invalid JSON-RPC 2.0 frame"));
        _emit(
            internal::Codec::encode_invalid_message(make_invalid_request()));
      } else {
        notify_invalid(
            _frame,
            rfl::Error("Invalid JSON-RPC message: expected a JSON object"));
      }
      return;
    }

    const auto obj = rpc::internal::scan_token_object(*root);
    if (internal::looks_like_response_scanned(obj)) {
      auto resp = internal::decode_response_from_scanned(obj);
      if (resp) {
        deliver_response(*resp);
      } else {
        notify_invalid(_frame, resp.error());
      }
      return;
    }

    if (router_ != nullptr) {
      rpc::internal::ParsedMessage msg{};
      internal::Codec::parse_scanned(obj, msg);
      msg.ctx.user_data = _user_data;
      if constexpr (IsAsync) {
        rpc::internal::dispatch_parsed_async<internal::Codec>(
            msg, *router_, std::forward<EmitFn>(_emit),
            std::exchange(_on_done, {}));
      } else if (auto out = rpc::internal::dispatch_parsed_sync<internal::Codec>(
                     msg, *router_, _emit)) {
        _emit(std::move(*out));
      }
      return;
    }

    auto decoded = internal::decode_peer_message_from_scanned(obj);
    if (!decoded) {
      notify_invalid(_frame, decoded.error());
      return;
    }
    deliver_raw_message(*decoded);
  }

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

  template <class EmitFn>
  void handle_scanned_batch_sync(const std::string_view _frame,
                                 const rfl::json::detail::Token& _root,
                                 EmitFn&& _emit, void* const _user_data) {
    using rpc::internal::ParsedMessage;
    using rpc::internal::ScannedObject;

    std::string batch;
    rfl::json::detail::ArrayCursor cur(_root);
    rfl::json::detail::Token tok;
    while (cur.next(tok)) {
      const ScannedObject item = rpc::internal::scan_token_object(tok);
      if (internal::looks_like_response_scanned(item)) {
        auto resp = internal::decode_response_from_scanned(item);
        if (resp) {
          deliver_response(*resp);
        } else {
          notify_invalid(_frame, resp.error());
        }
      } else if (router_ != nullptr) {
        ParsedMessage msg{};
        internal::Codec::parse_scanned(item, msg);
        msg.ctx.user_data = _user_data;
        if (auto out = rpc::internal::dispatch_parsed_sync<internal::Codec>(
                msg, *router_, _emit)) {
          batch += batch.empty() ? "[" : ",";
          batch += *out;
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
    if (!batch.empty()) {
      batch.push_back(']');
      _emit(std::move(batch));
    }
  }

  template <class EmitFn>
  void handle_scanned_batch_async(const std::string_view _frame,
                                  const rfl::json::detail::Token& _root,
                                  EmitFn&& _emit,
                                  std::function<void()>& _on_done,
                                  void* const _user_data) {
    using rpc::internal::ParsedMessage;
    using rpc::internal::ScannedObject;

    std::vector<ParsedMessage> router_msgs;
    if (router_ != nullptr) {
      router_msgs.reserve(_root.count);
    }
    rfl::json::detail::ArrayCursor cur(_root);
    rfl::json::detail::Token tok;
    while (cur.next(tok)) {
      const ScannedObject item = rpc::internal::scan_token_object(tok);
      if (internal::looks_like_response_scanned(item)) {
        auto resp = internal::decode_response_from_scanned(item);
        if (resp) {
          deliver_response(*resp);
        } else {
          notify_invalid(_frame, resp.error());
        }
      } else if (router_ != nullptr) {
        ParsedMessage msg{};
        internal::Codec::parse_scanned(item, msg);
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

    if (router_msgs.empty() || router_ == nullptr) {
      return;
    }
    rpc::internal::dispatch_batch_async<internal::Codec>(
        router_msgs, *router_, std::forward<EmitFn>(_emit),
        std::exchange(_on_done, {}));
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
