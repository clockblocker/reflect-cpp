#ifndef RFL_RPC_ROUTER_HPP_
#define RFL_RPC_ROUTER_HPP_

#include <algorithm>
#include <atomic>
#include <concepts>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../TaggedUnion.hpp"
#include "../internal/StringLiteral.hpp"
#include "../json/Flags.hpp"
#include "../json/Raw.hpp"
#include "../json/read.hpp"
#include "../json/to_schema.hpp"
#include "../json/write.hpp"
#include "../type_name_t.hpp"
#include "Types.hpp"
#include "Validation.hpp"

namespace rfl::rpc {

/// Type-erased completion callback for asynchronous RPC dispatch.
using AsyncResponder = std::function<void(Response)>;

namespace internal {

/// Returns a static-storage-duration view of a Procedure's unqualified wire
/// name:
/// - uses `Procedure::name` when provided (e.g. `rfl::rpc::Procedure`),
/// - otherwise strips any C++ namespace prefix from
///   `rfl::internal::get_type_name<Procedure>()`.
template <class Procedure>
std::string_view procedure_name_view() {
  if constexpr (requires { Procedure::name; }) {
    if constexpr (requires { Procedure::name.string_view(); }) {
      return Procedure::name.string_view();
    } else if constexpr (std::convertible_to<decltype(Procedure::name),
                                             std::string_view>) {
      return std::string_view(Procedure::name);
    } else if constexpr (requires { Procedure::name.str(); }) {
      static const std::string kName = Procedure::name.str();
      return kName;
    } else {
      static const std::string kName(Procedure::name);
      return kName;
    }
  } else {
    static constexpr auto kFullLit = rfl::internal::get_type_name<Procedure>();
    constexpr std::string_view full = kFullLit.string_view();
    constexpr auto sep = full.rfind("::");
    return sep == std::string_view::npos ? full : full.substr(sep + 2);
  }
}

/// Extracts the unqualified procedure name from a Procedure type.
template <class Procedure>
std::string procedure_name() {
  return std::string(procedure_name_view<Procedure>());
}

template <class Procedure>
struct ProcedurePayload {
  using type = std::remove_cvref_t<decltype(Procedure::payload)>;
};

template <class Procedure>
  requires requires { typename Procedure::Payload; }
struct ProcedurePayload<Procedure> {
  using type = typename Procedure::Payload;
};

template <class Procedure>
using procedure_payload_t = typename ProcedurePayload<Procedure>::type;

template <class Output>
struct ExtractProcedureErrors {
  using type = std::tuple<>;
};

template <rfl::internal::StringLiteral Disc, class First, class... Rest>
struct ExtractProcedureErrors<TaggedUnion<Disc, First, Rest...>> {
  using type = std::tuple<Rest...>;
};

template <class Procedure>
struct ProcedureErrors {
  using type = std::tuple<>;
};

template <class Procedure>
  requires requires { typename Procedure::Errors; }
struct ProcedureErrors<Procedure> {
  using type = typename Procedure::Errors;
};

template <class Procedure>
  requires(!requires { typename Procedure::Errors; } &&
           requires { Procedure::output; })
struct ProcedureErrors<Procedure> {
  using type = typename ExtractProcedureErrors<
      std::remove_cvref_t<decltype(Procedure::output)>>::type;
};

template <class Procedure>
using procedure_errors_t = typename ProcedureErrors<Procedure>::type;

template <class Procedure>
struct ProcedureChunk {
  using type = typename Procedure::Chunk;
};

template <class Procedure>
using procedure_chunk_t = typename ProcedureChunk<Procedure>::type;

template <class T>
struct AsRouterProcTuple {
  using type = std::tuple<T>;
};

template <class... Ps>
struct AsRouterProcTuple<std::tuple<Ps...>> {
  using type = std::tuple<Ps...>;
};

/// Deduces the parameter list of a non-overloaded callable / lambda / function.
template <class T>
struct CallableTraits : CallableTraits<decltype(&T::operator())> {};

template <class R, class... Args>
struct CallableTraits<R (*)(Args...)> {
  using return_type = R;
  using args_tuple = std::tuple<std::remove_cvref_t<Args>...>;
  static constexpr std::size_t arity = sizeof...(Args);
};

template <class R, class... Args>
struct CallableTraits<R (&)(Args...)> : CallableTraits<R (*)(Args...)> {};

template <class R, class C, class... Args>
struct CallableTraits<R (C::*)(Args...)> : CallableTraits<R (*)(Args...)> {};

template <class R, class C, class... Args>
struct CallableTraits<R (C::*)(Args...) const>
    : CallableTraits<R (*)(Args...)> {};

template <class R, class C, class... Args>
struct CallableTraits<R (C::*)(Args...) noexcept>
    : CallableTraits<R (*)(Args...)> {};

template <class R, class C, class... Args>
struct CallableTraits<R (C::*)(Args...) const noexcept>
    : CallableTraits<R (*)(Args...)> {};

template <class ArgsTuple>
struct DeduceRequestType;

template <>
struct DeduceRequestType<std::tuple<>> {
  using type = Nothing;
};

template <class A0>
struct DeduceRequestType<std::tuple<A0>> {
  using type = std::conditional_t<std::same_as<A0, Context>, Nothing, A0>;
};

template <class A0, class A1>
struct DeduceRequestType<std::tuple<A0, A1>> {
  static_assert(std::same_as<A0, Context>,
                "Two-argument unary RPC handler must take (const "
                "rfl::rpc::Context&, const Request&).");
  using type = A1;
};

template <class Fn>
using deduced_request_t =
    typename DeduceRequestType<typename CallableTraits<
        std::remove_cvref_t<Fn>>::args_tuple>::type;

template <class ArgsTuple>
struct DeduceAsyncRequestType;

template <class Resp>
struct DeduceAsyncRequestType<std::tuple<Resp>> {
  using type = Nothing;
};

template <class A0, class Resp>
struct DeduceAsyncRequestType<std::tuple<A0, Resp>> {
  using type = std::conditional_t<std::same_as<A0, Context>, Nothing, A0>;
};

template <class A0, class A1, class Resp>
struct DeduceAsyncRequestType<std::tuple<A0, A1, Resp>> {
  static_assert(std::same_as<A0, Context>,
                "Three-argument async RPC handler must take (const "
                "rfl::rpc::Context&, const Request&, Responder).");
  using type = A1;
};

template <class Fn>
using deduced_async_request_t =
    typename DeduceAsyncRequestType<typename CallableTraits<
        std::remove_cvref_t<Fn>>::args_tuple>::type;

template <class Fn, class Resp>
concept is_nothing_async_handler =
    std::invocable<const Fn&, Resp> ||
    std::invocable<const Fn&, const Context&, Resp> ||
    std::invocable<const Fn&, const Nothing&, Resp> ||
    std::invocable<const Fn&, const Context&, const Nothing&, Resp> ||
    std::invocable<const Fn&, AsyncResponder> ||
    std::invocable<const Fn&, const Context&, AsyncResponder> ||
    std::invocable<const Fn&, const Nothing&, AsyncResponder> ||
    std::invocable<const Fn&, const Context&, const Nothing&, AsyncResponder>;

template <class... WirePs, class Ret>
Response encode_handler_return(Ret&& _ret) {
  using R = std::remove_cvref_t<Ret>;
  if constexpr (std::same_as<R, Response>) {
    return std::forward<Ret>(_ret);
  } else if constexpr (std::same_as<R, RpcError>) {
    return Response::error(_ret.code, std::move(_ret.message),
                           std::move(_ret.data));
  } else if constexpr (std::same_as<R, Defect>) {
    return Response{Response::Die{std::forward<Ret>(_ret)}};
  } else if constexpr (std::same_as<R, Interrupted>) {
    return Response{Response::Interrupt{_ret.fiber_id}};
  } else if constexpr (is_outcome_v<R>) {
    return _ret.template encode<WirePs...>();
  } else if constexpr (is_result_v<R>) {
    if (_ret) {
      using ValT = std::remove_cvref_t<decltype(*_ret)>;
      if constexpr (std::same_as<ValT, Nothing>) {
        return Response::ok(json::Raw{});
      } else {
        return Response::ok(
            json::Raw::from_trusted_string(json::write<WirePs...>(*_ret)));
      }
    }
    return Response::die(_ret.error().what());
  } else if constexpr (std::same_as<R, Nothing>) {
    return Response::ok(json::Raw{});
  } else {
    return Response::ok(
        json::Raw::from_trusted_string(json::write<WirePs...>(_ret)));
  }
}

template <class T>
struct is_optional : std::false_type {};

template <class T>
struct is_optional<std::optional<T>> : std::true_type {};

template <class T>
inline constexpr bool is_optional_v =
    is_optional<std::remove_cvref_t<T>>::value;

template <class T, class Tuple>
struct tuple_contains : std::false_type {};

template <class T, class... Ts>
struct tuple_contains<T, std::tuple<Ts...>>
    : std::bool_constant<(std::same_as<T, Ts> || ...)> {};

template <class T, class Tuple>
inline constexpr bool tuple_contains_v =
    tuple_contains<std::remove_cvref_t<T>, Tuple>::value;

template <class Procedure>
inline constexpr bool procedure_has_invalid_params_v =
    tuple_contains_v<InvalidParams, procedure_errors_t<Procedure>>;

template <class... WirePs, class Ret>
Response encode_error_return(Ret&& _ret) {
  using R = std::remove_cvref_t<Ret>;
  if constexpr (std::same_as<R, Response>) {
    return std::forward<Ret>(_ret);
  } else if constexpr (std::same_as<R, RpcError>) {
    return Response::error(_ret.code, std::move(_ret.message),
                           std::move(_ret.data));
  } else if constexpr (std::same_as<R, Defect>) {
    return Response{Response::Die{std::forward<Ret>(_ret)}};
  } else if constexpr (std::same_as<R, Interrupted>) {
    return Response{Response::Interrupt{_ret.fiber_id}};
  } else {
    return Outcome<Nothing, R>::template encode_failure<WirePs...>(_ret);
  }
}

template <class... WirePs, class Ret>
std::optional<Response> encode_exception_return(Ret&& _ret) {
  using R = std::remove_cvref_t<Ret>;
  if constexpr (std::same_as<R, std::optional<Response>>) {
    return std::forward<Ret>(_ret);
  } else if constexpr (is_optional_v<R>) {
    if (!_ret.has_value()) {
      return std::nullopt;
    }
    return encode_error_return<WirePs...>(std::move(*_ret));
  } else {
    return encode_error_return<WirePs...>(std::forward<Ret>(_ret));
  }
}

struct OnceResponderState {
  explicit OnceResponderState(AsyncResponder _cb) : cb(std::move(_cb)) {}

  bool is_done() const noexcept { return done.load(std::memory_order_acquire); }

  void deliver(Response _resp) {
    if (!done.exchange(true, std::memory_order_acq_rel)) {
      auto fn = std::move(cb);
      if (fn) {
        fn(std::move(_resp));
      }
    }
  }

  std::atomic<bool> done{false};
  AsyncResponder cb;
};

}  // namespace internal

/// Thread-safe, copyable completion handle passed to async RPC handlers.
///
/// Invoking `respond(...)` converts `Success`, `Outcome<S, Es...>`,
/// `rfl::Result<T>`, `Response`, `RpcError` (`jsonrpc::Error`), `Defect`,
/// `Interrupted`, or `rfl::Nothing` into a wire `Response` using `WirePs...`
/// and invokes the underlying completion callback at most once.
template <class... WirePs>
class Responder {
 public:
  explicit Responder(AsyncResponder _cb)
      : state_(std::make_shared<internal::OnceResponderState>(std::move(_cb))) {
  }

  explicit Responder(std::shared_ptr<internal::OnceResponderState> _state)
      : state_(std::move(_state)) {}

  /// Completes with `null` (`rfl::Nothing`).
  void operator()() const { state_->deliver(Response::ok(json::Raw{})); }

  /// Completes with any reflectable success value, `Outcome`, `Result`,
  /// `Response`, `RpcError`, `Defect`, or `Interrupted`.
  template <class T>
  void operator()(T&& _val) const {
    state_->deliver(
        internal::encode_handler_return<WirePs...>(std::forward<T>(_val)));
  }

  /// Completes with a `_tag`-discriminated domain error.
  template <class E>
  void fail(const E& _err) const {
    state_->deliver(
        Outcome<Nothing, std::remove_cvref_t<E>>::template encode_failure<
            WirePs...>(_err));
  }

  /// Completes with an untagged RPC error (`code`, `message`, optional `data`).
  void error(const int _code, std::string _message,
             std::optional<json::Raw> _data = std::nullopt) const {
    state_->deliver(
        Response::error(_code, std::move(_message), std::move(_data)));
  }

  /// Completes with a protocol defect.
  void die(std::string _message, const int _code = -32603,
           std::string _name = "Error") const {
    state_->deliver(
        Response::die(std::move(_message), _code, std::move(_name)));
  }

  /// Returns a raw `AsyncResponder` sharing the same at-most-once state.
  AsyncResponder as_raw() const {
    return [state = state_](Response _resp) {
      state->deliver(std::move(_resp));
    };
  }

  bool completed() const noexcept { return state_->is_done(); }

 protected:
  std::shared_ptr<internal::OnceResponderState> state_;
};

/// Procedure-aware `Responder` that automatically wraps any error type listed
/// in `ErrorsTuple` as a `_tag`-discriminated `Response::Failure`.
template <class ErrorsTuple, class... WirePs>
class TypedResponder : public Responder<WirePs...> {
 public:
  using Base = Responder<WirePs...>;
  using Base::Base;

  void operator()() const { Base::operator()(); }

  template <class T>
  void operator()(T&& _val) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (internal::tuple_contains_v<U, ErrorsTuple> &&
                  !std::same_as<U, RpcError> && !std::same_as<U, Defect> &&
                  !std::same_as<U, Interrupted> &&
                  !std::same_as<U, Response>) {
      this->fail(_val);
    } else {
      Base::operator()(std::forward<T>(_val));
    }
  }
};

/// Transport- and protocol-agnostic RPC method registry & dispatcher.
///
/// Template parameters `WirePs...` are standard `reflect-cpp` processors
/// applied to every request read and every response write (for example
/// `rfl::SnakeCaseToCamelCase, rfl::NoExtraFields`).
///
/// Requests are decoded directly from raw JSON `std::string_view` slices via
/// `rfl::json::read<Request, WirePs...>` (zero-DOM `DirectJsonReader` hot
/// path), and responses are emitted as `rfl::json::Raw` for protocol adapters
/// (`rfl::rpc::jsonrpc`, `rfl::rpc::effect::jsonrpc`, `rfl::rpc::effect::json`).
template <class... WirePs>
class Router {
 public:
  using ChunkEmitFn = std::function<void(std::vector<json::Raw>&&)>;
  using RawHandler = std::function<Response(
      const Router&, const Context&, std::optional<std::string_view>,
      const ChunkEmitFn&)>;
  using RawAsyncHandler = std::function<void(
      const Router&, const Context&, std::optional<std::string_view>,
      const ChunkEmitFn&, std::shared_ptr<internal::OnceResponderState>)>;
  using ResponderType = Responder<WirePs...>;
  using BeforeDispatchFn = std::function<std::optional<Response>(const Context&)>;
  using DecodeErrorMapper = std::function<Response(Error&&)>;
  using ContextDecodeErrorMapper =
      std::function<Response(const Context&, Error&&)>;
  using ExceptionMapper =
      std::function<std::optional<Response>(std::exception_ptr)>;
  using ControlIdCallback = std::function<void(const RequestId&)>;
  using ControlCallback = std::function<void()>;

  struct HandlerEntry {
    RawHandler sync_handler{};
    RawAsyncHandler async_handler{};
    bool is_async = false;
  };

  Router() = default;

  /// Helper to serialize a typed success value using this router's wire
  /// processors.
  template <class Success>
  static Response succeed(const Success& _value) {
    if constexpr (std::same_as<std::remove_cvref_t<Success>, Nothing>) {
      return Response::ok(json::Raw{});
    } else {
      return Response::ok(
          json::Raw::from_trusted_string(json::write<WirePs...>(_value)));
    }
  }

  /// Helper to serialize a typed domain error as a `_tag`-discriminated
  /// failure using this router's wire processors and `ErrorTraits<E>`.
  template <class E>
  static Response fail(const E& _error) {
    return Outcome<Nothing, std::remove_cvref_t<E>>::template encode_failure<
        WirePs...>(_error);
  }

  /// Helper to create a defect response.
  static Response die(std::string _message, const int _code = -32603,
                      std::string _name = "Error") {
    return Response::die(std::move(_message), _code, std::move(_name));
  }

  /// Registers composable middleware invoked in registration order AFTER method
  /// lookup (`-32601`) and BEFORE parameter decoding (`-32602`).
  /// The first hook returning an engaged `Response` short-circuits dispatch.
  Router& before_dispatch(BeforeDispatchFn _fn) {
    before_dispatch_hooks_.push_back(std::move(_fn));
    return *this;
  }

  template <class Fn>
    requires(std::invocable<Fn, const Context&> &&
             !std::same_as<std::remove_cvref_t<Fn>, BeforeDispatchFn> &&
             !std::same_as<
                 std::remove_cvref_t<std::invoke_result_t<Fn, const Context&>>,
                 std::optional<Response>>)
  Router& before_dispatch(Fn&& _fn) {
    auto fn = std::forward<Fn>(_fn);
    before_dispatch_hooks_.push_back(
        [fn = std::move(fn)](const Context& _ctx) -> std::optional<Response> {
          return internal::encode_exception_return<WirePs...>(fn(_ctx));
        });
    return *this;
  }

  /// Customizes how request JSON/validator decode failures (`rfl::Error`) are
  /// mapped to an RPC `Response` (e.g. into a domain `InvalidRequest` error or
  /// `jsonrpc::Error`). Callbacks may accept `(rfl::Error&&)` or
  /// `(const Context&, rfl::Error&&)` and return `Response`, `RpcError`
  /// (`jsonrpc::Error`), `Defect`, `Interrupted`, or any domain error struct
  /// `E` (automatically wrapped via `Router::fail`).
  /// By default, decode errors become `Defect` with JSON-RPC code `-32602`.
  Router& on_decode_error(ContextDecodeErrorMapper _mapper) {
    decode_error_mapper_ = std::move(_mapper);
    return *this;
  }

  Router& on_decode_error(DecodeErrorMapper _mapper) {
    decode_error_mapper_ = [mapper = std::move(_mapper)](
                               const Context&, Error&& _err) -> Response {
      return mapper(std::move(_err));
    };
    return *this;
  }

  template <class Fn>
    requires(std::invocable<Fn, const Context&, Error&&> &&
             !std::same_as<std::remove_cvref_t<Fn>, ContextDecodeErrorMapper>)
  Router& on_decode_error(Fn&& _fn) {
    using Ret =
        std::remove_cvref_t<std::invoke_result_t<Fn, const Context&, Error&&>>;
    if constexpr (std::same_as<Ret, Response>) {
      decode_error_mapper_ = std::forward<Fn>(_fn);
    } else {
      auto fn = std::forward<Fn>(_fn);
      decode_error_mapper_ = [fn = std::move(fn)](const Context& _ctx,
                                                  Error&& _err) -> Response {
        return internal::encode_error_return<WirePs...>(
            fn(_ctx, std::move(_err)));
      };
    }
    return *this;
  }

  template <class Fn>
    requires(std::invocable<Fn, Error&&> &&
             !std::invocable<Fn, const Context&, Error&&> &&
             !std::same_as<std::remove_cvref_t<Fn>, DecodeErrorMapper>)
  Router& on_decode_error(Fn&& _fn) {
    auto fn = std::forward<Fn>(_fn);
    decode_error_mapper_ = [fn = std::move(fn)](const Context&,
                                                Error&& _err) -> Response {
      return internal::encode_error_return<WirePs...>(fn(std::move(_err)));
    };
    return *this;
  }

  /// Registers a generic exception mapper tried in registration order before
  /// falling through to default `Die`. Return `std::nullopt` to decline.
  Router& on_exception(ExceptionMapper _mapper) {
    exception_mappers_.push_back(std::move(_mapper));
    return *this;
  }

  /// Registers a typed exception mapper for `const Ex&`, tried in registration
  /// order. `_fn(const Ex&)` may return a domain error struct `E` (auto-wrapped
  /// via `Router::fail`), `std::optional<E>`, `RpcError` (`jsonrpc::Error`),
  /// `std::optional<RpcError>`, `Response`, `std::optional<Response>`,
  /// `Defect`, or `Interrupted`. Returning `std::nullopt` falls through to the
  /// next mapper or default `Die`.
  template <class Ex, class Fn>
    requires std::invocable<Fn, const Ex&>
  Router& on_exception(Fn&& _fn) {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    auto fn = std::forward<Fn>(_fn);
    exception_mappers_.push_back(
        [fn = std::move(fn)](std::exception_ptr _ep) -> std::optional<Response> {
          try {
            std::rethrow_exception(_ep);
          } catch (const Ex& _ex) {
            return internal::encode_exception_return<WirePs...>(fn(_ex));
          } catch (...) {
            return std::nullopt;
          }
        });
#else
    (void)_fn;
#endif
    return *this;
  }

  /// Creates a compile-time-checked field validation issue builder using this
  /// router's `WirePs...` naming processors.
  template <class Struct>
  static FieldIssues<Struct, WirePs...> field_issues() noexcept {
    return FieldIssues<Struct, WirePs...>{};
  }

  /// Registers a callback for `@effect/rpc/Interrupt` / `Interrupt` control
  /// messages.
  Router& on_interrupt(ControlIdCallback _cb) {
    on_interrupt_ = std::move(_cb);
    return *this;
  }

  /// Registers a callback for `@effect/rpc/Ack` / `Ack` control messages.
  Router& on_ack(ControlIdCallback _cb) {
    on_ack_ = std::move(_cb);
    return *this;
  }

  /// Registers a callback for `@effect/rpc/Eof` / `Eof` control messages.
  Router& on_eof(ControlCallback _cb) {
    on_eof_ = std::move(_cb);
    return *this;
  }

  /// Registers a unary handler for a Procedure contract type (such as
  /// `rfl::rpc::Procedure<"Name", Payload, Success, Errors...>` or any struct
  /// with a `payload` field).
  template <class Procedure, class Fn>
  Router& add(Fn&& _fn) {
    using Request = internal::procedure_payload_t<Procedure>;
    constexpr bool kAutoInvalidParams =
        internal::procedure_has_invalid_params_v<Procedure>;
    return add_unary_impl<Request, kAutoInvalidParams>(
        internal::procedure_name<Procedure>(), std::forward<Fn>(_fn));
  }

  /// Registers a unary handler by compile-time string name, deducing the
  /// request type from `_fn`'s signature.
  template <rfl::internal::StringLiteral Name, class Fn>
  Router& add(Fn&& _fn) {
    using Request = internal::deduced_request_t<Fn>;
    return add_unary_impl<Request>(Name.str(), std::forward<Fn>(_fn));
  }

  /// Registers a unary handler by compile-time string name and explicit
  /// `Request` type (supports generic lambdas).
  template <rfl::internal::StringLiteral Name, class Request, class Fn>
  Router& add(Fn&& _fn) {
    return add_unary_impl<Request>(Name.str(), std::forward<Fn>(_fn));
  }

  /// Registers a unary handler by runtime string name, deducing `Request`
  /// from `_fn`'s signature.
  template <class Fn>
  Router& add(std::string _name, Fn&& _fn) {
    using Request = internal::deduced_request_t<Fn>;
    return add_unary_impl<Request>(std::move(_name), std::forward<Fn>(_fn));
  }

  /// Registers a unary handler by runtime string name with explicit `Request`.
  template <class Request, class Fn>
  Router& add_typed(std::string _name, Fn&& _fn) {
    return add_unary_impl<Request>(std::move(_name), std::forward<Fn>(_fn));
  }

  /// Registers a two-stage checked unary handler for a Procedure contract:
  /// decode `Request` -> `_check` returning `rfl::Result<Checked>` (failures
  /// routed through `on_decode_error`, or automatically into `InvalidParams`
  /// when declared on `Procedure`) -> `_act(const Checked&)`.
  template <class Procedure, class CheckFn, class ActFn>
    requires(!std::is_member_function_pointer_v<std::remove_cvref_t<CheckFn>>)
  Router& add(CheckFn&& _check, ActFn&& _act) {
    using Request = internal::procedure_payload_t<Procedure>;
    constexpr bool kAutoInvalidParams =
        internal::procedure_has_invalid_params_v<Procedure>;
    return add_checked_impl<Request, kAutoInvalidParams>(
        internal::procedure_name<Procedure>(), std::forward<CheckFn>(_check),
        std::forward<ActFn>(_act));
  }

  /// Registers a two-stage checked unary handler by compile-time name,
  /// deducing `Request` from `_check`'s signature.
  template <rfl::internal::StringLiteral Name, class CheckFn, class ActFn>
    requires(!std::is_member_function_pointer_v<std::remove_cvref_t<CheckFn>>)
  Router& add(CheckFn&& _check, ActFn&& _act) {
    using Request = internal::deduced_request_t<CheckFn>;
    return add_checked_impl<Request>(Name.str(), std::forward<CheckFn>(_check),
                                     std::forward<ActFn>(_act));
  }

  /// Binds a C++ member function on `_instance` under a Procedure contract.
  template <class Procedure, class Service, class MemFn>
    requires std::is_member_function_pointer_v<std::remove_cvref_t<MemFn>>
  Router& add(MemFn _mem_fn, Service* _instance) {
    using Request = internal::procedure_payload_t<Procedure>;
    constexpr bool kAutoInvalidParams =
        internal::procedure_has_invalid_params_v<Procedure>;
    return add_member_impl<Request, kAutoInvalidParams>(
        internal::procedure_name<Procedure>(), _mem_fn, _instance);
  }

  /// Binds a C++ member function on `_instance` under a compile-time name.
  template <rfl::internal::StringLiteral Name, class Service, class MemFn>
    requires std::is_member_function_pointer_v<std::remove_cvref_t<MemFn>>
  Router& add(MemFn _mem_fn, Service* _instance) {
    using Request = internal::deduced_request_t<MemFn>;
    return add_member_impl<Request>(Name.str(), _mem_fn, _instance);
  }

  /// Registers an async handler for a Procedure contract type.
  /// `_fn` receives `(const Request&, auto respond)` or
  /// `(const Context&, const Request&, auto respond)` (or without `Request`
  /// when `Payload` is `rfl::Nothing`).
  template <class Procedure, class Fn>
  Router& add_async(Fn&& _fn) {
    using Request = internal::procedure_payload_t<Procedure>;
    using ErrorsTuple = internal::procedure_errors_t<Procedure>;
    constexpr bool kAutoInvalidParams =
        internal::procedure_has_invalid_params_v<Procedure>;
    return add_async_impl<Request, ErrorsTuple, kAutoInvalidParams>(
        internal::procedure_name<Procedure>(), std::forward<Fn>(_fn));
  }

  /// Registers an async handler by compile-time string name and explicit
  /// `Request` type (supports generic lambdas with `auto respond`).
  template <rfl::internal::StringLiteral Name, class Request, class Fn>
  Router& add_async(Fn&& _fn) {
    return add_async_impl<Request, std::tuple<>>(Name.str(),
                                                 std::forward<Fn>(_fn));
  }

  /// Registers an async handler by compile-time string name.
  /// Accepts `(auto respond)` / `(const Context&, auto respond)` for
  /// `rfl::Nothing` payloads, or deduces `Request` from a concrete callable
  /// taking `(const Request&, ResponderType / AsyncResponder)` or
  /// `(const Context&, const Request&, ResponderType / AsyncResponder)`.
  template <rfl::internal::StringLiteral Name, class Fn>
  Router& add_async(Fn&& _fn) {
    if constexpr (internal::is_nothing_async_handler<std::remove_cvref_t<Fn>,
                                                     Responder<WirePs...>>) {
      return add_async_impl<Nothing, std::tuple<>>(Name.str(),
                                                   std::forward<Fn>(_fn));
    } else {
      using Request = internal::deduced_async_request_t<Fn>;
      return add_async_impl<Request, std::tuple<>>(Name.str(),
                                                   std::forward<Fn>(_fn));
    }
  }

  /// Registers an async handler by runtime string name.
  template <class Fn>
  Router& add_async(std::string _name, Fn&& _fn) {
    if constexpr (internal::is_nothing_async_handler<std::remove_cvref_t<Fn>,
                                                     Responder<WirePs...>>) {
      return add_async_impl<Nothing, std::tuple<>>(std::move(_name),
                                                   std::forward<Fn>(_fn));
    } else {
      using Request = internal::deduced_async_request_t<Fn>;
      return add_async_impl<Request, std::tuple<>>(std::move(_name),
                                                   std::forward<Fn>(_fn));
    }
  }

  /// Registers an async handler by runtime string name with explicit `Request`
  /// type (supports generic lambdas with `auto respond`).
  template <class Request, class Fn>
  Router& add_async_typed(std::string _name, Fn&& _fn) {
    return add_async_impl<Request, std::tuple<>>(std::move(_name),
                                                 std::forward<Fn>(_fn));
  }

  /// Registers a streaming handler for a `StreamProcedure` contract.
  /// `_fn` receives `(const Request&, ChunkSink<Chunk, WirePs...>&)` or
  /// `(const Context&, const Request&, ChunkSink<Chunk, WirePs...>&)`.
  template <class StreamProc, class Fn>
  Router& add_stream(Fn&& _fn) {
    using Request = internal::procedure_payload_t<StreamProc>;
    using Chunk = internal::procedure_chunk_t<StreamProc>;
    constexpr bool kAutoInvalidParams =
        internal::procedure_has_invalid_params_v<StreamProc>;
    return add_stream_impl<Request, Chunk, kAutoInvalidParams>(
        internal::procedure_name<StreamProc>(), std::forward<Fn>(_fn));
  }

  /// Registers a streaming handler by compile-time name, explicit `Request`
  /// and `Chunk` types.
  template <rfl::internal::StringLiteral Name, class Request, class Chunk,
            class Fn>
  Router& add_stream(Fn&& _fn) {
    return add_stream_impl<Request, Chunk>(Name.str(), std::forward<Fn>(_fn));
  }

  /// Looks up a registered handler entry by method name without allocating.
  const HandlerEntry* find(const std::string_view _method) const noexcept {
    const auto it = handlers_.find(_method);
    return it == handlers_.end() ? nullptr : &it->second;
  }

  bool has_method(const std::string_view _method) const noexcept {
    return handlers_.find(_method) != handlers_.end();
  }

  bool contains(const std::string_view _method) const noexcept {
    return has_method(_method);
  }

  std::size_t size() const noexcept { return handlers_.size(); }

  /// Returns all registered method names in sorted order.
  /// Views remain valid while the router is not modified.
  std::vector<std::string_view> methods() const {
    std::vector<std::string_view> out;
    out.reserve(handlers_.size());
    for (const auto& kv : handlers_) {
      out.emplace_back(kv.first);
    }
    std::sort(out.begin(), out.end());
    return out;
  }

  /// Returns the names of procedures declared in `Group` (an
  /// `rfl::rpc::Group<...>` / `std::tuple<...>` or a single procedure contract)
  /// that are not registered on this router.
  template <class Group>
  std::vector<std::string_view> missing_methods() const {
    using ProcTuple = typename internal::AsRouterProcTuple<Group>::type;
    std::vector<std::string_view> missing;
    collect_missing_methods(static_cast<ProcTuple*>(nullptr), missing);
    return missing;
  }

  /// Returns true iff every procedure declared in `Group` is registered on
  /// this router.
  template <class Group>
  bool has_all() const noexcept {
    using ProcTuple = typename internal::AsRouterProcTuple<Group>::type;
    return check_all_methods(static_cast<ProcTuple*>(nullptr));
  }

  /// Dispatches one parsed request synchronously against registered handlers.
  ///
  /// If an async handler is invoked via synchronous `dispatch`, it completes
  /// immediately if the handler invokes `respond(...)` before returning;
  /// otherwise a `-32603` defect is returned.
  Response dispatch(const Context& _ctx,
                    const std::optional<std::string_view> _params,
                    const ChunkEmitFn& _emit_chunk = {},
                    void* const _user_data = nullptr) const {
    const auto it = handlers_.find(_ctx.method);
    if (it == handlers_.end()) {
      return Response::die("Unknown method: " + std::string(_ctx.method),
                           -32601);
    }
    const HandlerEntry& entry = it->second;
    Context ctx_override;
    const Context* ctx_ptr = &_ctx;
    if (_user_data != nullptr && _ctx.user_data != _user_data) {
      ctx_override = _ctx;
      ctx_override.user_data = _user_data;
      ctx_ptr = &ctx_override;
    }
    const Context& effective_ctx = *ctx_ptr;

    auto run = [&]() -> Response {
      for (const auto& hook : before_dispatch_hooks_) {
        if (auto early = hook(effective_ctx)) {
          return std::move(*early);
        }
      }
      if (!entry.is_async) [[likely]] {
        return entry.sync_handler(*this, effective_ctx, _params, _emit_chunk);
      }
      struct SyncBridge {
        std::mutex mtx{};
        bool closed = false;
        std::optional<Response> resp = std::nullopt;
      };
      auto bridge = std::make_shared<SyncBridge>();
      auto once_state = std::make_shared<internal::OnceResponderState>(
          [bridge](Response _resp) {
            std::lock_guard<std::mutex> lock(bridge->mtx);
            if (!bridge->closed) {
              bridge->resp = std::move(_resp);
            }
          });
      entry.async_handler(*this, effective_ctx, _params, _emit_chunk,
                          std::move(once_state));
      std::lock_guard<std::mutex> lock(bridge->mtx);
      bridge->closed = true;
      if (bridge->resp.has_value()) {
        return std::move(*bridge->resp);
      }
      return Response::die("Async procedure '" +
                               std::string(effective_ctx.method) +
                               "' requires handle_frame_async",
                           -32603);
    };

#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
      return run();
    } catch (const std::exception& _e) {
      if (auto mapped = try_map_exception(std::current_exception())) {
        return std::move(*mapped);
      }
      return Response::die(_e.what());
    } catch (...) {
      if (auto mapped = try_map_exception(std::current_exception())) {
        return std::move(*mapped);
      }
      return Response::die("Unknown exception");
    }
#else
    return run();
#endif
  }

  /// Dispatches one parsed request asynchronously against registered handlers.
  /// Both synchronous and asynchronous handlers are supported uniformly.
  /// Parameter decoding and `before_dispatch` run synchronously before the
  /// handler schedules deferred work.
  void dispatch_async(const Context& _ctx,
                      const std::optional<std::string_view> _params,
                      AsyncResponder _respond,
                      const ChunkEmitFn& _emit_chunk = {},
                      void* const _user_data = nullptr) const {
    const auto it = handlers_.find(_ctx.method);
    if (it == handlers_.end()) {
      if (_respond) {
        _respond(Response::die("Unknown method: " + std::string(_ctx.method),
                               -32601));
      }
      return;
    }
    const HandlerEntry& entry = it->second;
    Context effective_ctx = _ctx;
    effective_ctx.method = it->first;
    if (_user_data != nullptr) {
      effective_ctx.user_data = _user_data;
    }

    if (!entry.is_async) {
      std::optional<Response> out;
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
      try {
        for (const auto& hook : before_dispatch_hooks_) {
          if (auto early = hook(effective_ctx)) {
            out = std::move(*early);
            break;
          }
        }
        if (!out.has_value()) {
          out = entry.sync_handler(*this, effective_ctx, _params, _emit_chunk);
        }
      } catch (const std::exception& _e) {
        if (auto mapped = try_map_exception(std::current_exception())) {
          out = std::move(*mapped);
        } else {
          out = Response::die(_e.what());
        }
      } catch (...) {
        if (auto mapped = try_map_exception(std::current_exception())) {
          out = std::move(*mapped);
        } else {
          out = Response::die("Unknown exception");
        }
      }
#else
      for (const auto& hook : before_dispatch_hooks_) {
        if (auto early = hook(effective_ctx)) {
          out = std::move(*early);
          break;
        }
      }
      if (!out.has_value()) {
        out = entry.sync_handler(*this, effective_ctx, _params, _emit_chunk);
      }
#endif
      if (_respond && out.has_value()) {
        _respond(std::move(*out));
      }
      return;
    }

    auto state =
        std::make_shared<internal::OnceResponderState>(std::move(_respond));
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
      for (const auto& hook : before_dispatch_hooks_) {
        if (auto early = hook(effective_ctx)) {
          state->deliver(std::move(*early));
          return;
        }
      }
      entry.async_handler(*this, effective_ctx, _params, _emit_chunk, state);
    } catch (const std::exception& _e) {
      if (state->is_done()) throw;
      if (auto mapped = try_map_exception(std::current_exception())) {
        state->deliver(std::move(*mapped));
      } else {
        state->deliver(Response::die(_e.what()));
      }
    } catch (...) {
      if (state->is_done()) throw;
      if (auto mapped = try_map_exception(std::current_exception())) {
        state->deliver(std::move(*mapped));
      } else {
        state->deliver(Response::die("Unknown exception"));
      }
    }
#else
    for (const auto& hook : before_dispatch_hooks_) {
      if (auto early = hook(effective_ctx)) {
        state->deliver(std::move(*early));
        return;
      }
    }
    entry.async_handler(*this, effective_ctx, _params, _emit_chunk,
                        std::move(state));
#endif
  }

  void notify_interrupt(const RequestId& _id) const {
    if (on_interrupt_) on_interrupt_(_id);
  }

  void notify_ack(const RequestId& _id) const {
    if (on_ack_) on_ack_(_id);
  }

  void notify_eof() const {
    if (on_eof_) on_eof_();
  }

  Response map_decode_error(const Context& _ctx, Error&& _err,
                            const bool _auto_invalid_params = false) const {
    if (decode_error_mapper_) {
      return decode_error_mapper_(_ctx, std::move(_err));
    }
    if (_auto_invalid_params) {
      return Outcome<Nothing, InvalidParams>::template encode_failure<
          WirePs...>(InvalidParams::from_error(std::move(_err)));
    }
    return Response::die(_err.what(), -32602);
  }

  Response map_decode_error(Error&& _err,
                            const bool _auto_invalid_params = false) const {
    return map_decode_error(Context{}, std::move(_err), _auto_invalid_params);
  }

 private:
  template <class... Ps>
  bool check_all_methods(std::tuple<Ps...>*) const noexcept {
    return (has_method(internal::procedure_name_view<Ps>()) && ...);
  }

  template <class... Ps>
  void collect_missing_methods(std::tuple<Ps...>*,
                               std::vector<std::string_view>& _missing) const {
    if constexpr (sizeof...(Ps) > 0) {
      auto check_one = [&](const std::string_view _name) {
        if (!has_method(_name)) {
          _missing.push_back(_name);
        }
      };
      (check_one(internal::procedure_name_view<Ps>()), ...);
    } else {
      (void)_missing;
    }
  }

  template <class Request, bool AutoInvalidParams = false, class Fn>
  Router& add_unary_impl(std::string _name, Fn&& _fn) {
    auto fn = std::forward<Fn>(_fn);
    HandlerEntry entry{};
    entry.sync_handler =
        [fn = std::move(fn)](const Router& _self, const Context& _ctx,
                             const std::optional<std::string_view> _params,
                             const ChunkEmitFn&) -> Response {
      if constexpr (std::same_as<Request, Nothing>) {
        return invoke_unary_nothing(fn, _ctx);
      } else {
        auto parsed = decode_params<Request>(_params);
        if (!parsed) {
          return _self.map_decode_error(_ctx, std::move(parsed).error(),
                                        AutoInvalidParams);
        }
        return invoke_unary(fn, _ctx, *parsed);
      }
    };
    handlers_.insert_or_assign(std::move(_name), std::move(entry));
    return *this;
  }

  template <class Request, class ErrorsTuple, bool AutoInvalidParams = false,
            class Fn>
  Router& add_async_impl(std::string _name, Fn&& _fn) {
    auto fn = std::forward<Fn>(_fn);
    HandlerEntry entry{};
    entry.is_async = true;
    entry.async_handler =
        [fn = std::move(fn)](
            const Router& _self, const Context& _ctx,
            const std::optional<std::string_view> _params, const ChunkEmitFn&,
            std::shared_ptr<internal::OnceResponderState> _state) {
          TypedResponder<ErrorsTuple, WirePs...> responder(std::move(_state));
          if constexpr (std::same_as<Request, Nothing>) {
            invoke_async_nothing(fn, _ctx, responder);
          } else {
            auto parsed = decode_params<Request>(_params);
            if (!parsed) {
              responder(_self.map_decode_error(_ctx, std::move(parsed).error(),
                                               AutoInvalidParams));
              return;
            }
            invoke_async(fn, _ctx, *parsed, responder);
          }
        };
    handlers_.insert_or_assign(std::move(_name), std::move(entry));
    return *this;
  }

  template <class Request, bool AutoInvalidParams = false, class CheckFn,
            class ActFn>
  Router& add_checked_impl(std::string _name, CheckFn&& _check, ActFn&& _act) {
    auto check = std::forward<CheckFn>(_check);
    auto act = std::forward<ActFn>(_act);
    HandlerEntry entry{};
    entry.sync_handler =
        [check = std::move(check), act = std::move(act)](
            const Router& _self, const Context& _ctx,
            const std::optional<std::string_view> _params,
            const ChunkEmitFn&) -> Response {
      if constexpr (std::same_as<Request, Nothing>) {
        auto checked = invoke_check_nothing(check, _ctx);
        using CheckRet = std::remove_cvref_t<decltype(checked)>;
        static_assert(internal::is_result_v<CheckRet>,
                      "Two-stage RPC check must return rfl::Result<T>.");
        if (!checked) {
          return _self.map_decode_error(_ctx, std::move(checked).error(),
                                        AutoInvalidParams);
        }
        using CheckedT = std::remove_cvref_t<decltype(*checked)>;
        if constexpr (std::same_as<CheckedT, Nothing>) {
          return invoke_unary_nothing(act, _ctx);
        } else {
          return invoke_unary(act, _ctx, *checked);
        }
      } else {
        auto parsed = decode_params<Request>(_params);
        if (!parsed) {
          return _self.map_decode_error(_ctx, std::move(parsed).error(),
                                        AutoInvalidParams);
        }
        auto checked = invoke_check(check, _ctx, *parsed);
        using CheckRet = std::remove_cvref_t<decltype(checked)>;
        static_assert(internal::is_result_v<CheckRet>,
                      "Two-stage RPC check must return rfl::Result<T>.");
        if (!checked) {
          return _self.map_decode_error(_ctx, std::move(checked).error(),
                                        AutoInvalidParams);
        }
        using CheckedT = std::remove_cvref_t<decltype(*checked)>;
        if constexpr (std::same_as<CheckedT, Nothing>) {
          return invoke_unary_nothing(act, _ctx);
        } else {
          return invoke_unary(act, _ctx, *checked);
        }
      }
    };
    handlers_.insert_or_assign(std::move(_name), std::move(entry));
    return *this;
  }

  template <class CheckFn>
  static auto invoke_check_nothing(const CheckFn& _check, const Context& _ctx) {
    if constexpr (std::invocable<const CheckFn&, const Context&>) {
      return _check(_ctx);
    } else if constexpr (std::invocable<const CheckFn&, const Nothing&>) {
      return _check(Nothing{});
    } else {
      return _check();
    }
  }

  template <class CheckFn, class Request>
  static auto invoke_check(const CheckFn& _check, const Context& _ctx,
                           const Request& _req) {
    if constexpr (std::invocable<const CheckFn&, const Context&,
                                 const Request&>) {
      return _check(_ctx, _req);
    } else {
      return _check(_req);
    }
  }

  std::optional<Response> try_map_exception(std::exception_ptr _ep) const {
    for (const auto& mapper : exception_mappers_) {
      if (auto mapped = mapper(_ep)) {
        return mapped;
      }
    }
    return std::nullopt;
  }

  template <class Request, bool AutoInvalidParams = false, class Service,
            class MemFn>
  Router& add_member_impl(std::string _name, MemFn _mem_fn,
                          Service* _instance) {
    return add_unary_impl<Request, AutoInvalidParams>(
        std::move(_name),
        [_mem_fn, _instance](auto&&... _args)
            -> decltype((_instance->*_mem_fn)(
                std::forward<decltype(_args)>(_args)...)) {
          return (_instance->*_mem_fn)(std::forward<decltype(_args)>(_args)...);
        });
  }

  template <class Request, class Chunk, bool AutoInvalidParams = false,
            class Fn>
  Router& add_stream_impl(std::string _name, Fn&& _fn) {
    auto fn = std::forward<Fn>(_fn);
    HandlerEntry entry{};
    entry.sync_handler =
        [fn = std::move(fn)](const Router& _self, const Context& _ctx,
                             const std::optional<std::string_view> _params,
                             const ChunkEmitFn& _emit_chunk) -> Response {
      ChunkSink<Chunk, WirePs...> sink(
          _emit_chunk ? _emit_chunk
                      : ChunkEmitFn([](std::vector<json::Raw>&&) {}));
      if constexpr (std::same_as<Request, Nothing>) {
        return invoke_stream_nothing(fn, _ctx, sink);
      } else {
        auto parsed = decode_params<Request>(_params);
        if (!parsed) {
          return _self.map_decode_error(_ctx, std::move(parsed).error(),
                                        AutoInvalidParams);
        }
        return invoke_stream(fn, _ctx, *parsed, sink);
      }
    };
    handlers_.insert_or_assign(std::move(_name), std::move(entry));
    return *this;
  }

  template <class Request>
  static Result<Request> decode_params(
      const std::optional<std::string_view> _params) {
    if (!_params.has_value()) {
      if constexpr (internal::is_optional_v<Request>) {
        return Request{};
      } else {
        return json::read<Request, WirePs...>(std::string_view{"{}"});
      }
    }
    return json::read<Request, WirePs...>(*_params);
  }

  template <class Fn>
  static Response invoke_unary_nothing(const Fn& _fn, const Context& _ctx) {
    if constexpr (std::invocable<const Fn&, const Context&>) {
      if constexpr (std::same_as<std::invoke_result_t<const Fn&, const Context&>,
                                 void>) {
        _fn(_ctx);
        return Response::ok(json::Raw{});
      } else {
        return internal::encode_handler_return<WirePs...>(_fn(_ctx));
      }
    } else if constexpr (std::invocable<const Fn&, const Nothing&>) {
      if constexpr (std::same_as<std::invoke_result_t<const Fn&, const Nothing&>,
                                 void>) {
        _fn(Nothing{});
        return Response::ok(json::Raw{});
      } else {
        return internal::encode_handler_return<WirePs...>(_fn(Nothing{}));
      }
    } else {
      if constexpr (std::same_as<std::invoke_result_t<const Fn&>, void>) {
        _fn();
        return Response::ok(json::Raw{});
      } else {
        return internal::encode_handler_return<WirePs...>(_fn());
      }
    }
  }

  template <class Fn, class Request>
  static Response invoke_unary(const Fn& _fn, const Context& _ctx,
                               const Request& _req) {
    if constexpr (std::invocable<const Fn&, const Context&, const Request&>) {
      if constexpr (std::same_as<
                        std::invoke_result_t<const Fn&, const Context&,
                                             const Request&>,
                        void>) {
        _fn(_ctx, _req);
        return Response::ok(json::Raw{});
      } else {
        return internal::encode_handler_return<WirePs...>(_fn(_ctx, _req));
      }
    } else {
      if constexpr (std::same_as<
                        std::invoke_result_t<const Fn&, const Request&>,
                        void>) {
        _fn(_req);
        return Response::ok(json::Raw{});
      } else {
        return internal::encode_handler_return<WirePs...>(_fn(_req));
      }
    }
  }

  template <class Fn, class TypedResp>
  static void invoke_async_nothing(const Fn& _fn, const Context& _ctx,
                                   const TypedResp& _resp) {
    if constexpr (std::invocable<const Fn&, const Context&, TypedResp>) {
      _fn(_ctx, _resp);
    } else if constexpr (std::invocable<const Fn&, const Context&,
                                        const Nothing&, TypedResp>) {
      _fn(_ctx, Nothing{}, _resp);
    } else if constexpr (std::invocable<const Fn&, const Nothing&, TypedResp>) {
      _fn(Nothing{}, _resp);
    } else if constexpr (std::invocable<const Fn&, TypedResp>) {
      _fn(_resp);
    } else if constexpr (std::invocable<const Fn&, const Context&,
                                        AsyncResponder>) {
      _fn(_ctx, _resp.as_raw());
    } else if constexpr (std::invocable<const Fn&, const Context&,
                                        const Nothing&, AsyncResponder>) {
      _fn(_ctx, Nothing{}, _resp.as_raw());
    } else if constexpr (std::invocable<const Fn&, const Nothing&,
                                        AsyncResponder>) {
      _fn(Nothing{}, _resp.as_raw());
    } else {
      _fn(_resp.as_raw());
    }
  }

  template <class Fn, class Request, class TypedResp>
  static void invoke_async(const Fn& _fn, const Context& _ctx,
                           const Request& _req, const TypedResp& _resp) {
    if constexpr (std::invocable<const Fn&, const Context&, const Request&,
                                 TypedResp>) {
      _fn(_ctx, _req, _resp);
    } else if constexpr (std::invocable<const Fn&, const Request&, TypedResp>) {
      _fn(_req, _resp);
    } else if constexpr (std::invocable<const Fn&, const Context&,
                                        const Request&, AsyncResponder>) {
      _fn(_ctx, _req, _resp.as_raw());
    } else {
      _fn(_req, _resp.as_raw());
    }
  }

  template <class Fn, class Sink>
  static Response invoke_stream_nothing(const Fn& _fn, const Context& _ctx,
                                        Sink& _sink) {
    if constexpr (std::invocable<const Fn&, const Context&, Sink&>) {
      if constexpr (std::same_as<
                        std::invoke_result_t<const Fn&, const Context&, Sink&>,
                        void>) {
        _fn(_ctx, _sink);
        return Response::ok(json::Raw{});
      } else {
        return internal::encode_handler_return<WirePs...>(_fn(_ctx, _sink));
      }
    } else {
      if constexpr (std::same_as<std::invoke_result_t<const Fn&, Sink&>, void>) {
        _fn(_sink);
        return Response::ok(json::Raw{});
      } else {
        return internal::encode_handler_return<WirePs...>(_fn(_sink));
      }
    }
  }

  template <class Fn, class Request, class Sink>
  static Response invoke_stream(const Fn& _fn, const Context& _ctx,
                                const Request& _req, Sink& _sink) {
    if constexpr (std::invocable<const Fn&, const Context&, const Request&,
                                 Sink&>) {
      if constexpr (std::same_as<
                        std::invoke_result_t<const Fn&, const Context&,
                                             const Request&, Sink&>,
                        void>) {
        _fn(_ctx, _req, _sink);
        return Response::ok(json::Raw{});
      } else {
        return internal::encode_handler_return<WirePs...>(
            _fn(_ctx, _req, _sink));
      }
    } else {
      if constexpr (std::same_as<
                        std::invoke_result_t<const Fn&, const Request&, Sink&>,
                        void>) {
        _fn(_req, _sink);
        return Response::ok(json::Raw{});
      } else {
        return internal::encode_handler_return<WirePs...>(_fn(_req, _sink));
      }
    }
  }

  struct TransparentStringHash {
    using is_transparent = void;
    std::size_t operator()(const std::string_view _sv) const noexcept {
      return std::hash<std::string_view>{}(_sv);
    }
    std::size_t operator()(const std::string& _s) const noexcept {
      return std::hash<std::string_view>{}(_s);
    }
    std::size_t operator()(const char* _s) const noexcept {
      return std::hash<std::string_view>{}(_s);
    }
  };

  std::unordered_map<std::string, HandlerEntry, TransparentStringHash,
                     std::equal_to<>>
      handlers_{};
  std::vector<BeforeDispatchFn> before_dispatch_hooks_{};
  ContextDecodeErrorMapper decode_error_mapper_{};
  std::vector<ExceptionMapper> exception_mappers_{};
  ControlIdCallback on_interrupt_{};
  ControlIdCallback on_ack_{};
  ControlCallback on_eof_{};
};

/// Emits the JSON Schema for a procedure group (`rfl::rpc::Group<...>` or
/// `std::tuple<...>`), suitable for Effect/TypeScript schema code generation.
template <class Procedures, class... Ps>
std::string to_schema(const json::WriteFlag _flag = 0) {
  return json::to_schema<Procedures, Ps...>(_flag);
}

/// Emits the JSON Schema for a procedure group using customizable
/// `rfl::json::SchemaOptions` (e.g. `SchemaOptions::mcp()`,
/// `SchemaOptions::openai_strict()`).
template <class Procedures, class... Ps>
std::string to_schema(const json::SchemaOptions& _options) {
  return json::to_schema<Procedures, Ps...>(_options);
}

}  // namespace rfl::rpc

#endif
