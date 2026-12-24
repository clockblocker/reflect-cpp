#ifndef RFL_RPC_TYPES_HPP_
#define RFL_RPC_TYPES_HPP_

#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../Literal.hpp"
#include "../Result.hpp"
#include "../TaggedUnion.hpp"
#include "../internal/StringLiteral.hpp"
#include "../json/Raw.hpp"
#include "../json/write.hpp"
#include "../type_name_t.hpp"

namespace rfl::rpc {

/// Serialization format policy for JSON-based `rfl::rpc::Router` and
/// `rfl::rpc::BasicRouter<JsonFormat, WirePs...>`.
struct JsonFormat {
  using Raw = json::Raw;
  using ByteView = std::string_view;
  struct ReadOptions {};
  struct WriteOptions {};

  static Raw null_raw() { return json::Raw{}; }

  static ByteView empty_object_bytes() noexcept {
    return std::string_view{"{}"};
  }

  template <class T, class... WirePs>
  static Result<T> read(ByteView _bytes, const ReadOptions& _opts = {});

  template <class... WirePs, class T>
  static Raw write(const T& _val, const WriteOptions& = {}) {
    return json::Raw::from_trusted_string(json::write<WirePs...>(_val));
  }

  static std::string describe_raw(const Raw& _raw) { return _raw.str(); }
};

/// Preserves an RPC request identifier without loss of wire type (e.g. `0`
/// stays integer `0`, `"1"` stays string `"1"`, `null` stays null) across both
/// JSON and binary (MessagePack) transports without forcing JSON round-trips.
class RequestId {
 public:
  enum class Kind : std::uint8_t {
    Null = 0,
    Int64 = 1,
    Uint64 = 2,
    String = 3,
    RawJson = 4,
  };

  RequestId() = default;

  static RequestId null() noexcept { return RequestId{}; }

  static RequestId from_int64(const std::int64_t _id) noexcept {
    RequestId out;
    out.kind_ = Kind::Int64;
    out.int_val_ = _id;
    return out;
  }

  static RequestId from_uint64(const std::uint64_t _id) noexcept {
    RequestId out;
    if (_id <= static_cast<std::uint64_t>(
                   std::numeric_limits<std::int64_t>::max())) {
      out.kind_ = Kind::Int64;
      out.int_val_ = static_cast<std::int64_t>(_id);
    } else {
      out.kind_ = Kind::Uint64;
      out.uint_val_ = _id;
    }
    return out;
  }

  static RequestId from_string(std::string _id) {
    RequestId out;
    out.kind_ = Kind::String;
    out.str_val_ = std::move(_id);
    return out;
  }

  static RequestId from_string(const std::string_view _id) {
    return from_string(std::string(_id));
  }

  static RequestId from_raw(json::Raw _raw) {
    RequestId out;
    const std::string_view sv = _raw.str();
    if (sv == "null") {
      out.kind_ = Kind::Null;
    } else if (sv.size() >= 2U && sv.front() == '"' && sv.back() == '"') {
      const std::string_view inner = sv.substr(1U, sv.size() - 2U);
      if (inner.find('\\') == std::string_view::npos) {
        out.kind_ = Kind::String;
        out.str_val_.assign(inner.data(), inner.size());
      } else {
        std::string decoded;
        if (try_unescape_simple_json_string(inner, decoded)) {
          out.kind_ = Kind::String;
          out.str_val_ = std::move(decoded);
        } else {
          out.kind_ = Kind::RawJson;
        }
      }
    } else if (!sv.empty() &&
               (sv.front() == '-' || (sv.front() >= '0' && sv.front() <= '9')) &&
               sv.find_first_of(".eE") == std::string_view::npos) {
      if (sv.front() == '-') {
        std::int64_t v = 0;
        const auto [ptr, ec] =
            std::from_chars(sv.data(), sv.data() + sv.size(), v);
        if (ec == std::errc{} && ptr == sv.data() + sv.size() &&
            !(v == 0 && sv == "-0")) {
          out.kind_ = Kind::Int64;
          out.int_val_ = v;
        } else {
          out.kind_ = Kind::RawJson;
        }
      } else {
        std::uint64_t v = 0;
        const auto [ptr, ec] =
            std::from_chars(sv.data(), sv.data() + sv.size(), v);
        if (ec == std::errc{} && ptr == sv.data() + sv.size()) {
          if (v <= static_cast<std::uint64_t>(
                       std::numeric_limits<std::int64_t>::max())) {
            out.kind_ = Kind::Int64;
            out.int_val_ = static_cast<std::int64_t>(v);
          } else {
            out.kind_ = Kind::Uint64;
            out.uint_val_ = v;
          }
        } else {
          out.kind_ = Kind::RawJson;
        }
      }
    } else {
      out.kind_ = Kind::RawJson;
    }
    out.raw_ = std::move(_raw);
    out.raw_ready_ = true;
    return out;
  }

  explicit RequestId(const std::int64_t _id) noexcept
      : kind_(Kind::Int64), int_val_(_id) {}

  explicit RequestId(const std::uint64_t _id) noexcept {
    if (_id <= static_cast<std::uint64_t>(
                   std::numeric_limits<std::int64_t>::max())) {
      kind_ = Kind::Int64;
      int_val_ = static_cast<std::int64_t>(_id);
    } else {
      kind_ = Kind::Uint64;
      uint_val_ = _id;
    }
  }

  explicit RequestId(const int _id) noexcept
      : kind_(Kind::Int64), int_val_(static_cast<std::int64_t>(_id)) {}

  explicit RequestId(const std::string_view _id)
      : kind_(Kind::String), str_val_(_id) {}

  explicit RequestId(const std::string& _id)
      : kind_(Kind::String), str_val_(_id) {}

  explicit RequestId(const char* _id)
      : kind_(Kind::String), str_val_(_id ? _id : "") {}

  Kind kind() const noexcept { return kind_; }

  bool is_null() const noexcept { return kind_ == Kind::Null; }

  std::optional<std::int64_t> as_int64() const noexcept {
    if (kind_ == Kind::Int64) return int_val_;
    return std::nullopt;
  }

  std::optional<std::uint64_t> as_uint64() const noexcept {
    if (kind_ == Kind::Uint64) return uint_val_;
    if (kind_ == Kind::Int64 && int_val_ >= 0) {
      return static_cast<std::uint64_t>(int_val_);
    }
    return std::nullopt;
  }

  std::optional<std::string_view> as_string() const noexcept {
    if (kind_ == Kind::String) return std::string_view(str_val_);
    return std::nullopt;
  }

  const json::Raw& raw() const {
    ensure_json_raw();
    return raw_;
  }

  const std::string& str() const { return raw().str(); }

  bool operator==(const RequestId& _other) const noexcept {
    if (kind_ != _other.kind_) return false;
    switch (kind_) {
      case Kind::Null:
        return true;
      case Kind::Int64:
        return int_val_ == _other.int_val_;
      case Kind::Uint64:
        return uint_val_ == _other.uint_val_;
      case Kind::String:
        return str_val_ == _other.str_val_;
      case Kind::RawJson:
        return raw_.str() == _other.raw_.str();
    }
    return false;
  }

  auto operator<=>(const RequestId& _other) const noexcept {
    if (const auto cmp = (kind_ <=> _other.kind_); cmp != 0) {
      return cmp;
    }
    switch (kind_) {
      case Kind::Null:
        return std::strong_ordering::equal;
      case Kind::Int64:
        return int_val_ <=> _other.int_val_;
      case Kind::Uint64:
        return uint_val_ <=> _other.uint_val_;
      case Kind::String:
        return str_val_ <=> _other.str_val_;
      case Kind::RawJson:
        return raw_.str() <=> _other.raw_.str();
    }
    return std::strong_ordering::equal;
  }

 private:
  static bool try_unescape_simple_json_string(const std::string_view _in,
                                              std::string& _out) {
    _out.clear();
    _out.reserve(_in.size());
    for (std::size_t i = 0; i < _in.size(); ++i) {
      const char c = _in[i];
      if (c != '\\') {
        _out.push_back(c);
        continue;
      }
      if (i + 1U >= _in.size()) return false;
      switch (_in[++i]) {
        case '"':
          _out.push_back('"');
          break;
        case '\\':
          _out.push_back('\\');
          break;
        case '/':
          _out.push_back('/');
          break;
        case 'b':
          _out.push_back('\b');
          break;
        case 'f':
          _out.push_back('\f');
          break;
        case 'n':
          _out.push_back('\n');
          break;
        case 'r':
          _out.push_back('\r');
          break;
        case 't':
          _out.push_back('\t');
          break;
        default:
          return false;
      }
    }
    return true;
  }

  void ensure_json_raw() const {
    if (raw_ready_) return;
    switch (kind_) {
      case Kind::Null:
        raw_ = json::Raw{};
        break;
      case Kind::Int64:
        raw_ = json::Raw::from_trusted_string(std::to_string(int_val_));
        break;
      case Kind::Uint64:
        raw_ = json::Raw::from_trusted_string(std::to_string(uint_val_));
        break;
      case Kind::String:
        raw_ = json::Raw::from_trusted_string(json::write(str_val_));
        break;
      case Kind::RawJson:
        break;
    }
    raw_ready_ = true;
  }

  Kind kind_ = Kind::Null;
  std::int64_t int_val_ = 0;
  std::uint64_t uint_val_ = 0;
  std::string str_val_{};
  mutable json::Raw raw_{};
  mutable bool raw_ready_ = false;
};

/// Distributed tracing metadata carried by Effect RPC requests.
struct TraceContext {
  std::optional<std::string> trace_id = std::nullopt;
  std::optional<std::string> span_id = std::nullopt;
  std::optional<bool> sampled = std::nullopt;
};

/// Per-request metadata passed to handlers that accept `(const Context&, ...)`.
struct Context {
  std::optional<RequestId> id = std::nullopt;
  std::string_view method = {};
  std::vector<std::pair<std::string, std::string>> headers = {};
  std::optional<TraceContext> trace = std::nullopt;
  bool is_notification = false;
  void* user_data = nullptr;

  template <class T>
  T* user_data_as() const noexcept {
    return static_cast<T*>(user_data);
  }
};

/// Customization point for mapping domain error structs to human-readable
/// messages and optional numeric error codes (used in JSON-RPC `error.message`
/// / `error.code` and Effect's `Cause` envelope).
///
/// By default, if `E` has a `.message` field (plain `std::string` or wrapped
/// in `rfl::Description` / `rfl::Validator`) it is extracted automatically,
/// and likewise for an integral `.code` field (defaulting to `0`).
template <class E>
struct ErrorTraits {};

namespace internal {

template <class E, class FallbackFn>
std::string extract_error_message_lazy(const E& _err,
                                       FallbackFn&& _fallback_fn) {
  if constexpr (requires { ErrorTraits<E>::message(_err); }) {
    return std::string(ErrorTraits<E>::message(_err));
  } else if constexpr (requires { _err.message; }) {
    if constexpr (std::convertible_to<decltype(_err.message),
                                      std::string_view>) {
      return std::string(std::string_view(_err.message));
    } else if constexpr (requires { _err.message.value(); }) {
      if constexpr (std::convertible_to<decltype(_err.message.value()),
                                        std::string_view>) {
        return std::string(std::string_view(_err.message.value()));
      } else {
        return _fallback_fn();
      }
    } else {
      return _fallback_fn();
    }
  } else {
    return _fallback_fn();
  }
}

template <class E>
std::string extract_error_message(const E& _err,
                                  const std::string& _fallback_json) {
  return extract_error_message_lazy(
      _err, [&]() -> std::string { return _fallback_json; });
}

template <class E>
std::optional<int> extract_error_code_opt(const E& _err) {
  if constexpr (requires { ErrorTraits<E>::code(_err); }) {
    return static_cast<int>(ErrorTraits<E>::code(_err));
  } else if constexpr (requires { _err.code; }) {
    using CodeT = std::remove_cvref_t<decltype(_err.code)>;
    if constexpr (std::integral<CodeT> && !std::same_as<CodeT, bool>) {
      return static_cast<int>(_err.code);
    } else if constexpr (requires { _err.code.value(); }) {
      using InnerT = std::remove_cvref_t<decltype(_err.code.value())>;
      if constexpr (std::integral<InnerT> && !std::same_as<InnerT, bool>) {
        return static_cast<int>(_err.code.value());
      } else {
        return std::nullopt;
      }
    } else {
      return std::nullopt;
    }
  } else {
    return std::nullopt;
  }
}

template <class E>
int extract_error_code(const E& _err) {
  return extract_error_code_opt(_err).value_or(0);
}

template <class Format, class... WirePs, class Data>
std::optional<typename Format::Raw> serialize_untagged_data_as(
    const Data& _data, const typename Format::WriteOptions& _write_opts = {}) {
  using D = std::remove_cvref_t<Data>;
  using RawT = typename Format::Raw;
  if constexpr (std::same_as<D, RawT>) {
    return _data;
  } else if constexpr (std::same_as<D, std::nullopt_t>) {
    return std::nullopt;
  } else if constexpr (std::same_as<D, std::nullptr_t>) {
    return Format::null_raw();
  } else if constexpr (std::same_as<D, const char*> ||
                       std::same_as<D, char*>) {
    if (!_data) return Format::null_raw();
    return Format::template write<WirePs...>(std::string(_data), _write_opts);
  } else if constexpr (std::is_array_v<D> &&
                       std::same_as<std::remove_cv_t<std::remove_extent_t<D>>,
                                    char>) {
    return Format::template write<WirePs...>(std::string(_data), _write_opts);
  } else if constexpr (std::same_as<D, std::string_view>) {
    return Format::template write<WirePs...>(std::string(_data), _write_opts);
  } else {
    return Format::template write<WirePs...>(_data, _write_opts);
  }
}

template <class... WirePs, class Data>
std::optional<json::Raw> serialize_untagged_data(const Data& _data) {
  return serialize_untagged_data_as<JsonFormat, WirePs...>(_data);
}

template <class T>
struct is_tagged_union : std::false_type {};

template <rfl::internal::StringLiteral Discriminator, class... Alts>
struct is_tagged_union<TaggedUnion<Discriminator, Alts...>> : std::true_type {};

template <class T>
inline constexpr bool is_tagged_union_v =
    is_tagged_union<std::remove_cvref_t<T>>::value;

}  // namespace internal

/// Wire-encoded failure payload (protocol-independent, parameterized by wire
/// `Format`).
///
/// When `has_code` is `false`, protocol adapters choose their default
/// application error code (`-32000` in JSON-RPC 2.0, `0` in Effect). When
/// `has_code` is `true`, `code` is preserved verbatim (including `0`).
/// When `error` is `std::nullopt`, JSON-RPC 2.0 omits the `data` member.
template <class Format>
struct BasicEncodedFailure {
  using Raw = typename Format::Raw;
  std::optional<Raw> error = std::nullopt;
  std::string message{};
  int code = 0;
  bool has_code = false;
};

using EncodedFailure = BasicEncodedFailure<JsonFormat>;

/// Unexpected defect (uncaught exception, unknown method, internal bug).
struct Defect {
  std::string message{};
  std::string name{"Error"};
  int code = -32603;
};

/// Explicit interrupt exit signal.
struct Interrupted {
  std::optional<std::int64_t> fiber_id = std::nullopt;
};

/// Protocol-independent terminal outcome for a single RPC invocation,
/// parameterized by wire `Format` (e.g. `JsonFormat`, `MsgPackFormat`).
template <class Format>
struct BasicResponse {
  using FormatType = Format;
  using Raw = typename Format::Raw;
  using EncodedFailureType = BasicEncodedFailure<Format>;

  struct Success {
    Raw value = Format::null_raw();
  };
  struct Failure {
    EncodedFailureType failure{};
  };
  struct Die {
    Defect defect{};
  };
  struct Interrupt {
    std::optional<std::int64_t> fiber_id = std::nullopt;
  };

  std::variant<Success, Failure, Die, Interrupt> body;

  static BasicResponse ok(Raw _value) {
    return BasicResponse{Success{std::move(_value)}};
  }

  static BasicResponse fail(Raw _error, std::string _message) {
    return BasicResponse{Failure{
        EncodedFailureType{std::move(_error), std::move(_message), 0, false}}};
  }

  static BasicResponse fail(Raw _error, std::string _message,
                            const int _code) {
    return BasicResponse{Failure{EncodedFailureType{
        std::move(_error), std::move(_message), _code, true}}};
  }

  /// Creates an untagged RPC error response (`code`, `message`, optional raw
  /// `data`). Preserves `code == 0` verbatim and omits `data` when
  /// `std::nullopt`.
  static BasicResponse error(const int _code, std::string _message,
                             std::optional<Raw> _data = std::nullopt) {
    return BasicResponse{Failure{EncodedFailureType{
        std::move(_data), std::move(_message), _code, true}}};
  }

  static BasicResponse die(std::string _message, const int _code = -32603,
                           std::string _name = "Error") {
    return BasicResponse{
        Die{Defect{std::move(_message), std::move(_name), _code}}};
  }

  static BasicResponse interrupt(
      const std::optional<std::int64_t> _fiber_id = std::nullopt) {
    return BasicResponse{Interrupt{_fiber_id}};
  }
};

using Response = BasicResponse<JsonFormat>;

/// Standard untagged RPC error (`code`, `message`, optional raw `data`),
/// parameterized by wire `Format`.
template <class Format>
struct BasicRpcError {
  using Raw = typename Format::Raw;

  int code = -32000;
  std::string message{};
  std::optional<Raw> data = std::nullopt;

  BasicResponse<Format> to_response() const {
    return BasicResponse<Format>::error(code, message, data);
  }

  operator BasicResponse<Format>() const { return to_response(); }

  template <class... WirePs, class Data>
  static BasicRpcError make(
      const int _code, std::string _message, const Data& _data,
      const typename Format::WriteOptions& _write_opts = {}) {
    return BasicRpcError{
        .code = _code,
        .message = std::move(_message),
        .data = internal::serialize_untagged_data_as<Format, WirePs...>(
            _data, _write_opts),
    };
  }
};

/// Standard untagged JSON RPC error (`code`, `message`, optional raw JSON
/// `data`). Aliased as `rfl::rpc::jsonrpc::Error`.
using RpcError = BasicRpcError<JsonFormat>;

/// Helper for creating a defect outcome inside a handler.
inline Defect die(std::string _message, const int _code = -32603,
                  std::string _name = "Error") {
  return Defect{std::move(_message), std::move(_name), _code};
}

namespace internal {

template <bool IncludeRpcError, class SuccessType, class... ErrorTypes>
struct OutcomeStorage {
  using type =
      std::variant<SuccessType, ErrorTypes..., RpcError, Defect, Interrupted>;
};

template <class SuccessType, class... ErrorTypes>
struct OutcomeStorage<false, SuccessType, ErrorTypes...> {
  using type = std::variant<SuccessType, ErrorTypes..., Defect, Interrupted>;
};

}  // namespace internal

/// Typed RPC handler result: either `Success`, one of the declared domain
/// `Errors...`, an untagged `RpcError`, a `Defect`, or `Interrupted`.
///
/// Mirrors Effect's `Exit<Success, Error>` model in C++20:
/// - `Success` is serialized untagged as the RPC result.
/// - Any `E` in `Errors...` is serialized tagged (`_tag`) as a typed failure
///   (except `RpcError`, which is emitted untagged).
/// - `Defect` becomes a protocol defect (`Die` in Effect, `-32603` in
///   JSON-RPC 2.0).
template <class SuccessType, class... ErrorTypes>
class Outcome {
 public:
  static constexpr bool kHasExplicitRpcError =
      std::same_as<SuccessType, RpcError> ||
      (std::same_as<ErrorTypes, RpcError> || ...);
  using success_type = SuccessType;
  using storage_type = typename internal::OutcomeStorage<
      !kHasExplicitRpcError, SuccessType, ErrorTypes...>::type;

  Outcome(SuccessType _value)
      : storage_(std::in_place_index<0>, std::move(_value)) {}

  template <class E>
    requires((std::same_as<std::remove_cvref_t<E>, ErrorTypes> || ...) &&
             !std::same_as<std::remove_cvref_t<E>, SuccessType>)
  Outcome(E&& _error) : storage_(std::forward<E>(_error)) {}

  Outcome(RpcError _error)
    requires(!kHasExplicitRpcError)
      : storage_(std::move(_error)) {}

  Outcome(Defect _defect) : storage_(std::move(_defect)) {}

  Outcome(Interrupted _interrupted) : storage_(std::move(_interrupted)) {}

  bool is_success() const noexcept { return storage_.index() == 0; }

  const storage_type& storage() const noexcept { return storage_; }
  storage_type& storage() noexcept { return storage_; }

  template <class Format, class... WirePs>
  BasicResponse<Format> encode_as(
      const typename Format::WriteOptions& _write_opts = {}) const {
    using Resp = BasicResponse<Format>;
    return std::visit(
        [&]<class T>(const T& _val) -> Resp {
          if constexpr (std::same_as<T, Defect>) {
            return Resp{typename Resp::Die{_val}};
          } else if constexpr (std::same_as<T, Interrupted>) {
            return Resp{typename Resp::Interrupt{_val.fiber_id}};
          } else if constexpr (std::same_as<T, BasicRpcError<Format>>) {
            return _val.to_response();
          } else if constexpr (std::same_as<T, RpcError>) {
            if (!_val.data.has_value()) {
              return Resp::error(_val.code, _val.message, std::nullopt);
            }
            if constexpr (requires(const Generic& _g) {
                            Format::Raw::from_generic(_g, _write_opts);
                          }) {
              if (auto g = _val.data->to_generic()) {
                if (auto converted =
                        Format::Raw::from_generic(*g, _write_opts)) {
                  return Resp::error(_val.code, _val.message,
                                     std::move(*converted));
                }
              }
            }
            return Resp::error(_val.code, _val.message, std::nullopt);
          } else if constexpr (std::same_as<T, SuccessType>) {
            if constexpr (std::same_as<SuccessType, Nothing>) {
              return Resp::ok(Format::null_raw());
            } else {
              return Resp::ok(
                  Format::template write<WirePs...>(_val, _write_opts));
            }
          } else {
            return encode_failure_as<Format, WirePs...>(_val, _write_opts);
          }
        },
        storage_);
  }

  template <class... WirePs>
  Response encode() const {
    return encode_as<JsonFormat, WirePs...>();
  }

  template <class Format, class... WirePs, class E>
  static BasicResponse<Format> encode_failure_as(
      const E& _err, const typename Format::WriteOptions& _write_opts = {}) {
    using RawT = typename Format::Raw;
    RawT raw = [&]() -> RawT {
      if constexpr (internal::is_tagged_union_v<E>) {
        return Format::template write<WirePs...>(_err, _write_opts);
      } else {
        return Format::template write<WirePs...>(TaggedUnion<"_tag", E>(_err),
                                                 _write_opts);
      }
    }();
    const std::string msg = internal::extract_error_message_lazy(
        _err, [&]() -> std::string { return Format::describe_raw(raw); });
    const std::optional<int> code = internal::extract_error_code_opt(_err);
    if (code.has_value()) {
      return BasicResponse<Format>::fail(std::move(raw), msg, *code);
    }
    return BasicResponse<Format>::fail(std::move(raw), msg);
  }

  template <class... WirePs, class E>
  static Response encode_failure(const E& _err) {
    return encode_failure_as<JsonFormat, WirePs...>(_err);
  }

 private:
  storage_type storage_;
};

/// Sink passed to streaming RPC handlers to emit chunks incrementally in wire
/// `Format`.
template <class Format, class ChunkType, class... WirePs>
class BasicChunkSink {
 public:
  using RawType = typename Format::Raw;
  using WriteOptionsType = typename Format::WriteOptions;
  using raw_emit_fn = std::function<void(std::vector<RawType>&&)>;

  explicit BasicChunkSink(raw_emit_fn _emit,
                          WriteOptionsType _write_opts = {})
      : emit_(std::move(_emit)), write_opts_(std::move(_write_opts)) {}

  /// Emits a single chunk element in its own Chunk frame.
  /// Qt-safe alternative when Qt's `emit` keyword macro is active.
  void send(const ChunkType& _chunk) const {
    std::vector<RawType> batch;
    batch.push_back(Format::template write<WirePs...>(_chunk, write_opts_));
    emit_(std::move(batch));
  }

#ifdef emit
#pragma push_macro("emit")
#undef emit
#define RFL_RESTORE_EMIT_MACRO_
#endif
  /// Emits a single chunk element in its own Chunk frame.
  void emit(const ChunkType& _chunk) const { send(_chunk); }
#ifdef RFL_RESTORE_EMIT_MACRO_
#undef RFL_RESTORE_EMIT_MACRO_
#pragma pop_macro("emit")
#endif

  /// Emits a non-empty batch of chunk elements in one Chunk frame.
  void emit_batch(const std::vector<ChunkType>& _chunks) const {
    if (_chunks.empty()) return;
    std::vector<RawType> batch;
    batch.reserve(_chunks.size());
    for (const auto& chunk : _chunks) {
      batch.push_back(Format::template write<WirePs...>(chunk, write_opts_));
    }
    emit_(std::move(batch));
  }

 private:
  raw_emit_fn emit_;
  WriteOptionsType write_opts_{};
};

/// JSON chunk sink alias for streaming RPC handlers.
template <class ChunkType, class... WirePs>
using ChunkSink = BasicChunkSink<JsonFormat, ChunkType, WirePs...>;

/// Declarative unary RPC procedure contract whose JSON Schema matches the
/// standard `{ payload, output: TaggedUnion<"_tag", Success, Errors...> }`
/// shape used by TypeScript/Effect code generators.
template <rfl::internal::StringLiteral Name, class PayloadType,
          class SuccessType, class... ErrorTypes>
struct Procedure {
  static constexpr auto name = Name;
  using Payload = PayloadType;
  using Success = SuccessType;
  using Errors = std::tuple<ErrorTypes...>;
  using Output = TaggedUnion<"_tag", SuccessType, ErrorTypes...>;
  using OutcomeType = Outcome<SuccessType, ErrorTypes...>;

  PayloadType payload;
  Output output;
};

/// Declarative streaming RPC procedure contract.
template <rfl::internal::StringLiteral Name, class PayloadType,
          class ChunkType, class... ErrorTypes>
struct StreamProcedure {
  static constexpr auto name = Name;
  using Payload = PayloadType;
  using Chunk = ChunkType;
  using Errors = std::tuple<ErrorTypes...>;
  using Output = TaggedUnion<"_tag", Nothing, ErrorTypes...>;
  using OutcomeType = Outcome<Nothing, ErrorTypes...>;

  PayloadType payload;
  std::vector<ChunkType> chunks;
  Output output;
};

namespace internal {

template <class T>
struct is_std_tuple : std::false_type {};

template <class... Ts>
struct is_std_tuple<std::tuple<Ts...>> : std::true_type {};

template <class... Tuples>
struct TupleConcat;

template <>
struct TupleConcat<> {
  using type = std::tuple<>;
};

template <class... Ts>
struct TupleConcat<std::tuple<Ts...>> {
  using type = std::tuple<Ts...>;
};

template <class... As, class... Bs, class... Rest>
struct TupleConcat<std::tuple<As...>, std::tuple<Bs...>, Rest...>
    : TupleConcat<std::tuple<As..., Bs...>, Rest...> {};

template <class T>
struct FlattenGroup {
  using type = std::tuple<std::remove_cvref_t<T>>;
};

template <bool HasNested, class... Ts>
struct FlattenTupleImpl {
  using type = std::tuple<std::remove_cvref_t<Ts>...>;
};

template <class... Ts>
struct FlattenTupleImpl<true, Ts...>
    : TupleConcat<typename FlattenGroup<std::remove_cvref_t<Ts>>::type...> {};

template <class... Ts>
struct FlattenGroup<std::tuple<Ts...>>
    : FlattenTupleImpl<(is_std_tuple<std::remove_cvref_t<Ts>>::value || ...),
                       Ts...> {};

template <class Output>
struct ExtractOutputTraits {
  using Success = Output;
  using Errors = std::tuple<>;
  static constexpr std::string_view discriminator = "_tag";
};

template <rfl::internal::StringLiteral Disc, class First, class... Rest>
struct ExtractOutputTraits<TaggedUnion<Disc, First, Rest...>> {
  using Success = First;
  using Errors = std::tuple<Rest...>;
  static constexpr std::string_view discriminator = Disc.string_view();
};

template <class P>
struct TraitsPayload {
  using type = std::remove_cvref_t<decltype(P::payload)>;
};

template <class P>
  requires requires { typename P::Payload; }
struct TraitsPayload<P> {
  using type = typename P::Payload;
};

template <class P>
struct TraitsOutput {
  using type = Nothing;
};

template <class P>
  requires requires { typename P::Output; }
struct TraitsOutput<P> {
  using type = typename P::Output;
};

template <class P>
  requires(!requires { typename P::Output; } && requires { P::output; })
struct TraitsOutput<P> {
  using type = std::remove_cvref_t<decltype(P::output)>;
};

template <class P>
struct TraitsSuccess {
  using type = typename ExtractOutputTraits<typename TraitsOutput<P>::type>::Success;
};

template <class P>
  requires requires { typename P::Success; }
struct TraitsSuccess<P> {
  using type = typename P::Success;
};

template <class P>
  requires(!requires { typename P::Success; } && requires { typename P::Chunk; })
struct TraitsSuccess<P> {
  using type = Nothing;
};

template <class P>
struct TraitsChunk {
  using type = Nothing;
};

template <class P>
  requires requires { typename P::Chunk; }
struct TraitsChunk<P> {
  using type = typename P::Chunk;
};

template <class P>
struct TraitsErrors {
  using type = typename ExtractOutputTraits<typename TraitsOutput<P>::type>::Errors;
};

template <class P>
  requires requires { typename P::Errors; }
struct TraitsErrors<P> {
  using type = typename P::Errors;
};

template <class P, bool HasName = requires { P::name; }>
struct ProcedureNameStorage {
  static constexpr auto kFullLit = rfl::internal::get_type_name<P>();
  static constexpr std::string_view kView = []() consteval {
    const std::string_view full = kFullLit.string_view();
    const auto sep = full.rfind("::");
    return sep == std::string_view::npos ? full : full.substr(sep + 2);
  }();
};

template <class P>
struct ProcedureNameStorage<P, true> {
  static constexpr std::string_view kView = []() consteval {
    if constexpr (requires { P::name.string_view(); }) {
      return P::name.string_view();
    } else if constexpr (std::convertible_to<decltype(P::name),
                                             std::string_view>) {
      return std::string_view(P::name);
    } else {
      return std::string_view{};
    }
  }();
};

}  // namespace internal

/// Flattens a single procedure contract, a `rfl::rpc::Group<...>`, or
/// arbitrarily nested `std::tuple` / `rfl::rpc::Group` compositions into a
/// single flat `std::tuple<Procs...>`.
template <class GroupOrProc>
using flatten_group_t =
    typename internal::FlattenGroup<std::remove_cvref_t<GroupOrProc>>::type;

/// A flat tuple of procedure contracts, ready for `rfl::rpc::to_manifest`,
/// `rfl::rpc::to_schema`, `rfl::rpc::for_each_procedure`, and
/// `Router::has_all` / `missing_methods`.
///
/// Supports nested group composition: passing sub-groups (`rfl::rpc::Group` or
/// `std::tuple`) automatically flattens them in declaration order.
template <class... ProceduresOrGroups>
using Group = flatten_group_t<std::tuple<ProceduresOrGroups...>>;

/// Composes one or more procedure groups (or individual procedures) into a
/// single flattened `rfl::rpc::Group`.
template <class... GroupsOrProcedures>
using MergeGroups = flatten_group_t<std::tuple<GroupsOrProcedures...>>;

/// Total number of procedures contained in a procedure contract or (possibly
/// nested) procedure group.
template <class GroupOrProc>
inline constexpr std::size_t group_size_v =
    std::tuple_size_v<flatten_group_t<GroupOrProc>>;

/// Compile-time contract introspection for `rfl::rpc::Procedure`,
/// `rfl::rpc::StreamProcedure`, and plain `{ payload, output }` RPC contract
/// structs.
template <class P>
struct ProcedureTraits {
  using ProcedureType = std::remove_cvref_t<P>;
  static constexpr bool is_stream = requires { typename ProcedureType::Chunk; };
  using Payload = typename internal::TraitsPayload<ProcedureType>::type;
  using Success = typename internal::TraitsSuccess<ProcedureType>::type;
  using Chunk = typename internal::TraitsChunk<ProcedureType>::type;
  using Errors = typename internal::TraitsErrors<ProcedureType>::type;
  using Output = typename internal::TraitsOutput<ProcedureType>::type;
  static constexpr std::size_t error_count = std::tuple_size_v<Errors>;

  static constexpr std::string_view name() noexcept {
    return internal::ProcedureNameStorage<ProcedureType>::kView;
  }

  static constexpr std::string_view discriminator() noexcept {
    return internal::ExtractOutputTraits<Output>::discriminator;
  }
};

/// Non-templated runtime view of an RPC procedure contract, suitable for
/// passing into shared formatting or registration helpers without per-procedure
/// template instantiations.
struct ProcedureInfo {
  std::size_t index = 0;
  std::string_view name{};
  bool is_stream = false;
  std::size_t error_count = 0;
  std::string_view discriminator{};
};

/// Typed procedure tag passed to visitors in `rfl::rpc::for_each_procedure`.
///
/// Zero-size tag exposing `type`, `Traits`, `name()`, `is_stream`, `index`, and
/// conversion to the non-templated `rfl::rpc::ProcedureInfo` runtime view.
template <class Proc, std::size_t Index = 0>
struct ProcedureTag {
  using type = std::remove_cvref_t<Proc>;
  using Traits = ProcedureTraits<type>;

  static constexpr std::size_t index = Index;
  static constexpr bool is_stream = Traits::is_stream;
  static constexpr std::size_t error_count = Traits::error_count;

  static constexpr std::string_view name() noexcept { return Traits::name(); }

  static constexpr std::string_view discriminator() noexcept {
    return Traits::discriminator();
  }

  static constexpr ProcedureInfo info() noexcept {
    return ProcedureInfo{
        .index = Index,
        .name = Traits::name(),
        .is_stream = Traits::is_stream,
        .error_count = Traits::error_count,
        .discriminator = Traits::discriminator(),
    };
  }

  constexpr operator ProcedureInfo() const noexcept { return info(); }
};

namespace internal {

template <class ProcTuple, std::size_t... _is, class Fn>
constexpr void for_each_procedure_impl(std::index_sequence<_is...>, Fn&& _fn) {
  (_fn(ProcedureTag<std::tuple_element_t<_is, ProcTuple>, _is>{}), ...);
}

}  // namespace internal

/// Visits every procedure in a `rfl::rpc::Group<...>`, nested group
/// composition, `std::tuple<...>`, or single procedure contract in declaration
/// order, invoking `_fn(rfl::rpc::ProcedureTag<Proc, Index>{})`.
template <class GroupOrProc, class Fn>
constexpr void for_each_procedure(Fn&& _fn) {
  using Flat = flatten_group_t<GroupOrProc>;
  constexpr std::size_t kN = std::tuple_size_v<Flat>;
  if constexpr (kN > 0) {
    internal::for_each_procedure_impl<Flat>(std::make_index_sequence<kN>{},
                                            std::forward<Fn>(_fn));
  } else {
    (void)_fn;
  }
}

namespace internal {

template <class T>
struct is_outcome : std::false_type {};

template <class S, class... Es>
struct is_outcome<Outcome<S, Es...>> : std::true_type {};

template <class T>
inline constexpr bool is_outcome_v = is_outcome<std::remove_cvref_t<T>>::value;

template <class T>
struct is_result : std::false_type {};

template <class T>
struct is_result<Result<T>> : std::true_type {};

template <class T>
inline constexpr bool is_result_v = is_result<std::remove_cvref_t<T>>::value;

}  // namespace internal

}  // namespace rfl::rpc

#endif
