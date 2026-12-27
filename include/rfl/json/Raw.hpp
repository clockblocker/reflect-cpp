#ifndef RFL_JSON_RAW_HPP_
#define RFL_JSON_RAW_HPP_

#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../SchemaOverride.hpp"
#include "../common.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "../parsing/AreReaderAndWriter.hpp"
#include "../parsing/Parent.hpp"
#include "../parsing/Parser_base.hpp"
#include "../parsing/detail/DuplicateKeySet.hpp"
#include "../parsing/schemaful/IsSchemafulReader.hpp"
#include "../parsing/schemaful/IsSchemafulWriter.hpp"
#include "../parsing/supports_attributes.hpp"
#include "Reader.hpp"
#include "Writer.hpp"
#include "internal/DirectJsonUtf8.hpp"

namespace rfl {
#ifndef RFL_GENERIC_HPP_
class RFL_API Generic;
#endif
namespace bson {
#ifndef RFL_BSON_WRITER_HPP_
class RFL_API Writer;
#endif
}  // namespace bson
namespace cbor {
#ifndef RFL_CBOR_WRITER_HPP_
class RFL_API Writer;
#endif
}  // namespace cbor
namespace env {
#ifndef RFL_ENV_WRITER_HPP_
class RFL_API Writer;
#endif
}  // namespace env
namespace flexbuf {
#ifndef FLEXBUF_WRITER_HPP_
struct RFL_API Writer;
#endif
}  // namespace flexbuf
namespace msgpack {
#ifndef RFL_MSGPACK_WRITER_HPP_
class RFL_API Writer;
#endif
}  // namespace msgpack
namespace toml {
#ifndef RFL_TOML_WRITER_HPP_
class RFL_API Writer;
#endif
}  // namespace toml
namespace ubjson {
#ifndef RFL_UBJSON_WRITER_HPP_
class RFL_API Writer;
#endif
}  // namespace ubjson
namespace yaml {
#ifndef RFL_YAML_WRITER_HPP_
class RFL_API Writer;
#endif
}  // namespace yaml
}  // namespace rfl

namespace rfl::json {

/// Holds a raw JSON value for zero-DOM passthrough serialization and
/// deserialization without converting into intermediate C++ structures.
///
/// - Writing emits the stored JSON text verbatim into `rfl::json::Writer` on
///   the compact default path without re-parsing, and reformats/escapes it in
///   a single streaming pass when `WriteFlags` (`pretty`, `pretty_two_spaces`,
///   `escape_unicode`, `escape_slashes`) are active.
/// - Reading captures Pass-1-validated raw JSON slices directly from
///   `rfl::json::detail::Token` (`HasRawJsonSlice`), canonicalizing
///   non-canonical whitespace, escapes, and floats zero-DOM while preserving
///   arbitrary RFC 8259 integers verbatim and strictly rejecting non-standard
///   `NaN` / `Infinity` values.
/// - Self-describing non-schemaful formats (such as `rfl::msgpack`) stream
///   zero-DOM between `rfl::json::Raw` and the target format without building
///   an intermediate `rfl::Generic` DOM.
class RFL_API Raw {
 public:
  Raw() = default;

  /// Validates that `_str` contains a single strict RFC 8259 JSON value and
  /// constructs a `Raw` holding `_str` verbatim.
  static Result<Raw> from_string(std::string_view _str);

  /// Constructs a `Raw` from pre-validated JSON text without re-parsing.
  /// Empty input becomes `"null"`. Caller must guarantee `_value` is valid
  /// RFC 8259 JSON with no embedded NUL bytes.
  static Raw from_trusted_string(const std::string_view _value) {
    return Raw(_value.empty() ? std::string("null") : std::string(_value));
  }

  template <class T>
    requires std::is_same_v<T, std::string>
  static Raw from_trusted_string(T&& _value) {
    return Raw(_value.empty() ? std::string("null") : std::move(_value));
  }

  const std::string& str() const noexcept { return value_; }

  const std::string& value() const noexcept { return value_; }

  const std::string& get() const noexcept { return value_; }

  const std::string& operator*() const noexcept { return value_; }

  const std::string& operator()() const noexcept { return value_; }

  const char* c_str() const noexcept { return value_.c_str(); }

  bool operator==(const Raw&) const = default;

  /// Captures a raw JSON token from `rfl::json::Reader` (Pass-1-validated
  /// zero-DOM slice), canonicalizing whitespace/escapes/floats zero-DOM and
  /// strictly rejecting non-finite numbers.
  static Result<Raw> from_json_obj(const Reader::InputVarType& _var);

  /// Parses the stored raw JSON text into an `rfl::Generic`.
  Result<Generic> to_generic() const;

  /// Serializes an `rfl::Generic` into an `rfl::json::Raw`.
  static Result<Raw> from_generic(const Generic& _g);

 private:
  explicit Raw(std::string _value) : value_(std::move(_value)) {}

  std::string value_{"null"};
};

}  // namespace rfl::json

namespace rfl {

/// Codec-free schema customization for `rfl::json::Raw` (emits `Type::Any{}`
/// without pulling `parsing/schema/Type.hpp`, `Ref.hpp`, or `Generic.hpp`
/// into base `<rfl/json.hpp>` TUs).
template <>
struct SchemaOverride<json::Raw> {
  static constexpr bool enabled = true;

  template <class ProcessorsType, class DefsMap>
  static typename DefsMap::mapped_type to_schema(DefsMap*) {
    using SchemaType = typename DefsMap::mapped_type;
    return SchemaType{typename SchemaType::Any{}};
  }

  template <class RawT = json::Raw>
  static auto to_default_generic(const RawT& _raw) {
    auto res = _raw.to_generic();
    using GenericT = std::remove_cvref_t<decltype(*res)>;
    return res ? std::move(*res) : GenericT{};
  }
};

}  // namespace rfl

namespace rfl::parsing {

namespace detail {

template <class R>
concept HasRawJsonSlice = requires(const typename R::InputVarType& v) {
  { v.raw_json_slice() } -> std::same_as<std::string_view>;
};

/// Streaming zero-DOM sink adapting `rfl::json::Writer` to format readers
/// that expose `visit_json_value(var, sink)` (e.g. `rfl::msgpack::Reader`).
struct RawJsonArraySink;
struct RawJsonObjectSink;

template <class ParentT>
struct RawJsonWriterSink {
  const json::Writer* w;
  ParentT parent;

  std::optional<Error> on_null() {
    Parent<json::Writer>::add_null(*w, parent);
    return std::nullopt;
  }

  std::optional<Error> on_bool(const bool _v) {
    Parent<json::Writer>::add_value(*w, _v, parent);
    return std::nullopt;
  }

  std::optional<Error> on_uint64(const std::uint64_t _v) {
    Parent<json::Writer>::add_value(*w, _v, parent);
    return std::nullopt;
  }

  std::optional<Error> on_int64(const std::int64_t _v) {
    Parent<json::Writer>::add_value(*w, _v, parent);
    return std::nullopt;
  }

  std::optional<Error> on_double(const double _v) {
    if (!std::isfinite(_v)) {
      return Error(
          "Cannot convert non-finite floating-point value to rfl::json::Raw.");
    }
    Parent<json::Writer>::add_value(*w, _v, parent);
    return std::nullopt;
  }

  std::optional<Error> on_string(const std::string_view _v) {
#if !RFL_HAS_EXCEPTIONS
    if (!json::internal::utf8_simd::validate_utf8(_v.data(), _v.size())) {
      return Error("Invalid UTF-8 in string for rfl::json::Raw.");
    }
#endif
    Parent<json::Writer>::add_value(*w, _v, parent);
    return std::nullopt;
  }

  RawJsonArraySink begin_array(std::size_t _n);
  std::optional<Error> end_array(RawJsonArraySink& _arr);

  RawJsonObjectSink begin_object(std::size_t _n);
  std::optional<Error> end_object(RawJsonObjectSink& _obj);
};

struct RawJsonArraySink {
  const json::Writer* w;
  typename json::Writer::OutputArrayType arr;

  std::optional<Error> on_null() {
    w->add_null_to_array(&arr);
    return std::nullopt;
  }
  std::optional<Error> on_bool(const bool _v) {
    w->add_value_to_array(_v, &arr);
    return std::nullopt;
  }
  std::optional<Error> on_uint64(const std::uint64_t _v) {
    w->add_value_to_array(_v, &arr);
    return std::nullopt;
  }
  std::optional<Error> on_int64(const std::int64_t _v) {
    w->add_value_to_array(_v, &arr);
    return std::nullopt;
  }
  std::optional<Error> on_double(const double _v) {
    if (!std::isfinite(_v)) {
      return Error(
          "Cannot convert non-finite floating-point value to rfl::json::Raw.");
    }
    w->add_value_to_array(_v, &arr);
    return std::nullopt;
  }
  std::optional<Error> on_string(const std::string_view _v) {
#if !RFL_HAS_EXCEPTIONS
    if (!json::internal::utf8_simd::validate_utf8(_v.data(), _v.size())) {
      return Error("Invalid UTF-8 in string for rfl::json::Raw.");
    }
#endif
    w->add_value_to_array(_v, &arr);
    return std::nullopt;
  }
  RawJsonArraySink begin_array(const std::size_t _n) {
    return RawJsonArraySink{w, w->add_array_to_array(_n, &arr)};
  }
  std::optional<Error> end_array(RawJsonArraySink& _child) {
    w->end_array(&_child.arr);
    return std::nullopt;
  }
  RawJsonObjectSink begin_object(std::size_t _n);
  std::optional<Error> end_object(RawJsonObjectSink& _child);
};

struct RawJsonObjectSink {
  const json::Writer* w;
  typename json::Writer::OutputObjectType obj;

  /// Validates UTF-8 for `_key`. When exceptions are enabled, callers emit the
  /// field via `field(_key)` (whose `json::Writer` validates UTF-8 and throws
  /// on invalid bytes).
  std::optional<Error> validate_key(const std::string_view _key) const {
#if !RFL_HAS_EXCEPTIONS
    if (!json::internal::utf8_simd::validate_utf8(_key.data(), _key.size())) {
      return Error("Invalid UTF-8 in object key for rfl::json::Raw.");
    }
#else
    (void)_key;
#endif
    return std::nullopt;
  }

  RawJsonWriterSink<typename Parent<json::Writer>::Object> field(
      const std::string_view _key) {
    return RawJsonWriterSink<typename Parent<json::Writer>::Object>{
        w, typename Parent<json::Writer>::Object{_key, &obj}};
  }
};

template <class ParentT>
inline RawJsonArraySink RawJsonWriterSink<ParentT>::begin_array(
    const std::size_t _n) {
  return RawJsonArraySink{w, Parent<json::Writer>::add_array(*w, _n, parent)};
}

template <class ParentT>
inline std::optional<Error> RawJsonWriterSink<ParentT>::end_array(
    RawJsonArraySink& _arr) {
  w->end_array(&_arr.arr);
  return std::nullopt;
}

template <class ParentT>
inline RawJsonObjectSink RawJsonWriterSink<ParentT>::begin_object(
    const std::size_t _n) {
  return RawJsonObjectSink{w, Parent<json::Writer>::add_object(*w, _n, parent)};
}

template <class ParentT>
inline std::optional<Error> RawJsonWriterSink<ParentT>::end_object(
    RawJsonObjectSink& _obj) {
  w->end_object(&_obj.obj);
  return std::nullopt;
}

inline RawJsonObjectSink RawJsonArraySink::begin_object(const std::size_t _n) {
  return RawJsonObjectSink{w, w->add_object_to_array(_n, &arr)};
}

inline std::optional<Error> RawJsonArraySink::end_object(
    RawJsonObjectSink& _child) {
  w->end_object(&_child.obj);
  return std::nullopt;
}

/// True when `W` natively preserves full 64-bit unsigned integers (`> INT64_MAX`)
/// without compile failure or silent signed wraparound. Custom writers may opt
/// in via `static constexpr bool kSupportsUint64 = true;`.
template <class W>
inline constexpr bool writer_supports_uint64_v = []() consteval {
  using U = std::remove_cvref_t<W>;
  if constexpr (requires { U::kSupportsUint64; }) {
    return static_cast<bool>(U::kSupportsUint64);
  } else {
    return std::is_same_v<U, json::Writer> ||
           std::is_same_v<U, msgpack::Writer> ||
           std::is_same_v<U, cbor::Writer> || std::is_same_v<U, yaml::Writer> ||
           std::is_same_v<U, env::Writer>;
  }
}();

/// True when `W::value_as_root` accepts scalar root values without failing
/// compilation (`toml::Writer`, `bson::Writer`, and `env::Writer` disallow
/// scalar roots via `static_assert`).
template <class W>
inline constexpr bool writer_allows_root_scalar_v = []() consteval {
  using U = std::remove_cvref_t<W>;
  if constexpr (requires { U::kAllowsRootScalar; }) {
    return static_cast<bool>(U::kAllowsRootScalar);
  } else {
    return !std::is_same_v<U, toml::Writer> &&
           !std::is_same_v<U, bson::Writer> && !std::is_same_v<U, env::Writer>;
  }
}();

/// True when `W::array_as_root` is defined (`toml::Writer` only permits root
/// tables).
template <class W>
inline constexpr bool writer_allows_root_array_v = []() consteval {
  using U = std::remove_cvref_t<W>;
  if constexpr (requires { U::kAllowsRootArray; }) {
    return static_cast<bool>(U::kAllowsRootArray);
  } else {
    return !std::is_same_v<U, toml::Writer>;
  }
}();

/// True when `W::null_as_root` is permitted (`env::Writer` disallows root null
/// via `static_assert`).
template <class W>
inline constexpr bool writer_allows_root_null_v = []() consteval {
  using U = std::remove_cvref_t<W>;
  if constexpr (requires { U::kAllowsRootNull; }) {
    return static_cast<bool>(U::kAllowsRootNull);
  } else {
    return !std::is_same_v<U, env::Writer>;
  }
}();

/// True when `W` requires NUL-terminated C-string object keys (such as
/// `flexbuf::Writer`, which forwards `_name.data()` to `flexbuffers::Builder`).
/// Length-aware writers default to `false` and pay zero key-copy overhead.
/// Custom C-string-key writers may opt in via
/// `static constexpr bool kRequiresNulTerminatedKeys = true;`.
template <class W>
inline constexpr bool writer_requires_nul_terminated_keys_v = []() consteval {
  using U = std::remove_cvref_t<W>;
  if constexpr (requires { U::kRequiresNulTerminatedKeys; }) {
    return static_cast<bool>(U::kRequiresNulTerminatedKeys);
  } else {
    return std::is_same_v<U, flexbuf::Writer>;
  }
}();

/// True when `W` cannot represent embedded NUL bytes inside object keys
/// (`flexbuf::Writer`, `bson::Writer`, `env::Writer`, or custom writers setting
/// `static constexpr bool kForbidsEmbeddedNulKeys = true;`). Length-aware
/// writers default to `false` and pay zero embedded-NUL scan overhead.
template <class W>
inline constexpr bool writer_forbids_embedded_nul_keys_v = []() consteval {
  using U = std::remove_cvref_t<W>;
  if constexpr (requires { U::kForbidsEmbeddedNulKeys; }) {
    return static_cast<bool>(U::kForbidsEmbeddedNulKeys) ||
           writer_requires_nul_terminated_keys_v<U>;
  } else {
    return writer_requires_nul_terminated_keys_v<U> ||
           std::is_same_v<U, bson::Writer> || std::is_same_v<U, env::Writer>;
  }
}();

template <class W, class ParentT, class T>
void emit_raw_scalar_to_writer(const W& _w, const T& _val,
                               const ParentT& _parent) {
  using P = Parent<W>;
  if constexpr (std::is_same_v<std::remove_cvref_t<ParentT>, typename P::Root> &&
                !writer_allows_root_scalar_v<W>) {
    (void)_w;
    (void)_val;
    (void)_parent;
    RFL_THROW_OR_ABORT(std::runtime_error(
        "Cannot serialize a scalar rfl::json::Raw value as the root element "
        "for this writer."));
  } else {
    P::add_value(_w, _val, _parent);
  }
}

/// Zero-DOM streaming writer from validated JSON `Token` directly into any
/// self-describing non-JSON `Writer` (`msgpack::Writer`, `cbor::Writer`,
/// `yaml::Writer`, `bson::Writer`, `toml::Writer`, `ubjson::Writer`,
/// `flexbuf::Writer`, etc.), passing exact `Token::count` for counted
/// maps/arrays, preserving exact 64-bit unsigned integers on capable writers,
/// and raising an explicit error instead of wrapping or rounding `> INT64_MAX`
/// on signed-64-only writers.
template <class W, class ParentT>
void stream_json_token_to_writer(const W& _w, const json::detail::Token& _tok,
                                 const ParentT& _parent) {
  using P = Parent<W>;
  if (_tok.is_null()) {
    if constexpr (std::is_same_v<std::remove_cvref_t<ParentT>,
                                 typename P::Root> &&
                  !writer_allows_root_null_v<W>) {
      RFL_THROW_OR_ABORT(std::runtime_error(
          "Cannot serialize a null rfl::json::Raw value as the root element "
          "for this writer."));
    } else {
      P::add_null(_w, _parent);
    }
  } else if (_tok.is_object()) {
    auto obj = P::add_object(_w, _tok.count, _parent);
    json::detail::ObjectCursor cur(_tok);
    std::string_view key;
    json::detail::Token val;
    if constexpr (writer_requires_nul_terminated_keys_v<W>) {
      std::string key_buf;
      while (cur.next(key, val)) {
        if (key.find('\0') != std::string_view::npos) {
          RFL_THROW_OR_ABORT(std::runtime_error(
              "Cannot serialize an rfl::json::Raw object key containing an "
              "embedded NUL byte for this writer."));
        }
        key_buf.assign(key.data(), key.size());
        stream_json_token_to_writer(
            _w, val, typename P::Object{std::string_view(key_buf), &obj});
      }
    } else if constexpr (writer_forbids_embedded_nul_keys_v<W>) {
      while (cur.next(key, val)) {
        if (key.find('\0') != std::string_view::npos) {
          RFL_THROW_OR_ABORT(std::runtime_error(
              "Cannot serialize an rfl::json::Raw object key containing an "
              "embedded NUL byte for this writer."));
        }
        stream_json_token_to_writer(_w, val, typename P::Object{key, &obj});
      }
    } else {
      while (cur.next(key, val)) {
        stream_json_token_to_writer(_w, val, typename P::Object{key, &obj});
      }
    }
    _w.end_object(&obj);
  } else if (_tok.is_array()) {
    if constexpr (std::is_same_v<std::remove_cvref_t<ParentT>,
                                 typename P::Root> &&
                  !writer_allows_root_array_v<W>) {
      RFL_THROW_OR_ABORT(std::runtime_error(
          "Cannot serialize an array rfl::json::Raw value as the root element "
          "for this writer."));
    } else {
      auto arr = P::add_array(_w, _tok.count, _parent);
      json::detail::ArrayCursor cur(_tok);
      json::detail::Token item;
      while (cur.next(item)) {
        stream_json_token_to_writer(_w, item, typename P::Array{&arr});
      }
      _w.end_array(&arr);
    }
  } else if (_tok.bytes.starts_with('"')) {
    std::string_view sv;
    if (_tok.try_clean_string_view(sv)) [[likely]] {
      if constexpr (requires { requires W::kDirectStringViewWrite; }) {
        emit_raw_scalar_to_writer(_w, sv, _parent);
      } else {
        emit_raw_scalar_to_writer(_w, std::string(sv), _parent);
      }
      return;
    }
    auto s = _tok.string();
    if (!s) {
      RFL_THROW_OR_ABORT(std::runtime_error(s.error().what()));
    }
    if constexpr (requires { requires W::kDirectStringViewWrite; }) {
      emit_raw_scalar_to_writer(_w, std::string_view(*s), _parent);
    } else {
      emit_raw_scalar_to_writer(_w, *s, _parent);
    }
  } else if (_tok.bytes == "true") {
    emit_raw_scalar_to_writer(_w, true, _parent);
  } else if (_tok.bytes == "false") {
    emit_raw_scalar_to_writer(_w, false, _parent);
  } else if (_tok.is_integer()) {
    auto iv = _tok.integer();
    if (iv) {
      constexpr auto kMaxI64 = static_cast<std::uint64_t>(
          (std::numeric_limits<std::int64_t>::max)());
      if (!iv->negative) {
        if (iv->magnitude <= kMaxI64) {
          emit_raw_scalar_to_writer(
              _w, static_cast<std::int64_t>(iv->magnitude), _parent);
        } else if constexpr (writer_supports_uint64_v<W>) {
          emit_raw_scalar_to_writer(_w, iv->magnitude, _parent);
        } else {
          RFL_THROW_OR_ABORT(std::runtime_error(
              "Cannot serialize unsigned 64-bit integer greater than "
              "INT64_MAX from rfl::json::Raw into a signed-64-only writer."));
        }
        return;
      }
      if (iv->magnitude <= kMaxI64) {
        emit_raw_scalar_to_writer(
            _w, -static_cast<std::int64_t>(iv->magnitude), _parent);
        return;
      }
      if (iv->magnitude == kMaxI64 + 1ULL) {
        emit_raw_scalar_to_writer(
            _w, (std::numeric_limits<std::int64_t>::min)(), _parent);
        return;
      }
    }
    auto dv = _tok.real();
    if (!dv) {
      RFL_THROW_OR_ABORT(std::runtime_error(dv.error().what()));
    }
    emit_raw_scalar_to_writer(_w, *dv, _parent);
  } else {
    auto dv = _tok.real();
    if (!dv) {
      RFL_THROW_OR_ABORT(std::runtime_error(dv.error().what()));
    }
    emit_raw_scalar_to_writer(_w, *dv, _parent);
  }
}

/// Iterative zero-DOM duplicate-key verifier invoked only when
/// `rfl::NoDuplicateKeys` is active on `Parser<json::Reader, json::Writer,
/// json::Raw, P>`.
inline std::optional<Error> check_raw_json_no_duplicate_keys(
    const json::detail::Token& _root) {
  if (!_root.is_object() && !_root.is_array()) {
    return std::nullopt;
  }
  if (!_root.scanned) {
    json::detail::BoundaryBuf bounds;
    auto parsed =
        json::detail::scan_with_depth(_root.bytes, bounds, _root.flags, 1024U);
    if (!parsed) {
      return std::nullopt;
    }
    return check_raw_json_no_duplicate_keys(*parsed);
  }
  struct Frame {
    bool is_object = false;
    std::optional<json::detail::ObjectCursor> obj_cur;
    std::optional<json::detail::ArrayCursor> arr_cur;
    DuplicateKeySet seen_keys;
    explicit Frame(const json::detail::Token& _tok, const bool _obj)
        : is_object(_obj) {
      if (_obj) {
        obj_cur.emplace(_tok);
      } else {
        arr_cur.emplace(_tok);
      }
    }
  };
  std::vector<Frame> stack;
  stack.reserve(16U);
  stack.emplace_back(_root, _root.is_object());
  while (!stack.empty()) {
    auto& top = stack.back();
    if (top.is_object) {
      std::string_view key;
      json::detail::Token val;
      if (top.obj_cur->next(key, val)) {
        if (!top.seen_keys.insert(key)) [[unlikely]] {
          return Error("Duplicate key '" + std::string(key) + "'.");
        }
        if (val.is_object() || val.is_array()) {
          stack.emplace_back(val, val.is_object());
        }
      } else {
        stack.pop_back();
      }
    } else {
      json::detail::Token item;
      if (top.arr_cur->next(item)) {
        if (item.is_object() || item.is_array()) {
          stack.emplace_back(item, item.is_object());
        }
      } else {
        stack.pop_back();
      }
    }
  }
  return std::nullopt;
}

/// Iterative container-only nesting-depth verifier for `from_generic<Raw,
/// MaxDepth<N>>` using `R`'s zero-copy PullReader cursors (so `<rfl/json.hpp>`
/// stays free of `Generic.hpp` and `<variant>`).
template <class R>
std::optional<Error> check_generic_max_depth(
    const typename R::InputVarType& _root, const std::size_t _start_depth,
    const std::size_t _max_depth) {
  struct Frame {
    typename R::InputVarType var;
    std::size_t depth;
  };
  std::vector<Frame> stack;
  stack.reserve(16U);
  stack.push_back(Frame{_root, _start_depth});
  while (!stack.empty()) {
    const Frame cur = stack.back();
    stack.pop_back();
    if (!cur.var.node) {
      continue;
    }
    if (cur.var.is_array()) {
      if (cur.depth >= _max_depth) {
        return Error("Maximum nesting depth of " + std::to_string(_max_depth) +
                     " exceeded.");
      }
      typename R::InputArrayType arr(cur.var);
      typename R::InputVarType item;
      while (arr.next(item)) {
        stack.push_back(Frame{item, cur.depth + 1U});
      }
    } else if (cur.var.is_object()) {
      if (cur.depth >= _max_depth) {
        return Error("Maximum nesting depth of " + std::to_string(_max_depth) +
                     " exceeded.");
      }
      typename R::InputObjectType obj(cur.var);
      std::string_view key;
      typename R::InputVarType item;
      while (obj.next(key, item)) {
        stack.push_back(Frame{item, cur.depth + 1U});
      }
    }
  }
  return std::nullopt;
}

}  // namespace detail

template <class ProcessorsType>
  requires AreReaderAndWriter<json::Reader, json::Writer, json::Raw>
struct Parser<json::Reader, json::Writer, json::Raw, ProcessorsType> {
 public:
  using InputVarType = typename json::Reader::InputVarType;
  using ParentType = Parent<json::Writer>;

  static Result<json::Raw> read(const json::Reader&,
                                const InputVarType& _var) {
    static_assert(detail::HasRawJsonSlice<json::Reader>);
    if constexpr (internal::no_duplicate_keys_v<ProcessorsType>) {
      if (auto err = detail::check_raw_json_no_duplicate_keys(_var)) {
        return error(std::move(*err));
      }
    }
    return json::Raw::from_json_obj(_var);
  }

  template <class P>
  static void write(const json::Writer& _w, const json::Raw& _raw,
                    const P& _parent) {
    ParentType::add_raw_json(_w, _raw.str(), _parent);
  }

  template <class DefsMap>
  static typename DefsMap::mapped_type to_schema(DefsMap* _definitions) {
    return SchemaOverride<json::Raw>::template to_schema<ProcessorsType>(
        _definitions);
  }
};

template <class R, class W, class ProcessorsType>
  requires AreReaderAndWriter<R, W, json::Raw>
struct Parser<R, W, json::Raw, ProcessorsType> {
  static_assert(
      !schemaful::IsSchemafulReader<R> && !schemaful::IsSchemafulWriter<W> &&
          !supports_attributes<std::remove_cvref_t<W>>,
      "rfl::json::Raw requires a self-describing format (not schemaful or "
      "XML).");

 public:
  using InputVarType = typename R::InputVarType;

  static Result<json::Raw> read(const R& _r, const InputVarType& _var) {
    static_assert(!internal::no_duplicate_keys_v<ProcessorsType> ||
                      internal::reader_supports_no_duplicate_keys_v<R>,
                  "rfl::NoDuplicateKeys is not supported by this reader.");
    if constexpr (requires {
                    _var.node;
                    requires std::is_same_v<
                        std::remove_cv_t<
                            std::remove_pointer_t<decltype(_var.node)>>,
                        Generic>;
                  }) {
      if (!_var.node) {
        return json::Raw();
      }
      if constexpr (internal::max_depth_v<ProcessorsType> > 0U) {
        if (auto err = detail::check_generic_max_depth<R>(
                _var, internal::current_parse_depth(),
                internal::max_depth_v<ProcessorsType>)) {
          return error(std::move(*err));
        }
      }
      return json::Raw::from_generic(*_var.node);
    } else if constexpr (requires(detail::RawJsonWriterSink<
                                  Parent<json::Writer>::Root>& s) {
                           _r.visit_json_value(_var, s);
                         }) {
      using RootSink = detail::RawJsonWriterSink<Parent<json::Writer>::Root>;
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        json::Writer w(json::write_default);
        RootSink sink{&w, Parent<json::Writer>::Root{}};
        if constexpr (internal::max_depth_v<ProcessorsType> > 0U &&
                      requires(RootSink& s) {
                        _r.visit_json_value(_var, s, std::size_t{},
                                            std::size_t{});
                      }) {
          if (auto err = _r.visit_json_value(
                  _var, sink, internal::current_parse_depth(),
                  internal::max_depth_v<ProcessorsType>)) {
            return error(std::move(*err));
          }
        } else {
          if (auto err = _r.visit_json_value(_var, sink)) {
            return error(std::move(*err));
          }
        }
        return json::Raw::from_trusted_string(std::move(w).finish());
#if RFL_HAS_EXCEPTIONS
      } catch (const std::exception& e) {
        return error(e.what());
      } catch (...) {
        return error("Unknown exception while reading rfl::json::Raw.");
      }
#endif
    } else {
      auto g = Parser<R, W, Generic, ProcessorsType>::read(_r, _var);
      if (!g) return error(std::move(g).error());
      return json::Raw::from_generic(*g);
    }
  }

  template <class P>
  static void write(const W& _w, const json::Raw& _raw, const P& _parent) {
    if constexpr (std::is_same_v<typename W::OutputVarType, Generic>) {
      const auto g = [](const auto& _r) {
        auto res = _r.to_generic();
        if (!res) {
          RFL_THROW_OR_ABORT(std::runtime_error(res.error().what()));
        }
        return std::move(*res);
      }(static_cast<const std::conditional_t<std::is_same_v<W, W>, json::Raw,
                                             void>&>(_raw));
      Parser<R, W, Generic, ProcessorsType>::write(_w, g, _parent);
    } else {
      json::detail::BoundaryBuf bounds;
      const std::string_view src = _raw.str().empty()
                                       ? std::string_view("null")
                                       : std::string_view(_raw.str());
      auto root = json::detail::scan(src, bounds, json::read_default);
      if (!root) {
        RFL_THROW_OR_ABORT(std::runtime_error("Invalid JSON in rfl::json::Raw: " +
                                              root.error().what()));
      }
      detail::stream_json_token_to_writer(_w, *root, _parent);
    }
  }

  template <class DefsMap>
  static typename DefsMap::mapped_type to_schema(DefsMap* _definitions) {
    return SchemaOverride<json::Raw>::template to_schema<ProcessorsType>(
        _definitions);
  }
};

template <class R, class W, class ProcessorsType>
  requires AreReaderAndWriter<R, W, const json::Raw>
struct Parser<R, W, const json::Raw, ProcessorsType> {
 public:
  using Base = Parser<R, W, json::Raw, ProcessorsType>;
  using InputVarType = typename R::InputVarType;

  static Result<const json::Raw> read(const R& _r, const InputVarType& _var) {
    auto res = Base::read(_r, _var);
    if (!res) return error(std::move(res).error());
#ifdef REFLECTCPP_USE_STD_EXPECTED
    return Result<const json::Raw>(std::in_place, std::move(*res));
#else
    return Result<const json::Raw>(
        internal::cpp20::FromFactoryTag{},
        [&]() noexcept -> json::Raw&& { return std::move(*res); });
#endif
  }

  template <class P>
  static void write(const W& _w, const json::Raw& _raw, const P& _parent) {
    Base::write(_w, _raw, _parent);
  }

  template <class DefsMap>
  static typename DefsMap::mapped_type to_schema(DefsMap* _definitions) {
    return Base::to_schema(_definitions);
  }
};

}  // namespace rfl::parsing

#endif
