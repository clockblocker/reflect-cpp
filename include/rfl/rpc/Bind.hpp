#ifndef RFL_RPC_BIND_HPP_
#define RFL_RPC_BIND_HPP_

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

#include "../StringLiteral.hpp"
#include "Types.hpp"

namespace rfl::rpc {

/// Zero-size dispatch tag identifying a procedure contract in overloaded
/// `Handle(rfl::rpc::Of<Proc>, ...)` handler sets.
template <class Proc>
struct Of {
  using Procedure = std::remove_cvref_t<Proc>;
  using Traits = ProcedureTraits<Procedure>;
};

namespace internal {
struct TypedResultDisabledValCtor {};
struct TypedResultDisabledErrCtor {};
}  // namespace internal

/// Move-friendly typed outcome (`T` value or `E` domain error) suitable for
/// typed RPC handlers and domain helper functions.
///
/// Uses `std::get_if` exclusively so it compiles cleanly under
/// `-fno-exceptions -fno-rtti`. When `T` matches `EmptyTag` (default
/// `rfl::Nothing`), default construction (`return {};`) produces a success
/// outcome.
template <class T, class E, class EmptyTag = Nothing>
class TypedResult {
 public:
  using value_type = T;
  using error_type = E;
  using empty_tag = EmptyTag;

  static TypedResult ok(T _value) noexcept(
      std::is_nothrow_move_constructible_v<T>) {
    return TypedResult(std::in_place_index<0>, std::move(_value));
  }

  static TypedResult err(E _error) noexcept(
      std::is_nothrow_move_constructible_v<E>) {
    return TypedResult(std::in_place_index<1>, std::move(_error));
  }

  TypedResult(std::conditional_t<std::is_same_v<T, E>,
                                 internal::TypedResultDisabledValCtor, T>
                  _value) noexcept(std::is_nothrow_move_constructible_v<T>)
    requires(!std::is_same_v<T, E>)
      : storage_(std::in_place_index<0>, std::move(_value)) {}

  TypedResult(std::conditional_t<std::is_same_v<T, E>,
                                 internal::TypedResultDisabledErrCtor, E>
                  _error) noexcept(std::is_nothrow_move_constructible_v<E>)
    requires(!std::is_same_v<T, E>)
      : storage_(std::in_place_index<1>, std::move(_error)) {}

  TypedResult() noexcept(std::is_nothrow_default_constructible_v<T>)
    requires std::is_same_v<T, EmptyTag>
      : storage_(std::in_place_index<0>) {}

  explicit operator bool() const noexcept { return storage_.index() == 0U; }
  bool has_value() const noexcept { return storage_.index() == 0U; }

  T& value() & noexcept { return *std::get_if<0>(&storage_); }
  const T& value() const& noexcept { return *std::get_if<0>(&storage_); }
  T&& value() && noexcept { return std::move(*std::get_if<0>(&storage_)); }
  const T&& value() const&& noexcept {
    return std::move(*std::get_if<0>(&storage_));
  }

  T& operator*() & noexcept { return value(); }
  const T& operator*() const& noexcept { return value(); }
  T&& operator*() && noexcept { return std::move(*this).value(); }
  const T&& operator*() const&& noexcept { return std::move(*this).value(); }

  T* operator->() noexcept { return std::get_if<0>(&storage_); }
  const T* operator->() const noexcept { return std::get_if<0>(&storage_); }

  E& error() & noexcept { return *std::get_if<1>(&storage_); }
  const E& error() const& noexcept { return *std::get_if<1>(&storage_); }
  E&& error() && noexcept { return std::move(*std::get_if<1>(&storage_)); }
  const E&& error() const&& noexcept {
    return std::move(*std::get_if<1>(&storage_));
  }

 private:
  template <std::size_t _idx, class Arg>
  explicit TypedResult(std::in_place_index_t<_idx> _tag, Arg&& _arg) noexcept(
      std::is_nothrow_constructible_v<std::variant<T, E>,
                                      std::in_place_index_t<_idx>, Arg&&>)
      : storage_(_tag, std::forward<Arg>(_arg)) {}

  std::variant<T, E> storage_;
};

/// Returns `true` if two or more procedures in `GroupOrProc` (after flattening
/// nested `rfl::rpc::Group`s / `std::tuple`s) share the same wire name.
template <class GroupOrProc>
consteval bool has_duplicate_procedure_names() noexcept {
  using Flat = flatten_group_t<GroupOrProc>;
  constexpr std::size_t kN = std::tuple_size_v<Flat>;
  if constexpr (kN < 2U) {
    return false;
  } else {
    constexpr auto kNames = []<class... Procs>(
        std::type_identity<std::tuple<Procs...>>) consteval {
      return std::array<std::string_view, kN>{ProcedureTraits<Procs>::name()...};
    }(std::type_identity<Flat>{});
    for (std::size_t i = 0; i < kN; ++i) {
      for (std::size_t j = i + 1; j < kN; ++j) {
        if (kNames[i] == kNames[j]) {
          return true;
        }
      }
    }
    return false;
  }
}

/// Compile-time duplicate wire-name predicate for procedure groups.
template <class GroupOrProc>
inline constexpr bool has_duplicate_procedure_names_v =
    has_duplicate_procedure_names<GroupOrProc>();

/// Compact pure-`.rodata` procedure dispatch table produced by
/// `rfl::rpc::bind_group` / `rfl::rpc::bind_procedures`.
///
/// Packs all wire names into one contiguous `char` buffer with 1-byte lengths
/// (zero per-procedure name-pointer PIE relocations) alongside a flat array of
/// handler function pointers.
template <class InvokeFn>
struct BindingTable {
  using invoke_fn = InvokeFn;

  const char* names = nullptr;
  const std::uint8_t* name_lengths = nullptr;
  const InvokeFn* handlers = nullptr;
  std::size_t count = 0;

  constexpr std::size_t size() const noexcept { return count; }
  constexpr bool empty() const noexcept { return count == 0U; }

  constexpr std::string_view name_at(const std::size_t _index) const noexcept {
    if (_index >= count) {
      return {};
    }
    std::size_t offset = 0;
    for (std::size_t i = 0; i < _index; ++i) {
      offset += name_lengths[i];
    }
    return std::string_view(names + offset, name_lengths[_index]);
  }

  constexpr InvokeFn find(const std::string_view _name) const noexcept {
    const char* ptr = names;
    for (std::size_t i = 0; i < count; ++i) {
      const std::size_t len = name_lengths[i];
      if (std::string_view(ptr, len) == _name) {
        return handlers[i];
      }
      ptr += len;
    }
    return nullptr;
  }

  template <class Fn>
  constexpr void for_each(Fn&& _fn) const {
    const char* ptr = names;
    for (std::size_t i = 0; i < count; ++i) {
      const std::size_t len = name_lengths[i];
      _fn(std::string_view(ptr, len), handlers[i]);
      ptr += len;
    }
  }
};

namespace internal {

// Probe types used strictly inside unevaluated `requires` expressions to
// distinguish wrong parameter types from genuinely missing handlers.
struct AnyConstRefProbe {
  template <class T>
  operator const T&() const noexcept;
};

struct AnyMutRefProbe {
  template <class T>
  operator T&() const noexcept;
};

template <class Adapter>
struct AdapterSession {
  using type = void;
};

template <class Adapter>
  requires requires { typename Adapter::RawSession; }
struct AdapterSession<Adapter> {
  using type = typename Adapter::RawSession;
};

template <class Adapter>
using adapter_session_t = typename AdapterSession<Adapter>::type;

template <class Adapter>
struct AdapterContext {
  using type = void;
};

template <class Adapter>
  requires requires { typename Adapter::Context; }
struct AdapterContext<Adapter> {
  using type = typename Adapter::Context;
};

template <class Adapter>
using adapter_context_t = typename AdapterContext<Adapter>::type;

template <class Adapter>
struct AdapterEmptyPayload {
  using type = Nothing;
};

template <class Adapter>
  requires requires { typename Adapter::EmptyPayload; }
struct AdapterEmptyPayload<Adapter> {
  using type = typename Adapter::EmptyPayload;
};

template <class Adapter>
using adapter_empty_payload_t = typename AdapterEmptyPayload<Adapter>::type;

template <class Adapter, class Params>
inline constexpr bool is_adapter_empty_payload_v =
    std::is_same_v<std::remove_cvref_t<Params>,
                   std::remove_cvref_t<adapter_empty_payload_t<Adapter>>> ||
    std::is_same_v<std::remove_cvref_t<Params>, Nothing> ||
    std::is_void_v<Params>;

template <class Adapter, class RawSession = adapter_session_t<Adapter>>
struct AdapterInvokeFn {
  using type = typename Adapter::RawResult (*)(
      const typename Adapter::RawRequest&, const RawSession&);
};

template <class Adapter>
struct AdapterInvokeFn<Adapter, void> {
  using type =
      typename Adapter::RawResult (*)(const typename Adapter::RawRequest&);
};

template <class Adapter>
using adapter_invoke_fn_t = typename AdapterInvokeFn<Adapter>::type;

template <class Adapter>
inline typename Adapter::RawResult adapter_invalid_result() {
  if constexpr (requires { Adapter::invalid_handler_result(); }) {
    return Adapter::invalid_handler_result();
  } else {
    return typename Adapter::RawResult{};
  }
}

template <class Proc>
consteval void missing_handler_error() {
  static_assert(
      !sizeof(Proc),
      "rfl::rpc::bind_group: missing handler for procedure (define a typed "
      "overload Handle(rfl::rpc::Of<Proc>, [const Proc::Payload&], [Context&]) "
      "or a raw overload Handle(rfl::rpc::Of<Proc>, const RawRequest& "
      "[, const RawSession&])).");
}

template <class Proc, class ExpectedPayload>
consteval void missing_payload_parameter_error() {
  static_assert(
      !sizeof(Proc),
      "rfl::rpc::bind_group: handler for Proc omits its required request "
      "parameter (expected const ExpectedPayload& as second argument).");
}

template <class Proc, class ExpectedPayload>
consteval void wrong_payload_parameter_error() {
  static_assert(
      !sizeof(Proc),
      "rfl::rpc::bind_group: handler for Proc exists, but its request "
      "parameter type does not match const ExpectedPayload&.");
}

template <class Proc, class EmptyPayloadType>
consteval void unexpected_payload_parameter_error() {
  static_assert(
      !sizeof(Proc),
      "rfl::rpc::bind_group: Proc has an empty payload; omit the request "
      "parameter and declare Handle(rfl::rpc::Of<Proc> [, Context&]).");
}

template <class Proc, class ExpectedContext>
consteval void wrong_context_parameter_error() {
  static_assert(
      !sizeof(Proc),
      "rfl::rpc::bind_group: handler for Proc exists, but its context "
      "parameter type does not match ExpectedContext&.");
}

template <class Proc, class ActualReturn, class ExpectedReturn>
consteval void check_typed_return_type() {
  static_assert(
      std::is_same_v<ActualReturn, ExpectedReturn>,
      "rfl::rpc::bind_group: typed handler for Proc returned ActualReturn, "
      "expected ExpectedReturn.");
}

template <class Proc, class ActualReturn, class ExpectedReturn>
consteval void check_raw_return_type() {
  static_assert(
      std::is_same_v<ActualReturn, ExpectedReturn>,
      "rfl::rpc::bind_group: raw handler for Proc returned ActualReturn, "
      "expected ExpectedReturn.");
}

template <class Proc, class Adapter, class Call, bool _has_context,
          class... Args>
inline typename Adapter::RawResult invoke_typed_with_diag(
    const Call& _call, auto& _ctx_or_dummy, const Args&... _args) {
  using Tag = Of<Proc>;
  using Params = typename ProcedureTraits<Proc>::Payload;
  using Success = typename ProcedureTraits<Proc>::Success;
  using Expected = typename Adapter::template TypedOutcome<Success>;
  using ContextT = adapter_context_t<Adapter>;

  if constexpr (_has_context && requires { _call(Tag{}, _args..., _ctx_or_dummy); }) {
    using Actual = decltype(_call(Tag{}, _args..., _ctx_or_dummy));
    check_typed_return_type<Proc, Actual, Expected>();
    if constexpr (std::is_same_v<Actual, Expected>) {
      return Adapter::template encode_outcome<Success>(
          _call(Tag{}, _args..., _ctx_or_dummy));
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else if constexpr (requires { _call(Tag{}, _args...); }) {
    using Actual = decltype(_call(Tag{}, _args...));
    check_typed_return_type<Proc, Actual, Expected>();
    if constexpr (std::is_same_v<Actual, Expected>) {
      return Adapter::template encode_outcome<Success>(_call(Tag{}, _args...));
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else {
    // Distinguish specific signature mismatches from genuinely missing handlers.
    if constexpr (sizeof...(Args) == 0U) {
      if constexpr ((_has_context &&
                     (requires {
                       _call(Tag{}, AnyConstRefProbe{}, _ctx_or_dummy);
                     } ||
                      requires {
                        _call(Tag{}, AnyMutRefProbe{}, _ctx_or_dummy);
                      })) ||
                    requires { _call(Tag{}, AnyConstRefProbe{}); } ||
                    requires { _call(Tag{}, AnyMutRefProbe{}); }) {
        if constexpr (_has_context &&
                      requires { _call(Tag{}, AnyMutRefProbe{}); } &&
                      !requires { _call(Tag{}, AnyConstRefProbe{}); }) {
          wrong_context_parameter_error<Proc, ContextT>();
        } else {
          unexpected_payload_parameter_error<Proc, Params>();
        }
      } else {
        missing_handler_error<Proc>();
      }
    } else {
      if constexpr (requires { _call(Tag{}); } ||
                    (_has_context && requires { _call(Tag{}, _ctx_or_dummy); })) {
        missing_payload_parameter_error<Proc, Params>();
      } else if constexpr (requires { _call(Tag{}, AnyConstRefProbe{}); } ||
                           requires { _call(Tag{}, AnyMutRefProbe{}); } ||
                           (_has_context &&
                            (requires {
                              _call(Tag{}, AnyConstRefProbe{}, _ctx_or_dummy);
                            } ||
                             requires {
                               _call(Tag{}, AnyMutRefProbe{}, _ctx_or_dummy);
                             }))) {
        wrong_payload_parameter_error<Proc, Params>();
      } else if constexpr (_has_context &&
                           (requires {
                             _call(Tag{}, _args..., AnyMutRefProbe{});
                           } ||
                            requires {
                              _call(Tag{}, _args..., AnyConstRefProbe{});
                            })) {
        wrong_context_parameter_error<Proc, ContextT>();
      } else {
        missing_handler_error<Proc>();
      }
    }
    return adapter_invalid_result<Adapter>();
  }
}

template <class GroupTag, std::size_t _index, class Adapter, class Call>
typename Adapter::RawResult dispatch_bound_with_session(
    const typename Adapter::RawRequest& _request,
    const adapter_session_t<Adapter>& _session) {
  using Flat = flatten_group_t<typename GroupTag::Procedures>;
  using Proc = std::tuple_element_t<_index, Flat>;
  using RawResult = typename Adapter::RawResult;
  const Call call{};

  if constexpr (requires { call(Of<Proc>{}, _request, _session); }) {
    using Actual = decltype(call(Of<Proc>{}, _request, _session));
    check_raw_return_type<Proc, Actual, RawResult>();
    if constexpr (std::is_same_v<Actual, RawResult>) {
      return call(Of<Proc>{}, _request, _session);
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else if constexpr (requires { call(Of<Proc>{}, _request); }) {
    using Actual = decltype(call(Of<Proc>{}, _request));
    check_raw_return_type<Proc, Actual, RawResult>();
    if constexpr (std::is_same_v<Actual, RawResult>) {
      return call(Of<Proc>{}, _request);
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else {
    using Params = typename ProcedureTraits<Proc>::Payload;
    using ContextT = adapter_context_t<Adapter>;
    constexpr bool kHasContext = !std::is_void_v<ContextT>;
    constexpr bool kEmpty = is_adapter_empty_payload_v<Adapter, Params>;

    auto make_ctx = [&]() {
      if constexpr (kHasContext) {
        return Adapter::make_context(_request, _session);
      } else {
        return Nothing{};
      }
    };

    if constexpr (kEmpty) {
      auto ctx = make_ctx();
      return invoke_typed_with_diag<Proc, Adapter, Call, kHasContext>(call, ctx);
    } else {
      auto parsed = Adapter::template parse_params<Params>(_request);
      if (!parsed) [[unlikely]] {
        return Adapter::encode_parse_error(_request, parsed.error());
      }
      auto ctx = make_ctx();
      return invoke_typed_with_diag<Proc, Adapter, Call, kHasContext>(
          call, ctx, *parsed);
    }
  }
}

template <class GroupTag, std::size_t _index, class Adapter, class Call>
typename Adapter::RawResult dispatch_bound_no_session(
    const typename Adapter::RawRequest& _request) {
  using Flat = flatten_group_t<typename GroupTag::Procedures>;
  using Proc = std::tuple_element_t<_index, Flat>;
  using RawResult = typename Adapter::RawResult;
  const Call call{};

  if constexpr (requires { call(Of<Proc>{}, _request); }) {
    using Actual = decltype(call(Of<Proc>{}, _request));
    check_raw_return_type<Proc, Actual, RawResult>();
    if constexpr (std::is_same_v<Actual, RawResult>) {
      return call(Of<Proc>{}, _request);
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else {
    using Params = typename ProcedureTraits<Proc>::Payload;
    using ContextT = adapter_context_t<Adapter>;
    constexpr bool kHasContext = !std::is_void_v<ContextT>;
    constexpr bool kEmpty = is_adapter_empty_payload_v<Adapter, Params>;

    auto make_ctx = [&]() {
      if constexpr (kHasContext) {
        return Adapter::make_context(_request);
      } else {
        return Nothing{};
      }
    };

    if constexpr (kEmpty) {
      auto ctx = make_ctx();
      return invoke_typed_with_diag<Proc, Adapter, Call, kHasContext>(call, ctx);
    } else {
      auto parsed = Adapter::template parse_params<Params>(_request);
      if (!parsed) [[unlikely]] {
        return Adapter::encode_parse_error(_request, parsed.error());
      }
      auto ctx = make_ctx();
      return invoke_typed_with_diag<Proc, Adapter, Call, kHasContext>(
          call, ctx, *parsed);
    }
  }
}

template <class FlatGroup>
struct PackedProcedureNames {
  static constexpr std::size_t kCount = std::tuple_size_v<FlatGroup>;

  static constexpr std::array<std::uint8_t, kCount> kLengths =
      []<class... Procs>(std::type_identity<std::tuple<Procs...>>) consteval {
        static_assert(
            ((ProcedureTraits<Procs>::name().size() <= 255U) && ...),
            "rfl::rpc::bind_group: procedure wire name exceeds 255 bytes "
            "(uint8_t length table limit).");
        return std::array<std::uint8_t, kCount>{
            static_cast<std::uint8_t>(ProcedureTraits<Procs>::name().size())...};
      }(std::type_identity<FlatGroup>{});

  static constexpr std::size_t kTotalBytes = []() consteval {
    std::size_t sum = 0;
    for (std::size_t i = 0; i < kCount; ++i) {
      sum += kLengths[i];
    }
    return sum;
  }();

  static constexpr std::array<char, kTotalBytes + 1U> kChars =
      []<class... Procs>(std::type_identity<std::tuple<Procs...>>) consteval {
        std::array<char, kTotalBytes + 1U> out{};
        std::size_t pos = 0;
        const auto append = [&](const std::string_view _sv) {
          for (const char c : _sv) {
            out[pos++] = c;
          }
        };
        (append(ProcedureTraits<Procs>::name()), ...);
        out[pos] = '\0';
        return out;
      }(std::type_identity<FlatGroup>{});
};

template <class GroupTag, class Adapter, class Call, std::size_t... _is>
BindingTable<adapter_invoke_fn_t<Adapter>> bind_group_impl(
    std::index_sequence<_is...>) {
  using Flat = flatten_group_t<typename GroupTag::Procedures>;
  using InvokeFn = adapter_invoke_fn_t<Adapter>;
  using Names = PackedProcedureNames<Flat>;

  static_assert(
      !has_duplicate_procedure_names_v<Flat>,
      "rfl::rpc::bind_group: duplicate wire procedure name in procedure group.");

  if constexpr (sizeof...(_is) == 0U) {
    return BindingTable<InvokeFn>{nullptr, nullptr, nullptr, 0U};
  } else if constexpr (std::is_void_v<adapter_session_t<Adapter>>) {
    static constexpr std::array<InvokeFn, sizeof...(_is)> kHandlers{
        &dispatch_bound_no_session<GroupTag, _is, Adapter, Call>...};
    return BindingTable<InvokeFn>{Names::kChars.data(), Names::kLengths.data(),
                                  kHandlers.data(), sizeof...(_is)};
  } else {
    static constexpr std::array<InvokeFn, sizeof...(_is)> kHandlers{
        &dispatch_bound_with_session<GroupTag, _is, Adapter, Call>...};
    return BindingTable<InvokeFn>{Names::kChars.data(), Names::kLengths.data(),
                                  kHandlers.data(), sizeof...(_is)};
  }
}

template <class Success, class ErrorsTuple>
struct ExpectedOutcomeFor;

template <class Success, class... Errors>
struct ExpectedOutcomeFor<Success, std::tuple<Errors...>> {
  using type = Outcome<Success, Errors...>;
};

template <class Proc>
using expected_outcome_t =
    typename ExpectedOutcomeFor<typename ProcedureTraits<Proc>::Success,
                                typename ProcedureTraits<Proc>::Errors>::type;

template <class Proc, class RouterT, class Actual>
inline constexpr bool is_valid_router_return_v = []() consteval {
  using Clean = std::remove_cvref_t<Actual>;
  using Success = typename ProcedureTraits<Proc>::Success;
  using ExpectedOutcome = expected_outcome_t<Proc>;
  if constexpr (std::is_same_v<Clean, Success> ||
                std::is_same_v<Clean, Result<Success>> ||
                std::is_same_v<Clean, ExpectedOutcome> ||
                std::is_same_v<Clean, typename RouterT::ResponseType>) {
    return true;
  } else if constexpr (std::is_void_v<Clean> &&
                       std::is_same_v<Success, Nothing>) {
    return true;
  } else {
    return false;
  }
}();

template <class Proc, class ActualReturn, class ExpectedSuccess,
          class ExpectedOutcome>
consteval void check_router_return_type() {
  static_assert(
      !sizeof(Proc),
      "rfl::rpc::bind_router: handler for Proc returned ActualReturn, "
      "expected ExpectedSuccess, rfl::Result<ExpectedSuccess>, "
      "ExpectedOutcome, or Router::ResponseType.");
}

template <class Proc, class RouterT, class Call>
void register_router_proc_with_diag(RouterT& _router, const Call& _call) {
  using Tag = Of<Proc>;
  using Params = typename ProcedureTraits<Proc>::Payload;
  using Success = typename ProcedureTraits<Proc>::Success;
  using ExpectedOutcome = expected_outcome_t<Proc>;
  constexpr bool kEmpty =
      std::is_same_v<std::remove_cvref_t<Params>, Nothing> ||
      std::is_void_v<Params>;

  if constexpr (kEmpty) {
    if constexpr (requires(const Context& _ctx) { _call(Tag{}, _ctx); }) {
      using Actual =
          decltype(_call(Tag{}, std::declval<const Context&>()));
      if constexpr (!is_valid_router_return_v<Proc, RouterT, Actual>) {
        check_router_return_type<Proc, Actual, Success, ExpectedOutcome>();
      } else {
        _router.template add<Proc>(
            [_call](const Context& _ctx) { return _call(Tag{}, _ctx); });
      }
    } else if constexpr (requires { _call(Tag{}); }) {
      using Actual = decltype(_call(Tag{}));
      if constexpr (!is_valid_router_return_v<Proc, RouterT, Actual>) {
        check_router_return_type<Proc, Actual, Success, ExpectedOutcome>();
      } else {
        _router.template add<Proc>([_call]() { return _call(Tag{}); });
      }
    } else if constexpr (requires { _call(Tag{}, AnyConstRefProbe{}); } ||
                         requires { _call(Tag{}, AnyMutRefProbe{}); }) {
      unexpected_payload_parameter_error<Proc, Params>();
    } else {
      missing_handler_error<Proc>();
    }
  } else {
    if constexpr (requires(const Params& _p, const Context& _ctx) {
                    _call(Tag{}, _p, _ctx);
                  }) {
      using Actual = decltype(_call(Tag{}, std::declval<const Params&>(),
                                    std::declval<const Context&>()));
      if constexpr (!is_valid_router_return_v<Proc, RouterT, Actual>) {
        check_router_return_type<Proc, Actual, Success, ExpectedOutcome>();
      } else {
        _router.template add<Proc>(
            [_call](const Context& _ctx, const Params& _p) {
              return _call(Tag{}, _p, _ctx);
            });
      }
    } else if constexpr (requires(const Context& _ctx, const Params& _p) {
                           _call(Tag{}, _ctx, _p);
                         }) {
      using Actual = decltype(_call(Tag{}, std::declval<const Context&>(),
                                    std::declval<const Params&>()));
      if constexpr (!is_valid_router_return_v<Proc, RouterT, Actual>) {
        check_router_return_type<Proc, Actual, Success, ExpectedOutcome>();
      } else {
        _router.template add<Proc>(
            [_call](const Context& _ctx, const Params& _p) {
              return _call(Tag{}, _ctx, _p);
            });
      }
    } else if constexpr (requires(const Params& _p) { _call(Tag{}, _p); }) {
      using Actual = decltype(_call(Tag{}, std::declval<const Params&>()));
      if constexpr (!is_valid_router_return_v<Proc, RouterT, Actual>) {
        check_router_return_type<Proc, Actual, Success, ExpectedOutcome>();
      } else {
        _router.template add<Proc>(
            [_call](const Params& _p) { return _call(Tag{}, _p); });
      }
    } else if constexpr (requires { _call(Tag{}); } ||
                         requires(const Context& _ctx) { _call(Tag{}, _ctx); }) {
      missing_payload_parameter_error<Proc, Params>();
    } else if constexpr (requires { _call(Tag{}, AnyConstRefProbe{}); } ||
                         requires { _call(Tag{}, AnyMutRefProbe{}); } ||
                         requires(const Context& _ctx) {
                           _call(Tag{}, AnyConstRefProbe{}, _ctx);
                         } ||
                         requires(const Context& _ctx) {
                           _call(Tag{}, AnyMutRefProbe{}, _ctx);
                         }) {
      wrong_payload_parameter_error<Proc, Params>();
    } else if constexpr (requires(const Params& _p) {
                           _call(Tag{}, _p, AnyConstRefProbe{});
                         } ||
                         requires(const Params& _p) {
                           _call(Tag{}, _p, AnyMutRefProbe{});
                         }) {
      wrong_context_parameter_error<Proc, const Context>();
    } else {
      missing_handler_error<Proc>();
    }
  }
}

template <class GroupOrProc>
struct DirectGroupTag {
  using Procedures = flatten_group_t<GroupOrProc>;
};

}  // namespace internal

/// Binds every procedure in `GroupTag::Procedures` into a compact, pure-`.rodata`
/// `rfl::rpc::BindingTable` with compile-time exhaustiveness, duplicate wire-name
/// rejection, and actionable signature diagnostics.
///
/// Using a small `GroupTag` struct (at namespace scope, or locally with
/// `using Procedures [[maybe_unused]] = ...;` under GCC `-Wunused-local-typedefs`)
/// keeps the full flattened procedure tuple type out of thunk linker symbols.
/// `Call` must be a stateless (empty, default-constructible) callable forwarding
/// to the procedure handler overload set (for example via `RFL_RPC_OVERLOAD_SET`).
template <class GroupTag, class Adapter, class Call>
BindingTable<internal::adapter_invoke_fn_t<Adapter>> bind_group(Call) {
  using CleanCall = std::remove_cvref_t<Call>;
  static_assert(
      std::is_empty_v<CleanCall> && std::is_default_constructible_v<CleanCall>,
      "rfl::rpc::bind_group requires a stateless (captureless) dispatcher "
      "callable so generated thunks stay plain function pointers.");
  using Flat = flatten_group_t<typename GroupTag::Procedures>;
  return internal::bind_group_impl<GroupTag, Adapter, CleanCall>(
      std::make_index_sequence<std::tuple_size_v<Flat>>{});
}

/// Convenience wrapper around `rfl::rpc::bind_group` accepting a procedure
/// contract or `rfl::rpc::Group<...>` directly without defining a `GroupTag`.
template <class GroupOrProc, class Adapter, class Call>
BindingTable<internal::adapter_invoke_fn_t<Adapter>> bind_procedures(
    Call _call) {
  return bind_group<internal::DirectGroupTag<GroupOrProc>, Adapter>(
      std::move(_call));
}

/// Registers every unary procedure in `GroupOrProc` onto a `rfl::rpc::BasicRouter`
/// (or compatible router exposing `add<Proc>(fn)`) in a single call, enforcing
/// unique wire names and actionable handler signature diagnostics at compile time.
template <class GroupOrProc, class RouterT, class Call>
void bind_router(RouterT& _router, Call&& _call) {
  using Flat = flatten_group_t<GroupOrProc>;
  static_assert(
      !has_duplicate_procedure_names_v<Flat>,
      "rfl::rpc::bind_router: duplicate wire procedure name in procedure group.");
  const auto call = std::forward<Call>(_call);
  for_each_procedure<Flat>([&](const auto _tag) {
    using Proc = typename decltype(_tag)::type;
    internal::register_router_proc_with_diag<Proc>(_router, call);
  });
}

}  // namespace rfl::rpc

/// Creates a stateless forwarding lambda for a local `Handle(Of<Proc>, ...)`
/// overload set suitable for `rfl::rpc::bind_group`, `rfl::rpc::bind_procedures`,
/// and `rfl::rpc::bind_router`.
#define RFL_RPC_OVERLOAD_SET(fn)                                          \
  [](auto&&... _rfl_rpc_args)                                             \
      -> decltype(fn(std::forward<decltype(_rfl_rpc_args)>(               \
          _rfl_rpc_args)...)) {                                           \
    return fn(std::forward<decltype(_rfl_rpc_args)>(_rfl_rpc_args)...);   \
  }

#endif  // RFL_RPC_BIND_HPP_
