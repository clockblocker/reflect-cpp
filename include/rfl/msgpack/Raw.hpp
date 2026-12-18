#ifndef RFL_MSGPACK_RAW_HPP_
#define RFL_MSGPACK_RAW_HPP_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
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
/// Default construction yields a single inline MessagePack `nil` byte (`0xc0`)
/// with zero heap allocation, mirroring `rfl::json::Raw{}` holding `"null"`.
/// Payloads <= 32 bytes are stored inline (SSO) with zero heap allocation.
class Raw {
 public:
  static constexpr std::size_t kInlineCap = 32U;

  Raw() noexcept : inline_len_(1U), is_inline_(true), record_encoded_(false) {
    inline_buf_[0] = std::byte{0xc0};
  }

  Raw(const Raw& _other)
      : heap_(_other.is_inline_ ? std::vector<std::byte>{} : _other.heap_),
        inline_len_(_other.inline_len_),
        is_inline_(_other.is_inline_),
        record_encoded_(_other.record_encoded_) {
    if (is_inline_) {
      std::memcpy(inline_buf_, _other.inline_buf_, inline_len_);
    }
  }

  Raw(Raw&& _other) noexcept
      : heap_(_other.is_inline_ ? std::vector<std::byte>{}
                                : std::move(_other.heap_)),
        inline_len_(_other.inline_len_),
        is_inline_(_other.is_inline_),
        record_encoded_(_other.record_encoded_) {
    if (is_inline_) {
      std::memcpy(inline_buf_, _other.inline_buf_, inline_len_);
    } else {
      _other.is_inline_ = true;
      _other.inline_len_ = 1U;
      _other.inline_buf_[0] = std::byte{0xc0};
      _other.record_encoded_ = false;
    }
  }

  Raw& operator=(const Raw& _other) {
    if (this == &_other) return *this;
    if (_other.is_inline_) {
      std::memcpy(inline_buf_, _other.inline_buf_, _other.inline_len_);
      inline_len_ = _other.inline_len_;
      is_inline_ = true;
      if (!heap_.empty()) heap_.clear();
    } else {
      heap_ = _other.heap_;
      inline_len_ = 0U;
      is_inline_ = false;
    }
    record_encoded_ = _other.record_encoded_;
    return *this;
  }

  Raw& operator=(Raw&& _other) noexcept {
    if (this == &_other) return *this;
    if (_other.is_inline_) {
      std::memcpy(inline_buf_, _other.inline_buf_, _other.inline_len_);
      inline_len_ = _other.inline_len_;
      is_inline_ = true;
      if (!heap_.empty()) heap_.clear();
    } else {
      heap_ = std::move(_other.heap_);
      inline_len_ = 0U;
      is_inline_ = false;
      _other.is_inline_ = true;
      _other.inline_len_ = 1U;
      _other.inline_buf_[0] = std::byte{0xc0};
      _other.record_encoded_ = false;
    }
    record_encoded_ = _other.record_encoded_;
    return *this;
  }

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
      return from_trusted_bytes(_bytes, false);
    }
    std::vector<std::byte> normalized;
    normalized.reserve(_bytes.size());
    native::internal::write_node_to_buf(doc, doc.root, normalized,
                                        native::WriteOptions{});
    return from_trusted_bytes(std::move(normalized), false);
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
                                const bool _record_encoded = false) noexcept {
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
    if (_bytes.size() <= kInlineCap) [[likely]] {
      return Raw(_bytes.data(), _bytes.size(), _record_encoded);
    }
    return Raw(std::vector<std::byte>(_bytes.begin(), _bytes.end()),
               _record_encoded);
  }

  /// Overwrites this `Raw` in-place from pre-validated bytes without creating
  /// an extra temporary allocation for non-aliasing inputs. Self-assignment
  /// (`assign_trusted_bytes(raw.bytes())`) and nested subspans aliasing this
  /// `Raw`'s inline or heap storage are handled safely.
  void assign_trusted_bytes(const std::span<const std::byte> _bytes,
                            const bool _record_encoded = false) {
    if (_bytes.empty()) {
      inline_buf_[0] = std::byte{0xc0};
      inline_len_ = 1U;
      is_inline_ = true;
      record_encoded_ = false;
      return;
    }
    if (_bytes.size() <= kInlineCap) [[likely]] {
      std::memmove(inline_buf_, _bytes.data(), _bytes.size());
      inline_len_ = static_cast<std::uint8_t>(_bytes.size());
      is_inline_ = true;
      record_encoded_ = _record_encoded;
      return;
    }
    const auto* const src_begin = _bytes.data();
    const auto* const src_end = src_begin + _bytes.size();
    const auto* const heap_begin = heap_.data();
    const auto* const heap_cap_end = heap_begin + heap_.capacity();
    constexpr std::less<const std::byte*> ptr_lt{};
    if (heap_begin != nullptr && ptr_lt(src_begin, heap_cap_end) &&
        ptr_lt(heap_begin, src_end)) [[unlikely]] {
      if (src_begin != heap_begin || _bytes.size() != heap_.size()) {
        std::vector<std::byte> staged(src_begin, src_end);
        heap_ = std::move(staged);
      }
    } else {
      heap_.assign(src_begin, src_end);
    }
    inline_len_ = 0U;
    is_inline_ = false;
    record_encoded_ = _record_encoded;
  }

  /// Returns a borrowed view of the stored MessagePack bytes without copying
  /// or allocating. Stable across all `const` calls (including `vec()`).
  std::span<const std::byte> bytes() const noexcept {
    return is_inline_ ? std::span<const std::byte>(inline_buf_, inline_len_)
                      : std::span<const std::byte>(heap_.data(), heap_.size());
  }

  /// Returns an owning copy of the stored MessagePack bytes. Race-free on
  /// `const` instances; use `bytes()` for zero-copy borrowing.
  std::vector<std::byte> vec() const {
    const auto sp = bytes();
    return std::vector<std::byte>(sp.begin(), sp.end());
  }

  std::size_t size() const noexcept {
    return is_inline_ ? static_cast<std::size_t>(inline_len_) : heap_.size();
  }

  bool is_nil() const noexcept {
    const auto sp = bytes();
    return sp.size() == 1U && std::to_integer<std::uint8_t>(sp[0]) == 0xc0U;
  }

  bool is_map() const noexcept {
    const auto sp = bytes();
    if (sp.empty()) return false;
    const auto b0 = std::to_integer<std::uint8_t>(sp[0]);
    if ((b0 & 0xf0U) == 0x80U || b0 == 0xdeU || b0 == 0xdfU) return true;
    if ((b0 == 0xd4U || b0 == 0xd5U) && sp.size() >= 3U &&
        std::to_integer<std::uint8_t>(sp[1]) == 0x72U) {
      return true;
    }
    return false;
  }

  bool is_empty_map() const noexcept {
    const auto sp = bytes();
    if (sp.empty()) return false;
    const auto b0 = std::to_integer<std::uint8_t>(sp[0]);
    if (b0 == 0x80U && sp.size() == 1U) return true;
    if (b0 == 0xdeU && sp.size() == 3U &&
        std::to_integer<std::uint8_t>(sp[1]) == 0U &&
        std::to_integer<std::uint8_t>(sp[2]) == 0U) {
      return true;
    }
    if (b0 == 0xdfU && sp.size() == 5U &&
        std::to_integer<std::uint8_t>(sp[1]) == 0U &&
        std::to_integer<std::uint8_t>(sp[2]) == 0U &&
        std::to_integer<std::uint8_t>(sp[3]) == 0U &&
        std::to_integer<std::uint8_t>(sp[4]) == 0U) {
      return true;
    }
    if (b0 == 0xd4U && sp.size() == 4U &&
        std::to_integer<std::uint8_t>(sp[1]) == 0x72U &&
        std::to_integer<std::uint8_t>(sp[3]) == 0x90U) {
      return true;
    }
    return false;
  }

  bool is_array() const noexcept {
    const auto sp = bytes();
    if (sp.empty()) return false;
    const auto b0 = std::to_integer<std::uint8_t>(sp[0]);
    return (b0 & 0xf0U) == 0x90U || b0 == 0xdcU || b0 == 0xddU;
  }

  bool is_record_encoded() const noexcept { return record_encoded_; }

  bool operator==(const Raw& _other) const noexcept {
    const auto a = bytes();
    const auto b = _other.bytes();
    return a.size() == b.size() &&
           (a.empty() || std::memcmp(a.data(), b.data(), a.size()) == 0);
  }

  static Result<Raw> from_native_msgpack_obj(
      const native::Reader::InputVarType& _var) noexcept {
    if (!_var.doc) return Raw();
    const auto& doc = *_var.doc;
    const auto& n = doc.node(_var.idx);
    if (!doc.used_records && n.kind != native::internal::NodeKind::Undefined) {
      return from_trusted_bytes(doc.raw_slice(n), false);
    }
    std::vector<std::byte> out;
    native::internal::write_node_to_buf(doc, _var.idx, out,
                                        native::WriteOptions{});
    return from_trusted_bytes(std::move(out), false);
  }

  Result<Generic> to_generic(
      const native::ReadOptions& _opts = {}) const noexcept {
    native::internal::MsgPackDoc doc;
    if (auto err = native::internal::parse_doc(bytes(), _opts, doc, true)) {
      return error(std::move(*err));
    }
    return native::internal::node_to_generic(doc, doc.root);
  }

  static Result<Raw> from_generic(
      const Generic& _g, const native::WriteOptions& _opts = {}) noexcept {
    std::vector<std::byte> out;
    native::internal::write_generic_to_buf(_g, out, _opts);
    return from_trusted_bytes(std::move(out), _opts.msgpackr_records);
  }

 private:
  Raw(std::vector<std::byte> _bytes, const bool _record_encoded) noexcept
      : heap_(std::move(_bytes)),
        inline_len_(0U),
        is_inline_(false),
        record_encoded_(_record_encoded) {}

  Raw(const std::byte* _ptr, const std::size_t _len,
      const bool _record_encoded) noexcept
      : inline_len_(static_cast<std::uint8_t>(_len)),
        is_inline_(true),
        record_encoded_(_record_encoded) {
    std::memcpy(inline_buf_, _ptr, _len);
  }

  std::vector<std::byte> heap_{};
  std::byte inline_buf_[kInlineCap]{};
  std::uint8_t inline_len_ = 1U;
  bool is_inline_ = true;
  bool record_encoded_ = false;
};

namespace native {

/// Lightweight non-owning output handle for `DirectCodec<T>::write`, backed
/// exclusively by `reflectcpp_native_msgpack_write` (never pulls in DOM
/// `Writer` or `reflectcpp_native_msgpack_legacy`).
class DirectWriter {
 public:
  explicit DirectWriter(internal::DirectMsgPackBuf& _buf) noexcept
      : buf_(_buf) {}

  bool msgpackr_records() const noexcept { return buf_.msgpackr_records; }

  void write_nil() { buf_.write_nil(); }
  void write_bool(const bool _v) { buf_.write_bool(_v); }
  void write_int(const std::int64_t _v) { buf_.write_int(_v); }
  void write_uint(const std::uint64_t _v) { buf_.write_uint(_v); }
  void write_float32(const float _v) { buf_.write_float32(_v); }
  void write_float64(const double _v) { buf_.write_float64(_v); }
  void write_str(const std::string_view _s) {
    buf_.write_str(_s.data(), _s.size());
  }
  void write_bin(const std::span<const std::byte> _b) {
    buf_.write_bin(_b.data(), _b.size());
  }
  void write_array_header(const std::size_t _n) { buf_.write_array_header(_n); }
  void write_map_header(const std::size_t _n) { buf_.write_map_header(_n); }
  void write_record_prefix(const std::size_t _field_count) {
    buf_.write_record_prefix(_field_count);
  }
  void write_raw_bytes(const std::span<const std::byte> _bytes,
                       const bool _is_record_encoded = false) {
    buf_.write_raw_bytes(_bytes.data(), _bytes.size(), _is_record_encoded);
  }
  void write_raw(const Raw& _raw) {
    const auto sp = _raw.bytes();
    buf_.write_raw_bytes(sp.data(), sp.size(), _raw.is_record_encoded());
  }
  void write_generic(const Generic& _g) { buf_.write_generic(_g); }

 private:
  internal::DirectMsgPackBuf& buf_;
};

/// Optional customization point allowing user types (such as dual-codec opaque
/// wrappers) to participate directly in the zero-DOM `DirectMsgPack` fast path
/// without falling back to `Reader`/`Writer` DOM parsing or linking
/// `reflectcpp_native_msgpack_legacy`.
///
/// Specialize for `T` with `static constexpr bool enabled = true;` and any
/// combination of:
/// - `static Result<T> from_raw(rfl::msgpack::Raw&& _raw) noexcept;`
/// - `static void write(const T& _val, DirectWriter& _out);`
/// - Optional `static constexpr bool may_contain_enum = false;` (defaults to
///   `false` when `enabled == true`, letting enclosing DTOs strip enum-only
///   processors).
/// - Optional `static bool is_empty(const T& _val) noexcept;`
template <class T>
struct DirectCodec {
  static constexpr bool enabled = false;
};

}  // namespace native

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
  requires AreReaderAndWriter<msgpack::native::Reader, msgpack::native::Writer,
                              Generic>
struct Parser<msgpack::native::Reader, msgpack::native::Writer, Generic,
              ProcessorsType> {
 public:
  using InputVarType = typename msgpack::native::Reader::InputVarType;
  using ParentType = Parent<msgpack::native::Writer>;

  static Result<Generic> read(const msgpack::native::Reader&,
                              const InputVarType& _var) noexcept {
    if (!_var.doc) return Generic{};
    return msgpack::native::internal::node_to_generic(*_var.doc, _var.idx);
  }

  template <class P>
  static void write(const msgpack::native::Writer& _w, const Generic& _g,
                    const P& _parent) {
    using Type = std::remove_cvref_t<P>;
    if constexpr (std::is_same_v<Type, typename ParentType::Array>) {
      _w.add_generic_to_array(_g, _parent.arr_);
    } else if constexpr (std::is_same_v<Type, typename ParentType::Object>) {
      _w.add_generic_to_object(_parent.name_, _g, _parent.obj_);
    } else if constexpr (std::is_same_v<Type, typename ParentType::Root>) {
      _w.generic_as_root(_g);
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
