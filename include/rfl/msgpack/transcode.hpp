#ifndef RFL_MSGPACK_TRANSCODE_HPP_
#define RFL_MSGPACK_TRANSCODE_HPP_

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../json/Raw.hpp"
#include "../json/internal/DirectJsonBuf.hpp"
#include "../json/internal/JsonDom.hpp"
#include "Raw.hpp"
#include "internal/DirectMsgPackBuf.hpp"
#include "internal/NativeMsgPack.hpp"

namespace rfl::msgpack::native {

namespace internal {

inline std::optional<Error> encode_json_dom_to_msgpack(
    const rfl::json::internal::JsonDomNode* _node, DirectWriter& _out) {
  using Kind = rfl::json::internal::JsonDomNode::Kind;
  if (!_node) {
    _out.write_nil();
    return std::nullopt;
  }
  switch (_node->kind()) {
    case Kind::Null:
      _out.write_nil();
      return std::nullopt;
    case Kind::Bool:
      _out.write_bool(_node->as_bool());
      return std::nullopt;
    case Kind::Int:
      _out.write_int(_node->as_sint());
      return std::nullopt;
    case Kind::Uint:
      _out.write_uint(_node->as_uint());
      return std::nullopt;
    case Kind::Double: {
      const double d = _node->as_num();
      if (!std::isfinite(d)) {
        return Error(
            "Non-finite floating-point value cannot be transcoded to "
            "MessagePack");
      }
      _out.write_float64(d);
      return std::nullopt;
    }
    case Kind::String:
      _out.write_str(_node->as_str());
      return std::nullopt;
    case Kind::Array: {
      _out.write_array_header(_node->arr_size());
      for (const auto* it = _node->arr_head(); it != nullptr; it = it->next) {
        if (auto err = encode_json_dom_to_msgpack(it->val, _out)) {
          return err;
        }
      }
      return std::nullopt;
    }
    case Kind::Object: {
      if (_out.msgpackr_records()) {
        _out.write_record_prefix(_node->obj_size());
        for (const auto* it = _node->obj_head(); it != nullptr; it = it->next) {
          _out.write_str(it->key_sv());
        }
        for (const auto* it = _node->obj_head(); it != nullptr; it = it->next) {
          if (auto err = encode_json_dom_to_msgpack(it->val, _out)) {
            return err;
          }
        }
      } else {
        _out.write_map_header(_node->obj_size());
        for (const auto* it = _node->obj_head(); it != nullptr; it = it->next) {
          _out.write_str(it->key_sv());
          if (auto err = encode_json_dom_to_msgpack(it->val, _out)) {
            return err;
          }
        }
      }
      return std::nullopt;
    }
    case Kind::Raw:
      return Error("Unexpected raw JSON DOM node during MessagePack transcode");
  }
  return Error("Unknown JSON DOM node kind");
}

inline std::optional<Error> encode_msgpack_node_to_json(
    const MsgPackDoc& _doc, const std::uint32_t _idx,
    rfl::json::internal::DirectJsonBuf& _buf) {
  const auto& n = _doc.node(_idx);
  switch (n.kind) {
    case NodeKind::Nil:
    case NodeKind::Undefined:
      _buf.write_null();
      return std::nullopt;
    case NodeKind::Bool:
      _buf.write_bool(n.data.b_val);
      return std::nullopt;
    case NodeKind::Int:
      _buf.write_i64(n.data.i_val);
      return std::nullopt;
    case NodeKind::Uint:
      _buf.write_u64(n.data.u_val);
      return std::nullopt;
    case NodeKind::Float32:
    case NodeKind::Float64: {
      if (!std::isfinite(n.data.d_val)) {
        return Error(
            "Non-finite floating-point value cannot be encoded as RFC 8259 "
            "JSON");
      }
      _buf.write_double(n.data.d_val);
      return std::nullopt;
    }
    case NodeKind::Str: {
      const auto sv = _doc.str_view(n);
      _buf.write_string(sv.data(), sv.size());
      return std::nullopt;
    }
    case NodeKind::Bin:
      return Error(
          "MessagePack binary payload cannot be encoded as RFC 8259 JSON");
    case NodeKind::Ext:
      return Error(
          "MessagePack extension value cannot be encoded as RFC 8259 JSON");
    case NodeKind::Array: {
      _buf.put('[');
      const std::uint32_t first = n.data.span_val.offset;
      const std::uint32_t count = n.data.span_val.count;
      for (std::uint32_t i = 0; i < count; ++i) {
        if (i > 0U) _buf.put(',');
        if (auto err = encode_msgpack_node_to_json(
                _doc, _doc.array_items[first + i], _buf)) {
          return err;
        }
      }
      _buf.put(']');
      return std::nullopt;
    }
    case NodeKind::Map: {
      _buf.put('{');
      const std::uint32_t first = n.data.span_val.offset;
      const std::uint32_t count = n.data.span_val.count;
      bool emitted = false;
      for (std::uint32_t i = 0; i < count; ++i) {
        const auto& e = _doc.map_entries[first + i];
        const auto& kn = _doc.node(e.key);
        if (kn.kind != NodeKind::Str) {
          return Error(
              "MessagePack map with non-string key cannot be encoded as RFC "
              "8259 JSON");
        }
        if (_doc.node(e.val).kind == NodeKind::Undefined) continue;
        _buf.write_key(_doc.str_view(kn), emitted);
        emitted = true;
        if (auto err = encode_msgpack_node_to_json(_doc, e.val, _buf)) {
          return err;
        }
      }
      _buf.put('}');
      return std::nullopt;
    }
  }
  return Error("Unknown MessagePack node kind");
}

}  // namespace internal

/// Losslessly transcodes an opaque `rfl::json::Raw` value into
/// `rfl::msgpack::Raw`, preserving full 64-bit signed (`int64_t`) and unsigned
/// (`uint64_t`) integers without `rfl::Generic` widening.
///
/// Opt-in cross-encoding helper: not included by `<rfl/msgpack/native.hpp>`,
/// `<rfl/msgpack/Raw.hpp>`, or `<rfl/json.hpp>` so same-encoding JSON and
/// MessagePack paths remain completely decoupled.
inline Result<rfl::msgpack::Raw> from_json_raw(
    const rfl::json::Raw& _json, const WriteOptions& _opts = {},
    const int _max_depth = 128) {
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  const std::size_t depth_limit =
      static_cast<std::size_t>(std::clamp(_max_depth, 1, 1024));
  if (!rfl::json::internal::parse_json_dom(_json.str(), 0, doc, err_msg,
                                           depth_limit)) {
    return error(err_msg.empty() ? std::string("Invalid JSON input")
                                 : std::move(err_msg));
  }
  internal::DirectMsgPackBuf buf(_opts.msgpackr_records);
  DirectWriter dw(buf);
  if (auto err = internal::encode_json_dom_to_msgpack(doc.root, dw)) {
    return error(std::move(*err));
  }
  return rfl::msgpack::Raw::from_trusted_bytes(buf.span(),
                                               _opts.msgpackr_records);
}

/// Streams a valid `rfl::json::Raw` directly into a `DirectWriter` without an
/// intermediate `rfl::msgpack::Raw` buffer allocation and without linking
/// `reflectcpp_native_msgpack_legacy`.
inline std::optional<Error> write_json_raw_to(const rfl::json::Raw& _json,
                                              DirectWriter& _out,
                                              const int _max_depth = 128) {
  rfl::json::internal::JsonDomDoc doc;
  std::string err_msg;
  const std::size_t depth_limit =
      static_cast<std::size_t>(std::clamp(_max_depth, 1, 1024));
  if (!rfl::json::internal::parse_json_dom(_json.str(), 0, doc, err_msg,
                                           depth_limit)) {
    return Error(err_msg.empty() ? std::string("Invalid JSON input")
                                 : std::move(err_msg));
  }
  return internal::encode_json_dom_to_msgpack(doc.root, _out);
}

/// Losslessly transcodes an opaque `rfl::msgpack::Raw` value into compact RFC
/// 8259 `rfl::json::Raw`, preserving full 64-bit signed (`int64_t`) and
/// unsigned (`uint64_t`) integers without `double` widening.
///
/// Defaults to `ReadOptions::json_compatible()`, enforcing valid UTF-8, finite
/// floats, string map keys, bounded nesting depth, and rejecting `bin`/`ext`
/// and `msgpackr` record/undefined extensions in a single pass.
///
/// Strict RFC 8259 UTF-8 validation (`validate_utf8 = true`) is always enforced
/// regardless of `_opts`, and non-finite floats, `bin`, `ext`, and non-string
/// map keys are always rejected so the returned `rfl::json::Raw` is guaranteed
/// valid RFC 8259 JSON. When `_opts.allow_msgpackr_undefined` is explicitly
/// enabled, `msgpackr` `undefined` (`0xd4 0x00 0x00`) behaves like JavaScript
/// `JSON.stringify`: map entries with `undefined` values are omitted, and root
/// or array `undefined` values become JSON `null`.
inline Result<rfl::json::Raw> to_json_raw(
    const rfl::msgpack::Raw& _msgpack,
    const ReadOptions& _opts = ReadOptions::json_compatible()) {
  ReadOptions effective_opts = _opts;
  effective_opts.validate_utf8 = true;
  effective_opts.require_string_map_keys = true;
  internal::MsgPackDoc doc;
  if (auto err =
          internal::parse_doc(_msgpack.bytes(), effective_opts, doc, true)) {
    return error(std::move(*err));
  }
  rfl::json::internal::DirectJsonBuf buf;
  if (auto err = internal::encode_msgpack_node_to_json(doc, doc.root, buf)) {
    return error(std::move(*err));
  }
  return rfl::json::Raw::from_trusted_string(buf.to_string());
}

}  // namespace rfl::msgpack::native

#endif
