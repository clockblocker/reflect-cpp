#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rfl/Generic.hpp"
#include "rfl/internal/cold.hpp"
#include "rfl/internal/noinline.hpp"
#include "NativeMsgPackCommon.hpp"

namespace rfl::msgpack::native {

namespace internal {

// ---------------------------------------------------------------------------
// Vector-Backed Encoders (transcode, effect_msgpack, Raw, legacy Writer)
// ---------------------------------------------------------------------------

void push_bytes(std::vector<std::byte>& _out, const void* _ptr,
                const std::size_t _len) {
  if (_len == 0U) return;
  const std::size_t old_sz = _out.size();
  _out.resize(old_sz + _len);
  std::memcpy(_out.data() + old_sz, _ptr, _len);
}

void encode_nil(std::vector<std::byte>& _out) {
  _out.push_back(std::byte{0xc0});
}

void encode_bool(std::vector<std::byte>& _out, const bool _v) {
  _out.push_back(_v ? std::byte{0xc3} : std::byte{0xc2});
}

void encode_uint(std::vector<std::byte>& _out, const std::uint64_t _v,
                 const bool _avoid_record_fixints) {
  std::byte tmp[9];
  std::byte* p = tmp;
  if (_v <= 0x3fULL) {
    *p++ = static_cast<std::byte>(_v);
  } else if (_v <= 0x7fULL) {
    if (!_avoid_record_fixints) {
      *p++ = static_cast<std::byte>(_v);
    } else {
      p[0] = std::byte{0xcc};
      p[1] = static_cast<std::byte>(_v);
      p += 2;
    }
  } else if (_v <= 0xffULL) {
    p[0] = std::byte{0xcc};
    p[1] = static_cast<std::byte>(_v);
    p += 2;
  } else if (_v <= 0xffffULL) {
    p[0] = std::byte{0xcd};
    store_be16(p + 1, static_cast<std::uint16_t>(_v));
    p += 3;
  } else if (_v <= 0xffffffffULL) {
    p[0] = std::byte{0xce};
    store_be32(p + 1, static_cast<std::uint32_t>(_v));
    p += 5;
  } else {
    p[0] = std::byte{0xcf};
    store_be64(p + 1, _v);
    p += 9;
  }
  push_bytes(_out, tmp, static_cast<std::size_t>(p - tmp));
}

void encode_int(std::vector<std::byte>& _out, const std::int64_t _v,
                const bool _avoid_record_fixints) {
  if (_v >= 0) {
    encode_uint(_out, static_cast<std::uint64_t>(_v), _avoid_record_fixints);
    return;
  }
  std::byte tmp[9];
  std::byte* p = tmp;
  if (_v >= -32) {
    *p++ = static_cast<std::byte>(static_cast<std::uint8_t>(_v));
  } else if (_v >= -128) {
    p[0] = std::byte{0xd0};
    p[1] = static_cast<std::byte>(static_cast<std::uint8_t>(_v));
    p += 2;
  } else if (_v >= -32768) {
    p[0] = std::byte{0xd1};
    store_be16(p + 1,
               static_cast<std::uint16_t>(static_cast<std::int16_t>(_v)));
    p += 3;
  } else if (_v >= std::numeric_limits<std::int32_t>::min()) {
    p[0] = std::byte{0xd2};
    store_be32(p + 1,
               static_cast<std::uint32_t>(static_cast<std::int32_t>(_v)));
    p += 5;
  } else {
    p[0] = std::byte{0xd3};
    store_be64(p + 1, static_cast<std::uint64_t>(_v));
    p += 9;
  }
  push_bytes(_out, tmp, static_cast<std::size_t>(p - tmp));
}

void encode_float32(std::vector<std::byte>& _out, const float _v) {
  std::byte tmp[5];
  tmp[0] = std::byte{0xca};
  store_be32(tmp + 1, std::bit_cast<std::uint32_t>(_v));
  push_bytes(_out, tmp, 5U);
}

void encode_float64(std::vector<std::byte>& _out, const double _v) {
  std::byte tmp[9];
  tmp[0] = std::byte{0xcb};
  store_be64(tmp + 1, std::bit_cast<std::uint64_t>(_v));
  push_bytes(_out, tmp, 9U);
}

void encode_str(std::vector<std::byte>& _out, const std::string_view _s) {
  std::byte hdr[5];
  std::size_t hlen = 1U;
  const std::size_t n = _s.size();
  if (n <= 31U) {
    hdr[0] = static_cast<std::byte>(0xa0U | n);
  } else if (n <= 0xffU) {
    hdr[0] = std::byte{0xd9};
    hdr[1] = static_cast<std::byte>(n);
    hlen = 2U;
  } else if (n <= 0xffffU) {
    hdr[0] = std::byte{0xda};
    store_be16(hdr + 1, static_cast<std::uint16_t>(n));
    hlen = 3U;
  } else {
    hdr[0] = std::byte{0xdb};
    store_be32(hdr + 1, static_cast<std::uint32_t>(n));
    hlen = 5U;
  }
  const std::size_t old_sz = _out.size();
  _out.resize(old_sz + hlen + n);
  std::memcpy(_out.data() + old_sz, hdr, hlen);
  if (n > 0U) {
    std::memcpy(_out.data() + old_sz + hlen, _s.data(), n);
  }
}

void encode_bin(std::vector<std::byte>& _out, const void* _ptr,
                const std::size_t _n) {
  std::byte hdr[5];
  std::size_t hlen = 2U;
  if (_n <= 0xffU) {
    hdr[0] = std::byte{0xc4};
    hdr[1] = static_cast<std::byte>(_n);
  } else if (_n <= 0xffffU) {
    hdr[0] = std::byte{0xc5};
    store_be16(hdr + 1, static_cast<std::uint16_t>(_n));
    hlen = 3U;
  } else {
    hdr[0] = std::byte{0xc6};
    store_be32(hdr + 1, static_cast<std::uint32_t>(_n));
    hlen = 5U;
  }
  const std::size_t old_sz = _out.size();
  _out.resize(old_sz + hlen + _n);
  std::memcpy(_out.data() + old_sz, hdr, hlen);
  if (_n > 0U) {
    std::memcpy(_out.data() + old_sz + hlen, _ptr, _n);
  }
}

void encode_array_header(std::vector<std::byte>& _out, const std::size_t _n) {
  std::byte hdr[5];
  std::size_t hlen = 1U;
  if (_n <= 15U) {
    hdr[0] = static_cast<std::byte>(0x90U | _n);
  } else if (_n <= 0xffffU) {
    hdr[0] = std::byte{0xdc};
    store_be16(hdr + 1, static_cast<std::uint16_t>(_n));
    hlen = 3U;
  } else {
    hdr[0] = std::byte{0xdd};
    store_be32(hdr + 1, static_cast<std::uint32_t>(_n));
    hlen = 5U;
  }
  push_bytes(_out, hdr, hlen);
}

void encode_map_header(std::vector<std::byte>& _out, const std::size_t _n) {
  std::byte hdr[5];
  std::size_t hlen = 1U;
  if (_n <= 15U) {
    hdr[0] = static_cast<std::byte>(0x80U | _n);
  } else if (_n <= 0xffffU) {
    hdr[0] = std::byte{0xde};
    store_be16(hdr + 1, static_cast<std::uint16_t>(_n));
    hlen = 3U;
  } else {
    hdr[0] = std::byte{0xdf};
    store_be32(hdr + 1, static_cast<std::uint32_t>(_n));
    hlen = 5U;
  }
  push_bytes(_out, hdr, hlen);
}

void encode_ext(std::vector<std::byte>& _out, const std::int8_t _type,
                const std::span<const std::byte> _data) {
  const std::size_t n = _data.size();
  const auto t = static_cast<std::byte>(static_cast<std::uint8_t>(_type));
  std::byte hdr[6];
  std::size_t hlen = 2U;
  if (n == 1U) {
    hdr[0] = std::byte{0xd4};
    hdr[1] = t;
  } else if (n == 2U) {
    hdr[0] = std::byte{0xd5};
    hdr[1] = t;
  } else if (n == 4U) {
    hdr[0] = std::byte{0xd6};
    hdr[1] = t;
  } else if (n == 8U) {
    hdr[0] = std::byte{0xd7};
    hdr[1] = t;
  } else if (n == 16U) {
    hdr[0] = std::byte{0xd8};
    hdr[1] = t;
  } else if (n <= 0xffU) {
    hdr[0] = std::byte{0xc7};
    hdr[1] = static_cast<std::byte>(n);
    hdr[2] = t;
    hlen = 3U;
  } else if (n <= 0xffffU) {
    hdr[0] = std::byte{0xc8};
    store_be16(hdr + 1, static_cast<std::uint16_t>(n));
    hdr[3] = t;
    hlen = 4U;
  } else {
    hdr[0] = std::byte{0xc9};
    store_be32(hdr + 1, static_cast<std::uint32_t>(n));
    hdr[5] = t;
    hlen = 6U;
  }
  const std::size_t old_sz = _out.size();
  _out.resize(old_sz + hlen + n);
  std::memcpy(_out.data() + old_sz, hdr, hlen);
  if (n > 0U) {
    std::memcpy(_out.data() + old_sz + hlen, _data.data(), n);
  }
}

void encode_record_prefix(std::vector<std::byte>& _out,
                          const std::size_t _field_count) {
  std::byte pfx[3]{std::byte{0xd4}, std::byte{0x72}, std::byte{0x40}};
  push_bytes(_out, pfx, 3U);
  encode_array_header(_out, _field_count);
}

// ---------------------------------------------------------------------------
// Generic <-> DOM/Vector Bridges
// ---------------------------------------------------------------------------

Result<Generic> node_to_generic(const MsgPackDoc& _doc,
                                const std::uint32_t _idx) noexcept {
  const auto& n = _doc.node(_idx);
  switch (n.kind) {
    case NodeKind::Nil:
    case NodeKind::Undefined:
      return Generic{};
    case NodeKind::Bool:
      return Generic(n.data.b_val);
    case NodeKind::Int:
      return Generic(n.data.i_val);
    case NodeKind::Uint:
      if (n.data.u_val <= static_cast<std::uint64_t>(
                              std::numeric_limits<std::int64_t>::max())) {
        return Generic(static_cast<std::int64_t>(n.data.u_val));
      }
      return error(
          "MessagePack uint64 value exceeds signed int64 range representable "
          "by rfl::Generic; use rfl::msgpack::Raw or a typed uint64_t field.");
    case NodeKind::Float32:
    case NodeKind::Float64:
      return Generic(n.data.d_val);
    case NodeKind::Str:
      return Generic(std::string(_doc.str_view(n)));
    case NodeKind::Bin:
      return error(
          "MessagePack binary payload cannot be represented losslessly in "
          "rfl::Generic; use rfl::msgpack::Raw or rfl::Bytestring.");
    case NodeKind::Ext:
      return error("Cannot convert MessagePack ext value to rfl::Generic.");
    case NodeKind::Array: {
      const std::uint32_t first = n.data.span_val.offset;
      const std::uint32_t count = n.data.span_val.count;
      Generic::Array arr;
      arr.reserve(count);
      for (std::uint32_t i = 0; i < count; ++i) {
        auto item = node_to_generic(_doc, _doc.array_items[first + i]);
        if (!item) return error(std::move(item).error());
        arr.push_back(std::move(*item));
      }
      return Generic(std::move(arr));
    }
    case NodeKind::Map: {
      const std::uint32_t first = n.data.span_val.offset;
      const std::uint32_t count = n.data.span_val.count;
      Generic::Object obj;
      for (std::uint32_t i = 0; i < count; ++i) {
        const auto& e = _doc.map_entries[first + i];
        if (_doc.node(e.val).kind == NodeKind::Undefined) continue;
        const auto& kn = _doc.node(e.key);
        if (kn.kind != NodeKind::Str) {
          return error(
              "Cannot convert MessagePack map with non-string key to "
              "rfl::Generic::Object.");
        }
        auto val = node_to_generic(_doc, e.val);
        if (!val) return error(std::move(val).error());
        obj[std::string(_doc.str_view(kn))] = std::move(*val);
      }
      return Generic(std::move(obj));
    }
  }
  return error("Unknown MessagePack node kind.");
}

void write_generic_to_buf(const Generic& _g, std::vector<std::byte>& _out,
                          const WriteOptions& _opts) {
  DirectMsgPackBuf buf(_opts.msgpackr_records);
  write_generic_to_direct_buf(_g, buf);
  buf.append_to_vector(_out);
}

// ---------------------------------------------------------------------------
// NativeWriterState, Reader, and Writer Out-of-Line Methods
// ---------------------------------------------------------------------------

namespace {

std::size_t reserved_header_width(const std::size_t _hint) noexcept {
  if (_hint <= 15U) return 1U;
  if (_hint <= 0xffffU) return 3U;
  return 5U;
}

void patch_vec_header(std::vector<std::byte>& _buf, const std::size_t _pos,
                      const std::size_t _reserved_width,
                      const std::size_t _count, const bool _is_map) {
  const std::size_t needed_width =
      (_count <= 15U) ? 1U : ((_count <= 0xffffU) ? 3U : 5U);
  const std::size_t width = std::max(_reserved_width, needed_width);
  if (width > _reserved_width) {
    _buf.insert(_buf.begin() + static_cast<std::ptrdiff_t>(_pos),
                width - _reserved_width, std::byte{0});
  }
  if (width == 1U) {
    _buf[_pos] = static_cast<std::byte>((_is_map ? 0x80U : 0x90U) | _count);
  } else if (width == 3U) {
    _buf[_pos] = static_cast<std::byte>(_is_map ? 0xdeU : 0xdcU);
    store_be16(_buf.data() + _pos + 1, static_cast<std::uint16_t>(_count));
  } else {
    _buf[_pos] = static_cast<std::byte>(_is_map ? 0xdfU : 0xddU);
    store_be32(_buf.data() + _pos + 1, static_cast<std::uint32_t>(_count));
  }
}

void patch_direct_header(DirectMsgPackBuf& _buf, const std::size_t _pos,
                         const std::size_t _reserved_width,
                         const std::size_t _count, const bool _is_map) {
  const std::size_t needed_width =
      (_count <= 15U) ? 1U : ((_count <= 0xffffU) ? 3U : 5U);
  const std::size_t width = std::max(_reserved_width, needed_width);
  if (width > _reserved_width) {
    _buf.insert_zeros_at(_pos, width - _reserved_width);
  }
  if (width == 1U) {
    _buf.data[_pos] =
        static_cast<std::byte>((_is_map ? 0x80U : 0x90U) | _count);
  } else if (width == 3U) {
    _buf.data[_pos] = static_cast<std::byte>(_is_map ? 0xdeU : 0xdcU);
    store_be16(_buf.data + _pos + 1, static_cast<std::uint16_t>(_count));
  } else {
    _buf.data[_pos] = static_cast<std::byte>(_is_map ? 0xdfU : 0xddU);
    store_be32(_buf.data + _pos + 1, static_cast<std::uint32_t>(_count));
  }
}

}  // namespace

void NativeWriterState::write_raw_bytes(const std::span<const std::byte> _bytes,
                                        const bool _is_record_encoded) {
  if (record_stack.empty() && direct_buf != nullptr) {
    direct_buf->write_raw_bytes(_bytes.data(), _bytes.size(),
                                _is_record_encoded);
    return;
  }
  auto& dst = record_stack.empty() ? *out : record_stack.back().values_buf;
  if (_bytes.empty()) {
    encode_nil(dst);
    return;
  }
  if (opts.msgpackr_records == _is_record_encoded) {
    push_bytes(dst, _bytes.data(), _bytes.size());
    return;
  }
  MsgPackDoc doc;
  if (!parse_doc(_bytes, ReadOptions{}, doc, true)) {
    write_node_to_buf(doc, doc.root, dst, opts);
  } else {
    push_bytes(dst, _bytes.data(), _bytes.size());
  }
}

void NativeWriterState::write_generic(const Generic& _g) {
  if (record_stack.empty() && direct_buf != nullptr) {
    write_generic_to_direct_buf(_g, *direct_buf);
    return;
  }
  auto& dst = record_stack.empty() ? *out : record_stack.back().values_buf;
  write_generic_to_buf(_g, dst, opts);
}

}  // namespace internal

// ---------------------------------------------------------------------------
// Reader Out-of-Line Methods
// ---------------------------------------------------------------------------

rfl::Result<Reader::InputVarType> Reader::get_field_from_array(
    const std::size_t _idx, const InputArrayType _arr) const noexcept {
  if (!_arr.doc || _idx >= _arr.count) {
    return error("Index " + std::to_string(_idx) + " out of bounds.");
  }
  return InputVarType{_arr.doc, _arr.doc->array_items[_arr.first + _idx]};
}

rfl::Result<Reader::InputVarType> Reader::get_field_from_object(
    const std::string& _name, const InputObjectType& _obj) const noexcept {
  if (!_obj.doc) {
    return error("Invalid MessagePack object.");
  }
  for (std::uint32_t i = 0; i < _obj.count; ++i) {
    const auto& entry = _obj.doc->map_entries[_obj.first + i];
    const auto& key = _obj.doc->node(entry.key);
    if (key.kind != internal::NodeKind::Str) {
      return error("Key in element " + std::to_string(i) +
                   " was not a string.");
    }
    if (_obj.doc->str_view(key) == _name) {
      if (_obj.doc->node(entry.val).kind == internal::NodeKind::Undefined) {
        return error("No field named '" + _name + "' was found.");
      }
      return InputVarType{_obj.doc, entry.val};
    }
  }
  return error("No field named '" + _name + "' was found.");
}

bool Reader::is_empty(const InputVarType& _var) const noexcept {
  if (!_var.doc) return true;
  const auto k = _var.doc->node(_var.idx).kind;
  return k == internal::NodeKind::Nil || k == internal::NodeKind::Undefined;
}

rfl::Result<Reader::InputArrayType> Reader::to_array(
    const InputVarType& _var) const noexcept {
  if (!_var.doc) return error("Null MessagePack document.");
  const auto& n = _var.doc->node(_var.idx);
  if (n.kind != internal::NodeKind::Array) {
    return error("Could not cast to an array.");
  }
  return InputArrayType{_var.doc, n.data.span_val.offset,
                        n.data.span_val.count};
}

rfl::Result<Reader::InputObjectType> Reader::to_object(
    const InputVarType& _var) const noexcept {
  if (!_var.doc) return error("Null MessagePack document.");
  const auto& n = _var.doc->node(_var.idx);
  if (n.kind != internal::NodeKind::Map) {
    return error("Could not cast to an object.");
  }
  return InputObjectType{_var.doc, n.data.span_val.offset,
                         n.data.span_val.count};
}

// ---------------------------------------------------------------------------
// Writer Out-of-Line Methods
// ---------------------------------------------------------------------------

Writer::OutputArrayType Writer::array_as_root(const std::size_t _size) const {
  const std::size_t width = internal::reserved_header_width(_size);
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    const std::size_t pos = state_->direct_buf->size();
    state_->direct_buf->insert_zeros_at(pos, width);
    return OutputArrayType{pos, width, 0U};
  }
  auto& buf = state_->record_stack.empty()
                  ? *state_->out
                  : state_->record_stack.back().values_buf;
  const std::size_t pos = buf.size();
  buf.resize(pos + width, std::byte{0});
  return OutputArrayType{pos, width, 0U};
}

Writer::OutputObjectType Writer::object_as_root(const std::size_t _size) const {
  if (state_->opts.msgpackr_records) {
    state_->record_stack.emplace_back();
    return OutputObjectType{0U, 0U, 0U, true};
  }
  const std::size_t width = internal::reserved_header_width(_size);
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    const std::size_t pos = state_->direct_buf->size();
    state_->direct_buf->insert_zeros_at(pos, width);
    return OutputObjectType{pos, width, 0U, false};
  }
  auto& buf = state_->record_stack.empty()
                  ? *state_->out
                  : state_->record_stack.back().values_buf;
  const std::size_t pos = buf.size();
  buf.resize(pos + width, std::byte{0});
  return OutputObjectType{pos, width, 0U, false};
}

Writer::OutputVarType Writer::null_as_root() const {
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    state_->direct_buf->write_nil();
  } else {
    auto& buf = state_->record_stack.empty()
                    ? *state_->out
                    : state_->record_stack.back().values_buf;
    internal::encode_nil(buf);
  }
  return {};
}

Writer::OutputVarType Writer::raw_as_root(
    const std::span<const std::byte> _bytes,
    const bool _is_record_encoded) const {
  state_->write_raw_bytes(_bytes, _is_record_encoded);
  return {};
}

Writer::OutputVarType Writer::generic_as_root(const Generic& _g) const {
  state_->write_generic(_g);
  return {};
}

Writer::OutputArrayType Writer::add_array_to_array(
    const std::size_t _size, OutputArrayType* _parent) const {
  ++_parent->count;
  return array_as_root(_size);
}

Writer::OutputArrayType Writer::add_array_to_object(
    const std::string_view _name, const std::size_t _size,
    OutputObjectType* _parent) const {
  write_object_key(_name, _parent);
  return array_as_root(_size);
}

Writer::OutputObjectType Writer::add_object_to_array(
    const std::size_t _size, OutputArrayType* _parent) const {
  ++_parent->count;
  return object_as_root(_size);
}

Writer::OutputObjectType Writer::add_object_to_object(
    const std::string_view _name, const std::size_t _size,
    OutputObjectType* _parent) const {
  write_object_key(_name, _parent);
  return object_as_root(_size);
}

Writer::OutputVarType Writer::add_null_to_array(
    OutputArrayType* _parent) const {
  ++_parent->count;
  return null_as_root();
}

Writer::OutputVarType Writer::add_null_to_object(
    const std::string_view _name, OutputObjectType* _parent) const {
  write_object_key(_name, _parent);
  return null_as_root();
}

Writer::OutputVarType Writer::add_raw_to_array(
    const std::span<const std::byte> _bytes, const bool _is_record_encoded,
    OutputArrayType* _parent) const {
  ++_parent->count;
  state_->write_raw_bytes(_bytes, _is_record_encoded);
  return {};
}

Writer::OutputVarType Writer::add_raw_to_object(
    const std::string_view _name, const std::span<const std::byte> _bytes,
    const bool _is_record_encoded, OutputObjectType* _parent) const {
  write_object_key(_name, _parent);
  state_->write_raw_bytes(_bytes, _is_record_encoded);
  return {};
}

Writer::OutputVarType Writer::add_generic_to_array(
    const Generic& _g, OutputArrayType* _parent) const {
  ++_parent->count;
  state_->write_generic(_g);
  return {};
}

Writer::OutputVarType Writer::add_generic_to_object(
    const std::string_view _name, const Generic& _g,
    OutputObjectType* _parent) const {
  write_object_key(_name, _parent);
  state_->write_generic(_g);
  return {};
}

void Writer::end_array(OutputArrayType* _arr) const {
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    internal::patch_direct_header(*state_->direct_buf, _arr->header_pos,
                                  _arr->header_width, _arr->count, false);
    return;
  }
  auto& buf = state_->record_stack.empty()
                  ? *state_->out
                  : state_->record_stack.back().values_buf;
  internal::patch_vec_header(buf, _arr->header_pos, _arr->header_width,
                             _arr->count, false);
}

void Writer::end_object(OutputObjectType* _obj) const {
  if (_obj->is_record) {
    internal::RecordFrame frame = std::move(state_->record_stack.back());
    state_->record_stack.pop_back();
    if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
      auto& db = *state_->direct_buf;
      db.write_record_prefix(frame.count);
      db.append_bytes(frame.keys_buf.data(), frame.keys_buf.size());
      db.append_bytes(frame.values_buf.data(), frame.values_buf.size());
      return;
    }
    auto& dst = state_->record_stack.empty()
                    ? *state_->out
                    : state_->record_stack.back().values_buf;
    internal::encode_record_prefix(dst, frame.count);
    internal::push_bytes(dst, frame.keys_buf.data(), frame.keys_buf.size());
    internal::push_bytes(dst, frame.values_buf.data(), frame.values_buf.size());
    return;
  }
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    internal::patch_direct_header(*state_->direct_buf, _obj->header_pos,
                                  _obj->header_width, _obj->count, true);
    return;
  }
  auto& buf = state_->record_stack.empty()
                  ? *state_->out
                  : state_->record_stack.back().values_buf;
  internal::patch_vec_header(buf, _obj->header_pos, _obj->header_width,
                             _obj->count, true);
}

void Writer::write_object_key(const std::string_view _name,
                              OutputObjectType* _parent) const {
  if (_parent->is_record) {
    auto& frame = state_->record_stack.back();
    internal::encode_str(frame.keys_buf, _name);
    ++frame.count;
    return;
  }
  ++_parent->count;
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    state_->direct_buf->write_str(_name.data(), _name.size());
    return;
  }
  auto& buf = state_->record_stack.empty()
                  ? *state_->out
                  : state_->record_stack.back().values_buf;
  internal::encode_str(buf, _name);
}

void Writer::write_str_val(const std::string_view _s) const {
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    state_->direct_buf->write_str(_s.data(), _s.size());
    return;
  }
  auto& buf = state_->record_stack.empty()
                  ? *state_->out
                  : state_->record_stack.back().values_buf;
  internal::encode_str(buf, _s);
}

void Writer::write_bin_val(const void* _ptr, const std::size_t _n) const {
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    state_->direct_buf->write_bin(_ptr, _n);
    return;
  }
  auto& buf = state_->record_stack.empty()
                  ? *state_->out
                  : state_->record_stack.back().values_buf;
  internal::encode_bin(buf, _ptr, _n);
}

void Writer::write_bool_val(const bool _v) const {
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    state_->direct_buf->write_bool(_v);
    return;
  }
  auto& buf = state_->record_stack.empty()
                  ? *state_->out
                  : state_->record_stack.back().values_buf;
  internal::encode_bool(buf, _v);
}

void Writer::write_f32_val(const float _v) const {
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    state_->direct_buf->write_float32(_v);
    return;
  }
  auto& buf = state_->record_stack.empty()
                  ? *state_->out
                  : state_->record_stack.back().values_buf;
  internal::encode_float32(buf, _v);
}

void Writer::write_f64_val(const double _v) const {
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    state_->direct_buf->write_float64(_v);
    return;
  }
  auto& buf = state_->record_stack.empty()
                  ? *state_->out
                  : state_->record_stack.back().values_buf;
  internal::encode_float64(buf, _v);
}

void Writer::write_u64_val(const std::uint64_t _v) const {
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    state_->direct_buf->write_uint(_v);
    return;
  }
  auto& buf = state_->record_stack.empty()
                  ? *state_->out
                  : state_->record_stack.back().values_buf;
  internal::encode_uint(buf, _v, state_->opts.msgpackr_records);
}

void Writer::write_i64_val(const std::int64_t _v) const {
  if (state_->record_stack.empty() && state_->direct_buf != nullptr) {
    state_->direct_buf->write_int(_v);
    return;
  }
  auto& buf = state_->record_stack.empty()
                  ? *state_->out
                  : state_->record_stack.back().values_buf;
  internal::encode_int(buf, _v, state_->opts.msgpackr_records);
}

}  // namespace rfl::msgpack::native
