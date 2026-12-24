#ifndef RFL_RPC_INTERNAL_JSONFRAME_HPP_
#define RFL_RPC_INTERNAL_JSONFRAME_HPP_

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../../internal/cold.hpp"
#include "../../json/Raw.hpp"
#include "../../json/internal/DirectGeneric.hpp"
#include "../../json/internal/DirectJsonBuf.hpp"
#include "../../json/internal/DirectJsonPrimitives.hpp"
#include "../../json/internal/JsonDom.hpp"
#include "../../json/write.hpp"
#include "../Router.hpp"
#include "../Types.hpp"

namespace rfl::rpc::internal {

// ============================================================================
// Architecture & Zero-DOM Tradeoffs
// ============================================================================
//
// Incoming RPC frames (`handle_json_frame`, `handle_json_frame_async`, and
// bidirectional JSON-RPC peer helpers) take a zero-DOM hot path built on
// `DirectJsonPrimitives.hpp`:
//
// 1. A single-pass top-level envelope scanner (`scan_json_object` /
//    `scan_json_batch`) extracts known envelope keys (`jsonrpc`, `id`,
//    `method`, `params`, `result`, `error`, and Effect v4 `_tag`/`tag`/
//    `payload`/`requestId`/`isNotification`/`headers`/`traceId`/`spanId`/
//    `sampled`) directly as zero-copy `std::string_view` slices without
//    allocating a `JsonDomDoc` DOM or heap buffers for typical short request
//    IDs (which stay in `std::string` SSO).
// 2. `"params"` / `"payload"` is bounded and RFC-8259/UTF-8 validated by
//    `skip_json_value_fast`, warming L1 cache before `Router` hands the raw
//    `std::string_view` slice directly to `rfl::json::read<Request, WirePs...>`
//    (`DirectJsonReader`). Tradeoff: the `"params"`/`"payload"` bytes are read
//    twice in L1 (once to validate/slice the envelope before dispatch and once
//    during typed deserialization), in exchange for zero DOM allocation,
//    full-frame syntax validation prior to dispatching any batch entry, and
//    keeping `Router.hpp` completely decoupled from JSON DOM parsing.
// 3. Any syntax error, invalid UTF-8, escaped/non-ASCII envelope key or
//    control string, duplicate envelope key, extreme numeric literal, or
//    non-canonical numeric ID bails out cleanly to a `RFL_COLD` native
//    `parse_json_dom` fallback so RFC `-32700 Parse error` and `-32600
//    Invalid Request` diagnostics remain exact.
// 4. Outgoing JSON-RPC 2.0 envelopes (`write_jsonrpc_result`,
//    `write_jsonrpc_error`, `write_jsonrpc_request`,
//    `write_jsonrpc_request_value`) serialize directly into a stack-backed
//    `DirectJsonBuf` in a single pass with no intermediate DOM.

// ============================================================================
// Single-Pass DirectJsonBuf Writers (JSON-RPC 2.0)
// ============================================================================

inline std::string write_jsonrpc_result(const std::string_view _id_raw,
                                        const std::string_view _result_raw) {
  rfl::json::internal::DirectJsonBuf buf;
  const std::string_view id_sv =
      _id_raw.empty() ? std::string_view("null") : _id_raw;
  const std::string_view res_sv =
      _result_raw.empty() ? std::string_view("null") : _result_raw;
  constexpr std::string_view kPrefix = R"({"jsonrpc":"2.0","id":)";
  constexpr std::string_view kMid = R"(,"result":)";
  buf.ensure(kPrefix.size() + id_sv.size() + kMid.size() + res_sv.size() + 1);
  buf.append(kPrefix.data(), kPrefix.size());
  buf.append(id_sv.data(), id_sv.size());
  buf.append(kMid.data(), kMid.size());
  buf.append(res_sv.data(), res_sv.size());
  buf.put('}');
  return buf.to_string();
}

inline std::string write_jsonrpc_error(
    const std::string_view _id_raw, const int _code,
    const std::string_view _message,
    const std::optional<json::Raw>& _data = std::nullopt) {
  rfl::json::internal::DirectJsonBuf buf;
  const std::string_view id_sv =
      _id_raw.empty() ? std::string_view("null") : _id_raw;
  constexpr std::string_view kPrefix = R"({"jsonrpc":"2.0","id":)";
  constexpr std::string_view kErrCode = R"(,"error":{"code":)";
  constexpr std::string_view kMsg = R"(,"message":)";
  buf.append(kPrefix.data(), kPrefix.size());
  buf.append(id_sv.data(), id_sv.size());
  buf.append(kErrCode.data(), kErrCode.size());
  buf.write_i64(static_cast<std::int64_t>(_code));
  buf.append(kMsg.data(), kMsg.size());
  buf.write_string(_message.data(), _message.size());
  if (_data.has_value()) {
    constexpr std::string_view kData = R"(,"data":)";
    buf.append(kData.data(), kData.size());
    const std::string_view d_sv = _data->str().empty()
                                      ? std::string_view("null")
                                      : std::string_view(_data->str());
    buf.append(d_sv.data(), d_sv.size());
  }
  buf.append("}}", 2);
  return buf.to_string();
}

inline std::string write_jsonrpc_request(
    const std::optional<std::string_view> _id_raw,
    const std::string_view _method,
    const std::optional<std::string_view> _params_raw) {
  rfl::json::internal::DirectJsonBuf buf;
  constexpr std::string_view kPrefix = R"({"jsonrpc":"2.0")";
  buf.append(kPrefix.data(), kPrefix.size());
  if (_id_raw.has_value()) {
    constexpr std::string_view kId = R"(,"id":)";
    buf.append(kId.data(), kId.size());
    const std::string_view id_sv =
        _id_raw->empty() ? std::string_view("null") : *_id_raw;
    buf.append(id_sv.data(), id_sv.size());
  }
  constexpr std::string_view kMethod = R"(,"method":)";
  buf.append(kMethod.data(), kMethod.size());
  buf.write_string(_method.data(), _method.size());
  if (_params_raw.has_value()) {
    constexpr std::string_view kParams = R"(,"params":)";
    buf.append(kParams.data(), kParams.size());
    const std::string_view p_sv =
        _params_raw->empty() ? std::string_view("null") : *_params_raw;
    buf.append(p_sv.data(), p_sv.size());
  }
  buf.put('}');
  return buf.to_string();
}

/// Streams a typed payload directly into a single stack-backed `DirectJsonBuf`
/// JSON-RPC 2.0 request/notification envelope, avoiding an intermediate
/// `std::string` allocation on direct-eligible payloads.
template <class... WirePs, class Payload>
inline std::string write_jsonrpc_request_value(
    const std::optional<std::string_view> _id_raw,
    const std::string_view _method, const Payload& _payload) {
  rfl::json::internal::DirectJsonBuf buf;
  constexpr std::string_view kPrefix = R"({"jsonrpc":"2.0")";
  buf.append(kPrefix.data(), kPrefix.size());
  if (_id_raw.has_value()) {
    constexpr std::string_view kId = R"(,"id":)";
    buf.append(kId.data(), kId.size());
    const std::string_view id_sv =
        _id_raw->empty() ? std::string_view("null") : *_id_raw;
    buf.append(id_sv.data(), id_sv.size());
  }
  constexpr std::string_view kMethod = R"(,"method":)";
  buf.append(kMethod.data(), kMethod.size());
  buf.write_string(_method.data(), _method.size());
  constexpr std::string_view kParams = R"(,"params":)";
  buf.append(kParams.data(), kParams.size());
  using T = std::remove_cvref_t<Payload>;
  if constexpr (rfl::json::internal::use_direct_generic_writer_v<T,
                                                                 WirePs...>) {
    rfl::json::internal::write_generic_into_buf(buf, _payload);
  } else if constexpr (rfl::json::internal::use_direct_json_writer_v<
                           T, WirePs...>) {
    rfl::json::internal::direct_json_writer_for_t<T, WirePs...>::write_val(
        buf, _payload);
  } else {
    const std::string p_str = rfl::json::write<WirePs...>(_payload);
    buf.append(p_str.data(), p_str.size());
  }
  buf.put('}');
  return buf.to_string();
}

// ============================================================================
// Cold Native JsonDom Helpers (Fallback Path Only)
// ============================================================================

/// First-key-wins lookup on a native `JsonDomNode` object.
inline const rfl::json::internal::JsonDomNode* dom_obj_get(
    const rfl::json::internal::JsonDomNode* _obj,
    const std::string_view _key) noexcept {
  if (!_obj || !_obj->is_obj()) return nullptr;
  for (const auto* kv = _obj->obj_head(); kv; kv = kv->next) {
    if (kv->key_sv() == _key) return kv->val;
  }
  return nullptr;
}

/// Serializes a `JsonDomNode` subtree to compact JSON text (cold fallback).
inline std::optional<std::string> extract_raw_json(
    const rfl::json::internal::JsonDomNode* _val) {
  if (!_val) return std::nullopt;
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
  try {
    return rfl::json::internal::write_dom_node_to_string(_val, 0);
  } catch (...) {
    return std::nullopt;
  }
#else
  return rfl::json::internal::write_dom_node_to_string(_val, 0);
#endif
}

/// Captures a `JsonDomNode` verbatim into a `RequestId`.
inline std::optional<RequestId> extract_request_id(
    const rfl::json::internal::JsonDomNode* _val) {
  auto raw = extract_raw_json(_val);
  if (!raw) return std::nullopt;
  return RequestId::from_raw(json::Raw::from_trusted_string(std::move(*raw)));
}

inline std::optional<std::string_view> extract_string_view(
    const rfl::json::internal::JsonDomNode* _val) noexcept {
  if (!_val || !_val->is_str()) return std::nullopt;
  return std::string_view(_val->as_str());
}

/// Extracts optional `headers: [[k, v], ...]` and optional tracing fields
/// (`traceId`, `spanId`, `sampled`) from a native `JsonDomNode` envelope object.
inline void extract_effect_metadata(
    const rfl::json::internal::JsonDomNode* _obj, Context& _ctx) {
  if (const auto* hdrs = dom_obj_get(_obj, "headers");
      hdrs && hdrs->is_arr()) {
    for (const auto* item = hdrs->arr_head(); item; item = item->next) {
      const auto* entry = item->val;
      if (entry && entry->is_arr() && entry->arr_size() == 2U) {
        const auto* first = entry->arr_head();
        const auto* second = first ? first->next : nullptr;
        const auto* k = first ? first->val : nullptr;
        const auto* v = second ? second->val : nullptr;
        if (k && v && k->is_str() && v->is_str()) {
          _ctx.headers.emplace_back(std::string(k->as_str()),
                                    std::string(v->as_str()));
        }
      }
    }
  }
  const auto* trace_val = dom_obj_get(_obj, "traceId");
  const auto* span_val = dom_obj_get(_obj, "spanId");
  const auto* sampled_val = dom_obj_get(_obj, "sampled");
  if ((trace_val && trace_val->is_str()) || (span_val && span_val->is_str()) ||
      (sampled_val && sampled_val->is_bool())) {
    TraceContext tc{};
    if (trace_val && trace_val->is_str()) {
      tc.trace_id = std::string(trace_val->as_str());
    }
    if (span_val && span_val->is_str()) {
      tc.span_id = std::string(span_val->as_str());
    }
    if (sampled_val && sampled_val->is_bool()) {
      tc.sampled = sampled_val->as_bool();
    }
    _ctx.trace = std::move(tc);
  }
}

// ============================================================================
// Zero-DOM Top-Level JSON Envelope Scanner
// ============================================================================

enum class ScanStatus : std::uint8_t {
  Ok,
  Fallback,
};

enum class ScannedValKind : std::uint8_t {
  Absent = 0,
  String,
  IntNumber,
  Null,
  Bool,
  Object,
  Array,
  Other,
};

struct ScannedObject {
  bool is_object = false;

  ScannedValKind jsonrpc_kind = ScannedValKind::Absent;
  std::string_view jsonrpc_str{};

  ScannedValKind id_kind = ScannedValKind::Absent;
  std::string_view id_raw{};

  ScannedValKind method_kind = ScannedValKind::Absent;
  std::string_view method_str{};

  ScannedValKind params_kind = ScannedValKind::Absent;
  std::string_view params_raw{};

  ScannedValKind result_kind = ScannedValKind::Absent;
  std::string_view result_raw{};

  ScannedValKind error_kind = ScannedValKind::Absent;
  std::string_view error_raw{};

  // Effect v4 fields
  ScannedValKind tag_disc_kind = ScannedValKind::Absent;  // "_tag"
  std::string_view tag_disc_str{};

  ScannedValKind tag_method_kind = ScannedValKind::Absent;  // "tag"
  std::string_view tag_method_str{};

  ScannedValKind payload_kind = ScannedValKind::Absent;  // "payload"
  std::string_view payload_raw{};

  ScannedValKind request_id_kind = ScannedValKind::Absent;  // "requestId"
  std::string_view request_id_raw{};

  ScannedValKind is_notif_kind = ScannedValKind::Absent;  // "isNotification"
  bool is_notif_val = false;

  ScannedValKind headers_kind = ScannedValKind::Absent;  // "headers"
  std::string_view headers_raw{};

  ScannedValKind trace_id_kind = ScannedValKind::Absent;  // "traceId"
  std::string_view trace_id_str{};

  ScannedValKind span_id_kind = ScannedValKind::Absent;  // "spanId"
  std::string_view span_id_str{};

  ScannedValKind sampled_kind = ScannedValKind::Absent;  // "sampled"
  bool sampled_val = false;
};

inline const char* scan_clean_ascii_string(const char* p,
                                           const char* const _end,
                                           std::string_view& _out) noexcept {
  if (p >= _end || *p != '"') [[unlikely]] return nullptr;
  const char* const start = p + 1;
  const char* const sp = rfl::json::internal::find_json_str_special(start, _end);
  if (sp < _end && *sp == '"') [[likely]] {
    _out = std::string_view(start, static_cast<std::size_t>(sp - start));
    return sp + 1;
  }
  return nullptr;
}

/// Scans a canonical JSON integer ID (`0`, `-42`, `12345`, up to 18 digits,
/// excluding `-0`, decimals, and exponents so raw text matches canonical DOM
/// serialization).
inline const char* scan_canonical_int_id(const char* p,
                                         const char* const _end) noexcept {
  if (p >= _end) return nullptr;
  const bool neg = (*p == '-');
  if (neg) {
    ++p;
    if (p >= _end) return nullptr;
  }
  if (*p == '0') {
    if (neg) return nullptr;
    ++p;
    if (p < _end) {
      const char c = *p;
      if ((c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E') {
        return nullptr;
      }
    }
    return p;
  }
  if (*p < '1' || *p > '9') return nullptr;
  const char* const digits_start = p;
  ++p;
  while (p < _end && *p >= '0' && *p <= '9') {
    ++p;
  }
  if (static_cast<std::size_t>(p - digits_start) > 18U) return nullptr;
  if (p < _end && (*p == '.' || *p == 'e' || *p == 'E')) return nullptr;
  return p;
}

inline const char* scan_id_value(const char* p, const char* const _end,
                                 ScannedValKind& _kind,
                                 std::string_view& _raw) noexcept {
  if (p >= _end) return nullptr;
  const char c = *p;
  if (c == '"') {
    std::string_view inner;
    const char* const next = scan_clean_ascii_string(p, _end, inner);
    if (!next) return nullptr;
    _kind = ScannedValKind::String;
    _raw = std::string_view(p, static_cast<std::size_t>(next - p));
    return next;
  }
  if (c == '-' || (c >= '0' && c <= '9')) {
    const char* const next = scan_canonical_int_id(p, _end);
    if (!next) return nullptr;
    _kind = ScannedValKind::IntNumber;
    _raw = std::string_view(p, static_cast<std::size_t>(next - p));
    return next;
  }
  if (c == 'n') {
    if (static_cast<std::size_t>(_end - p) >= 4 &&
        std::memcmp(p, "null", 4) == 0) {
      _kind = ScannedValKind::Null;
      _raw = std::string_view(p, 4);
      return p + 4;
    }
    return nullptr;
  }
  const char* const next = rfl::json::internal::skip_json_value_fast(p, _end);
  if (!next) return nullptr;
  _kind = ScannedValKind::Other;
  _raw = std::string_view(p, static_cast<std::size_t>(next - p));
  return next;
}

inline const char* scan_string_field(const char* p, const char* const _end,
                                     ScannedValKind& _kind,
                                     std::string_view& _out) noexcept {
  if (p >= _end) return nullptr;
  if (*p == '"') [[likely]] {
    const char* const next = scan_clean_ascii_string(p, _end, _out);
    if (!next) return nullptr;
    _kind = ScannedValKind::String;
    return next;
  }
  const char* const next = rfl::json::internal::skip_json_value_fast(p, _end);
  if (!next) return nullptr;
  _kind = ScannedValKind::Other;
  return next;
}

inline const char* scan_raw_slice_field(const char* p, const char* const _end,
                                        ScannedValKind& _kind,
                                        std::string_view& _raw) noexcept {
  if (p >= _end) return nullptr;
  const char c = *p;
  const char* const next = rfl::json::internal::skip_json_value_fast(p, _end);
  if (!next) return nullptr;
  if (c == '{') {
    _kind = ScannedValKind::Object;
  } else if (c == '[') {
    _kind = ScannedValKind::Array;
  } else if (c == '"') {
    _kind = ScannedValKind::String;
  } else if (c == 'n') {
    _kind = ScannedValKind::Null;
  } else if (c == 't' || c == 'f') {
    _kind = ScannedValKind::Bool;
  } else {
    _kind = ScannedValKind::Other;
  }
  _raw = std::string_view(p, static_cast<std::size_t>(next - p));
  return next;
}

inline const char* scan_bool_field(const char* p, const char* const _end,
                                   ScannedValKind& _kind, bool& _val) noexcept {
  if (p >= _end) return nullptr;
  if (*p == 't' || *p == 'f') {
    const char* const next = rfl::json::internal::scan_bool_fast(p, _end, _val);
    if (!next) return nullptr;
    _kind = ScannedValKind::Bool;
    return next;
  }
  const char* const next = rfl::json::internal::skip_json_value_fast(p, _end);
  if (!next) return nullptr;
  _kind = ScannedValKind::Other;
  return next;
}

/// Scans a single top-level JSON object into `_out` without building a DOM.
/// Returns pointer past closing `}`, or `nullptr` to request cold native
/// `JsonDom` fallback.
inline const char* scan_json_object(const char* p, const char* const _end,
                                    ScannedObject& _out) noexcept {
  using rfl::json::internal::skip_json_value_fast;
  using rfl::json::internal::skip_ws_fast;
  if (p >= _end || *p != '{') return nullptr;
  _out.is_object = true;
  p = skip_ws_fast(p + 1, _end);
  if (p < _end && *p == '}') return p + 1;

  std::uint32_t seen_mask = 0;
  for (;;) {
    if (p >= _end || *p != '"') return nullptr;
    std::string_view key;
    p = scan_clean_ascii_string(p, _end, key);
    if (!p) return nullptr;
    p = skip_ws_fast(p, _end);
    if (p >= _end || *p != ':') return nullptr;
    p = skip_ws_fast(p + 1, _end);
    if (p >= _end) return nullptr;

    switch (key.size()) {
      case 2:
        if (key == "id") {
          if (seen_mask & (1U << 0)) return nullptr;
          seen_mask |= (1U << 0);
          p = scan_id_value(p, _end, _out.id_kind, _out.id_raw);
        } else {
          p = skip_json_value_fast(p, _end);
        }
        break;
      case 3:
        if (key == "tag") {
          if (seen_mask & (1U << 1)) return nullptr;
          seen_mask |= (1U << 1);
          p = scan_string_field(p, _end, _out.tag_method_kind,
                                _out.tag_method_str);
        } else {
          p = skip_json_value_fast(p, _end);
        }
        break;
      case 4:
        if (key == "_tag") {
          if (seen_mask & (1U << 2)) return nullptr;
          seen_mask |= (1U << 2);
          p = scan_string_field(p, _end, _out.tag_disc_kind, _out.tag_disc_str);
        } else {
          p = skip_json_value_fast(p, _end);
        }
        break;
      case 5:
        if (key == "error") {
          if (seen_mask & (1U << 3)) return nullptr;
          seen_mask |= (1U << 3);
          p = scan_raw_slice_field(p, _end, _out.error_kind, _out.error_raw);
        } else {
          p = skip_json_value_fast(p, _end);
        }
        break;
      case 6:
        if (key == "method") {
          if (seen_mask & (1U << 4)) return nullptr;
          seen_mask |= (1U << 4);
          p = scan_string_field(p, _end, _out.method_kind, _out.method_str);
        } else if (key == "params") {
          if (seen_mask & (1U << 5)) return nullptr;
          seen_mask |= (1U << 5);
          p = scan_raw_slice_field(p, _end, _out.params_kind, _out.params_raw);
        } else if (key == "result") {
          if (seen_mask & (1U << 6)) return nullptr;
          seen_mask |= (1U << 6);
          p = scan_raw_slice_field(p, _end, _out.result_kind, _out.result_raw);
        } else if (key == "spanId") {
          if (seen_mask & (1U << 7)) return nullptr;
          seen_mask |= (1U << 7);
          p = scan_string_field(p, _end, _out.span_id_kind, _out.span_id_str);
        } else {
          p = skip_json_value_fast(p, _end);
        }
        break;
      case 7:
        if (key == "jsonrpc") {
          if (seen_mask & (1U << 8)) return nullptr;
          seen_mask |= (1U << 8);
          p = scan_string_field(p, _end, _out.jsonrpc_kind, _out.jsonrpc_str);
        } else if (key == "payload") {
          if (seen_mask & (1U << 9)) return nullptr;
          seen_mask |= (1U << 9);
          p = scan_raw_slice_field(p, _end, _out.payload_kind,
                                   _out.payload_raw);
        } else if (key == "headers") {
          if (seen_mask & (1U << 10)) return nullptr;
          seen_mask |= (1U << 10);
          p = scan_raw_slice_field(p, _end, _out.headers_kind,
                                   _out.headers_raw);
        } else if (key == "traceId") {
          if (seen_mask & (1U << 11)) return nullptr;
          seen_mask |= (1U << 11);
          p = scan_string_field(p, _end, _out.trace_id_kind, _out.trace_id_str);
        } else if (key == "sampled") {
          if (seen_mask & (1U << 12)) return nullptr;
          seen_mask |= (1U << 12);
          p = scan_bool_field(p, _end, _out.sampled_kind, _out.sampled_val);
        } else {
          p = skip_json_value_fast(p, _end);
        }
        break;
      case 9:
        if (key == "requestId") {
          if (seen_mask & (1U << 13)) return nullptr;
          seen_mask |= (1U << 13);
          p = scan_id_value(p, _end, _out.request_id_kind, _out.request_id_raw);
        } else {
          p = skip_json_value_fast(p, _end);
        }
        break;
      case 14:
        if (key == "isNotification") {
          if (seen_mask & (1U << 14)) return nullptr;
          seen_mask |= (1U << 14);
          p = scan_bool_field(p, _end, _out.is_notif_kind, _out.is_notif_val);
        } else {
          p = skip_json_value_fast(p, _end);
        }
        break;
      default:
        p = skip_json_value_fast(p, _end);
        break;
    }

    if (!p) return nullptr;
    p = skip_ws_fast(p, _end);
    if (p >= _end) return nullptr;
    if (*p == '}') return p + 1;
    if (*p != ',') return nullptr;
    p = skip_ws_fast(p + 1, _end);
  }
}

/// Scans a top-level JSON batch array `[...]` and validates trailing EOF.
inline ScanStatus scan_json_batch(const char* p, const char* const _end,
                                  std::vector<ScannedObject>& _items) {
  using rfl::json::internal::skip_json_value_fast;
  using rfl::json::internal::skip_ws_fast;
  p = skip_ws_fast(p + 1, _end);  // past '['
  if (p < _end && *p == ']') {
    p = skip_ws_fast(p + 1, _end);
    return p == _end ? ScanStatus::Ok : ScanStatus::Fallback;
  }
  for (;;) {
    if (p >= _end) return ScanStatus::Fallback;
    ScannedObject item{};
    if (*p == '{') {
      p = scan_json_object(p, _end, item);
      if (!p) return ScanStatus::Fallback;
    } else {
      p = skip_json_value_fast(p, _end);
      if (!p) return ScanStatus::Fallback;
      item.is_object = false;
    }
    _items.push_back(item);
    p = skip_ws_fast(p, _end);
    if (p >= _end) return ScanStatus::Fallback;
    if (*p == ']') {
      p = skip_ws_fast(p + 1, _end);
      return p == _end ? ScanStatus::Ok : ScanStatus::Fallback;
    }
    if (*p != ',') return ScanStatus::Fallback;
    p = skip_ws_fast(p + 1, _end);
  }
}

/// Extracts Effect v4 `headers`, `traceId`, `spanId`, `sampled` from a
/// zero-DOM `ScannedObject` without allocating a DOM.
inline void extract_effect_metadata_scanned(const ScannedObject& _obj,
                                            Context& _ctx) {
  if (_obj.headers_kind == ScannedValKind::Array && !_obj.headers_raw.empty()) {
    using rfl::json::internal::scan_string_view_or_unescape;
    using rfl::json::internal::skip_json_value_fast;
    using rfl::json::internal::skip_ws_fast;
    const char* p = _obj.headers_raw.data();
    const char* const end = p + _obj.headers_raw.size();
    if (p < end && *p == '[') {
      p = skip_ws_fast(p + 1, end);
      if (p < end && *p != ']') {
        std::string scratch_k;
        std::string scratch_v;
        for (;;) {
          if (p < end && *p == '[') {
            const char* const ep = skip_ws_fast(p + 1, end);
            bool parsed_pair = false;
            if (ep < end && *ep == '"') {
              std::string_view k_sv;
              const char* const after_k =
                  scan_string_view_or_unescape(ep, end, k_sv, scratch_k);
              if (after_k) {
                const char* const comma = skip_ws_fast(after_k, end);
                if (comma < end && *comma == ',') {
                  const char* const vp = skip_ws_fast(comma + 1, end);
                  if (vp < end && *vp == '"') {
                    std::string_view v_sv;
                    const char* const after_v =
                        scan_string_view_or_unescape(vp, end, v_sv, scratch_v);
                    if (after_v) {
                      const char* const close = skip_ws_fast(after_v, end);
                      if (close < end && *close == ']') {
                        _ctx.headers.emplace_back(std::string(k_sv),
                                                  std::string(v_sv));
                        p = close + 1;
                        parsed_pair = true;
                      }
                    }
                  }
                }
              }
            }
            if (!parsed_pair) {
              p = skip_json_value_fast(p, end);
              if (!p) break;
            }
          } else {
            p = skip_json_value_fast(p, end);
            if (!p) break;
          }
          p = skip_ws_fast(p, end);
          if (p >= end || *p == ']') break;
          if (*p != ',') break;
          p = skip_ws_fast(p + 1, end);
        }
      }
    }
  }

  if (_obj.trace_id_kind == ScannedValKind::String ||
      _obj.span_id_kind == ScannedValKind::String ||
      _obj.sampled_kind == ScannedValKind::Bool) {
    TraceContext tc{};
    if (_obj.trace_id_kind == ScannedValKind::String) {
      tc.trace_id = std::string(_obj.trace_id_str);
    }
    if (_obj.span_id_kind == ScannedValKind::String) {
      tc.span_id = std::string(_obj.span_id_str);
    }
    if (_obj.sampled_kind == ScannedValKind::Bool) {
      tc.sampled = _obj.sampled_val;
    }
    _ctx.trace = std::move(tc);
  }
}

/// Extracts `requestId` from an Effect control `params` JSON object zero-DOM.
inline ScanStatus extract_nested_request_id(
    const std::string_view _params_obj, std::optional<RequestId>& _out_id) {
  ScannedObject inner{};
  const char* p = _params_obj.data();
  const char* const end = p + _params_obj.size();
  p = scan_json_object(p, end, inner);
  if (!p) return ScanStatus::Fallback;
  if (inner.request_id_kind == ScannedValKind::String ||
      inner.request_id_kind == ScannedValKind::IntNumber ||
      inner.request_id_kind == ScannedValKind::Null) {
    _out_id = RequestId::from_raw(
        json::Raw::from_trusted_string(inner.request_id_raw));
    return ScanStatus::Ok;
  }
  if (inner.request_id_kind == ScannedValKind::Absent) {
    _out_id = std::nullopt;
    return ScanStatus::Ok;
  }
  return ScanStatus::Fallback;
}

/// Zero-DOM root classifier/scanner for a single JSON frame (object, array, or
/// primitive), validating full RFC 8259 syntax and trailing EOF.
inline ScanStatus scan_single_frame_root(const std::string_view _frame,
                                         ScannedObject& _out_obj,
                                         bool& _out_is_array,
                                         bool& _out_empty_array) noexcept {
  using rfl::json::internal::skip_json_value_fast;
  using rfl::json::internal::skip_ws_fast;
  _out_obj = ScannedObject{};
  _out_is_array = false;
  _out_empty_array = false;
  const char* p = _frame.data();
  const char* const end = p + _frame.size();
  p = skip_ws_fast(p, end);
  if (p >= end) return ScanStatus::Fallback;
  if (*p == '{') {
    const char* const after = scan_json_object(p, end, _out_obj);
    if (after && skip_ws_fast(after, end) == end) {
      return ScanStatus::Ok;
    }
    return ScanStatus::Fallback;
  }
  if (*p == '[') {
    const char* const after = skip_json_value_fast(p, end);
    if (!after || skip_ws_fast(after, end) != end) {
      return ScanStatus::Fallback;
    }
    _out_is_array = true;
    const char* const first = skip_ws_fast(p + 1, end);
    _out_empty_array = (first < end && *first == ']');
    return ScanStatus::Ok;
  }
  const char* const after = skip_json_value_fast(p, end);
  if (after && skip_ws_fast(after, end) == end) {
    _out_obj.is_object = false;
    return ScanStatus::Ok;
  }
  return ScanStatus::Fallback;
}

// ============================================================================
// ParsedMessage & Shared Sync / Async Frame Dispatch Engine
// ============================================================================

/// Protocol-agnostic representation of a single decoded message inside a
/// JSON frame. Produced by a protocol Codec's `parse_scanned` (zero-DOM fast
/// path) or `parse_object` (cold native `JsonDom` fallback).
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
  /// Zero-copy slice into the input frame (hot path).
  std::optional<std::string_view> params = std::nullopt;
  /// Owned JSON text materialized from `JsonDomNode` (cold fallback only).
  std::optional<std::string> params_owned = std::nullopt;
  std::optional<RequestId> control_request_id = std::nullopt;
  std::string error_message{};
  int error_code = -32600;

  std::optional<std::string_view> params_view() const noexcept {
    if (params.has_value()) return params;
    if (params_owned.has_value()) return std::string_view(*params_owned);
    return std::nullopt;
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
      const RequestId effective_id = _msg.ctx.id.value_or(RequestId{});
      typename Router<WirePs...>::ChunkEmitFn chunk_cb;
      if (!_msg.ctx.is_notification) {
        chunk_cb = [&](std::vector<json::Raw>&& _values) {
          if (_values.empty()) return;
          if (auto encoded =
                  Codec::encode_chunk(effective_id, std::move(_values))) {
            _emit(std::move(*encoded));
          }
        };
      }
      const Response resp =
          _router.dispatch(_msg.ctx, _msg.params_view(), chunk_cb);
      if (_msg.ctx.is_notification) {
        return std::nullopt;
      }
      return Codec::encode_response(effective_id, resp);
    }
  }
  return std::nullopt;
}

template <class Codec, class... WirePs, class EmitFn>
RFL_COLD void handle_json_frame_dom_fallback(const std::string_view _frame,
                                             const Router<WirePs...>& _router,
                                             EmitFn&& _emit,
                                             void* const _user_data) {
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  if (!rfl::json::internal::parse_json_dom(_frame, 0, doc, err_msg)) {
    _emit(Codec::encode_parse_error(
        err_msg.empty() ? std::string_view("parse error")
                        : std::string_view(err_msg)));
    return;
  }

  const rfl::json::internal::JsonDomNode* root = doc.root;
  if (root && root->is_arr()) {
    if (root->arr_size() == 0U) {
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
    for (const auto* item = root->arr_head(); item; item = item->next) {
      ParsedMessage msg = Codec::parse_object(item->val);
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

  ParsedMessage msg = Codec::parse_object(root);
  msg.ctx.user_data = _user_data;
  if (auto response = dispatch_parsed_sync<Codec>(msg, _router, _emit)) {
    _emit(std::move(*response));
  }
}

/// Shared synchronous frame dispatcher used by all JSON-based RPC protocol
/// adapters (`rfl::rpc::jsonrpc`, `rfl::rpc::effect::jsonrpc`,
/// `rfl::rpc::effect::json`).
///
/// Uses the zero-DOM scanner on the hot path (lock-free, zero DOM allocation)
/// and falls back to native `parse_json_dom` on syntax/escaped/duplicate
/// envelope edge cases.
template <class Codec, class... WirePs, class EmitFn>
void handle_json_frame(const std::string_view _frame,
                       const Router<WirePs...>& _router, EmitFn&& _emit,
                       void* const _user_data = nullptr) {
  const char* p = _frame.data();
  const char* const end = p + _frame.size();
  p = rfl::json::internal::skip_ws_fast(p, end);
  if (p < end) [[likely]] {
    if (*p == '{') [[likely]] {
      ScannedObject scanned{};
      const char* const after = scan_json_object(p, end, scanned);
      if (after && rfl::json::internal::skip_ws_fast(after, end) == end)
          [[likely]] {
        ParsedMessage msg{};
        if (Codec::parse_scanned(scanned, msg) == ScanStatus::Ok) [[likely]] {
          msg.ctx.user_data = _user_data;
          if (auto response =
                  dispatch_parsed_sync<Codec>(msg, _router, _emit)) {
            _emit(std::move(*response));
          }
          return;
        }
      }
    } else if (*p == '[') {
      std::vector<ScannedObject> items;
      if (scan_json_batch(p, end, items) == ScanStatus::Ok) [[likely]] {
        if (items.empty()) {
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
        msgs.reserve(items.size());
        bool all_ok = true;
        for (const auto& item : items) {
          ParsedMessage msg{};
          if (Codec::parse_scanned(item, msg) != ScanStatus::Ok) {
            all_ok = false;
            break;
          }
          msg.ctx.user_data = _user_data;
          msgs.push_back(std::move(msg));
        }
        if (all_ok) [[likely]] {
          std::string batch;
          for (const auto& msg : msgs) {
            if (auto response =
                    dispatch_parsed_sync<Codec>(msg, _router, _emit)) {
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
      }
    } else {
      const char* const after = rfl::json::internal::skip_json_value_fast(p, end);
      if (after && rfl::json::internal::skip_ws_fast(after, end) == end) {
        ScannedObject non_obj{};
        non_obj.is_object = false;
        ParsedMessage msg{};
        if (Codec::parse_scanned(non_obj, msg) == ScanStatus::Ok) {
          msg.ctx.user_data = _user_data;
          if (auto response =
                  dispatch_parsed_sync<Codec>(msg, _router, _emit)) {
            _emit(std::move(*response));
          }
          return;
        }
      }
    }
  }
  handle_json_frame_dom_fallback<Codec>(
      _frame, _router, std::forward<EmitFn>(_emit), _user_data);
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

template <class Codec, class... WirePs, class EmitFn>
void dispatch_parsed_async(const ParsedMessage& _msg,
                           const Router<WirePs...>& _router, EmitFn&& _emit,
                           std::function<void()> _on_done) {
  switch (_msg.kind) {
    case ParsedMessage::Kind::Invalid:
      _emit(Codec::encode_invalid_message(_msg));
      if (_on_done) _on_done();
      return;
    case ParsedMessage::Kind::Ignored:
      if (_on_done) _on_done();
      return;
    case ParsedMessage::Kind::Ping:
      if (auto pong = Codec::encode_pong()) {
        _emit(std::move(*pong));
      }
      if (_on_done) _on_done();
      return;
    case ParsedMessage::Kind::Ack:
      if (_msg.control_request_id) {
        _router.notify_ack(*_msg.control_request_id);
      }
      if (_on_done) _on_done();
      return;
    case ParsedMessage::Kind::Interrupt:
      if (_msg.control_request_id) {
        _router.notify_interrupt(*_msg.control_request_id);
      }
      if (_on_done) _on_done();
      return;
    case ParsedMessage::Kind::Eof:
      _router.notify_eof();
      if (_on_done) _on_done();
      return;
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
        std::mutex emit_mtx{};
      };

      auto state = std::make_shared<SingleAsyncState>(
          std::forward<EmitFn>(_emit), std::move(_on_done),
          _msg.ctx.id.value_or(RequestId{}), _msg.ctx.is_notification);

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

      _router.dispatch_async(
          _msg.ctx, _msg.params_view(),
          [state](Response _resp) {
            if (!state->is_notification) {
              std::string encoded =
                  Codec::encode_response(state->effective_id, _resp);
              std::lock_guard<std::mutex> lock(state->emit_mtx);
              state->emit_fn(std::move(encoded));
            }
            if (state->on_done) {
              state->on_done();
            }
          },
          std::move(chunk_cb));
      return;
    }
  }
}

template <class Codec, class... WirePs, class EmitFn>
void dispatch_batch_async(const std::vector<ParsedMessage>& _msgs,
                          const Router<WirePs...>& _router, EmitFn&& _emit,
                          std::function<void()> _on_done) {
  struct BatchAsyncState {
    BatchAsyncState(std::decay_t<EmitFn> _e, std::function<void()> _done,
                    const std::size_t _count)
        : emit_fn(std::move(_e)),
          on_done(std::move(_done)),
          reply_slots(_count),
          remaining(_count + 1) {}

    std::decay_t<EmitFn> emit_fn;
    std::function<void()> on_done;
    std::mutex mtx{};
    std::mutex emit_mtx{};
    std::vector<std::optional<std::string>> reply_slots;
    std::atomic<std::size_t> remaining;

    void finish_slot(const std::size_t _idx,
                     std::optional<std::string> _encoded) {
      if (_encoded.has_value()) {
        std::lock_guard<std::mutex> lock(mtx);
        reply_slots[_idx] = std::move(_encoded);
      }
      decrement_and_maybe_finalize();
    }

    void finish_dispatch() { decrement_and_maybe_finalize(); }

    void decrement_and_maybe_finalize() {
      if (remaining.fetch_sub(1, std::memory_order_acq_rel) == 1) {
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
        if (on_done) {
          on_done();
        }
      }
    }
  };

  auto state = std::make_shared<BatchAsyncState>(
      std::forward<EmitFn>(_emit), std::move(_on_done), _msgs.size());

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
        const RequestId effective_id = msg.ctx.id.value_or(RequestId{});
        const bool is_notif = msg.ctx.is_notification;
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
        _router.dispatch_async(
            msg.ctx, msg.params_view(),
            [state, i, effective_id, is_notif](Response _resp) {
              if (is_notif) {
                state->finish_slot(i, std::nullopt);
              } else {
                state->finish_slot(i,
                                   Codec::encode_response(effective_id, _resp));
              }
            },
            std::move(chunk_cb));
        break;
      }
    }
  }

  state->finish_dispatch();
}

template <class Codec, class... WirePs, class EmitFn>
RFL_COLD void handle_json_frame_async_dom_fallback(
    const std::string_view _frame, const Router<WirePs...>& _router,
    EmitFn&& _emit, std::function<void()> _on_done, void* const _user_data) {
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  if (!rfl::json::internal::parse_json_dom(_frame, 0, doc, err_msg)) {
    _emit(Codec::encode_parse_error(
        err_msg.empty() ? std::string_view("parse error")
                        : std::string_view(err_msg)));
    if (_on_done) _on_done();
    return;
  }

  const rfl::json::internal::JsonDomNode* root = doc.root;
  if (root && root->is_arr()) {
    if (root->arr_size() == 0U) {
      if constexpr (Codec::empty_batch_is_error) {
        ParsedMessage bad{};
        bad.kind = ParsedMessage::Kind::Invalid;
        bad.error_message = "Invalid Request";
        bad.error_code = -32600;
        _emit(Codec::encode_invalid_message(bad));
      }
      if (_on_done) _on_done();
      return;
    }
    std::vector<ParsedMessage> msgs;
    msgs.reserve(root->arr_size());
    for (const auto* item = root->arr_head(); item; item = item->next) {
      ParsedMessage msg = Codec::parse_object(item->val);
      msg.ctx.user_data = _user_data;
      msgs.push_back(std::move(msg));
    }
    dispatch_batch_async<Codec>(msgs, _router, std::forward<EmitFn>(_emit),
                                std::move(_on_done));
    return;
  }

  ParsedMessage msg = Codec::parse_object(root);
  msg.ctx.user_data = _user_data;
  dispatch_parsed_async<Codec>(msg, _router, std::forward<EmitFn>(_emit),
                               std::move(_on_done));
}

/// Shared asynchronous frame dispatcher supporting single sync/async requests,
/// notifications, and mixed sync/async batch arrays with preserved response
/// order.
template <class Codec, class... WirePs, class EmitFn>
void handle_json_frame_async(const std::string_view _frame,
                             const Router<WirePs...>& _router, EmitFn&& _emit,
                             std::function<void()> _on_done = {},
                             void* const _user_data = nullptr) {
  const char* p = _frame.data();
  const char* const end = p + _frame.size();
  p = rfl::json::internal::skip_ws_fast(p, end);
  if (p < end) [[likely]] {
    if (*p == '{') [[likely]] {
      ScannedObject scanned{};
      const char* const after = scan_json_object(p, end, scanned);
      if (after && rfl::json::internal::skip_ws_fast(after, end) == end)
          [[likely]] {
        ParsedMessage msg{};
        if (Codec::parse_scanned(scanned, msg) == ScanStatus::Ok) [[likely]] {
          msg.ctx.user_data = _user_data;
          dispatch_parsed_async<Codec>(
              msg, _router, std::forward<EmitFn>(_emit), std::move(_on_done));
          return;
        }
      }
    } else if (*p == '[') {
      std::vector<ScannedObject> items;
      if (scan_json_batch(p, end, items) == ScanStatus::Ok) [[likely]] {
        if (items.empty()) {
          if constexpr (Codec::empty_batch_is_error) {
            ParsedMessage bad{};
            bad.kind = ParsedMessage::Kind::Invalid;
            bad.error_message = "Invalid Request";
            bad.error_code = -32600;
            _emit(Codec::encode_invalid_message(bad));
          }
          if (_on_done) _on_done();
          return;
        }
        std::vector<ParsedMessage> msgs;
        msgs.reserve(items.size());
        bool all_ok = true;
        for (const auto& item : items) {
          ParsedMessage msg{};
          if (Codec::parse_scanned(item, msg) != ScanStatus::Ok) {
            all_ok = false;
            break;
          }
          msg.ctx.user_data = _user_data;
          msgs.push_back(std::move(msg));
        }
        if (all_ok) [[likely]] {
          dispatch_batch_async<Codec>(
              msgs, _router, std::forward<EmitFn>(_emit), std::move(_on_done));
          return;
        }
      }
    } else {
      const char* const after =
          rfl::json::internal::skip_json_value_fast(p, end);
      if (after && rfl::json::internal::skip_ws_fast(after, end) == end) {
        ScannedObject non_obj{};
        non_obj.is_object = false;
        ParsedMessage msg{};
        if (Codec::parse_scanned(non_obj, msg) == ScanStatus::Ok) {
          msg.ctx.user_data = _user_data;
          dispatch_parsed_async<Codec>(
              msg, _router, std::forward<EmitFn>(_emit), std::move(_on_done));
          return;
        }
      }
    }
  }
  handle_json_frame_async_dom_fallback<Codec>(
      _frame, _router, std::forward<EmitFn>(_emit), std::move(_on_done),
      _user_data);
}

}  // namespace rfl::rpc::internal

#endif
