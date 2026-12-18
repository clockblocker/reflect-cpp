#ifndef RFL_MSGPACK_RAW_HPP_
#define RFL_MSGPACK_RAW_HPP_

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Generic.hpp"
#include "../Result.hpp"
#include "../always_false.hpp"
#include "../generic/FastWriter.hpp"
#include "../generic/PtrReader.hpp"
#include "../generic/Reader.hpp"
#include "../generic/Writer.hpp"
#include "../parsing/AreReaderAndWriter.hpp"
#include "../parsing/Parent.hpp"
#include "../parsing/Parser.hpp"
#include "../parsing/schema/Type.hpp"
#include "internal/NativeMsgPack.hpp"

namespace rfl::msgpack {

/// Holds a validated, self-contained MessagePack value for passthrough binary
/// serialization and deserialization without converting through JSON text or
/// intermediate C++ structures.
///
/// Default construction yields a single MessagePack `nil` byte (`0xc0`),
/// mirroring `rfl::json::Raw{}` holding `"null"`.
class Raw {
 public:
  Raw() = default;

  /// Validates that `_bytes` contains a single well-formed MessagePack value
  /// with no trailing bytes. If the input uses `msgpackr` record extensions,
  /// the value is normalized into self-contained standard MessagePack bytes so
  /// it can be stored and replayed independently of its source frame.
  static Result<Raw> from_bytes(const std::span<const std::byte> _bytes,
                                const native::ReadOptions& _opts = {}) {
    native::internal::MsgPackDoc doc;
    if (auto err = native::internal::parse_doc(_bytes, _opts, doc, true)) {
      return error(std::move(*err));
    }
    if (!doc.used_records) {
      return Raw(std::vector<std::byte>(_bytes.begin(), _bytes.end()), false);
    }
    std::vector<std::byte> normalized;
    normalized.reserve(_bytes.size());
    native::internal::write_node_to_buf(doc, doc.root, normalized,
                                        native::WriteOptions{});
    return Raw(std::move(normalized), false);
  }

  static Result<Raw> from_bytes(const std::string_view _bytes,
                                const native::ReadOptions& _opts = {}) {
    return from_bytes(
        std::span<const std::byte>(
            reinterpret_cast<const std::byte*>(_bytes.data()), _bytes.size()),
        _opts);
  }

  /// Constructs a `Raw` from pre-validated, self-contained MessagePack bytes
  /// without re-parsing. Empty input becomes MessagePack `nil` (`0xc0`).
  static Raw from_trusted_bytes(std::vector<std::byte> _bytes,
                                const bool _record_encoded = false) {
    if (_bytes.empty()) {
      return Raw();
    }
    return Raw(std::move(_bytes), _record_encoded);
  }

  static Raw from_trusted_bytes(const std::span<const std::byte> _bytes,
                                const bool _record_encoded = false) {
    if (_bytes.empty()) {
      return Raw();
    }
    return Raw(std::vector<std::byte>(_bytes.begin(), _bytes.end()),
               _record_encoded);
  }

  std::span<const std::byte> bytes() const noexcept { return bytes_; }

  const std::vector<std::byte>& vec() const noexcept { return bytes_; }

  std::size_t size() const noexcept { return bytes_.size(); }

  bool is_nil() const noexcept {
    return bytes_.size() == 1U &&
           std::to_integer<std::uint8_t>(bytes_[0]) == 0xc0U;
  }

  bool is_map() const noexcept {
    if (bytes_.empty()) return false;
    const auto b0 = std::to_integer<std::uint8_t>(bytes_[0]);
    if ((b0 & 0xf0U) == 0x80U || b0 == 0xdeU || b0 == 0xdfU) return true;
    if ((b0 == 0xd4U || b0 == 0xd5U) && bytes_.size() >= 3U &&
        std::to_integer<std::uint8_t>(bytes_[1]) == 0x72U) {
      return true;
    }
    return false;
  }

  bool is_empty_map() const noexcept {
    if (bytes_.empty()) return false;
    const auto b0 = std::to_integer<std::uint8_t>(bytes_[0]);
    if (b0 == 0x80U && bytes_.size() == 1U) return true;
    if (b0 == 0xdeU && bytes_.size() == 3U &&
        std::to_integer<std::uint8_t>(bytes_[1]) == 0U &&
        std::to_integer<std::uint8_t>(bytes_[2]) == 0U) {
      return true;
    }
    if (b0 == 0xdfU && bytes_.size() == 5U &&
        std::to_integer<std::uint8_t>(bytes_[1]) == 0U &&
        std::to_integer<std::uint8_t>(bytes_[2]) == 0U &&
        std::to_integer<std::uint8_t>(bytes_[3]) == 0U &&
        std::to_integer<std::uint8_t>(bytes_[4]) == 0U) {
      return true;
    }
    if (b0 == 0xd4U && bytes_.size() == 4U &&
        std::to_integer<std::uint8_t>(bytes_[1]) == 0x72U &&
        std::to_integer<std::uint8_t>(bytes_[3]) == 0x90U) {
      return true;
    }
    return false;
  }

  bool is_array() const noexcept {
    if (bytes_.empty()) return false;
    const auto b0 = std::to_integer<std::uint8_t>(bytes_[0]);
    return (b0 & 0xf0U) == 0x90U || b0 == 0xdcU || b0 == 0xddU;
  }

  bool is_record_encoded() const noexcept { return record_encoded_; }

  bool operator==(const Raw& _other) const noexcept {
    return bytes_ == _other.bytes_;
  }

  static Result<Raw> from_native_msgpack_obj(
      const native::Reader::InputVarType& _var) noexcept {
    if (!_var.doc) return Raw();
    const auto& doc = *_var.doc;
    const auto& n = doc.node(_var.idx);
    if (!doc.used_records && n.kind != native::internal::NodeKind::Undefined) {
      const auto slice = doc.raw_slice(n);
      return Raw(std::vector<std::byte>(slice.begin(), slice.end()), false);
    }
    std::vector<std::byte> out;
    native::internal::write_node_to_buf(doc, _var.idx, out,
                                        native::WriteOptions{});
    return Raw(std::move(out), false);
  }

  Result<Generic> to_generic() const noexcept {
    native::internal::MsgPackDoc doc;
    if (auto err = native::internal::parse_doc(bytes_, native::ReadOptions{},
                                               doc, true)) {
      return error(std::move(*err));
    }
    return native::internal::node_to_generic(doc, doc.root);
  }

  static Result<Raw> from_generic(
      const Generic& _g, const native::WriteOptions& _opts = {}) noexcept {
    std::vector<std::byte> out;
    native::internal::write_generic_to_buf(_g, out, _opts);
    return Raw(std::move(out), _opts.msgpackr_records);
  }

 private:
  Raw(std::vector<std::byte> _bytes, const bool _record_encoded)
      : bytes_(std::move(_bytes)), record_encoded_(_record_encoded) {}

  std::vector<std::byte> bytes_{std::byte{0xc0}};
  bool record_encoded_ = false;
};

}  // namespace rfl::msgpack

namespace rfl::parsing {

template <class R, class W, class ProcessorsType>
  requires AreReaderAndWriter<R, W, msgpack::Raw>
struct Parser<R, W, msgpack::Raw, ProcessorsType> {
  static_assert(always_false_v<R>,
                "rfl::msgpack::Raw is only supported with rfl::msgpack::native "
                "and rfl::Generic.");
};

template <class ProcessorsType>
  requires AreReaderAndWriter<msgpack::native::Reader, msgpack::native::Writer,
                              msgpack::Raw>
struct Parser<msgpack::native::Reader, msgpack::native::Writer, msgpack::Raw,
              ProcessorsType> {
 public:
  using InputVarType = typename msgpack::native::Reader::InputVarType;
  using ParentType = Parent<msgpack::native::Writer>;

  static Result<msgpack::Raw> read(const msgpack::native::Reader& _r,
                                   const InputVarType& _var) noexcept {
    return _r.template use_custom_constructor<msgpack::Raw>(_var);
  }

  template <class P>
  static void write(const msgpack::native::Writer& _w,
                    const msgpack::Raw& _raw, const P& _parent) {
    using Type = std::remove_cvref_t<P>;
    if constexpr (std::is_same_v<Type, typename ParentType::Array>) {
      _w.add_raw_to_array(_raw.bytes(), _raw.is_record_encoded(), _parent.arr_);
    } else if constexpr (std::is_same_v<Type, typename ParentType::Object>) {
      _w.add_raw_to_object(_parent.name_, _raw.bytes(),
                           _raw.is_record_encoded(), _parent.obj_);
    } else if constexpr (std::is_same_v<Type, typename ParentType::Root>) {
      _w.raw_as_root(_raw.bytes(), _raw.is_record_encoded());
    } else {
      static_assert(always_false_v<Type>, "Unsupported parent type.");
    }
  }

  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::Any{}};
  }
};

template <class ProcessorsType>
  requires AreReaderAndWriter<generic::Reader, generic::Writer, msgpack::Raw>
struct Parser<generic::Reader, generic::Writer, msgpack::Raw, ProcessorsType> {
 public:
  using InputVarType = typename generic::Reader::InputVarType;

  static Result<msgpack::Raw> read(const generic::Reader&,
                                   const InputVarType& _var) noexcept {
    return msgpack::Raw::from_generic(_var);
  }

  template <class P>
  static void write(const generic::Writer& _w, const msgpack::Raw& _raw,
                    const P& _parent) {
    const auto g = _raw.to_generic().value_or(Generic{});
    Parser<generic::Reader, generic::Writer, Generic, ProcessorsType>::write(
        _w, g, _parent);
  }

  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::Any{}};
  }
};

template <class ProcessorsType>
  requires AreReaderAndWriter<internal::generic::PtrReader,
                              internal::generic::FastWriter, msgpack::Raw>
struct Parser<internal::generic::PtrReader, internal::generic::FastWriter,
              msgpack::Raw, ProcessorsType> {
 public:
  using InputVarType = typename internal::generic::PtrReader::InputVarType;

  static Result<msgpack::Raw> read(const internal::generic::PtrReader&,
                                   const InputVarType& _var) noexcept {
    if (!_var) {
      return msgpack::Raw();
    }
    return msgpack::Raw::from_generic(*_var);
  }

  template <class P>
  static void write(const internal::generic::FastWriter& _w,
                    const msgpack::Raw& _raw, const P& _parent) {
    const auto g = _raw.to_generic().value_or(Generic{});
    Parser<internal::generic::PtrReader, internal::generic::FastWriter, Generic,
           ProcessorsType>::write(_w, g, _parent);
  }

  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::Any{}};
  }
};

}  // namespace rfl::parsing

#endif
