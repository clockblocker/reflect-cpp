#ifndef RFL_RPC_TYPES_HPP_
#define RFL_RPC_TYPES_HPP_

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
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

/// Preserves an RPC request identifier verbatim as raw JSON (number, string,
/// or null) without loss of wire type (e.g. `0` stays `0`, `"1"` stays `"1"`).
class RequestId {
 public:
  RequestId() = default;

  static RequestId from_raw(json::Raw _raw) {
    return RequestId(std::move(_raw));
  }

  explicit RequestId(const std::int64_t _id)
      : raw_(json::Raw::from_trusted_string(std::to_string(_id))) {}

  explicit RequestId(const std::uint64_t _id)
      : raw_(json::Raw::from_trusted_string(std::to_string(_id))) {}

  explicit RequestId(const int _id)
      : raw_(json::Raw::from_trusted_string(std::to_string(_id))) {}

  explicit RequestId(const std::string_view _id)
      : raw_(json::Raw::from_trusted_string(json::write(std::string(_id)))) {}

  explicit RequestId(const std::string& _id)
      : raw_(json::Raw::from_trusted_string(json::write(_id))) {}

  explicit RequestId(const char* _id)
      : raw_(json::Raw::from_trusted_string(
            json::write(std::string(_id ? _id : "")))) {}

  const json::Raw& raw() const noexcept { return raw_; }

  const std::string& str() const noexcept { return raw_.str(); }

  bool is_null() const noexcept { return raw_.str() == "null"; }

  bool operator==(const RequestId&) const = default;
  auto operator<=>(const RequestId& _other) const noexcept {
    return raw_.str() <=> _other.raw_.str();
  }

 private:
  explicit RequestId(json::Raw _raw) : raw_(std::move(_raw)) {}

  json::Raw raw_{};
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

template <class E>
std::string extract_error_message(const E& _err,
                                  const std::string& _fallback_json) {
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
        return _fallback_json;
      }
    } else {
      return _fallback_json;
    }
  } else {
    return _fallback_json;
  }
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

template <class... WirePs, class Data>
std::optional<json::Raw> serialize_untagged_data(const Data& _data) {
  using D = std::remove_cvref_t<Data>;
  if constexpr (std::same_as<D, json::Raw>) {
    return _data;
  } else if constexpr (std::same_as<D, std::nullopt_t>) {
    return std::nullopt;
  } else if constexpr (std::same_as<D, std::nullptr_t>) {
    return json::Raw{};
  } else if constexpr (std::same_as<D, const char*> ||
                       std::same_as<D, char*>) {
    if (!_data) return json::Raw{};
    return json::Raw::from_trusted_string(
        json::write<WirePs...>(std::string(_data)));
  } else if constexpr (std::is_array_v<D> &&
                       std::same_as<std::remove_cv_t<std::remove_extent_t<D>>,
                                    char>) {
    return json::Raw::from_trusted_string(
        json::write<WirePs...>(std::string(_data)));
  } else if constexpr (std::same_as<D, std::string_view>) {
    return json::Raw::from_trusted_string(
        json::write<WirePs...>(std::string(_data)));
  } else {
    return json::Raw::from_trusted_string(json::write<WirePs...>(_data));
  }
}

template <class T>
struct is_tagged_union : std::false_type {};

template <rfl::internal::StringLiteral Discriminator, class... Alts>
struct is_tagged_union<TaggedUnion<Discriminator, Alts...>> : std::true_type {};

template <class T>
inline constexpr bool is_tagged_union_v =
    is_tagged_union<std::remove_cvref_t<T>>::value;

}  // namespace internal

/// Wire-encoded failure payload (protocol-independent).
///
/// When `has_code` is `false`, protocol adapters choose their default
/// application error code (`-32000` in JSON-RPC 2.0, `0` in Effect). When
/// `has_code` is `true`, `code` is preserved verbatim (including `0`).
/// When `error` is `std::nullopt`, JSON-RPC 2.0 omits the `data` member.
struct EncodedFailure {
  std::optional<json::Raw> error = std::nullopt;
  std::string message{};
  int code = 0;
  bool has_code = false;
};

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

/// Protocol-independent terminal outcome for a single RPC invocation.
struct Response {
  struct Success {
    json::Raw value{};
  };
  struct Failure {
    EncodedFailure failure{};
  };
  struct Die {
    Defect defect{};
  };
  struct Interrupt {
    std::optional<std::int64_t> fiber_id = std::nullopt;
  };

  std::variant<Success, Failure, Die, Interrupt> body;

  static Response ok(json::Raw _value) {
    return Response{Success{std::move(_value)}};
  }

  static Response fail(json::Raw _error, std::string _message) {
    return Response{Failure{
        EncodedFailure{std::move(_error), std::move(_message), 0, false}}};
  }

  static Response fail(json::Raw _error, std::string _message,
                       const int _code) {
    return Response{Failure{
        EncodedFailure{std::move(_error), std::move(_message), _code, true}}};
  }

  /// Creates an untagged RPC error response (`code`, `message`, optional raw
  /// JSON `data`). Preserves `code == 0` verbatim and omits `data` when
  /// `std::nullopt`.
  static Response error(const int _code, std::string _message,
                        std::optional<json::Raw> _data = std::nullopt) {
    return Response{Failure{
        EncodedFailure{std::move(_data), std::move(_message), _code, true}}};
  }

  static Response die(std::string _message, const int _code = -32603,
                      std::string _name = "Error") {
    return Response{
        Die{Defect{std::move(_message), std::move(_name), _code}}};
  }

  static Response interrupt(
      const std::optional<std::int64_t> _fiber_id = std::nullopt) {
    return Response{Interrupt{_fiber_id}};
  }
};

/// Standard untagged RPC error (`code`, `message`, optional raw JSON `data`).
/// Aliased as `rfl::rpc::jsonrpc::Error` for standard JSON-RPC 2.0 APIs that
/// do not wrap `error.data` in an Effect `_tag` object.
struct RpcError {
  int code = -32000;
  std::string message{};
  std::optional<json::Raw> data = std::nullopt;

  Response to_response() const {
    return Response::error(code, message, data);
  }

  operator Response() const { return to_response(); }

  template <class... WirePs, class Data>
  static RpcError make(const int _code, std::string _message,
                       const Data& _data) {
    return RpcError{
        .code = _code,
        .message = std::move(_message),
        .data = internal::serialize_untagged_data<WirePs...>(_data),
    };
  }
};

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

  template <class... WirePs>
  Response encode() const {
    return std::visit(
        [&]<class T>(const T& _val) -> Response {
          if constexpr (std::same_as<T, Defect>) {
            return Response{Response::Die{_val}};
          } else if constexpr (std::same_as<T, Interrupted>) {
            return Response{Response::Interrupt{_val.fiber_id}};
          } else if constexpr (std::same_as<T, RpcError>) {
            return _val.to_response();
          } else if constexpr (std::same_as<T, SuccessType>) {
            if constexpr (std::same_as<SuccessType, Nothing>) {
              return Response::ok(json::Raw{});
            } else {
              return Response::ok(
                  json::Raw::from_trusted_string(json::write<WirePs...>(_val)));
            }
          } else {
            return encode_failure<WirePs...>(_val);
          }
        },
        storage_);
  }

  template <class... WirePs, class E>
  static Response encode_failure(const E& _err) {
    std::string raw_json;
    if constexpr (internal::is_tagged_union_v<E>) {
      raw_json = json::write<WirePs...>(_err);
    } else {
      raw_json = json::write<WirePs...>(TaggedUnion<"_tag", E>(_err));
    }
    const std::string msg = internal::extract_error_message(_err, raw_json);
    const std::optional<int> code = internal::extract_error_code_opt(_err);
    if (code.has_value()) {
      return Response::fail(json::Raw::from_trusted_string(std::move(raw_json)),
                            msg, *code);
    }
    return Response::fail(json::Raw::from_trusted_string(std::move(raw_json)),
                          msg);
  }

 private:
  storage_type storage_;
};

/// Sink passed to streaming RPC handlers to emit chunks incrementally.
template <class ChunkType, class... WirePs>
class ChunkSink {
 public:
  using raw_emit_fn = std::function<void(std::vector<json::Raw>&&)>;

  explicit ChunkSink(raw_emit_fn _emit) : emit_(std::move(_emit)) {}

  /// Emits a single chunk element in its own Chunk frame.
  /// Qt-safe alternative when Qt's `emit` keyword macro is active.
  void send(const ChunkType& _chunk) const {
    std::vector<json::Raw> batch;
    batch.push_back(
        json::Raw::from_trusted_string(json::write<WirePs...>(_chunk)));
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
    std::vector<json::Raw> batch;
    batch.reserve(_chunks.size());
    for (const auto& chunk : _chunks) {
      batch.push_back(
          json::Raw::from_trusted_string(json::write<WirePs...>(chunk)));
    }
    emit_(std::move(batch));
  }

 private:
  raw_emit_fn emit_;
};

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
