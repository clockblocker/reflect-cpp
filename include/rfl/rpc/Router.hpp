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

template <class T, class... WirePs>
inline Result<T> JsonFormat::read(const ByteView _bytes, const ReadOptions&) {
  return json::read<T, WirePs...>(_bytes);
}

/// Type-erased completion callback for asynchronous RPC dispatch,
/// parameterized by wire `Format`.
template <class Format>
using BasicAsyncResponder = std::function<void(BasicResponse<Format>)>;

/// Type-erased completion callback for asynchronous JSON RPC dispatch.
using AsyncResponder = BasicAsyncResponder<JsonFormat>;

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
  using type = flatten_group_t<T>;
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

template <class Fn, class Resp, class AsyncResp>
concept is_nothing_async_handler =
    std::invocable<const Fn&, Resp> ||
    std::invocable<const Fn&, const Context&, Resp> ||
    std::invocable<const Fn&, const Nothing&, Resp> ||
    std::invocable<const Fn&, const Context&, const Nothing&, Resp> ||
    std::invocable<const Fn&, AsyncResp> ||
    std::invocable<const Fn&, const Context&, AsyncResp> ||
    std::invocable<const Fn&, const Nothing&, AsyncResp> ||
    std::invocable<const Fn&, const Context&, const Nothing&, AsyncResp>;

template <class Format, class... WirePs, class Ret>
BasicResponse<Format> encode_handler_return(
    Ret&& _ret, const typename Format::WriteOptions& _write_opts = {}) {
  using R = std::remove_cvref_t<Ret>;
  using Resp = BasicResponse<Format>;
  if constexpr (std::same_as<R, Resp>) {
    return std::forward<Ret>(_ret);
  } else if constexpr (std::same_as<R, BasicRpcError<Format>>) {
    return Resp::error(_ret.code, std::move(_ret.message),
                       std::move(_ret.data));
  } else if constexpr (std::same_as<R, RpcError>) {
    return Outcome<Nothing>(std::forward<Ret>(_ret))
        .template encode_as<Format, WirePs...>(_write_opts);
  } else if constexpr (std::same_as<R, Defect>) {
    return Resp{typename Resp::Die{std::forward<Ret>(_ret)}};
  } else if constexpr (std::same_as<R, Interrupted>) {
    return Resp{typename Resp::Interrupt{_ret.fiber_id}};
  } else if constexpr (is_outcome_v<R>) {
    return _ret.template encode_as<Format, WirePs...>(_write_opts);
  } else if constexpr (is_result_v<R>) {
    if (_ret) {
      using ValT = std::remove_cvref_t<decltype(*_ret)>;
      if constexpr (std::same_as<ValT, Nothing>) {
        return Resp::ok(Format::null_raw());
      } else {
        return Resp::ok(Format::template write<WirePs...>(*_ret, _write_opts));
      }
    }
    return Resp::die(_ret.error().what());
  } else if constexpr (std::same_as<R, Nothing>) {
    return Resp::ok(Format::null_raw());
  } else {
    return Resp::ok(Format::template write<WirePs...>(_ret, _write_opts));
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

template <class Format, class... WirePs, class Ret>
BasicResponse<Format> encode_error_return(
    Ret&& _ret, const typename Format::WriteOptions& _write_opts = {}) {
  using R = std::remove_cvref_t<Ret>;
  using Resp = BasicResponse<Format>;
  if constexpr (std::same_as<R, Resp>) {
    return std::forward<Ret>(_ret);
  } else if constexpr (std::same_as<R, BasicRpcError<Format>>) {
    return Resp::error(_ret.code, std::move(_ret.message),
                       std::move(_ret.data));
  } else if constexpr (std::same_as<R, RpcError>) {
    return Outcome<Nothing>(std::forward<Ret>(_ret))
        .template encode_as<Format, WirePs...>(_write_opts);
  } else if constexpr (std::same_as<R, Defect>) {
    return Resp{typename Resp::Die{std::forward<Ret>(_ret)}};
  } else if constexpr (std::same_as<R, Interrupted>) {
    return Resp{typename Resp::Interrupt{_ret.fiber_id}};
  } else {
    return Outcome<Nothing, R>::template encode_failure_as<Format, WirePs...>(
        _ret, _write_opts);
  }
}

template <class Format, class... WirePs, class Ret>
std::optional<BasicResponse<Format>> encode_exception_return(
    Ret&& _ret, const typename Format::WriteOptions& _write_opts = {}) {
  using R = std::remove_cvref_t<Ret>;
  using Resp = BasicResponse<Format>;
  if constexpr (std::same_as<R, std::optional<Resp>>) {
    return std::forward<Ret>(_ret);
  } else if constexpr (is_optional_v<R>) {
    if (!_ret.has_value()) {
      return std::nullopt;
    }
    return encode_error_return<Format, WirePs...>(std::move(*_ret),
                                                  _write_opts);
  } else {
    return encode_error_return<Format, WirePs...>(std::forward<Ret>(_ret),
                                                  _write_opts);
  }
}

template <class Format>
struct OnceResponderState {
  explicit OnceResponderState(
      BasicAsyncResponder<Format> _cb,
      typename Format::WriteOptions _write_opts = {})
      : cb(std::move(_cb)), write_opts(std::move(_write_opts)) {}

  bool is_done() const noexcept { return done.load(std::memory_order_acquire); }

  void deliver(BasicResponse<Format> _resp) {
    if (!done.exchange(true, std::memory_order_acq_rel)) {
      auto fn = std::move(cb);
      if (fn) {
        fn(std::move(_resp));
      }
    }
  }

  std::atomic<bool> done{false};
  BasicAsyncResponder<Format> cb;
  typename Format::WriteOptions write_opts{};
};

}  // namespace internal

/// Thread-safe, copyable completion handle passed to async RPC handlers,
/// parameterized by wire `Format`.
template <class Format, class... WirePs>
class BasicResponder {
 public:
  using ResponseType = BasicResponse<Format>;
  using AsyncResponderType = BasicAsyncResponder<Format>;
  using RawType = typename Format::Raw;
  using WriteOptionsType = typename Format::WriteOptions;

  explicit BasicResponder(AsyncResponderType _cb,
                          WriteOptionsType _write_opts = {})
      : state_(std::make_shared<internal::OnceResponderState<Format>>(
            std::move(_cb), std::move(_write_opts))) {}

  explicit BasicResponder(
      std::shared_ptr<internal::OnceResponderState<Format>> _state)
      : state_(std::move(_state)) {}

  /// Completes with `null` (`rfl::Nothing`).
  void operator()() const {
    state_->deliver(ResponseType::ok(Format::null_raw()));
  }

  /// Completes with any reflectable success value, `Outcome`, `Result`,
  /// `BasicResponse`, `BasicRpcError`, `RpcError`, `Defect`, or `Interrupted`.
  template <class T>
  void operator()(T&& _val) const {
    state_->deliver(internal::encode_handler_return<Format, WirePs...>(
        std::forward<T>(_val), state_->write_opts));
  }

  /// Completes with a `_tag`-discriminated domain error.
  template <class E>
  void fail(const E& _err) const {
    state_->deliver(
        Outcome<Nothing, std::remove_cvref_t<E>>::template encode_failure_as<
            Format, WirePs...>(_err, state_->write_opts));
  }

  /// Completes with an untagged RPC error (`code`, `message`, optional `data`).
  void error(const int _code, std::string _message,
             std::optional<RawType> _data = std::nullopt) const {
    state_->deliver(
        ResponseType::error(_code, std::move(_message), std::move(_data)));
  }

  /// Completes with a protocol defect.
  void die(std::string _message, const int _code = -32603,
           std::string _name = "Error") const {
    state_->deliver(
        ResponseType::die(std::move(_message), _code, std::move(_name)));
  }

  /// Returns a raw `BasicAsyncResponder<Format>` sharing the same at-most-once
  /// state.
  AsyncResponderType as_raw() const {
    return [state = state_](ResponseType _resp) {
      state->deliver(std::move(_resp));
    };
  }

  bool completed() const noexcept { return state_->is_done(); }

 protected:
  std::shared_ptr<internal::OnceResponderState<Format>> state_;
};

/// JSON async completion handle alias.
template <class... WirePs>
using Responder = BasicResponder<JsonFormat, WirePs...>;

/// Procedure-aware `BasicResponder` that automatically wraps any error type
/// listed in `ErrorsTuple` as a `_tag`-discriminated failure response.
template <class Format, class ErrorsTuple, class... WirePs>
class BasicTypedResponder : public BasicResponder<Format, WirePs...> {
 public:
  using Base = BasicResponder<Format, WirePs...>;
  using Base::Base;

  void operator()() const { Base::operator()(); }

  template <class T>
  void operator()(T&& _val) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (internal::tuple_contains_v<U, ErrorsTuple> &&
                  !std::same_as<U, RpcError> &&
                  !std::same_as<U, BasicRpcError<Format>> &&
                  !std::same_as<U, Defect> &&
                  !std::same_as<U, Interrupted> &&
                  !std::same_as<U, BasicResponse<Format>>) {
      this->fail(_val);
    } else {
      Base::operator()(std::forward<T>(_val));
    }
  }
};

/// JSON procedure-aware async completion handle alias.
template <class ErrorsTuple, class... WirePs>
using TypedResponder = BasicTypedResponder<JsonFormat, ErrorsTuple, WirePs...>;

/// Transport-, protocol-, and wire-format-agnostic RPC method registry &
/// dispatcher.
///
/// Template parameter `Format` selects the wire serialization policy (for
/// example `rfl::rpc::JsonFormat` via `rfl::rpc::Router<WirePs...>`, or
/// `rfl::rpc::MsgPackFormat` via `rfl::rpc::MsgPackRouter<WirePs...>`).
/// Template parameters `WirePs...` are standard `reflect-cpp` processors
/// applied to every request read and every response write (for example
/// `rfl::SnakeCaseToCamelCase, rfl::NoExtraFields`).
template <class Format, class... WirePs>
class BasicRouter {
 public:
  using FormatType = Format;
  using RawType = typename Format::Raw;
  using ByteViewType = typename Format::ByteView;
  using ReadOptionsType = typename Format::ReadOptions;
  using WriteOptionsType = typename Format::WriteOptions;
  using ResponseType = BasicResponse<Format>;
  using AsyncResponderType = BasicAsyncResponder<Format>;
  using ChunkEmitFn = std::function<void(std::vector<RawType>&&)>;
  using RawHandler = std::function<ResponseType(
      const BasicRouter&, const Context&, std::optional<ByteViewType>,
      const ChunkEmitFn&, const ReadOptionsType&, const WriteOptionsType&)>;
  using RawAsyncHandler = std::function<void(
      const BasicRouter&, const Context&, std::optional<ByteViewType>,
      const ChunkEmitFn&, const ReadOptionsType&,
      std::shared_ptr<internal::OnceResponderState<Format>>)>;
  using ResponderType = BasicResponder<Format, WirePs...>;
  using BeforeDispatchFn =
      std::function<std::optional<ResponseType>(const Context&)>;
  using DecodeErrorMapper = std::function<ResponseType(Error&&)>;
  using ContextDecodeErrorMapper =
      std::function<ResponseType(const Context&, Error&&)>;
  using ExceptionMapper =
      std::function<std::optional<ResponseType>(std::exception_ptr)>;
  using ControlIdCallback = std::function<void(const RequestId&)>;
  using ControlCallback = std::function<void()>;

  struct HandlerEntry {
    RawHandler sync_handler{};
    RawAsyncHandler async_handler{};
    bool is_async = false;
  };

  BasicRouter() = default;

  /// Helper to serialize a typed success value using this router's wire
  /// format and processors.
  template <class Success>
  static ResponseType succeed(const Success& _value,
                              const WriteOptionsType& _write_opts = {}) {
    if constexpr (std::same_as<std::remove_cvref_t<Success>, Nothing>) {
      return ResponseType::ok(Format::null_raw());
    } else {
      return ResponseType::ok(
          Format::template write<WirePs...>(_value, _write_opts));
    }
  }

  /// Helper to serialize a typed domain error as a `_tag`-discriminated
  /// failure using this router's wire format, processors, and `ErrorTraits<E>`.
  template <class E>
  static ResponseType fail(const E& _error,
                           const WriteOptionsType& _write_opts = {}) {
    return Outcome<Nothing, std::remove_cvref_t<E>>::template encode_failure_as<
        Format, WirePs...>(_error, _write_opts);
  }

  /// Helper to create a defect response.
  static ResponseType die(std::string _message, const int _code = -32603,
                          std::string _name = "Error") {
    return ResponseType::die(std::move(_message), _code, std::move(_name));
  }

  /// Registers composable middleware invoked in registration order AFTER method
  /// lookup (`-32601`) and BEFORE parameter decoding (`-32602`).
  /// The first hook returning an engaged response short-circuits dispatch.
  BasicRouter& before_dispatch(BeforeDispatchFn _fn) {
    auto fn = std::move(_fn);
    before_dispatch_hooks_.push_back(
        [fn = std::move(fn)](const Context& _ctx,
                             const WriteOptionsType&)
            -> std::optional<ResponseType> { return fn(_ctx); });
    return *this;
  }

  template <class Fn>
    requires(std::invocable<Fn, const Context&> &&
             !std::same_as<std::remove_cvref_t<Fn>, BeforeDispatchFn> &&
             !std::same_as<
                 std::remove_cvref_t<std::invoke_result_t<Fn, const Context&>>,
                 std::optional<ResponseType>>)
  BasicRouter& before_dispatch(Fn&& _fn) {
    auto fn = std::forward<Fn>(_fn);
    before_dispatch_hooks_.push_back(
        [fn = std::move(fn)](const Context& _ctx,
                             const WriteOptionsType& _write_opts)
            -> std::optional<ResponseType> {
          return internal::encode_exception_return<Format, WirePs...>(
              fn(_ctx), _write_opts);
        });
    return *this;
  }

  /// Customizes how request decode/validation failures (`rfl::Error`) are
  /// mapped to an RPC response.
  BasicRouter& on_decode_error(ContextDecodeErrorMapper _mapper) {
    auto mapper = std::move(_mapper);
    decode_error_mapper_ = [mapper = std::move(mapper)](
                               const Context& _ctx, Error&& _err,
                               const WriteOptionsType&) -> ResponseType {
      return mapper(_ctx, std::move(_err));
    };
    return *this;
  }

  BasicRouter& on_decode_error(DecodeErrorMapper _mapper) {
    auto mapper = std::move(_mapper);
    decode_error_mapper_ = [mapper = std::move(mapper)](
                               const Context&, Error&& _err,
                               const WriteOptionsType&) -> ResponseType {
      return mapper(std::move(_err));
    };
    return *this;
  }

  template <class Fn>
    requires(std::invocable<Fn, const Context&, Error&&> &&
             !std::same_as<std::remove_cvref_t<Fn>, ContextDecodeErrorMapper>)
  BasicRouter& on_decode_error(Fn&& _fn) {
    using Ret =
        std::remove_cvref_t<std::invoke_result_t<Fn, const Context&, Error&&>>;
    auto fn = std::forward<Fn>(_fn);
    if constexpr (std::same_as<Ret, ResponseType>) {
      decode_error_mapper_ = [fn = std::move(fn)](
                                 const Context& _ctx, Error&& _err,
                                 const WriteOptionsType&) -> ResponseType {
        return fn(_ctx, std::move(_err));
      };
    } else {
      decode_error_mapper_ =
          [fn = std::move(fn)](const Context& _ctx, Error&& _err,
                               const WriteOptionsType& _write_opts)
              -> ResponseType {
            return internal::encode_error_return<Format, WirePs...>(
                fn(_ctx, std::move(_err)), _write_opts);
          };
    }
    return *this;
  }

  template <class Fn>
    requires(std::invocable<Fn, Error&&> &&
             !std::invocable<Fn, const Context&, Error&&> &&
             !std::same_as<std::remove_cvref_t<Fn>, DecodeErrorMapper>)
  BasicRouter& on_decode_error(Fn&& _fn) {
    auto fn = std::forward<Fn>(_fn);
    decode_error_mapper_ =
        [fn = std::move(fn)](const Context&, Error&& _err,
                             const WriteOptionsType& _write_opts)
            -> ResponseType {
          return internal::encode_error_return<Format, WirePs...>(
              fn(std::move(_err)), _write_opts);
        };
    return *this;
  }

  /// Registers a generic exception mapper tried in registration order before
  /// falling through to default `Die`. Return `std::nullopt` to decline.
  BasicRouter& on_exception(ExceptionMapper _mapper) {
    auto mapper = std::move(_mapper);
    exception_mappers_.push_back(
        [mapper = std::move(mapper)](std::exception_ptr _ep,
                                     const WriteOptionsType&)
            -> std::optional<ResponseType> { return mapper(_ep); });
    return *this;
  }

  /// Registers a typed exception mapper for `const Ex&`, tried in registration
  /// order.
  template <class Ex, class Fn>
    requires std::invocable<Fn, const Ex&>
  BasicRouter& on_exception(Fn&& _fn) {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    auto fn = std::forward<Fn>(_fn);
    exception_mappers_.push_back(
        [fn = std::move(fn)](std::exception_ptr _ep,
                             const WriteOptionsType& _write_opts)
            -> std::optional<ResponseType> {
          try {
            std::rethrow_exception(_ep);
          } catch (const Ex& _ex) {
            return internal::encode_exception_return<Format, WirePs...>(
                fn(_ex), _write_opts);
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
  BasicRouter& on_interrupt(ControlIdCallback _cb) {
    on_interrupt_ = std::move(_cb);
    return *this;
  }

  /// Registers a callback for `@effect/rpc/Ack` / `Ack` control messages.
  BasicRouter& on_ack(ControlIdCallback _cb) {
    on_ack_ = std::move(_cb);
    return *this;
  }

  /// Registers a callback for `@effect/rpc/Eof` / `Eof` control messages.
  BasicRouter& on_eof(ControlCallback _cb) {
    on_eof_ = std::move(_cb);
    return *this;
  }

  /// Registers a unary handler for a Procedure contract type.
  template <class Procedure, class Fn>
  BasicRouter& add(Fn&& _fn) {
    using Request = internal::procedure_payload_t<Procedure>;
    constexpr bool kAutoInvalidParams =
        internal::procedure_has_invalid_params_v<Procedure>;
    return add_unary_impl<Request, kAutoInvalidParams>(
        internal::procedure_name<Procedure>(), std::forward<Fn>(_fn));
  }

  /// Registers a unary handler by compile-time string name, deducing the
  /// request type from `_fn`'s signature.
  template <rfl::internal::StringLiteral Name, class Fn>
  BasicRouter& add(Fn&& _fn) {
    using Request = internal::deduced_request_t<Fn>;
    return add_unary_impl<Request>(Name.str(), std::forward<Fn>(_fn));
  }

  /// Registers a unary handler by compile-time string name and explicit
  /// `Request` type (supports generic lambdas).
  template <rfl::internal::StringLiteral Name, class Request, class Fn>
  BasicRouter& add(Fn&& _fn) {
    return add_unary_impl<Request>(Name.str(), std::forward<Fn>(_fn));
  }

  /// Registers a unary handler by runtime string name, deducing `Request`
  /// from `_fn`'s signature.
  template <class Fn>
  BasicRouter& add(std::string _name, Fn&& _fn) {
    using Request = internal::deduced_request_t<Fn>;
    return add_unary_impl<Request>(std::move(_name), std::forward<Fn>(_fn));
  }

  /// Registers a unary handler by runtime string name with explicit `Request`.
  template <class Request, class Fn>
  BasicRouter& add_typed(std::string _name, Fn&& _fn) {
    return add_unary_impl<Request>(std::move(_name), std::forward<Fn>(_fn));
  }

  /// Registers a two-stage checked unary handler for a Procedure contract.
  template <class Procedure, class CheckFn, class ActFn>
    requires(!std::is_member_function_pointer_v<std::remove_cvref_t<CheckFn>>)
  BasicRouter& add(CheckFn&& _check, ActFn&& _act) {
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
  BasicRouter& add(CheckFn&& _check, ActFn&& _act) {
    using Request = internal::deduced_request_t<CheckFn>;
    return add_checked_impl<Request>(Name.str(), std::forward<CheckFn>(_check),
                                     std::forward<ActFn>(_act));
  }

  /// Binds a C++ member function on `_instance` under a Procedure contract.
  template <class Procedure, class Service, class MemFn>
    requires std::is_member_function_pointer_v<std::remove_cvref_t<MemFn>>
  BasicRouter& add(MemFn _mem_fn, Service* _instance) {
    using Request = internal::procedure_payload_t<Procedure>;
    constexpr bool kAutoInvalidParams =
        internal::procedure_has_invalid_params_v<Procedure>;
    return add_member_impl<Request, kAutoInvalidParams>(
        internal::procedure_name<Procedure>(), _mem_fn, _instance);
  }

  /// Binds a C++ member function on `_instance` under a compile-time name.
  template <rfl::internal::StringLiteral Name, class Service, class MemFn>
    requires std::is_member_function_pointer_v<std::remove_cvref_t<MemFn>>
  BasicRouter& add(MemFn _mem_fn, Service* _instance) {
    using Request = internal::deduced_request_t<MemFn>;
    return add_member_impl<Request>(Name.str(), _mem_fn, _instance);
  }

  /// Registers an async handler for a Procedure contract type.
  template <class Procedure, class Fn>
  BasicRouter& add_async(Fn&& _fn) {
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
  BasicRouter& add_async(Fn&& _fn) {
    return add_async_impl<Request, std::tuple<>>(Name.str(),
                                                 std::forward<Fn>(_fn));
  }

  /// Registers an async handler by compile-time string name.
  template <rfl::internal::StringLiteral Name, class Fn>
  BasicRouter& add_async(Fn&& _fn) {
    if constexpr (internal::is_nothing_async_handler<
                      std::remove_cvref_t<Fn>, ResponderType,
                      AsyncResponderType>) {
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
  BasicRouter& add_async(std::string _name, Fn&& _fn) {
    if constexpr (internal::is_nothing_async_handler<
                      std::remove_cvref_t<Fn>, ResponderType,
                      AsyncResponderType>) {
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
  BasicRouter& add_async_typed(std::string _name, Fn&& _fn) {
    return add_async_impl<Request, std::tuple<>>(std::move(_name),
                                                 std::forward<Fn>(_fn));
  }

  /// Registers a streaming handler for a `StreamProcedure` contract.
  template <class StreamProc, class Fn>
  BasicRouter& add_stream(Fn&& _fn) {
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
  BasicRouter& add_stream(Fn&& _fn) {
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
  ResponseType dispatch(const Context& _ctx,
                        const std::optional<ByteViewType> _params,
                        const ChunkEmitFn& _emit_chunk = {},
                        void* const _user_data = nullptr,
                        const ReadOptionsType& _read_opts = {},
                        const WriteOptionsType& _write_opts = {}) const {
    const auto it = handlers_.find(_ctx.method);
    if (it == handlers_.end()) {
      return ResponseType::die("Unknown method: " + std::string(_ctx.method),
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

    auto run = [&]() -> ResponseType {
      for (const auto& hook : before_dispatch_hooks_) {
        if (auto early = hook(effective_ctx, _write_opts)) {
          return std::move(*early);
        }
      }
      if (!entry.is_async) [[likely]] {
        return entry.sync_handler(*this, effective_ctx, _params, _emit_chunk,
                                  _read_opts, _write_opts);
      }
      struct SyncBridge {
        std::mutex mtx{};
        bool closed = false;
        std::optional<ResponseType> resp = std::nullopt;
      };
      auto bridge = std::make_shared<SyncBridge>();
      auto once_state = std::make_shared<internal::OnceResponderState<Format>>(
          [bridge](ResponseType _resp) {
            std::lock_guard<std::mutex> lock(bridge->mtx);
            if (!bridge->closed) {
              bridge->resp = std::move(_resp);
            }
          },
          _write_opts);
      entry.async_handler(*this, effective_ctx, _params, _emit_chunk,
                          _read_opts, std::move(once_state));
      std::lock_guard<std::mutex> lock(bridge->mtx);
      bridge->closed = true;
      if (bridge->resp.has_value()) {
        return std::move(*bridge->resp);
      }
      return ResponseType::die("Async procedure '" +
                                   std::string(effective_ctx.method) +
                                   "' requires handle_frame_async",
                               -32603);
    };

#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
      return run();
    } catch (const std::exception& _e) {
      if (auto mapped =
              try_map_exception(std::current_exception(), _write_opts)) {
        return std::move(*mapped);
      }
      return ResponseType::die(_e.what());
    } catch (...) {
      if (auto mapped =
              try_map_exception(std::current_exception(), _write_opts)) {
        return std::move(*mapped);
      }
      return ResponseType::die("Unknown exception");
    }
#else
    return run();
#endif
  }

  /// Dispatches one parsed request asynchronously against registered handlers.
  void dispatch_async(const Context& _ctx,
                      const std::optional<ByteViewType> _params,
                      AsyncResponderType _respond,
                      const ChunkEmitFn& _emit_chunk = {},
                      void* const _user_data = nullptr,
                      const ReadOptionsType& _read_opts = {},
                      const WriteOptionsType& _write_opts = {}) const {
    const auto it = handlers_.find(_ctx.method);
    if (it == handlers_.end()) {
      if (_respond) {
        _respond(ResponseType::die(
            "Unknown method: " + std::string(_ctx.method), -32601));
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
      std::optional<ResponseType> out;
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
      try {
        for (const auto& hook : before_dispatch_hooks_) {
          if (auto early = hook(effective_ctx, _write_opts)) {
            out = std::move(*early);
            break;
          }
        }
        if (!out.has_value()) {
          out = entry.sync_handler(*this, effective_ctx, _params, _emit_chunk,
                                   _read_opts, _write_opts);
        }
      } catch (const std::exception& _e) {
        if (auto mapped =
                try_map_exception(std::current_exception(), _write_opts)) {
          out = std::move(*mapped);
        } else {
          out = ResponseType::die(_e.what());
        }
      } catch (...) {
        if (auto mapped =
                try_map_exception(std::current_exception(), _write_opts)) {
          out = std::move(*mapped);
        } else {
          out = ResponseType::die("Unknown exception");
        }
      }
#else
      for (const auto& hook : before_dispatch_hooks_) {
        if (auto early = hook(effective_ctx, _write_opts)) {
          out = std::move(*early);
          break;
        }
      }
      if (!out.has_value()) {
        out = entry.sync_handler(*this, effective_ctx, _params, _emit_chunk,
                                 _read_opts, _write_opts);
      }
#endif
      if (_respond && out.has_value()) {
        _respond(std::move(*out));
      }
      return;
    }

    auto state = std::make_shared<internal::OnceResponderState<Format>>(
        std::move(_respond), _write_opts);
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
      for (const auto& hook : before_dispatch_hooks_) {
        if (auto early = hook(effective_ctx, _write_opts)) {
          state->deliver(std::move(*early));
          return;
        }
      }
      entry.async_handler(*this, effective_ctx, _params, _emit_chunk,
                          _read_opts, state);
    } catch (const std::exception& _e) {
      if (state->is_done()) throw;
      if (auto mapped =
              try_map_exception(std::current_exception(), _write_opts)) {
        state->deliver(std::move(*mapped));
      } else {
        state->deliver(ResponseType::die(_e.what()));
      }
    } catch (...) {
      if (state->is_done()) throw;
      if (auto mapped =
              try_map_exception(std::current_exception(), _write_opts)) {
        state->deliver(std::move(*mapped));
      } else {
        state->deliver(ResponseType::die("Unknown exception"));
      }
    }
#else
    for (const auto& hook : before_dispatch_hooks_) {
      if (auto early = hook(effective_ctx, _write_opts)) {
        state->deliver(std::move(*early));
        return;
      }
    }
    entry.async_handler(*this, effective_ctx, _params, _emit_chunk, _read_opts,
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

  ResponseType map_decode_error(
      const Context& _ctx, Error&& _err,
      const bool _auto_invalid_params = false,
      const WriteOptionsType& _write_opts = {}) const {
    if (decode_error_mapper_) {
      return decode_error_mapper_(_ctx, std::move(_err), _write_opts);
    }
    if (_auto_invalid_params) {
      return Outcome<Nothing, InvalidParams>::template encode_failure_as<
          Format, WirePs...>(InvalidParams::from_error(std::move(_err)),
                             _write_opts);
    }
    return ResponseType::die(_err.what(), -32602);
  }

  ResponseType map_decode_error(
      Error&& _err, const bool _auto_invalid_params = false,
      const WriteOptionsType& _write_opts = {}) const {
    return map_decode_error(Context{}, std::move(_err), _auto_invalid_params,
                            _write_opts);
  }

 private:
  using InternalBeforeDispatchFn = std::function<std::optional<ResponseType>(
      const Context&, const WriteOptionsType&)>;
  using InternalDecodeErrorMapper = std::function<ResponseType(
      const Context&, Error&&, const WriteOptionsType&)>;
  using InternalExceptionMapper = std::function<std::optional<ResponseType>(
      std::exception_ptr, const WriteOptionsType&)>;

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
  BasicRouter& add_unary_impl(std::string _name, Fn&& _fn) {
    auto fn = std::forward<Fn>(_fn);
    HandlerEntry entry{};
    entry.sync_handler =
        [fn = std::move(fn)](const BasicRouter& _self, const Context& _ctx,
                             const std::optional<ByteViewType> _params,
                             const ChunkEmitFn&,
                             const ReadOptionsType& _read_opts,
                             const WriteOptionsType& _write_opts)
            -> ResponseType {
      if constexpr (std::same_as<Request, Nothing>) {
        return invoke_unary_nothing(fn, _ctx, _write_opts);
      } else {
        auto parsed = decode_params<Request>(_params, _read_opts);
        if (!parsed) {
          return _self.map_decode_error(_ctx, std::move(parsed).error(),
                                        AutoInvalidParams, _write_opts);
        }
        return invoke_unary(fn, _ctx, *parsed, _write_opts);
      }
    };
    handlers_.insert_or_assign(std::move(_name), std::move(entry));
    return *this;
  }

  template <class Request, class ErrorsTuple, bool AutoInvalidParams = false,
            class Fn>
  BasicRouter& add_async_impl(std::string _name, Fn&& _fn) {
    auto fn = std::forward<Fn>(_fn);
    HandlerEntry entry{};
    entry.is_async = true;
    entry.async_handler =
        [fn = std::move(fn)](
            const BasicRouter& _self, const Context& _ctx,
            const std::optional<ByteViewType> _params, const ChunkEmitFn&,
            const ReadOptionsType& _read_opts,
            std::shared_ptr<internal::OnceResponderState<Format>> _state) {
          const WriteOptionsType write_opts = _state->write_opts;
          BasicTypedResponder<Format, ErrorsTuple, WirePs...> responder(
              std::move(_state));
          if constexpr (std::same_as<Request, Nothing>) {
            invoke_async_nothing(fn, _ctx, responder);
          } else {
            auto parsed = decode_params<Request>(_params, _read_opts);
            if (!parsed) {
              responder(_self.map_decode_error(_ctx, std::move(parsed).error(),
                                               AutoInvalidParams, write_opts));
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
  BasicRouter& add_checked_impl(std::string _name, CheckFn&& _check,
                                ActFn&& _act) {
    auto check = std::forward<CheckFn>(_check);
    auto act = std::forward<ActFn>(_act);
    HandlerEntry entry{};
    entry.sync_handler =
        [check = std::move(check), act = std::move(act)](
            const BasicRouter& _self, const Context& _ctx,
            const std::optional<ByteViewType> _params, const ChunkEmitFn&,
            const ReadOptionsType& _read_opts,
            const WriteOptionsType& _write_opts) -> ResponseType {
      if constexpr (std::same_as<Request, Nothing>) {
        auto checked = invoke_check_nothing(check, _ctx);
        using CheckRet = std::remove_cvref_t<decltype(checked)>;
        static_assert(internal::is_result_v<CheckRet>,
                      "Two-stage RPC check must return rfl::Result<T>.");
        if (!checked) {
          return _self.map_decode_error(_ctx, std::move(checked).error(),
                                        AutoInvalidParams, _write_opts);
        }
        using CheckedT = std::remove_cvref_t<decltype(*checked)>;
        if constexpr (std::same_as<CheckedT, Nothing>) {
          return invoke_unary_nothing(act, _ctx, _write_opts);
        } else {
          return invoke_unary(act, _ctx, *checked, _write_opts);
        }
      } else {
        auto parsed = decode_params<Request>(_params, _read_opts);
        if (!parsed) {
          return _self.map_decode_error(_ctx, std::move(parsed).error(),
                                        AutoInvalidParams, _write_opts);
        }
        auto checked = invoke_check(check, _ctx, *parsed);
        using CheckRet = std::remove_cvref_t<decltype(checked)>;
        static_assert(internal::is_result_v<CheckRet>,
                      "Two-stage RPC check must return rfl::Result<T>.");
        if (!checked) {
          return _self.map_decode_error(_ctx, std::move(checked).error(),
                                        AutoInvalidParams, _write_opts);
        }
        using CheckedT = std::remove_cvref_t<decltype(*checked)>;
        if constexpr (std::same_as<CheckedT, Nothing>) {
          return invoke_unary_nothing(act, _ctx, _write_opts);
        } else {
          return invoke_unary(act, _ctx, *checked, _write_opts);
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

  std::optional<ResponseType> try_map_exception(
      std::exception_ptr _ep, const WriteOptionsType& _write_opts) const {
    for (const auto& mapper : exception_mappers_) {
      if (auto mapped = mapper(_ep, _write_opts)) {
        return mapped;
      }
    }
    return std::nullopt;
  }

  template <class Request, bool AutoInvalidParams = false, class Service,
            class MemFn>
  BasicRouter& add_member_impl(std::string _name, MemFn _mem_fn,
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
  BasicRouter& add_stream_impl(std::string _name, Fn&& _fn) {
    auto fn = std::forward<Fn>(_fn);
    HandlerEntry entry{};
    entry.sync_handler =
        [fn = std::move(fn)](const BasicRouter& _self, const Context& _ctx,
                             const std::optional<ByteViewType> _params,
                             const ChunkEmitFn& _emit_chunk,
                             const ReadOptionsType& _read_opts,
                             const WriteOptionsType& _write_opts)
            -> ResponseType {
      BasicChunkSink<Format, Chunk, WirePs...> sink(
          _emit_chunk ? _emit_chunk : ChunkEmitFn([](std::vector<RawType>&&) {}),
          _write_opts);
      if constexpr (std::same_as<Request, Nothing>) {
        return invoke_stream_nothing(fn, _ctx, sink, _write_opts);
      } else {
        auto parsed = decode_params<Request>(_params, _read_opts);
        if (!parsed) {
          return _self.map_decode_error(_ctx, std::move(parsed).error(),
                                        AutoInvalidParams, _write_opts);
        }
        return invoke_stream(fn, _ctx, *parsed, sink, _write_opts);
      }
    };
    handlers_.insert_or_assign(std::move(_name), std::move(entry));
    return *this;
  }

  template <class Request>
  static Result<Request> decode_params(
      const std::optional<ByteViewType> _params,
      const ReadOptionsType& _read_opts) {
    if (!_params.has_value()) {
      if constexpr (internal::is_optional_v<Request>) {
        return Request{};
      } else {
        return Format::template read<Request, WirePs...>(
            Format::empty_object_bytes(), _read_opts);
      }
    }
    return Format::template read<Request, WirePs...>(*_params, _read_opts);
  }

  template <class Fn>
  static ResponseType invoke_unary_nothing(
      const Fn& _fn, const Context& _ctx,
      const WriteOptionsType& _write_opts) {
    if constexpr (std::invocable<const Fn&, const Context&>) {
      if constexpr (std::same_as<std::invoke_result_t<const Fn&, const Context&>,
                                 void>) {
        _fn(_ctx);
        return ResponseType::ok(Format::null_raw());
      } else {
        return internal::encode_handler_return<Format, WirePs...>(_fn(_ctx),
                                                                  _write_opts);
      }
    } else if constexpr (std::invocable<const Fn&, const Nothing&>) {
      if constexpr (std::same_as<std::invoke_result_t<const Fn&, const Nothing&>,
                                 void>) {
        _fn(Nothing{});
        return ResponseType::ok(Format::null_raw());
      } else {
        return internal::encode_handler_return<Format, WirePs...>(
            _fn(Nothing{}), _write_opts);
      }
    } else {
      if constexpr (std::same_as<std::invoke_result_t<const Fn&>, void>) {
        _fn();
        return ResponseType::ok(Format::null_raw());
      } else {
        return internal::encode_handler_return<Format, WirePs...>(_fn(),
                                                                  _write_opts);
      }
    }
  }

  template <class Fn, class Request>
  static ResponseType invoke_unary(const Fn& _fn, const Context& _ctx,
                                   const Request& _req,
                                   const WriteOptionsType& _write_opts) {
    if constexpr (std::invocable<const Fn&, const Context&, const Request&>) {
      if constexpr (std::same_as<
                        std::invoke_result_t<const Fn&, const Context&,
                                             const Request&>,
                        void>) {
        _fn(_ctx, _req);
        return ResponseType::ok(Format::null_raw());
      } else {
        return internal::encode_handler_return<Format, WirePs...>(
            _fn(_ctx, _req), _write_opts);
      }
    } else {
      if constexpr (std::same_as<
                        std::invoke_result_t<const Fn&, const Request&>,
                        void>) {
        _fn(_req);
        return ResponseType::ok(Format::null_raw());
      } else {
        return internal::encode_handler_return<Format, WirePs...>(_fn(_req),
                                                                  _write_opts);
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
                                        AsyncResponderType>) {
      _fn(_ctx, _resp.as_raw());
    } else if constexpr (std::invocable<const Fn&, const Context&,
                                        const Nothing&, AsyncResponderType>) {
      _fn(_ctx, Nothing{}, _resp.as_raw());
    } else if constexpr (std::invocable<const Fn&, const Nothing&,
                                        AsyncResponderType>) {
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
                                        const Request&, AsyncResponderType>) {
      _fn(_ctx, _req, _resp.as_raw());
    } else {
      _fn(_req, _resp.as_raw());
    }
  }

  template <class Fn, class Sink>
  static ResponseType invoke_stream_nothing(
      const Fn& _fn, const Context& _ctx, Sink& _sink,
      const WriteOptionsType& _write_opts) {
    if constexpr (std::invocable<const Fn&, const Context&, Sink&>) {
      if constexpr (std::same_as<
                        std::invoke_result_t<const Fn&, const Context&, Sink&>,
                        void>) {
        _fn(_ctx, _sink);
        return ResponseType::ok(Format::null_raw());
      } else {
        return internal::encode_handler_return<Format, WirePs...>(
            _fn(_ctx, _sink), _write_opts);
      }
    } else {
      if constexpr (std::same_as<std::invoke_result_t<const Fn&, Sink&>, void>) {
        _fn(_sink);
        return ResponseType::ok(Format::null_raw());
      } else {
        return internal::encode_handler_return<Format, WirePs...>(_fn(_sink),
                                                                  _write_opts);
      }
    }
  }

  template <class Fn, class Request, class Sink>
  static ResponseType invoke_stream(const Fn& _fn, const Context& _ctx,
                                    const Request& _req, Sink& _sink,
                                    const WriteOptionsType& _write_opts) {
    if constexpr (std::invocable<const Fn&, const Context&, const Request&,
                                 Sink&>) {
      if constexpr (std::same_as<
                        std::invoke_result_t<const Fn&, const Context&,
                                             const Request&, Sink&>,
                        void>) {
        _fn(_ctx, _req, _sink);
        return ResponseType::ok(Format::null_raw());
      } else {
        return internal::encode_handler_return<Format, WirePs...>(
            _fn(_ctx, _req, _sink), _write_opts);
      }
    } else {
      if constexpr (std::same_as<
                        std::invoke_result_t<const Fn&, const Request&, Sink&>,
                        void>) {
        _fn(_req, _sink);
        return ResponseType::ok(Format::null_raw());
      } else {
        return internal::encode_handler_return<Format, WirePs...>(
            _fn(_req, _sink), _write_opts);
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
  std::vector<InternalBeforeDispatchFn> before_dispatch_hooks_{};
  InternalDecodeErrorMapper decode_error_mapper_{};
  std::vector<InternalExceptionMapper> exception_mappers_{};
  ControlIdCallback on_interrupt_{};
  ControlIdCallback on_ack_{};
  ControlCallback on_eof_{};
};

/// JSON RPC router alias (`rfl::rpc::BasicRouter<rfl::rpc::JsonFormat, ...>`).
template <class... WirePs>
using Router = BasicRouter<JsonFormat, WirePs...>;

/// Emits the JSON Schema for a procedure group (`rfl::rpc::Group<...>`, nested
/// group composition, `std::tuple<...>`, or a single procedure contract),
/// suitable for Effect/TypeScript schema code generation.
template <class Procedures, class... Ps>
std::string to_schema(const json::WriteFlag _flag = 0) {
  return json::to_schema<flatten_group_t<Procedures>, Ps...>(_flag);
}

/// Emits the JSON Schema for a procedure group using customizable
/// `rfl::json::SchemaOptions` (e.g. `SchemaOptions::mcp()`,
/// `SchemaOptions::openai_strict()`).
template <class Procedures, class... Ps>
std::string to_schema(const json::SchemaOptions& _options) {
  return json::to_schema<flatten_group_t<Procedures>, Ps...>(_options);
}

}  // namespace rfl::rpc

#endif
