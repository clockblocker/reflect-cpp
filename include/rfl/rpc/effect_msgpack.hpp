#ifndef RFL_RPC_EFFECT_MSGPACK_HPP_
#define RFL_RPC_EFFECT_MSGPACK_HPP_

#include <algorithm>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "../Result.hpp"
#include "../msgpack/Raw.hpp"
#include "../msgpack/native.hpp"
#include "Router.hpp"
#include "Types.hpp"
#include "msgpack.hpp"

namespace rfl::rpc::effect::msgpack {

/// Controls whether Effect MessagePack responses use standard RFC MessagePack
/// maps (`useRecords: false`) or `msgpackr` record extensions (`useRecords:
/// true`, the default of Effect's `RpcSerialization.layerMsgPack`).
enum class RecordMode : std::uint8_t {
  /// Automatically matches the incoming client wire encoding: standard maps
  /// when the client sends standard maps, `msgpackr` records when the client
  /// sends `msgpackr` record extensions.
  Auto = 0,
  /// Always decode and encode standard RFC MessagePack maps (rejects `msgpackr`
  /// record extensions).
  StandardMaps = 1,
  /// Allow `msgpackr` record extensions on decode and always encode replies
  /// with self-contained `msgpackr` records.
  Records = 2,
};

/// Configuration for incremental Effect MessagePack stream framing.
struct StreamOptions {
  /// Maximum unread bytes retained across partial chunks before failing with
  /// an oversized-buffer error.
  std::size_t max_buffer_size = 16U * 1024U * 1024U;

  /// Maximum MessagePack nesting depth accepted per frame.
  int max_depth = 128;

  /// Record encoding mode for replies (and decoding permission for incoming
  /// `msgpackr` record extensions).
  RecordMode record_mode = RecordMode::Auto;
};

namespace internal {

namespace mp = rfl::msgpack::native::internal;
using WriteOpts = rfl::msgpack::native::WriteOptions;
using ReadOpts = rfl::msgpack::native::ReadOptions;

inline void encode_request_id(std::vector<std::byte>& _out,
                              const RequestId& _id, const WriteOpts& _opts) {
  switch (_id.kind()) {
    case RequestId::Kind::Null:
      mp::encode_nil(_out);
      return;
    case RequestId::Kind::Int64:
      mp::encode_int(_out, *_id.as_int64(), _opts.msgpackr_records);
      return;
    case RequestId::Kind::Uint64:
      mp::encode_uint(_out, *_id.as_uint64(), _opts.msgpackr_records);
      return;
    case RequestId::Kind::String:
      mp::encode_str(_out, *_id.as_string());
      return;
    case RequestId::Kind::RawJson:
      mp::encode_str(_out, _id.str());
      return;
  }
}

inline void encode_raw_value(std::vector<std::byte>& _out,
                             const rfl::msgpack::Raw& _raw,
                             const WriteOpts& _opts) {
  const auto bytes = _raw.bytes();
  if (bytes.empty()) {
    mp::encode_nil(_out);
    return;
  }
  if (_raw.is_record_encoded() == _opts.msgpackr_records) {
    mp::push_bytes(_out, bytes.data(), bytes.size());
    return;
  }
  mp::MsgPackDoc doc;
  if (!mp::parse_doc(bytes, ReadOpts{}, doc, true)) {
    mp::write_node_to_buf(doc, doc.root, _out, _opts);
  } else {
    mp::push_bytes(_out, bytes.data(), bytes.size());
  }
}

template <class... PairFns>
void encode_object(std::vector<std::byte>& _out, const WriteOpts& _opts,
                   std::pair<std::string_view, PairFns>... _fields) {
  constexpr std::size_t kN = sizeof...(PairFns);
  if (_opts.msgpackr_records) {
    mp::encode_record_prefix(_out, kN);
    (mp::encode_str(_out, _fields.first), ...);
    (_fields.second(), ...);
  } else {
    mp::encode_map_header(_out, kN);
    ((mp::encode_str(_out, _fields.first), _fields.second()), ...);
  }
}

inline void encode_defect_obj(std::vector<std::byte>& _out,
                              const std::string_view _name,
                              const std::string_view _message,
                              const WriteOpts& _opts) {
  encode_object(
      _out, _opts,
      std::pair{std::string_view("name"),
                [&]() { mp::encode_str(_out, _name); }},
      std::pair{std::string_view("message"),
                [&]() { mp::encode_str(_out, _message); }});
}

inline std::vector<std::byte> encode_pong_frame(const WriteOpts& _opts) {
  std::vector<std::byte> out;
  out.reserve(24U);
  encode_object(out, _opts,
                std::pair{std::string_view("_tag"),
                          [&]() { mp::encode_str(out, "Pong"); }});
  return out;
}

inline std::vector<std::byte> encode_defect_frame(
    const std::string_view _message, const WriteOpts& _opts,
    const std::string_view _name = "Error") {
  std::vector<std::byte> out;
  out.reserve(64U + _message.size());
  encode_object(
      out, _opts,
      std::pair{std::string_view("_tag"),
                [&]() { mp::encode_str(out, "Defect"); }},
      std::pair{std::string_view("defect"),
                [&]() { encode_defect_obj(out, _name, _message, _opts); }});
  return out;
}

inline std::vector<std::byte> encode_chunk_frame(
    const RequestId& _id, const std::vector<rfl::msgpack::Raw>& _values,
    const WriteOpts& _opts) {
  std::vector<std::byte> out;
  out.reserve(64U);
  encode_object(
      out, _opts,
      std::pair{std::string_view("_tag"),
                [&]() { mp::encode_str(out, "Chunk"); }},
      std::pair{std::string_view("requestId"),
                [&]() { encode_request_id(out, _id, _opts); }},
      std::pair{std::string_view("values"), [&]() {
                  mp::encode_array_header(out, _values.size());
                  for (const auto& v : _values) {
                    encode_raw_value(out, v, _opts);
                  }
                }});
  return out;
}

inline std::vector<std::byte> encode_response_frame(
    const RequestId& _id, const MsgPackResponse& _resp,
    const WriteOpts& _opts) {
  std::vector<std::byte> out;
  out.reserve(64U);
  std::visit(
      [&]<class T>(const T& _body) {
        if constexpr (std::same_as<T, MsgPackResponse::Success>) {
          encode_object(
              out, _opts,
              std::pair{std::string_view("_tag"),
                        [&]() { mp::encode_str(out, "Exit"); }},
              std::pair{std::string_view("requestId"),
                        [&]() { encode_request_id(out, _id, _opts); }},
              std::pair{
                  std::string_view("exit"), [&]() {
                    encode_object(
                        out, _opts,
                        std::pair{std::string_view("_tag"),
                                  [&]() { mp::encode_str(out, "Success"); }},
                        std::pair{std::string_view("value"), [&]() {
                                    encode_raw_value(out, _body.value, _opts);
                                  }});
                  }});
        } else if constexpr (std::same_as<T, MsgPackResponse::Failure>) {
          const rfl::msgpack::Raw fallback_nil{};
          const rfl::msgpack::Raw& err_raw =
              _body.failure.error.has_value() ? *_body.failure.error
                                              : fallback_nil;
          encode_object(
              out, _opts,
              std::pair{std::string_view("_tag"),
                        [&]() { mp::encode_str(out, "Exit"); }},
              std::pair{std::string_view("requestId"),
                        [&]() { encode_request_id(out, _id, _opts); }},
              std::pair{
                  std::string_view("exit"), [&]() {
                    encode_object(
                        out, _opts,
                        std::pair{std::string_view("_tag"),
                                  [&]() { mp::encode_str(out, "Failure"); }},
                        std::pair{
                            std::string_view("cause"), [&]() {
                              mp::encode_array_header(out, 1U);
                              encode_object(
                                  out, _opts,
                                  std::pair{std::string_view("_tag"),
                                            [&]() {
                                              mp::encode_str(out, "Fail");
                                            }},
                                  std::pair{std::string_view("error"), [&]() {
                                              encode_raw_value(out, err_raw,
                                                               _opts);
                                            }});
                            }});
                  }});
        } else if constexpr (std::same_as<T, MsgPackResponse::Die>) {
          encode_object(
              out, _opts,
              std::pair{std::string_view("_tag"),
                        [&]() { mp::encode_str(out, "Exit"); }},
              std::pair{std::string_view("requestId"),
                        [&]() { encode_request_id(out, _id, _opts); }},
              std::pair{
                  std::string_view("exit"), [&]() {
                    encode_object(
                        out, _opts,
                        std::pair{std::string_view("_tag"),
                                  [&]() { mp::encode_str(out, "Failure"); }},
                        std::pair{
                            std::string_view("cause"), [&]() {
                              mp::encode_array_header(out, 1U);
                              encode_object(
                                  out, _opts,
                                  std::pair{std::string_view("_tag"),
                                            [&]() {
                                              mp::encode_str(out, "Die");
                                            }},
                                  std::pair{
                                      std::string_view("defect"), [&]() {
                                        encode_defect_obj(out,
                                                          _body.defect.name,
                                                          _body.defect.message,
                                                          _opts);
                                      }});
                            }});
                  }});
        } else {
          encode_object(
              out, _opts,
              std::pair{std::string_view("_tag"),
                        [&]() { mp::encode_str(out, "Exit"); }},
              std::pair{std::string_view("requestId"),
                        [&]() { encode_request_id(out, _id, _opts); }},
              std::pair{
                  std::string_view("exit"), [&]() {
                    encode_object(
                        out, _opts,
                        std::pair{std::string_view("_tag"),
                                  [&]() { mp::encode_str(out, "Failure"); }},
                        std::pair{
                            std::string_view("cause"), [&]() {
                              mp::encode_array_header(out, 1U);
                              if (_body.fiber_id.has_value()) {
                                encode_object(
                                    out, _opts,
                                    std::pair{std::string_view("_tag"),
                                              [&]() {
                                                mp::encode_str(out,
                                                               "Interrupt");
                                              }},
                                    std::pair{
                                        std::string_view("fiberId"), [&]() {
                                          mp::encode_int(
                                              out, *_body.fiber_id,
                                              _opts.msgpackr_records);
                                        }});
                              } else {
                                encode_object(
                                    out, _opts,
                                    std::pair{std::string_view("_tag"), [&]() {
                                                mp::encode_str(out,
                                                               "Interrupt");
                                              }});
                              }
                            }});
                  }});
        }
      },
      _resp.body);
  return out;
}

inline std::optional<RequestId> extract_request_id(const mp::MsgPackDoc& _doc,
                                                   const std::uint32_t _idx) {
  const auto& n = _doc.node(_idx);
  switch (n.kind) {
    case mp::NodeKind::Nil:
    case mp::NodeKind::Undefined:
      return RequestId::null();
    case mp::NodeKind::Int:
      return RequestId::from_int64(n.data.i_val);
    case mp::NodeKind::Uint:
      return RequestId::from_uint64(n.data.u_val);
    case mp::NodeKind::Str:
      return RequestId::from_string(_doc.str_view(n));
    default:
      return std::nullopt;
  }
}

inline void extract_effect_metadata(const mp::MsgPackDoc& _doc,
                                    const std::uint32_t _map_idx,
                                    Context& _ctx) {
  if (const auto hdrs_idx = _doc.map_find(_map_idx, "headers")) {
    const auto& hdrs = _doc.node(*hdrs_idx);
    if (hdrs.kind == mp::NodeKind::Array) {
      const std::uint32_t first = hdrs.data.span_val.offset;
      const std::uint32_t count = hdrs.data.span_val.count;
      for (std::uint32_t i = 0; i < count; ++i) {
        const auto& item = _doc.node(_doc.array_items[first + i]);
        if (item.kind == mp::NodeKind::Array &&
            item.data.span_val.count == 2U) {
          const auto& k =
              _doc.node(_doc.array_items[item.data.span_val.offset]);
          const auto& v =
              _doc.node(_doc.array_items[item.data.span_val.offset + 1U]);
          if (k.kind == mp::NodeKind::Str && v.kind == mp::NodeKind::Str) {
            _ctx.headers.emplace_back(std::string(_doc.str_view(k)),
                                      std::string(_doc.str_view(v)));
          }
        }
      }
    }
  }

  const auto trace_idx = _doc.map_find(_map_idx, "traceId");
  const auto span_idx = _doc.map_find(_map_idx, "spanId");
  const auto sampled_idx = _doc.map_find(_map_idx, "sampled");
  const bool has_trace =
      trace_idx && _doc.node(*trace_idx).kind == mp::NodeKind::Str;
  const bool has_span =
      span_idx && _doc.node(*span_idx).kind == mp::NodeKind::Str;
  const bool has_sampled =
      sampled_idx && _doc.node(*sampled_idx).kind == mp::NodeKind::Bool;
  if (has_trace || has_span || has_sampled) {
    TraceContext tc{};
    if (has_trace) tc.trace_id = std::string(_doc.str_view(_doc.node(*trace_idx)));
    if (has_span) tc.span_id = std::string(_doc.str_view(_doc.node(*span_idx)));
    if (has_sampled) tc.sampled = _doc.node(*sampled_idx).data.b_val;
    _ctx.trace = std::move(tc);
  }
}

struct ParsedMsgPackMessage {
  enum class Kind : std::uint8_t {
    Request,
    Ping,
    Ack,
    Interrupt,
    Eof,
    Invalid,
  };

  Kind kind = Kind::Invalid;
  Context ctx{};
  bool has_payload = false;
  std::uint32_t payload_node = 0;
  std::optional<RequestId> control_request_id = std::nullopt;
  std::string error_message{};
};

inline ParsedMsgPackMessage parse_envelope_node(const mp::MsgPackDoc& _doc,
                                                const std::uint32_t _node_idx,
                                                void* const _user_data) {
  ParsedMsgPackMessage out{};
  out.ctx.user_data = _user_data;
  const auto& n = _doc.node(_node_idx);
  if (n.kind != mp::NodeKind::Map) {
    out.kind = ParsedMsgPackMessage::Kind::Invalid;
    out.error_message = "Expected a MessagePack map";
    return out;
  }

  const auto tag_idx = _doc.map_find(_node_idx, "_tag");
  if (!tag_idx || _doc.node(*tag_idx).kind != mp::NodeKind::Str) {
    out.kind = ParsedMsgPackMessage::Kind::Invalid;
    out.error_message = "Expected an Effect RPC message with _tag";
    return out;
  }

  const std::string_view msg_tag = _doc.str_view(_doc.node(*tag_idx));
  if (msg_tag == "Ping") {
    out.kind = ParsedMsgPackMessage::Kind::Ping;
    return out;
  }
  if (msg_tag == "Ack" || msg_tag == "Interrupt") {
    out.kind = (msg_tag == "Ack") ? ParsedMsgPackMessage::Kind::Ack
                                  : ParsedMsgPackMessage::Kind::Interrupt;
    if (const auto req_id_idx = _doc.map_find(_node_idx, "requestId")) {
      out.control_request_id = extract_request_id(_doc, *req_id_idx);
    }
    return out;
  }
  if (msg_tag == "Eof") {
    out.kind = ParsedMsgPackMessage::Kind::Eof;
    return out;
  }
  if (msg_tag != "Request") {
    out.kind = ParsedMsgPackMessage::Kind::Invalid;
    out.error_message =
        "Unexpected client message _tag: " + std::string(msg_tag);
    return out;
  }

  const auto method_idx = _doc.map_find(_node_idx, "tag");
  if (!method_idx || _doc.node(*method_idx).kind != mp::NodeKind::Str) {
    out.kind = ParsedMsgPackMessage::Kind::Invalid;
    out.error_message = "Request missing string tag";
    return out;
  }

  out.kind = ParsedMsgPackMessage::Kind::Request;
  out.ctx.method = _doc.str_view(_doc.node(*method_idx));
  if (const auto id_idx = _doc.map_find(_node_idx, "id");
      id_idx && _doc.node(*id_idx).kind != mp::NodeKind::Undefined) {
    out.ctx.id = extract_request_id(_doc, *id_idx);
  }
  if (const auto notif_idx = _doc.map_find(_node_idx, "isNotification");
      notif_idx && _doc.node(*notif_idx).kind == mp::NodeKind::Bool &&
      _doc.node(*notif_idx).data.b_val) {
    out.ctx.is_notification = true;
  }
  if (const auto payload_idx = _doc.map_find(_node_idx, "payload");
      payload_idx && _doc.node(*payload_idx).kind != mp::NodeKind::Undefined) {
    out.has_payload = true;
    out.payload_node = *payload_idx;
  }
  extract_effect_metadata(_doc, _node_idx, out.ctx);
  return out;
}

template <class... WirePs, class EmitFn>
std::optional<std::vector<std::byte>> dispatch_message_sync(
    const mp::MsgPackDoc& _doc, const ParsedMsgPackMessage& _msg,
    const MsgPackRouter<WirePs...>& _router, EmitFn&& _emit_fn,
    const ReadOpts& _read_opts, const WriteOpts& _write_opts) {
  switch (_msg.kind) {
    case ParsedMsgPackMessage::Kind::Invalid:
      return encode_defect_frame(
          _msg.error_message.empty() ? std::string_view("Invalid message")
                                     : std::string_view(_msg.error_message),
          _write_opts);
    case ParsedMsgPackMessage::Kind::Ping:
      return encode_pong_frame(_write_opts);
    case ParsedMsgPackMessage::Kind::Ack:
      if (_msg.control_request_id) {
        _router.notify_ack(*_msg.control_request_id);
      }
      return std::nullopt;
    case ParsedMsgPackMessage::Kind::Interrupt:
      if (_msg.control_request_id) {
        _router.notify_interrupt(*_msg.control_request_id);
      }
      return std::nullopt;
    case ParsedMsgPackMessage::Kind::Eof:
      _router.notify_eof();
      return std::nullopt;
    case ParsedMsgPackMessage::Kind::Request: {
      const RequestId effective_id = _msg.ctx.id.value_or(RequestId::null());
      typename MsgPackRouter<WirePs...>::ChunkEmitFn chunk_cb;
      if (!_msg.ctx.is_notification) {
        chunk_cb = [&](std::vector<rfl::msgpack::Raw>&& _values) {
          if (_values.empty()) return;
          _emit_fn(encode_chunk_frame(effective_id, _values, _write_opts));
        };
      }
      MsgPackFormat::ReadOptions fmt_read{};
      fmt_read.msgpack = _read_opts;
      std::optional<MsgPackFormat::ByteView> params = std::nullopt;
      if (_msg.has_payload) {
        fmt_read.pre_parsed_doc = &_doc;
        fmt_read.pre_parsed_node = _msg.payload_node;
        params = MsgPackFormat::ByteView{};
      }
      const MsgPackResponse resp = _router.dispatch(
          _msg.ctx, params, chunk_cb, _msg.ctx.user_data, fmt_read,
          _write_opts);
      if (_msg.ctx.is_notification) {
        return std::nullopt;
      }
      return encode_response_frame(effective_id, resp, _write_opts);
    }
  }
  return std::nullopt;
}

template <class... WirePs, class EmitFn>
void dispatch_message_async(const mp::MsgPackDoc& _doc,
                            const ParsedMsgPackMessage& _msg,
                            const MsgPackRouter<WirePs...>& _router,
                            EmitFn&& _emit_fn, std::function<void()> _on_done,
                            const ReadOpts& _read_opts,
                            const WriteOpts& _write_opts) {
  switch (_msg.kind) {
    case ParsedMsgPackMessage::Kind::Invalid:
      _emit_fn(encode_defect_frame(
          _msg.error_message.empty() ? std::string_view("Invalid message")
                                     : std::string_view(_msg.error_message),
          _write_opts));
      if (_on_done) _on_done();
      return;
    case ParsedMsgPackMessage::Kind::Ping:
      _emit_fn(encode_pong_frame(_write_opts));
      if (_on_done) _on_done();
      return;
    case ParsedMsgPackMessage::Kind::Ack:
      if (_msg.control_request_id) {
        _router.notify_ack(*_msg.control_request_id);
      }
      if (_on_done) _on_done();
      return;
    case ParsedMsgPackMessage::Kind::Interrupt:
      if (_msg.control_request_id) {
        _router.notify_interrupt(*_msg.control_request_id);
      }
      if (_on_done) _on_done();
      return;
    case ParsedMsgPackMessage::Kind::Eof:
      _router.notify_eof();
      if (_on_done) _on_done();
      return;
    case ParsedMsgPackMessage::Kind::Request: {
      struct SingleAsyncState {
        SingleAsyncState(std::decay_t<EmitFn> _e, std::function<void()> _done,
                         RequestId _id, const bool _notif, WriteOpts _wopts)
            : emit_fn(std::move(_e)),
              on_done(std::move(_done)),
              effective_id(std::move(_id)),
              is_notification(_notif),
              write_opts(_wopts) {}

        std::decay_t<EmitFn> emit_fn;
        std::function<void()> on_done;
        RequestId effective_id;
        bool is_notification;
        WriteOpts write_opts;
        std::mutex emit_mtx{};
      };

      auto state = std::make_shared<SingleAsyncState>(
          std::forward<EmitFn>(_emit_fn), std::move(_on_done),
          _msg.ctx.id.value_or(RequestId::null()), _msg.ctx.is_notification,
          _write_opts);

      typename MsgPackRouter<WirePs...>::ChunkEmitFn chunk_cb;
      if (!state->is_notification) {
        chunk_cb = [state](std::vector<rfl::msgpack::Raw>&& _values) {
          if (_values.empty()) return;
          auto encoded = encode_chunk_frame(state->effective_id, _values,
                                            state->write_opts);
          std::lock_guard<std::mutex> lock(state->emit_mtx);
          state->emit_fn(std::move(encoded));
        };
      }

      MsgPackFormat::ReadOptions fmt_read{};
      fmt_read.msgpack = _read_opts;
      std::optional<MsgPackFormat::ByteView> params = std::nullopt;
      if (_msg.has_payload) {
        fmt_read.pre_parsed_doc = &_doc;
        fmt_read.pre_parsed_node = _msg.payload_node;
        params = MsgPackFormat::ByteView{};
      }

      _router.dispatch_async(
          _msg.ctx, params,
          [state](MsgPackResponse _resp) {
            if (!state->is_notification) {
              auto encoded = encode_response_frame(state->effective_id, _resp,
                                                   state->write_opts);
              std::lock_guard<std::mutex> lock(state->emit_mtx);
              state->emit_fn(std::move(encoded));
            }
            if (state->on_done) state->on_done();
          },
          std::move(chunk_cb), _msg.ctx.user_data, fmt_read, _write_opts);
      return;
    }
  }
}

template <class... WirePs, class EmitFn>
void dispatch_batch_async(const mp::MsgPackDoc& _doc,
                          const std::vector<ParsedMsgPackMessage>& _msgs,
                          const MsgPackRouter<WirePs...>& _router,
                          EmitFn&& _emit_fn, std::function<void()> _on_done,
                          const ReadOpts& _read_opts,
                          const WriteOpts& _write_opts) {
  struct BatchAsyncState {
    BatchAsyncState(std::decay_t<EmitFn> _e, std::function<void()> _done,
                    const std::size_t _count, WriteOpts _wopts)
        : emit_fn(std::move(_e)),
          on_done(std::move(_done)),
          write_opts(_wopts),
          reply_entries(_count),
          remaining(_count + 1U) {}

    std::decay_t<EmitFn> emit_fn;
    std::function<void()> on_done;
    WriteOpts write_opts;
    std::mutex mtx{};
    std::mutex emit_mtx{};
    std::vector<std::optional<std::vector<std::byte>>> reply_entries;
    std::atomic<std::size_t> remaining;

    void finish_entry(const std::size_t _idx,
                      std::optional<std::vector<std::byte>> _encoded) {
      if (_encoded.has_value()) {
        std::lock_guard<std::mutex> lock(mtx);
        reply_entries[_idx] = std::move(_encoded);
      }
      decrement_and_maybe_finalize();
    }

    void finish_dispatch() { decrement_and_maybe_finalize(); }

    void decrement_and_maybe_finalize() {
      if (remaining.fetch_sub(1U, std::memory_order_acq_rel) == 1U) {
        std::vector<std::byte> batch;
        std::size_t count = 0U;
        {
          std::lock_guard<std::mutex> lock(mtx);
          for (const auto& entry : reply_entries) {
            if (entry.has_value()) ++count;
          }
          if (count > 0U) {
            mp::encode_array_header(batch, count);
            for (const auto& entry : reply_entries) {
              if (entry.has_value()) {
                mp::push_bytes(batch, entry->data(), entry->size());
              }
            }
          }
        }
        if (count > 0U) {
          std::lock_guard<std::mutex> lock(emit_mtx);
          emit_fn(std::move(batch));
        }
        if (on_done) on_done();
      }
    }
  };

  auto state = std::make_shared<BatchAsyncState>(
      std::forward<EmitFn>(_emit_fn), std::move(_on_done), _msgs.size(),
      _write_opts);

  for (std::size_t i = 0; i < _msgs.size(); ++i) {
    const auto& msg = _msgs[i];
    switch (msg.kind) {
      case ParsedMsgPackMessage::Kind::Invalid:
        state->finish_entry(
            i, encode_defect_frame(
                   msg.error_message.empty()
                       ? std::string_view("Invalid message")
                       : std::string_view(msg.error_message),
                   _write_opts));
        break;
      case ParsedMsgPackMessage::Kind::Ping:
        state->finish_entry(i, encode_pong_frame(_write_opts));
        break;
      case ParsedMsgPackMessage::Kind::Ack:
        if (msg.control_request_id) _router.notify_ack(*msg.control_request_id);
        state->finish_entry(i, std::nullopt);
        break;
      case ParsedMsgPackMessage::Kind::Interrupt:
        if (msg.control_request_id) {
          _router.notify_interrupt(*msg.control_request_id);
        }
        state->finish_entry(i, std::nullopt);
        break;
      case ParsedMsgPackMessage::Kind::Eof:
        _router.notify_eof();
        state->finish_entry(i, std::nullopt);
        break;
      case ParsedMsgPackMessage::Kind::Request: {
        const RequestId effective_id = msg.ctx.id.value_or(RequestId::null());
        const bool is_notif = msg.ctx.is_notification;
        typename MsgPackRouter<WirePs...>::ChunkEmitFn chunk_cb;
        if (!is_notif) {
          chunk_cb = [state,
                      effective_id](std::vector<rfl::msgpack::Raw>&& _values) {
            if (_values.empty()) return;
            auto encoded = encode_chunk_frame(effective_id, _values,
                                              state->write_opts);
            std::lock_guard<std::mutex> lock(state->emit_mtx);
            state->emit_fn(std::move(encoded));
          };
        }
        MsgPackFormat::ReadOptions fmt_read{};
        fmt_read.msgpack = _read_opts;
        std::optional<MsgPackFormat::ByteView> params = std::nullopt;
        if (msg.has_payload) {
          fmt_read.pre_parsed_doc = &_doc;
          fmt_read.pre_parsed_node = msg.payload_node;
          params = MsgPackFormat::ByteView{};
        }
        _router.dispatch_async(
            msg.ctx, params,
            [state, i, effective_id, is_notif](MsgPackResponse _resp) {
              if (is_notif) {
                state->finish_entry(i, std::nullopt);
              } else {
                state->finish_entry(
                    i, encode_response_frame(effective_id, _resp,
                                             state->write_opts));
              }
            },
            std::move(chunk_cb), msg.ctx.user_data, fmt_read, _write_opts);
        break;
      }
    }
  }

  state->finish_dispatch();
}

inline WriteOpts resolve_write_opts(const RecordMode _mode,
                                    const bool _frame_used_records,
                                    const bool _sticky_records) noexcept {
  WriteOpts out{};
  switch (_mode) {
    case RecordMode::Auto:
      out.msgpackr_records = _frame_used_records || _sticky_records;
      break;
    case RecordMode::StandardMaps:
      out.msgpackr_records = false;
      break;
    case RecordMode::Records:
      out.msgpackr_records = true;
      break;
  }
  return out;
}

inline ReadOpts resolve_read_opts(const StreamOptions& _opts) noexcept {
  ReadOpts out{};
  out.max_depth = _opts.max_depth;
  out.allow_msgpackr_records = (_opts.record_mode != RecordMode::StandardMaps);
  out.allow_msgpackr_undefined = true;
  return out;
}

}  // namespace internal

/// Dispatches one complete binary Effect MessagePack frame synchronously,
/// invoking `_emit_fn(std::vector<std::byte>)` for every outgoing response or
/// stream chunk frame.
template <class... WirePs, class EmitFn>
  requires std::invocable<EmitFn&, std::vector<std::byte>>
void handle_frame(const std::span<const std::byte> _frame,
                  const MsgPackRouter<WirePs...>& _router, EmitFn&& _emit_fn,
                  void* const _user_data = nullptr,
                  const RecordMode _record_mode = RecordMode::Auto,
                  const int _max_depth = 128) {
  internal::ReadOpts read_opts{};
  read_opts.max_depth = _max_depth;
  read_opts.allow_msgpackr_records = (_record_mode != RecordMode::StandardMaps);

  internal::mp::MsgPackDoc doc;
  if (auto err = internal::mp::parse_doc(_frame, read_opts, doc, true)) {
    const auto wopts = internal::resolve_write_opts(_record_mode, false, false);
    _emit_fn(internal::encode_defect_frame(
        "Unparseable frame: " + err->what(), wopts));
    return;
  }

  const auto wopts =
      internal::resolve_write_opts(_record_mode, doc.used_records, false);
  const auto& root = doc.node(doc.root);
  if (root.kind == internal::mp::NodeKind::Array) {
    const std::uint32_t first = root.data.span_val.offset;
    const std::uint32_t count = root.data.span_val.count;
    if (count == 0U) return;
    std::vector<std::vector<std::byte>> replies;
    replies.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
      const auto msg = internal::parse_envelope_node(
          doc, doc.array_items[first + i], _user_data);
      if (auto reply = internal::dispatch_message_sync(
              doc, msg, _router, _emit_fn, read_opts, wopts)) {
        replies.push_back(std::move(*reply));
      }
    }
    if (!replies.empty()) {
      std::vector<std::byte> batch;
      internal::mp::encode_array_header(batch, replies.size());
      for (const auto& r : replies) {
        internal::mp::push_bytes(batch, r.data(), r.size());
      }
      _emit_fn(std::move(batch));
    }
    return;
  }

  const auto msg =
      internal::parse_envelope_node(doc, doc.root, _user_data);
  if (auto reply = internal::dispatch_message_sync(doc, msg, _router, _emit_fn,
                                                   read_opts, wopts)) {
    _emit_fn(std::move(*reply));
  }
}

template <class... WirePs, class EmitFn>
  requires std::invocable<EmitFn&, std::vector<std::byte>>
void handle_frame(const std::string_view _frame,
                  const MsgPackRouter<WirePs...>& _router, EmitFn&& _emit_fn,
                  void* const _user_data = nullptr,
                  const RecordMode _record_mode = RecordMode::Auto,
                  const int _max_depth = 128) {
  handle_frame(std::span<const std::byte>(
                   reinterpret_cast<const std::byte*>(_frame.data()),
                   _frame.size()),
               _router, std::forward<EmitFn>(_emit_fn), _user_data,
               _record_mode, _max_depth);
}

/// Convenience wrapper returning all emitted binary frames concatenated into a
/// single buffer (or `std::nullopt` if no reply frames were emitted).
template <class... WirePs>
std::optional<std::vector<std::byte>> handle_frame(
    const std::span<const std::byte> _frame,
    const MsgPackRouter<WirePs...>& _router, void* const _user_data = nullptr,
    const RecordMode _record_mode = RecordMode::Auto,
    const int _max_depth = 128) {
  std::optional<std::vector<std::byte>> out;
  handle_frame(
      _frame, _router,
      [&](std::vector<std::byte> _encoded) {
        if (!out) {
          out = std::move(_encoded);
        } else {
          out->insert(out->end(), _encoded.begin(), _encoded.end());
        }
      },
      _user_data, _record_mode, _max_depth);
  return out;
}

template <class... WirePs>
std::optional<std::vector<std::byte>> handle_frame(
    const std::string_view _frame, const MsgPackRouter<WirePs...>& _router,
    void* const _user_data = nullptr,
    const RecordMode _record_mode = RecordMode::Auto,
    const int _max_depth = 128) {
  return handle_frame(
      std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(_frame.data()), _frame.size()),
      _router, _user_data, _record_mode, _max_depth);
}

/// Dispatches one complete binary Effect MessagePack frame asynchronously.
template <class... WirePs, class EmitFn>
  requires std::invocable<EmitFn&, std::vector<std::byte>>
void handle_frame_async(const std::span<const std::byte> _frame,
                        const MsgPackRouter<WirePs...>& _router,
                        EmitFn&& _emit_fn, std::function<void()> _on_done = {},
                        void* const _user_data = nullptr,
                        const RecordMode _record_mode = RecordMode::Auto,
                        const int _max_depth = 128) {
  internal::ReadOpts read_opts{};
  read_opts.max_depth = _max_depth;
  read_opts.allow_msgpackr_records = (_record_mode != RecordMode::StandardMaps);

  internal::mp::MsgPackDoc doc;
  if (auto err = internal::mp::parse_doc(_frame, read_opts, doc, true)) {
    const auto wopts = internal::resolve_write_opts(_record_mode, false, false);
    _emit_fn(internal::encode_defect_frame(
        "Unparseable frame: " + err->what(), wopts));
    if (_on_done) _on_done();
    return;
  }

  const auto wopts =
      internal::resolve_write_opts(_record_mode, doc.used_records, false);
  const auto& root = doc.node(doc.root);
  if (root.kind == internal::mp::NodeKind::Array) {
    const std::uint32_t first = root.data.span_val.offset;
    const std::uint32_t count = root.data.span_val.count;
    if (count == 0U) {
      if (_on_done) _on_done();
      return;
    }
    std::vector<internal::ParsedMsgPackMessage> msgs;
    msgs.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
      msgs.push_back(internal::parse_envelope_node(
          doc, doc.array_items[first + i], _user_data));
    }
    internal::dispatch_batch_async(doc, msgs, _router,
                                   std::forward<EmitFn>(_emit_fn),
                                   std::move(_on_done), read_opts, wopts);
    return;
  }

  const auto msg = internal::parse_envelope_node(doc, doc.root, _user_data);
  internal::dispatch_message_async(doc, msg, _router,
                                   std::forward<EmitFn>(_emit_fn),
                                   std::move(_on_done), read_opts, wopts);
}

template <class... WirePs, class EmitFn>
  requires std::invocable<EmitFn&, std::vector<std::byte>>
void handle_frame_async(const std::string_view _frame,
                        const MsgPackRouter<WirePs...>& _router,
                        EmitFn&& _emit_fn, std::function<void()> _on_done = {},
                        void* const _user_data = nullptr,
                        const RecordMode _record_mode = RecordMode::Auto,
                        const int _max_depth = 128) {
  handle_frame_async(
      std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(_frame.data()), _frame.size()),
      _router, std::forward<EmitFn>(_emit_fn), std::move(_on_done), _user_data,
      _record_mode, _max_depth);
}

/// Incremental streaming decoder & dispatcher for Effect MessagePack frames.
///
/// Handles arbitrarily split (including 1-byte) chunks and coalesced
/// multi-frame buffers without copying complete frames, enforces
/// `max_buffer_size` and `max_depth`, and in `RecordMode::Auto` automatically
/// matches standard maps vs `msgpackr` record mode per peer.
class StreamDecoder {
 public:
  explicit StreamDecoder(const StreamOptions _opts = {}) : opts_(_opts) {}

  const StreamOptions& options() const noexcept { return opts_; }

  std::size_t buffered_size() const noexcept {
    return buffer_.size() - read_offset_;
  }

  bool detected_records() const noexcept { return saw_records_; }

  void clear() noexcept {
    buffer_.clear();
    read_offset_ = 0U;
  }

  void reset() noexcept {
    clear();
    saw_records_ = false;
  }

  /// Appends `_chunk` and invokes `_on_frame(std::span<const std::byte>, bool
  /// used_records)` for every complete MessagePack value frame found.
  ///
  /// Consumes complete frames incrementally from `_chunk` so coalesced multi-
  /// frame chunks larger than `max_buffer_size` succeed whenever each frame
  /// and any retained trailing bytes fit within `max_buffer_size`. Returns the
  /// number of extracted frames or an error on oversized/malformed input
  /// (resetting the unread buffer on error).
  template <class OnFrameFn>
    requires std::invocable<OnFrameFn&, std::span<const std::byte>, bool>
  Result<std::size_t> feed(const std::span<const std::byte> _chunk,
                           OnFrameFn&& _on_frame) {
    if (_chunk.empty() && buffered_size() == 0U) {
      return std::size_t{0U};
    }

    const auto read_opts = internal::resolve_read_opts(opts_);
    std::size_t frames = 0U;
    std::size_t chunk_pos = 0U;

    auto drain_buffered = [&]() -> std::optional<Error> {
      while (buffered_size() > 0U) {
        const std::span<const std::byte> avail(buffer_.data() + read_offset_,
                                               buffer_.size() - read_offset_);
        const auto scan = rfl::msgpack::native::scan_frame(avail, read_opts);
        if (scan.status ==
            rfl::msgpack::native::FrameScanResult::Status::Incomplete) {
          break;
        }
        if (scan.status ==
            rfl::msgpack::native::FrameScanResult::Status::Malformed) {
          clear();
          return Error(scan.error_message.empty()
                           ? std::string("Malformed MessagePack frame")
                           : scan.error_message);
        }
        if (scan.frame_length > opts_.max_buffer_size) {
          clear();
          return Error("MessagePack frame exceeded max_buffer_size");
        }
        const std::span<const std::byte> frame_slice =
            avail.first(scan.frame_length);
        read_offset_ += scan.frame_length;
        if (scan.used_records) {
          saw_records_ = true;
        }
        _on_frame(frame_slice, scan.used_records);
        ++frames;
      }
      compact_buffer();
      return std::nullopt;
    };

    while (chunk_pos < _chunk.size()) {
      // Fast zero-copy path when no pending partial frame is buffered.
      if (buffered_size() == 0U) {
        const std::span<const std::byte> rem = _chunk.subspan(chunk_pos);
        const auto scan = rfl::msgpack::native::scan_frame(rem, read_opts);
        if (scan.status ==
            rfl::msgpack::native::FrameScanResult::Status::Complete) {
          if (scan.frame_length > opts_.max_buffer_size) {
            clear();
            return error("MessagePack frame exceeded max_buffer_size");
          }
          const std::span<const std::byte> frame_slice =
              rem.first(scan.frame_length);
          chunk_pos += scan.frame_length;
          if (scan.used_records) {
            saw_records_ = true;
          }
          _on_frame(frame_slice, scan.used_records);
          ++frames;
          continue;
        }
        if (scan.status ==
            rfl::msgpack::native::FrameScanResult::Status::Malformed) {
          clear();
          return error(scan.error_message.empty()
                           ? std::string("Malformed MessagePack frame")
                           : scan.error_message);
        }
        // Incomplete trailing frame: retain if within max_buffer_size.
        if (rem.size() > opts_.max_buffer_size) {
          clear();
          return error("MessagePack stream buffer exceeded max_buffer_size");
        }
        buffer_.assign(rem.begin(), rem.end());
        read_offset_ = 0U;
        chunk_pos = _chunk.size();
        break;
      }

      // Pending partial frame exists: top up to max_buffer_size, drain, repeat.
      const std::size_t unread = buffered_size();
      if (unread >= opts_.max_buffer_size) {
        clear();
        return error("MessagePack stream buffer exceeded max_buffer_size");
      }
      const std::size_t room = opts_.max_buffer_size - unread;
      const std::size_t take = std::min(room, _chunk.size() - chunk_pos);
      buffer_.insert(buffer_.end(),
                     _chunk.begin() + static_cast<std::ptrdiff_t>(chunk_pos),
                     _chunk.begin() +
                         static_cast<std::ptrdiff_t>(chunk_pos + take));
      chunk_pos += take;

      if (auto err = drain_buffered()) {
        return error(std::move(*err));
      }
      if (chunk_pos < _chunk.size() && buffered_size() >= opts_.max_buffer_size) {
        clear();
        return error("MessagePack stream buffer exceeded max_buffer_size");
      }
    }

    return frames;
  }

  template <class OnFrameFn>
    requires std::invocable<OnFrameFn&, std::span<const std::byte>, bool>
  Result<std::size_t> feed(const std::string_view _chunk,
                           OnFrameFn&& _on_frame) {
    return feed(std::span<const std::byte>(
                    reinterpret_cast<const std::byte*>(_chunk.data()),
                    _chunk.size()),
                std::forward<OnFrameFn>(_on_frame));
  }

  /// Appends `_chunk` and synchronously dispatches every complete Effect
  /// MessagePack frame against `_router`, calling `_emit_fn` for every emitted
  /// binary response / chunk frame.
  template <class... WirePs, class EmitFn>
    requires std::invocable<EmitFn&, std::vector<std::byte>>
  Result<std::size_t> feed_and_dispatch(
      const std::span<const std::byte> _chunk,
      const MsgPackRouter<WirePs...>& _router, EmitFn&& _emit_fn,
      void* const _user_data = nullptr) {
    return feed(
        _chunk,
        [&](const std::span<const std::byte> _frame,
            const bool _used_records) {
          const RecordMode effective_mode =
              (opts_.record_mode == RecordMode::Auto &&
               (_used_records || saw_records_))
                  ? RecordMode::Records
                  : (opts_.record_mode == RecordMode::Auto
                         ? RecordMode::StandardMaps
                         : opts_.record_mode);
          handle_frame(_frame, _router, _emit_fn, _user_data, effective_mode,
                       opts_.max_depth);
        });
  }

  template <class... WirePs, class EmitFn>
    requires std::invocable<EmitFn&, std::vector<std::byte>>
  Result<std::size_t> feed_and_dispatch(
      const std::string_view _chunk, const MsgPackRouter<WirePs...>& _router,
      EmitFn&& _emit_fn, void* const _user_data = nullptr) {
    return feed_and_dispatch(
        std::span<const std::byte>(
            reinterpret_cast<const std::byte*>(_chunk.data()), _chunk.size()),
        _router, std::forward<EmitFn>(_emit_fn), _user_data);
  }

  /// Appends `_chunk` and asynchronously dispatches every complete Effect
  /// MessagePack frame against `_router`.
  template <class... WirePs, class EmitFn>
    requires std::invocable<EmitFn&, std::vector<std::byte>>
  Result<std::size_t> feed_and_dispatch_async(
      const std::span<const std::byte> _chunk,
      const MsgPackRouter<WirePs...>& _router, EmitFn&& _emit_fn,
      std::function<void()> _on_frame_done = {},
      void* const _user_data = nullptr) {
    return feed(
        _chunk,
        [&](const std::span<const std::byte> _frame,
            const bool _used_records) {
          const RecordMode effective_mode =
              (opts_.record_mode == RecordMode::Auto &&
               (_used_records || saw_records_))
                  ? RecordMode::Records
                  : (opts_.record_mode == RecordMode::Auto
                         ? RecordMode::StandardMaps
                         : opts_.record_mode);
          handle_frame_async(_frame, _router, _emit_fn, _on_frame_done,
                             _user_data, effective_mode, opts_.max_depth);
        });
  }

  template <class... WirePs, class EmitFn>
    requires std::invocable<EmitFn&, std::vector<std::byte>>
  Result<std::size_t> feed_and_dispatch_async(
      const std::string_view _chunk, const MsgPackRouter<WirePs...>& _router,
      EmitFn&& _emit_fn, std::function<void()> _on_frame_done = {},
      void* const _user_data = nullptr) {
    return feed_and_dispatch_async(
        std::span<const std::byte>(
            reinterpret_cast<const std::byte*>(_chunk.data()), _chunk.size()),
        _router, std::forward<EmitFn>(_emit_fn), std::move(_on_frame_done),
        _user_data);
  }

 private:
  void compact_buffer() noexcept {
    if (read_offset_ == 0U) return;
    if (read_offset_ >= buffer_.size()) {
      buffer_.clear();
      read_offset_ = 0U;
    } else if (read_offset_ >= 4096U && read_offset_ * 2U >= buffer_.size()) {
      buffer_.erase(buffer_.begin(),
                    buffer_.begin() + static_cast<std::ptrdiff_t>(read_offset_));
      read_offset_ = 0U;
    }
  }

  StreamOptions opts_{};
  std::vector<std::byte> buffer_{};
  std::size_t read_offset_ = 0U;
  bool saw_records_ = false;
};

/// Encodes an Effect MessagePack `Request` frame (`{ _tag: "Request", id, tag,
/// payload, headers }`).
template <class... WirePs, class Payload>
std::vector<std::byte> encode_request(
    const RequestId& _id, const std::string_view _tag, const Payload& _payload,
    const rfl::msgpack::native::WriteOptions& _opts = {}) {
  const auto payload_raw = [&]() {
    if constexpr (std::same_as<std::remove_cvref_t<Payload>, Nothing>) {
      (void)_payload;
      return MsgPackFormat::null_raw();
    } else {
      return MsgPackFormat::write<WirePs...>(_payload, _opts);
    }
  }();
  std::vector<std::byte> out;
  out.reserve(64U + payload_raw.size());
  internal::encode_object(
      out, _opts,
      std::pair{std::string_view("_tag"),
                [&]() { internal::mp::encode_str(out, "Request"); }},
      std::pair{std::string_view("id"),
                [&]() { internal::encode_request_id(out, _id, _opts); }},
      std::pair{std::string_view("tag"),
                [&]() { internal::mp::encode_str(out, _tag); }},
      std::pair{std::string_view("payload"),
                [&]() { internal::encode_raw_value(out, payload_raw, _opts); }},
      std::pair{std::string_view("headers"),
                [&]() { internal::mp::encode_array_header(out, 0U); }});
  return out;
}

inline std::vector<std::byte> encode_ping(
    const rfl::msgpack::native::WriteOptions& _opts = {}) {
  std::vector<std::byte> out;
  out.reserve(24U);
  internal::encode_object(
      out, _opts,
      std::pair{std::string_view("_tag"),
                [&]() { internal::mp::encode_str(out, "Ping"); }});
  return out;
}

inline std::vector<std::byte> encode_ack(
    const RequestId& _id,
    const rfl::msgpack::native::WriteOptions& _opts = {}) {
  std::vector<std::byte> out;
  out.reserve(32U);
  internal::encode_object(
      out, _opts,
      std::pair{std::string_view("_tag"),
                [&]() { internal::mp::encode_str(out, "Ack"); }},
      std::pair{std::string_view("requestId"),
                [&]() { internal::encode_request_id(out, _id, _opts); }});
  return out;
}

inline std::vector<std::byte> encode_interrupt(
    const RequestId& _id,
    const rfl::msgpack::native::WriteOptions& _opts = {}) {
  std::vector<std::byte> out;
  out.reserve(32U);
  internal::encode_object(
      out, _opts,
      std::pair{std::string_view("_tag"),
                [&]() { internal::mp::encode_str(out, "Interrupt"); }},
      std::pair{std::string_view("requestId"),
                [&]() { internal::encode_request_id(out, _id, _opts); }});
  return out;
}

inline std::vector<std::byte> encode_eof(
    const rfl::msgpack::native::WriteOptions& _opts = {}) {
  std::vector<std::byte> out;
  out.reserve(24U);
  internal::encode_object(
      out, _opts,
      std::pair{std::string_view("_tag"),
                [&]() { internal::mp::encode_str(out, "Eof"); }});
  return out;
}

}  // namespace rfl::rpc::effect::msgpack

#endif
