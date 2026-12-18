#ifndef RFL_MSGPACK_INTERNAL_NATIVEMSGPACK_HPP_
#define RFL_MSGPACK_INTERNAL_NATIVEMSGPACK_HPP_

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "../../Generic.hpp"
#include "../../Result.hpp"
#include "../../always_false.hpp"
#include "../../common.hpp"
#include "../../concepts.hpp"
#include "../../internal/exceptions.hpp"
#include "../../internal/ptr_cast.hpp"
#include "DirectMsgPackBuf.hpp"

namespace rfl::msgpack::native {

namespace internal {

/// Validates strict RFC 3629 UTF-8 (SWAR ASCII fast-path + strict RFC 3629
/// validation rejecting overlong sequences, surrogates, and > U+10FFFF).
RFL_API bool is_valid_utf8(std::span<const std::byte> _bytes) noexcept;

// Out-of-line vector-backed encoders (kept for transcode.hpp, effect_msgpack.hpp,
// and Raw.hpp compatibility).
RFL_API void push_bytes(std::vector<std::byte>& _out, const void* _ptr,
                        std::size_t _len);
RFL_API void encode_nil(std::vector<std::byte>& _out);
RFL_API void encode_bool(std::vector<std::byte>& _out, bool _v);
RFL_API void encode_uint(std::vector<std::byte>& _out, std::uint64_t _v,
                         bool _avoid_record_fixints);
RFL_API void encode_int(std::vector<std::byte>& _out, std::int64_t _v,
                        bool _avoid_record_fixints);
RFL_API void encode_float32(std::vector<std::byte>& _out, float _v);
RFL_API void encode_float64(std::vector<std::byte>& _out, double _v);
RFL_API void encode_str(std::vector<std::byte>& _out, std::string_view _s);
RFL_API void encode_bin(std::vector<std::byte>& _out, const void* _ptr,
                        std::size_t _n);
RFL_API void encode_array_header(std::vector<std::byte>& _out, std::size_t _n);
RFL_API void encode_map_header(std::vector<std::byte>& _out, std::size_t _n);
RFL_API void encode_ext(std::vector<std::byte>& _out, std::int8_t _type,
                        std::span<const std::byte> _data);
RFL_API void encode_record_prefix(std::vector<std::byte>& _out,
                                  std::size_t _field_count);

/// Scans `_buf` iteratively for a single complete MessagePack value frame
/// starting at offset 0. Performs zero recursion and validates depth, reserved
/// bytes (`0xc1`), and `msgpackr` record schemas.
RFL_API FrameScanResult scan_frame_impl(std::span<const std::byte> _buf,
                                        const ReadOptions& _opts);

// ---------------------------------------------------------------------------
// Arena-Allocated MessagePack DOM (for Raw, transcode, msgpackr records, and
// legacy custom Parser fallback leaves)
// ---------------------------------------------------------------------------

enum class NodeKind : std::uint8_t {
  Nil,
  Undefined,
  Bool,
  Int,
  Uint,
  Float32,
  Float64,
  Str,
  Bin,
  Array,
  Map,
  Ext,
};

struct MapEntry {
  std::uint32_t key = 0;
  std::uint32_t val = 0;
};

struct MsgPackNode {
  NodeKind kind = NodeKind::Nil;
  std::int8_t ext_type = 0;
  std::uint32_t raw_offset = 0;
  std::uint32_t raw_length = 0;
  union {
    bool b_val;
    std::int64_t i_val;
    std::uint64_t u_val;
    double d_val;
    struct {
      std::uint32_t offset;
      std::uint32_t count;
    } span_val;
  } data{.u_val = 0};
};

struct MsgPackDoc {
  std::span<const std::byte> source{};
  std::vector<MsgPackNode> nodes{};
  std::vector<std::uint32_t> array_items{};
  std::vector<MapEntry> map_entries{};
  std::vector<std::uint32_t> record_key_pool{};
  bool used_records = false;
  std::uint32_t root = 0;

  const MsgPackNode& node(const std::uint32_t _idx) const noexcept {
    return nodes[_idx];
  }

  std::string_view str_view(const MsgPackNode& _n) const noexcept {
    return std::string_view(
        reinterpret_cast<const char*>(source.data() + _n.data.span_val.offset),
        _n.data.span_val.count);
  }

  std::span<const std::byte> bin_span(const MsgPackNode& _n) const noexcept {
    return source.subspan(_n.data.span_val.offset, _n.data.span_val.count);
  }

  std::span<const std::byte> raw_slice(const MsgPackNode& _n) const noexcept {
    return source.subspan(_n.raw_offset, _n.raw_length);
  }

  RFL_API std::optional<std::uint32_t> map_find(
      std::uint32_t _map_idx, std::string_view _key) const noexcept;
};

RFL_API std::optional<Error> parse_doc(std::span<const std::byte> _buf,
                                       const ReadOptions& _opts,
                                       MsgPackDoc& _doc,
                                       bool _require_full_consumption,
                                       std::size_t* _consumed = nullptr);

RFL_API void write_node_to_buf(const MsgPackDoc& _doc, std::uint32_t _idx,
                               std::vector<std::byte>& _out,
                               const WriteOptions& _opts);

RFL_API void write_node_to_direct_buf(const MsgPackDoc& _doc,
                                      std::uint32_t _idx,
                                      DirectMsgPackBuf& _buf);

RFL_API Result<Generic> node_to_generic(const MsgPackDoc& _doc,
                                        std::uint32_t _idx) noexcept;

RFL_API void write_generic_to_buf(const Generic& _g,
                                  std::vector<std::byte>& _out,
                                  const WriteOptions& _opts);

RFL_API void write_generic_to_direct_buf(const Generic& _g,
                                         DirectMsgPackBuf& _buf);

// ---------------------------------------------------------------------------
// Native Writer State (Standard Maps + msgpackr Records + DirectMsgPackBuf)
// ---------------------------------------------------------------------------

struct RecordFrame {
  std::vector<std::byte> keys_buf{};
  std::vector<std::byte> values_buf{};
  std::size_t count = 0;
};

struct NativeWriterState {
  std::vector<std::byte>* out = nullptr;
  DirectMsgPackBuf* direct_buf = nullptr;
  WriteOptions opts{};
  std::vector<RecordFrame> record_stack{};

  RFL_API void write_raw_bytes(std::span<const std::byte> _bytes,
                               bool _is_record_encoded);
  RFL_API void write_generic(const Generic& _g);
};

}  // namespace internal

// ---------------------------------------------------------------------------
// Native MessagePack Reader (`rfl::parsing::IsReader` compatible)
// ---------------------------------------------------------------------------

struct Reader {
  struct InputVarType {
    const internal::MsgPackDoc* doc = nullptr;
    std::uint32_t idx = 0;
  };

  struct InputArrayType {
    const internal::MsgPackDoc* doc = nullptr;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
  };

  struct InputObjectType {
    const internal::MsgPackDoc* doc = nullptr;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
  };

  template <class T>
  static constexpr bool has_custom_constructor =
      (requires(InputVarType _var) { T::from_native_msgpack_obj(_var); });

  RFL_API rfl::Result<InputVarType> get_field_from_array(
      std::size_t _idx, InputArrayType _arr) const noexcept;

  RFL_API rfl::Result<InputVarType> get_field_from_object(
      const std::string& _name, const InputObjectType& _obj) const noexcept;

  RFL_API bool is_empty(const InputVarType& _var) const noexcept;

  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType& _var) const noexcept {
    if (!_var.doc) {
      return error("Null MessagePack document.");
    }
    using U = std::remove_cvref_t<T>;
    const auto& n = _var.doc->node(_var.idx);
    const auto k = n.kind;

    if constexpr (std::is_same_v<U, std::string>) {
      if (k != internal::NodeKind::Str) {
        return error("Could not cast to string.");
      }
      const auto sv = _var.doc->str_view(n);
      return std::string(sv.data(), sv.size());

    } else if constexpr (concepts::MutableContiguousByteContainer<U>) {
      using ValueType = typename U::value_type;
      if (k != internal::NodeKind::Bin) {
        return error("Could not cast to bytestring.");
      }
      const auto sp = _var.doc->bin_span(n);
      const auto* data = rfl::internal::ptr_cast<const ValueType*>(sp.data());
      return U(data, data + sp.size());

    } else if constexpr (std::is_same_v<U, bool>) {
      if (k != internal::NodeKind::Bool) {
        return error("Could not cast to boolean.");
      }
      return n.data.b_val;

    } else if constexpr (std::is_floating_point_v<U>) {
      if (k == internal::NodeKind::Float32 ||
          k == internal::NodeKind::Float64) {
        return static_cast<U>(n.data.d_val);
      }
      if (k == internal::NodeKind::Int) {
        return static_cast<U>(n.data.i_val);
      }
      if (k == internal::NodeKind::Uint) {
        return static_cast<U>(n.data.u_val);
      }
      return error(
          "Could not cast to numeric value. The type must be numeric.");

    } else if constexpr (std::is_integral_v<U>) {
      if constexpr (std::is_unsigned_v<U>) {
        if (k == internal::NodeKind::Uint) {
          if (n.data.u_val >
              static_cast<std::uint64_t>(std::numeric_limits<U>::max())) {
            return error("Integer is out of range for the target type.");
          }
          return static_cast<U>(n.data.u_val);
        }
        if (k == internal::NodeKind::Int) {
          if (n.data.i_val < 0) {
            return error("Integer is out of range for the target type.");
          }
          const auto uv = static_cast<std::uint64_t>(n.data.i_val);
          if (uv > static_cast<std::uint64_t>(std::numeric_limits<U>::max())) {
            return error("Integer is out of range for the target type.");
          }
          return static_cast<U>(uv);
        }
        return error(
            "Could not cast to numeric value. The type must be integral.");
      } else {
        if (k == internal::NodeKind::Int) {
          if (n.data.i_val <
                  static_cast<std::int64_t>(std::numeric_limits<U>::min()) ||
              n.data.i_val >
                  static_cast<std::int64_t>(std::numeric_limits<U>::max())) {
            return error("Integer is out of range for the target type.");
          }
          return static_cast<U>(n.data.i_val);
        }
        if (k == internal::NodeKind::Uint) {
          if (n.data.u_val >
              static_cast<std::uint64_t>(std::numeric_limits<U>::max())) {
            return error("Integer is out of range for the target type.");
          }
          return static_cast<U>(n.data.u_val);
        }
        return error(
            "Could not cast to numeric value. The type must be integral.");
      }
    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  RFL_API rfl::Result<InputArrayType> to_array(
      const InputVarType& _var) const noexcept;

  RFL_API rfl::Result<InputObjectType> to_object(
      const InputVarType& _var) const noexcept;

  template <class ArrayReader>
  std::optional<Error> read_array(const ArrayReader& _array_reader,
                                  const InputArrayType& _arr) const noexcept {
    if constexpr (requires { _array_reader.reserve(_arr.count); }) {
      if (auto err = _array_reader.reserve(_arr.count)) {
        return err;
      }
    }
    for (std::uint32_t i = 0; i < _arr.count; ++i) {
      if (auto err = _array_reader.read(
              InputVarType{_arr.doc, _arr.doc->array_items[_arr.first + i]})) {
        return err;
      }
    }
    return std::nullopt;
  }

  template <class ObjectReader>
  std::optional<Error> read_object(const ObjectReader& _object_reader,
                                   const InputObjectType& _obj) const noexcept {
    for (std::uint32_t i = 0; i < _obj.count; ++i) {
      const auto& entry = _obj.doc->map_entries[_obj.first + i];
      const auto& key = _obj.doc->node(entry.key);
      if (key.kind != internal::NodeKind::Str) {
        return rfl::Error("Key in element " + std::to_string(i) +
                          " was not a string.");
      }
      if (_obj.doc->node(entry.val).kind == internal::NodeKind::Undefined) {
        continue;
      }
      _object_reader.read(_obj.doc->str_view(key),
                          InputVarType{_obj.doc, entry.val});
    }
    return std::nullopt;
  }

  template <class T>
  rfl::Result<T> use_custom_constructor(
      const InputVarType& _var) const noexcept {
#if RFL_HAS_EXCEPTIONS
    try {
      return T::from_native_msgpack_obj(_var);
    } catch (const std::exception& _e) {
      return error(_e.what());
    }
#else
    return T::from_native_msgpack_obj(_var);
#endif
  }
};

// ---------------------------------------------------------------------------
// Native MessagePack Writer (`rfl::parsing::IsWriter` compatible)
// ---------------------------------------------------------------------------

class Writer {
 public:
  struct OutputArrayType {
    std::size_t header_pos = 0;
    std::size_t header_width = 1;
    std::size_t count = 0;
  };

  struct OutputObjectType {
    std::size_t header_pos = 0;
    std::size_t header_width = 1;
    std::size_t count = 0;
    bool is_record = false;
  };

  struct OutputVarType {};

  explicit Writer(internal::NativeWriterState* _state) noexcept
      : state_(_state) {}

  RFL_API OutputArrayType array_as_root(std::size_t _size) const;
  RFL_API OutputObjectType object_as_root(std::size_t _size) const;
  RFL_API OutputVarType null_as_root() const;
  RFL_API OutputVarType raw_as_root(std::span<const std::byte> _bytes,
                                    bool _is_record_encoded) const;
  RFL_API OutputVarType generic_as_root(const Generic& _g) const;

  template <class T>
  OutputVarType value_as_root(const T& _var) const {
    encode_value(_var);
    return {};
  }

  RFL_API OutputArrayType add_array_to_array(std::size_t _size,
                                             OutputArrayType* _parent) const;
  RFL_API OutputArrayType add_array_to_object(std::string_view _name,
                                              std::size_t _size,
                                              OutputObjectType* _parent) const;
  RFL_API OutputObjectType add_object_to_array(std::size_t _size,
                                               OutputArrayType* _parent) const;
  RFL_API OutputObjectType add_object_to_object(
      std::string_view _name, std::size_t _size,
      OutputObjectType* _parent) const;

  template <class T>
  OutputVarType add_value_to_array(const T& _var,
                                   OutputArrayType* _parent) const {
    ++_parent->count;
    encode_value(_var);
    return {};
  }

  template <class T>
  OutputVarType add_value_to_object(const std::string_view& _name,
                                    const T& _var,
                                    OutputObjectType* _parent) const {
    write_object_key(_name, _parent);
    encode_value(_var);
    return {};
  }

  RFL_API OutputVarType add_null_to_array(OutputArrayType* _parent) const;
  RFL_API OutputVarType add_null_to_object(std::string_view _name,
                                           OutputObjectType* _parent) const;
  RFL_API OutputVarType add_raw_to_array(std::span<const std::byte> _bytes,
                                         bool _is_record_encoded,
                                         OutputArrayType* _parent) const;
  RFL_API OutputVarType add_raw_to_object(std::string_view _name,
                                          std::span<const std::byte> _bytes,
                                          bool _is_record_encoded,
                                          OutputObjectType* _parent) const;
  RFL_API OutputVarType add_generic_to_array(const Generic& _g,
                                             OutputArrayType* _parent) const;
  RFL_API OutputVarType add_generic_to_object(std::string_view _name,
                                              const Generic& _g,
                                              OutputObjectType* _parent) const;

  RFL_API void end_array(OutputArrayType* _arr) const;
  RFL_API void end_object(OutputObjectType* _obj) const;

 private:
  RFL_API void write_object_key(std::string_view _name,
                                OutputObjectType* _parent) const;
  RFL_API void write_str_val(std::string_view _s) const;
  RFL_API void write_bin_val(const void* _ptr, std::size_t _n) const;
  RFL_API void write_bool_val(bool _v) const;
  RFL_API void write_f32_val(float _v) const;
  RFL_API void write_f64_val(double _v) const;
  RFL_API void write_u64_val(std::uint64_t _v) const;
  RFL_API void write_i64_val(std::int64_t _v) const;

  template <class T>
  void encode_value(const T& _var) const {
    using Type = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<Type, std::string>) {
      write_str_val(_var);
    } else if constexpr (concepts::MutableContiguousByteContainer<Type>) {
      write_bin_val(_var.data(), _var.size());
    } else if constexpr (std::is_same_v<Type, bool>) {
      write_bool_val(_var);
    } else if constexpr (std::is_same_v<Type, float>) {
      write_f32_val(_var);
    } else if constexpr (std::is_floating_point_v<Type>) {
      write_f64_val(static_cast<double>(_var));
    } else if constexpr (std::is_unsigned_v<Type>) {
      write_u64_val(static_cast<std::uint64_t>(_var));
    } else if constexpr (std::is_integral_v<Type>) {
      write_i64_val(static_cast<std::int64_t>(_var));
    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  internal::NativeWriterState* state_;
};

/// Scans a byte slice for a single complete MessagePack frame starting at byte
/// 0 (handling `msgpackr` record schemas when `allow_msgpackr_records` is
/// enabled).
inline FrameScanResult scan_frame(const std::span<const std::byte> _bytes,
                                  const ReadOptions& _opts = {}) {
  return internal::scan_frame_impl(_bytes, _opts);
}

inline FrameScanResult scan_frame(const std::string_view _bytes,
                                  const ReadOptions& _opts = {}) {
  return internal::scan_frame_impl(
      std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(_bytes.data()), _bytes.size()),
      _opts);
}

}  // namespace rfl::msgpack::native

#endif
