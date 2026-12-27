#ifndef RFL_RPC_BIND_HPP_
#define RFL_RPC_BIND_HPP_

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "../internal/NameIndex.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/exceptions.hpp"
#include "Types.hpp"

namespace rfl::rpc {

/// Zero-size dispatch tag identifying a procedure contract in overloaded
/// `Handle(rfl::rpc::Of<Proc>, ...)` handler sets.
///
/// Typed `Of<Proc>` overloads take precedence over `RawOf<Proc>` when both are
/// callable. On adapters that define `Context`, a contextless typed overload
/// `(Of<Proc>, ...)` takes precedence over `(Of<Proc>, ..., Context&)` when
/// both are callable, and `Adapter::make_context` is invoked lazily only when
/// a context-taking overload is selected.
template <class Proc>
struct Of {
  using Procedure = std::remove_cvref_t<Proc>;
  using Traits = ProcedureTraits<Procedure>;
};

/// Explicit opt-in dispatch tag for raw escape-hatch handlers in
/// `rfl::rpc::bind_group` / `rfl::rpc::bind_procedures`, avoiding any
/// ambiguity when a procedure's `Payload` matches or converts from
/// `Adapter::RawRequest`. Used when no typed `Of<Proc>` overload is callable.
template <class Proc>
struct RawOf {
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
/// Backed by a direct tagged union (`union { T value_; E error_; }; bool
/// has_value_;`) rather than `std::variant`, avoiding `std::__do_visit`
/// indirect dispatch tables, enabling SROA, preserving triviality when `T` and
/// `E` are trivial, and compiling cleanly under `-fno-exceptions -fno-rtti`.
/// When `T` matches `EmptyTag` (default `rfl::Nothing`), default construction
/// (`return {};`) produces a success outcome.
template <class T, class E, class EmptyTag = Nothing>
class TypedResult {
  static constexpr bool kTrivDtor =
      std::is_trivially_destructible_v<T> &&
      std::is_trivially_destructible_v<E>;
  static constexpr bool kTrivCopyCtor =
      std::is_trivially_copy_constructible_v<T> &&
      std::is_trivially_copy_constructible_v<E>;
  static constexpr bool kTrivMoveCtor =
      std::is_trivially_move_constructible_v<T> &&
      std::is_trivially_move_constructible_v<E>;
  static constexpr bool kCopyCtor =
      std::is_copy_constructible_v<T> && std::is_copy_constructible_v<E>;
  static constexpr bool kMoveCtor =
      std::is_move_constructible_v<T> && std::is_move_constructible_v<E>;
  static constexpr bool kCopyAssign =
      kCopyCtor && std::is_copy_assignable_v<T> &&
      std::is_copy_assignable_v<E>;
  static constexpr bool kMoveAssign =
      kMoveCtor && std::is_move_assignable_v<T> &&
      std::is_move_assignable_v<E>;
  static constexpr bool kTrivCopyAssign =
      kTrivDtor && kTrivCopyCtor && std::is_trivially_copy_assignable_v<T> &&
      std::is_trivially_copy_assignable_v<E>;
  static constexpr bool kTrivMoveAssign =
      kTrivDtor && kTrivMoveCtor && std::is_trivially_move_assignable_v<T> &&
      std::is_trivially_move_assignable_v<E>;

 public:
  using value_type = T;
  using error_type = E;
  using empty_tag = EmptyTag;

  static TypedResult ok(const T& _value) noexcept(
      std::is_nothrow_copy_constructible_v<T>)
    requires std::is_copy_constructible_v<T>
  {
    return TypedResult(std::in_place_index<0>, _value);
  }

  static TypedResult ok(T&& _value) noexcept(
      std::is_nothrow_move_constructible_v<T>)
    requires std::is_move_constructible_v<T>
  {
    return TypedResult(std::in_place_index<0>, std::move(_value));
  }

  template <class... Args>
    requires std::is_constructible_v<T, Args...>
  static TypedResult ok(std::in_place_t, Args&&... _args) noexcept(
      std::is_nothrow_constructible_v<T, Args...>) {
    return TypedResult(std::in_place_index<0>, std::forward<Args>(_args)...);
  }

  static TypedResult err(const E& _error) noexcept(
      std::is_nothrow_copy_constructible_v<E>)
    requires std::is_copy_constructible_v<E>
  {
    return TypedResult(std::in_place_index<1>, _error);
  }

  static TypedResult err(E&& _error) noexcept(
      std::is_nothrow_move_constructible_v<E>)
    requires std::is_move_constructible_v<E>
  {
    return TypedResult(std::in_place_index<1>, std::move(_error));
  }

  template <class... Args>
    requires std::is_constructible_v<E, Args...>
  static TypedResult err(std::in_place_t, Args&&... _args) noexcept(
      std::is_nothrow_constructible_v<E, Args...>) {
    return TypedResult(std::in_place_index<1>, std::forward<Args>(_args)...);
  }

  template <class... Args>
    requires std::is_constructible_v<T, Args...>
  explicit TypedResult(std::in_place_t, Args&&... _args) noexcept(
      std::is_nothrow_constructible_v<T, Args...>)
      : value_(std::forward<Args>(_args)...), state_(State::Value) {}

  template <class... Args>
    requires std::is_constructible_v<T, Args...>
  explicit TypedResult(std::in_place_index_t<0>, Args&&... _args) noexcept(
      std::is_nothrow_constructible_v<T, Args...>)
      : value_(std::forward<Args>(_args)...), state_(State::Value) {}

  template <class... Args>
    requires std::is_constructible_v<E, Args...>
  explicit TypedResult(std::in_place_index_t<1>, Args&&... _args) noexcept(
      std::is_nothrow_constructible_v<E, Args...>)
      : error_(std::forward<Args>(_args)...), state_(State::Error) {}

  TypedResult(const std::conditional_t<std::is_same_v<T, E>,
                                       internal::TypedResultDisabledValCtor,
                                       T>& _value) noexcept(
      std::is_nothrow_copy_constructible_v<T>)
    requires(!std::is_same_v<T, E> && std::is_copy_constructible_v<T>)
      : value_(_value), state_(State::Value) {}

  TypedResult(std::conditional_t<std::is_same_v<T, E>,
                                 internal::TypedResultDisabledValCtor,
                                 T>&& _value) noexcept(
      std::is_nothrow_move_constructible_v<T>)
    requires(!std::is_same_v<T, E> && std::is_move_constructible_v<T>)
      : value_(std::move(_value)), state_(State::Value) {}

  TypedResult(const std::conditional_t<std::is_same_v<T, E>,
                                       internal::TypedResultDisabledErrCtor,
                                       E>& _error) noexcept(
      std::is_nothrow_copy_constructible_v<E>)
    requires(!std::is_same_v<T, E> && std::is_copy_constructible_v<E>)
      : error_(_error), state_(State::Error) {}

  TypedResult(std::conditional_t<std::is_same_v<T, E>,
                                 internal::TypedResultDisabledErrCtor,
                                 E>&& _error) noexcept(
      std::is_nothrow_move_constructible_v<E>)
    requires(!std::is_same_v<T, E> && std::is_move_constructible_v<E>)
      : error_(std::move(_error)), state_(State::Error) {}

  TypedResult() noexcept(std::is_nothrow_default_constructible_v<T>)
    requires std::is_same_v<T, EmptyTag>
      : value_(), state_(State::Value) {}

  TypedResult(const TypedResult&)
    requires(kTrivCopyCtor)
  = default;

  TypedResult(const TypedResult& _other) noexcept(
      std::is_nothrow_copy_constructible_v<T> &&
      std::is_nothrow_copy_constructible_v<E>)
    requires(kCopyCtor && !kTrivCopyCtor)
      : state_(State::Valueless) {
    if (_other.state_ == State::Value) {
      std::construct_at(std::addressof(value_), _other.value_);
      state_ = State::Value;
    } else if (_other.state_ == State::Error) {
      std::construct_at(std::addressof(error_), _other.error_);
      state_ = State::Error;
    }
  }

  TypedResult(const TypedResult&)
    requires(!kCopyCtor)
  = delete;

  TypedResult(TypedResult&&)
    requires(kTrivMoveCtor)
  = default;

  TypedResult(TypedResult&& _other) noexcept(
      std::is_nothrow_move_constructible_v<T> &&
      std::is_nothrow_move_constructible_v<E>)
    requires(kMoveCtor && !kTrivMoveCtor)
      : state_(State::Valueless) {
    if (_other.state_ == State::Value) {
      std::construct_at(std::addressof(value_), std::move(_other.value_));
      state_ = State::Value;
    } else if (_other.state_ == State::Error) {
      std::construct_at(std::addressof(error_), std::move(_other.error_));
      state_ = State::Error;
    }
  }

  TypedResult& operator=(const TypedResult&)
    requires(kTrivCopyAssign)
  = default;

  TypedResult& operator=(const TypedResult& _other) noexcept(
      std::is_nothrow_copy_constructible_v<T> &&
      std::is_nothrow_copy_constructible_v<E> &&
      std::is_nothrow_copy_assignable_v<T> &&
      std::is_nothrow_copy_assignable_v<E>)
    requires(kCopyAssign && !kTrivCopyAssign)
  {
    if (this == &_other) {
      return *this;
    }
    if (_other.state_ == State::Valueless) {
      destroy_active();
      return *this;
    }
    if (state_ == State::Value && _other.state_ == State::Value) {
      value_ = _other.value_;
    } else if (state_ == State::Error && _other.state_ == State::Error) {
      error_ = _other.error_;
    } else if (_other.state_ == State::Error) {
      assign_cross<E, T, State::Error, State::Value>(error_, value_,
                                                     _other.error_);
    } else {
      assign_cross<T, E, State::Value, State::Error>(value_, error_,
                                                     _other.value_);
    }
    return *this;
  }

  TypedResult& operator=(const TypedResult&)
    requires(!kCopyAssign)
  = delete;

  TypedResult& operator=(TypedResult&&)
    requires(kTrivMoveAssign)
  = default;

  TypedResult& operator=(TypedResult&& _other) noexcept(
      std::is_nothrow_move_constructible_v<T> &&
      std::is_nothrow_move_constructible_v<E> &&
      std::is_nothrow_move_assignable_v<T> &&
      std::is_nothrow_move_assignable_v<E>)
    requires(kMoveAssign && !kTrivMoveAssign)
  {
    if (this == &_other) {
      return *this;
    }
    if (_other.state_ == State::Valueless) {
      destroy_active();
      return *this;
    }
    if (state_ == State::Value && _other.state_ == State::Value) {
      value_ = std::move(_other.value_);
    } else if (state_ == State::Error && _other.state_ == State::Error) {
      error_ = std::move(_other.error_);
    } else if (_other.state_ == State::Error) {
      assign_cross<E, T, State::Error, State::Value>(error_, value_,
                                                     std::move(_other.error_));
    } else {
      assign_cross<T, E, State::Value, State::Error>(value_, error_,
                                                     std::move(_other.value_));
    }
    return *this;
  }

  TypedResult& operator=(TypedResult&&)
    requires(!kMoveAssign && !kCopyAssign)
  = delete;

  ~TypedResult()
    requires(kTrivDtor)
  = default;

  ~TypedResult() noexcept
    requires(!kTrivDtor)
  {
    destroy_active();
  }

  explicit operator bool() const noexcept { return state_ == State::Value; }
  bool has_value() const noexcept { return state_ == State::Value; }
  bool has_error() const noexcept { return state_ == State::Error; }

  T& value() & noexcept { return value_; }
  const T& value() const& noexcept { return value_; }
  T&& value() && noexcept { return std::move(value_); }
  const T&& value() const&& noexcept { return std::move(value_); }

  T& operator*() & noexcept { return value_; }
  const T& operator*() const& noexcept { return value_; }
  T&& operator*() && noexcept { return std::move(value_); }
  const T&& operator*() const&& noexcept { return std::move(value_); }

  T* operator->() noexcept { return std::addressof(value_); }
  const T* operator->() const noexcept { return std::addressof(value_); }

  E& error() & noexcept { return error_; }
  const E& error() const& noexcept { return error_; }
  E&& error() && noexcept { return std::move(error_); }
  const E&& error() const&& noexcept { return std::move(error_); }

 private:
  enum class State : std::uint8_t {
    Valueless = 0,
    Value = 1,
    Error = 2,
  };

  void destroy_active() noexcept {
    if (state_ == State::Value) {
      state_ = State::Valueless;
      std::destroy_at(std::addressof(value_));
    } else if (state_ == State::Error) {
      state_ = State::Valueless;
      std::destroy_at(std::addressof(error_));
    }
  }

  template <class NewT, class OldT, State NewState, State OldState, class Arg>
  void assign_cross(NewT& _dst, OldT& _old, Arg&& _arg) {
    if (state_ == State::Valueless) {
      std::construct_at(std::addressof(_dst), std::forward<Arg>(_arg));
      state_ = NewState;
      return;
    }
    if constexpr (std::is_nothrow_constructible_v<NewT, Arg&&>) {
      state_ = State::Valueless;
      std::destroy_at(std::addressof(_old));
      std::construct_at(std::addressof(_dst), std::forward<Arg>(_arg));
      state_ = NewState;
    } else if constexpr (std::is_nothrow_move_constructible_v<NewT>) {
      NewT tmp(std::forward<Arg>(_arg));
      state_ = State::Valueless;
      std::destroy_at(std::addressof(_old));
      std::construct_at(std::addressof(_dst), std::move(tmp));
      state_ = NewState;
    } else if constexpr (std::is_nothrow_move_constructible_v<OldT>) {
#if RFL_HAS_EXCEPTIONS
      OldT saved(std::move(_old));
      state_ = State::Valueless;
      std::destroy_at(std::addressof(_old));
      try {
        std::construct_at(std::addressof(_dst), std::forward<Arg>(_arg));
        state_ = NewState;
      } catch (...) {
        std::construct_at(std::addressof(_old), std::move(saved));
        state_ = OldState;
        throw;
      }
#else
      state_ = State::Valueless;
      std::destroy_at(std::addressof(_old));
      std::construct_at(std::addressof(_dst), std::forward<Arg>(_arg));
      state_ = NewState;
#endif
    } else {
      // Both T and E have throwing moves: transition through State::Valueless
      // so ~TypedResult() never double-destroys `_old` if construction throws.
      state_ = State::Valueless;
      std::destroy_at(std::addressof(_old));
      std::construct_at(std::addressof(_dst), std::forward<Arg>(_arg));
      state_ = NewState;
    }
  }

  union {
    T value_;
    E error_;
  };
  State state_;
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
    return ::rfl::internal::name_index_detail::deduplicate_keys<kN>(kNames)
               .count < kN;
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
/// and 4-byte offsets (zero per-procedure name-pointer PIE relocations)
/// alongside a flat array of handler function pointers and an optional
/// pure-`.rodata` `StaticIndexView` for O(1) lookup when `count >= 9`.
template <class InvokeFn>
struct BindingTable {
  using invoke_fn = InvokeFn;

  const char* names = nullptr;
  const std::uint8_t* name_lengths = nullptr;
  const InvokeFn* handlers = nullptr;
  std::size_t count = 0;
  const std::uint32_t* name_offsets = nullptr;
  const ::rfl::internal::StaticIndexView* index_view = nullptr;

  constexpr std::size_t size() const noexcept { return count; }
  constexpr bool empty() const noexcept { return count == 0U; }

  constexpr std::string_view name_at(const std::size_t _index) const noexcept {
    if (_index >= count) {
      return {};
    }
    if (name_offsets != nullptr) [[likely]] {
      return std::string_view(names + name_offsets[_index],
                              name_lengths[_index]);
    }
    std::size_t offset = 0;
    for (std::size_t i = 0; i < _index; ++i) {
      offset += name_lengths[i];
    }
    return std::string_view(names + offset, name_lengths[_index]);
  }

  constexpr InvokeFn find(const std::string_view _name) const noexcept {
    if (!std::is_constant_evaluated() && index_view != nullptr &&
        name_offsets != nullptr) {
      const std::uint32_t idx = ::rfl::internal::lookup_static_index(
          *index_view, _name,
          [this](const std::uint32_t _i) noexcept -> std::string_view {
            return std::string_view(names + name_offsets[_i],
                                    name_lengths[_i]);
          });
      return idx == ::rfl::internal::StaticIndexView::kNotFound ? nullptr
                                                                : handlers[idx];
    }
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

template <class Proc, class ActualReturn, class ExpectedOutcome,
          class ExpectedSuccess, bool _allow_void>
consteval void check_typed_return_type() {
  static_assert(
      std::is_same_v<ActualReturn, ExpectedOutcome> ||
          std::is_same_v<ActualReturn, ExpectedSuccess> ||
          (_allow_void && std::is_void_v<ActualReturn>),
      "rfl::rpc::bind_group: typed handler for Proc returned ActualReturn, "
      "expected ExpectedOutcome or infallible ExpectedSuccess.");
}

template <class Adapter, class Success>
inline typename Adapter::RawResult encode_infallible_success(Success&& _val) {
  if constexpr (requires {
                  Adapter::template encode_success<Success>(std::move(_val));
                }) {
    return Adapter::template encode_success<Success>(std::move(_val));
  } else {
    using Expected = typename Adapter::template TypedOutcome<Success>;
    if constexpr (requires { Expected::ok(std::move(_val)); }) {
      return Adapter::template encode_outcome<Success>(
          Expected::ok(std::move(_val)));
    } else {
      return Adapter::template encode_outcome<Success>(
          Expected(std::move(_val)));
    }
  }
}

template <class Adapter, class Success>
inline typename Adapter::RawResult encode_infallible_empty_success() {
  if constexpr (!std::is_void_v<Success> &&
                requires {
                  Adapter::template encode_success<Success>(Success{});
                }) {
    return Adapter::template encode_success<Success>(Success{});
  } else {
    using Expected = typename Adapter::template TypedOutcome<Success>;
    if constexpr (requires { Expected{}; }) {
      return Adapter::template encode_outcome<Success>(Expected{});
    } else if constexpr (requires { Expected::ok(Success{}); }) {
      return Adapter::template encode_outcome<Success>(
          Expected::ok(Success{}));
    } else {
      return Adapter::template encode_outcome<Success>(Expected(Success{}));
    }
  }
}

template <class Proc, class ActualReturn, class ExpectedReturn>
consteval void check_raw_return_type() {
  static_assert(
      std::is_same_v<ActualReturn, ExpectedReturn>,
      "rfl::rpc::bind_group: raw handler for Proc returned ActualReturn, "
      "expected ExpectedReturn.");
}

template <class Proc, class Adapter, class Call, bool _has_context,
          class MakeCtx, class... Args>
inline typename Adapter::RawResult invoke_typed_with_diag(
    const Call& _call, const MakeCtx& _make_ctx, const Args&... _args) {
  using Tag = Of<Proc>;
  using Params = typename ProcedureTraits<Proc>::Payload;
  using Success = typename ProcedureTraits<Proc>::Success;
  using Expected = typename Adapter::template TypedOutcome<Success>;
  using ContextT = adapter_context_t<Adapter>;
  using CtxRef = std::conditional_t<_has_context, ContextT, Nothing>&;
  constexpr bool kEmptySuccess = is_adapter_empty_payload_v<Adapter, Success>;

  if constexpr (requires { _call(Tag{}, _args...); }) {
    using Actual = decltype(_call(Tag{}, _args...));
    check_typed_return_type<Proc, Actual, Expected, Success, kEmptySuccess>();
    if constexpr (std::is_same_v<Actual, Expected>) {
      return Adapter::template encode_outcome<Success>(_call(Tag{}, _args...));
    } else if constexpr (std::is_same_v<Actual, Success>) {
      return encode_infallible_success<Adapter, Success>(
          _call(Tag{}, _args...));
    } else if constexpr (kEmptySuccess && std::is_void_v<Actual>) {
      _call(Tag{}, _args...);
      return encode_infallible_empty_success<Adapter, Success>();
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else if constexpr ([]() consteval {
                         if constexpr (_has_context) {
                           return requires(const Call& _c, const Args&... _a,
                                           CtxRef _ctx) {
                             _c(Tag{}, _a..., _ctx);
                           };
                         } else {
                           return false;
                         }
                       }()) {
    using Actual = decltype(_call(Tag{}, _args..., std::declval<CtxRef>()));
    check_typed_return_type<Proc, Actual, Expected, Success, kEmptySuccess>();
    if constexpr (std::is_same_v<Actual, Expected>) {
      decltype(auto) ctx = _make_ctx();
      return Adapter::template encode_outcome<Success>(
          _call(Tag{}, _args..., ctx));
    } else if constexpr (std::is_same_v<Actual, Success>) {
      decltype(auto) ctx = _make_ctx();
      return encode_infallible_success<Adapter, Success>(
          _call(Tag{}, _args..., ctx));
    } else if constexpr (kEmptySuccess && std::is_void_v<Actual>) {
      decltype(auto) ctx = _make_ctx();
      _call(Tag{}, _args..., ctx);
      return encode_infallible_empty_success<Adapter, Success>();
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else {
    (void)_make_ctx;
    // Distinguish specific signature mismatches from genuinely missing handlers.
    if constexpr (sizeof...(Args) == 0U) {
      if constexpr ((_has_context &&
                     (requires(CtxRef _c) {
                       _call(Tag{}, AnyConstRefProbe{}, _c);
                     } ||
                      requires(CtxRef _c) {
                        _call(Tag{}, AnyMutRefProbe{}, _c);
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
                    (_has_context && requires(CtxRef _c) { _call(Tag{}, _c); })) {
        missing_payload_parameter_error<Proc, Params>();
      } else if constexpr (requires { _call(Tag{}, AnyConstRefProbe{}); } ||
                           requires { _call(Tag{}, AnyMutRefProbe{}); } ||
                           (_has_context &&
                            (requires(CtxRef _c) {
                              _call(Tag{}, AnyConstRefProbe{}, _c);
                            } ||
                             requires(CtxRef _c) {
                               _call(Tag{}, AnyMutRefProbe{}, _c);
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

enum class BindDispatchMode : std::uint8_t {
  ExplicitRawSession,
  ExplicitRaw,
  LegacyRawSession,
  LegacyRaw,
  Typed,
};

template <class GroupTag, std::size_t _index, class Adapter, class Call>
typename Adapter::RawResult dispatch_bound_with_session(
    const typename Adapter::RawRequest& _request,
    const adapter_session_t<Adapter>& _session) {
  using Flat = flatten_group_t<typename GroupTag::Procedures>;
  using Proc = std::tuple_element_t<_index, Flat>;
  using RawRequest = typename Adapter::RawRequest;
  using RawSession = adapter_session_t<Adapter>;
  using RawResult = typename Adapter::RawResult;
  using Params = typename ProcedureTraits<Proc>::Payload;
  using ContextT = adapter_context_t<Adapter>;
  constexpr bool kHasContext = !std::is_void_v<ContextT>;
  using CtxRef = std::conditional_t<kHasContext, ContextT, Nothing>&;
  constexpr bool kEmpty = is_adapter_empty_payload_v<Adapter, Params>;
  using ParamRef = const std::conditional_t<kEmpty, Nothing, Params>&;
  const Call call{};

  constexpr bool kHasTyped = []() consteval {
    if constexpr (kEmpty) {
      if constexpr (requires(const Call& _c) { _c(Of<Proc>{}); }) {
        return true;
      } else if constexpr (kHasContext) {
        return requires(const Call& _c, CtxRef _ctx) { _c(Of<Proc>{}, _ctx); };
      } else {
        return false;
      }
    } else {
      if constexpr (requires(const Call& _c, ParamRef _p) {
                      _c(Of<Proc>{}, _p);
                    }) {
        return true;
      } else if constexpr (kHasContext) {
        return requires(const Call& _c, ParamRef _p, CtxRef _ctx) {
          _c(Of<Proc>{}, _p, _ctx);
        };
      } else {
        return false;
      }
    }
  }();

  constexpr BindDispatchMode kMode = []() consteval {
    if constexpr (kHasTyped) {
      return BindDispatchMode::Typed;
    } else if constexpr (requires(const Call& _c, const RawRequest& _r,
                                  const RawSession& _s) {
                           _c(RawOf<Proc>{}, _r, _s);
                         }) {
      return BindDispatchMode::ExplicitRawSession;
    } else if constexpr (requires(const Call& _c, const RawRequest& _r) {
                           _c(RawOf<Proc>{}, _r);
                         }) {
      return BindDispatchMode::ExplicitRaw;
    } else if constexpr (requires(const Call& _c, const RawRequest& _r,
                                  const RawSession& _s) {
                           _c(Of<Proc>{}, _r, _s);
                         }) {
      return BindDispatchMode::LegacyRawSession;
    } else if constexpr (requires(const Call& _c, const RawRequest& _r) {
                           _c(Of<Proc>{}, _r);
                         }) {
      return BindDispatchMode::LegacyRaw;
    } else {
      return BindDispatchMode::Typed;
    }
  }();

  if constexpr (kMode == BindDispatchMode::ExplicitRawSession) {
    using Actual = decltype(call(RawOf<Proc>{}, _request, _session));
    check_raw_return_type<Proc, Actual, RawResult>();
    if constexpr (std::is_same_v<Actual, RawResult>) {
      return call(RawOf<Proc>{}, _request, _session);
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else if constexpr (kMode == BindDispatchMode::ExplicitRaw) {
    using Actual = decltype(call(RawOf<Proc>{}, _request));
    check_raw_return_type<Proc, Actual, RawResult>();
    if constexpr (std::is_same_v<Actual, RawResult>) {
      return call(RawOf<Proc>{}, _request);
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else if constexpr (kMode == BindDispatchMode::LegacyRawSession) {
    using Actual = decltype(call(Of<Proc>{}, _request, _session));
    check_raw_return_type<Proc, Actual, RawResult>();
    if constexpr (std::is_same_v<Actual, RawResult>) {
      return call(Of<Proc>{}, _request, _session);
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else if constexpr (kMode == BindDispatchMode::LegacyRaw) {
    using Actual = decltype(call(Of<Proc>{}, _request));
    check_raw_return_type<Proc, Actual, RawResult>();
    if constexpr (std::is_same_v<Actual, RawResult>) {
      return call(Of<Proc>{}, _request);
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else {
    auto make_ctx = [&]() -> decltype(auto) {
      if constexpr (kHasContext) {
        return Adapter::make_context(_request, _session);
      } else {
        return Nothing{};
      }
    };

    if constexpr (kEmpty) {
      return invoke_typed_with_diag<Proc, Adapter, Call, kHasContext>(
          call, make_ctx);
    } else {
      auto parsed = Adapter::template parse_params<Params>(_request);
      if (!parsed) [[unlikely]] {
        return Adapter::encode_parse_error(_request, parsed.error());
      }
      return invoke_typed_with_diag<Proc, Adapter, Call, kHasContext>(
          call, make_ctx, *parsed);
    }
  }
}

template <class GroupTag, std::size_t _index, class Adapter, class Call>
typename Adapter::RawResult dispatch_bound_no_session(
    const typename Adapter::RawRequest& _request) {
  using Flat = flatten_group_t<typename GroupTag::Procedures>;
  using Proc = std::tuple_element_t<_index, Flat>;
  using RawRequest = typename Adapter::RawRequest;
  using RawResult = typename Adapter::RawResult;
  using Params = typename ProcedureTraits<Proc>::Payload;
  using ContextT = adapter_context_t<Adapter>;
  constexpr bool kHasContext = !std::is_void_v<ContextT>;
  using CtxRef = std::conditional_t<kHasContext, ContextT, Nothing>&;
  constexpr bool kEmpty = is_adapter_empty_payload_v<Adapter, Params>;
  using ParamRef = const std::conditional_t<kEmpty, Nothing, Params>&;
  const Call call{};

  constexpr bool kHasTyped = []() consteval {
    if constexpr (kEmpty) {
      if constexpr (requires(const Call& _c) { _c(Of<Proc>{}); }) {
        return true;
      } else if constexpr (kHasContext) {
        return requires(const Call& _c, CtxRef _ctx) { _c(Of<Proc>{}, _ctx); };
      } else {
        return false;
      }
    } else {
      if constexpr (requires(const Call& _c, ParamRef _p) {
                      _c(Of<Proc>{}, _p);
                    }) {
        return true;
      } else if constexpr (kHasContext) {
        return requires(const Call& _c, ParamRef _p, CtxRef _ctx) {
          _c(Of<Proc>{}, _p, _ctx);
        };
      } else {
        return false;
      }
    }
  }();

  constexpr BindDispatchMode kMode = []() consteval {
    if constexpr (kHasTyped) {
      return BindDispatchMode::Typed;
    } else if constexpr (requires(const Call& _c, const RawRequest& _r) {
                           _c(RawOf<Proc>{}, _r);
                         }) {
      return BindDispatchMode::ExplicitRaw;
    } else if constexpr (requires(const Call& _c, const RawRequest& _r) {
                           _c(Of<Proc>{}, _r);
                         }) {
      return BindDispatchMode::LegacyRaw;
    } else {
      return BindDispatchMode::Typed;
    }
  }();

  if constexpr (kMode == BindDispatchMode::ExplicitRaw) {
    using Actual = decltype(call(RawOf<Proc>{}, _request));
    check_raw_return_type<Proc, Actual, RawResult>();
    if constexpr (std::is_same_v<Actual, RawResult>) {
      return call(RawOf<Proc>{}, _request);
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else if constexpr (kMode == BindDispatchMode::LegacyRaw) {
    using Actual = decltype(call(Of<Proc>{}, _request));
    check_raw_return_type<Proc, Actual, RawResult>();
    if constexpr (std::is_same_v<Actual, RawResult>) {
      return call(Of<Proc>{}, _request);
    } else {
      return adapter_invalid_result<Adapter>();
    }
  } else {
    auto make_ctx = [&]() -> decltype(auto) {
      if constexpr (kHasContext) {
        return Adapter::make_context(_request);
      } else {
        return Nothing{};
      }
    };

    if constexpr (kEmpty) {
      return invoke_typed_with_diag<Proc, Adapter, Call, kHasContext>(
          call, make_ctx);
    } else {
      auto parsed = Adapter::template parse_params<Params>(_request);
      if (!parsed) [[unlikely]] {
        return Adapter::encode_parse_error(_request, parsed.error());
      }
      return invoke_typed_with_diag<Proc, Adapter, Call, kHasContext>(
          call, make_ctx, *parsed);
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

  static_assert(kTotalBytes <= 0xFFFFFFFFULL,
                "rfl::rpc::bind_group: total packed procedure name bytes "
                "exceed uint32_t offset table limit.");

  static constexpr std::array<std::uint32_t, kCount> kOffsets =
      []() consteval {
        std::array<std::uint32_t, kCount> out{};
        std::size_t pos = 0;
        for (std::size_t i = 0; i < kCount; ++i) {
          out[i] = static_cast<std::uint32_t>(pos);
          pos += kLengths[i];
        }
        return out;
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

template <class FlatGroup>
struct PackedProcedureIndex {
  static constexpr std::size_t kCount = std::tuple_size_v<FlatGroup>;
  static constexpr std::size_t kLinearThreshold = 9U;
  using PlanT = ::rfl::internal::StaticIndexPlan<kCount, kLinearThreshold>;

  static constexpr PlanT kPlan = []() consteval {
    const auto names = []<class... Procs>(
        std::type_identity<std::tuple<Procs...>>) consteval {
      return std::array<std::string_view, kCount>{
          ProcedureTraits<Procs>::name()...};
    }(std::type_identity<FlatGroup>{});
    std::array<std::uint32_t, (kCount > 0U ? kCount : 1U)> indices{};
    for (std::size_t i = 0; i < kCount; ++i) {
      indices[i] = static_cast<std::uint32_t>(i);
    }
    return PlanT::build(names, indices, kCount, nullptr);
  }();

  static constexpr auto kStorage = ::rfl::internal::materialize_static_index<
      kCount, kPlan.active, PlanT::kTableCap, kPlan.strategy>(kPlan);

  static constexpr ::rfl::internal::StaticIndexView kView = kStorage.view();
};

template <class GroupTag, class Adapter, class Call, std::size_t... _is>
BindingTable<adapter_invoke_fn_t<Adapter>> bind_group_impl(
    std::index_sequence<_is...>) {
  using Flat = flatten_group_t<typename GroupTag::Procedures>;
  using InvokeFn = adapter_invoke_fn_t<Adapter>;

  static_assert(
      !has_duplicate_procedure_names_v<Flat>,
      "rfl::rpc::bind_group: duplicate wire procedure name in procedure group.");

  if constexpr (sizeof...(_is) == 0U) {
    return BindingTable<InvokeFn>{nullptr, nullptr, nullptr, 0U, nullptr,
                                  nullptr};
  } else {
    using Names = PackedProcedureNames<Flat>;
    constexpr const ::rfl::internal::StaticIndexView* kIdxView = []() {
      if constexpr (sizeof...(_is) >= 9U &&
                    !has_duplicate_procedure_names_v<Flat>) {
        return &PackedProcedureIndex<Flat>::kView;
      } else {
        return static_cast<const ::rfl::internal::StaticIndexView*>(nullptr);
      }
    }();
    if constexpr (std::is_void_v<adapter_session_t<Adapter>>) {
      static constexpr std::array<InvokeFn, sizeof...(_is)> kHandlers{
          &dispatch_bound_no_session<GroupTag, _is, Adapter, Call>...};
      return BindingTable<InvokeFn>{Names::kChars.data(),
                                    Names::kLengths.data(), kHandlers.data(),
                                    sizeof...(_is), Names::kOffsets.data(),
                                    kIdxView};
    } else {
      static constexpr std::array<InvokeFn, sizeof...(_is)> kHandlers{
          &dispatch_bound_with_session<GroupTag, _is, Adapter, Call>...};
      return BindingTable<InvokeFn>{Names::kChars.data(),
                                    Names::kLengths.data(), kHandlers.data(),
                                    sizeof...(_is), Names::kOffsets.data(),
                                    kIdxView};
    }
  }
}

template <class RouterT>
struct RouterResponseType {
  using type = Response;
};

template <class RouterT>
  requires requires { typename RouterT::ResponseType; }
struct RouterResponseType<RouterT> {
  using type = typename RouterT::ResponseType;
};

template <class RouterT>
using router_response_t = typename RouterResponseType<RouterT>::type;

template <class Proc, class RouterT, class Actual>
inline constexpr bool is_valid_router_return_v = []() consteval {
  using Clean = std::remove_cvref_t<Actual>;
  using Success = typename ProcedureTraits<Proc>::Success;
  using ExpectedOutcome = procedure_outcome_t<Proc>;
  if constexpr (std::is_same_v<Clean, Success> ||
                std::is_same_v<Clean, Result<Success>> ||
                std::is_same_v<Clean, ExpectedOutcome> ||
                std::is_same_v<Clean, router_response_t<RouterT>>) {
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
      "ExpectedOutcome, or rfl::rpc::Response / Router::ResponseType.");
}

template <class Proc, class RouterT, class Call>
void register_router_proc_with_diag(RouterT& _router, const Call& _call) {
  if constexpr (ProcedureTraits<Proc>::is_stream) {
    static_assert(
        !sizeof(Proc),
        "rfl::rpc::bind_router only supports unary procedures; register "
        "streaming procedures with Router::add_stream.");
  } else {
    using Tag = Of<Proc>;
    using Params = typename ProcedureTraits<Proc>::Payload;
    using Success = typename ProcedureTraits<Proc>::Success;
    using ExpectedOutcome = procedure_outcome_t<Proc>;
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
                           requires(const Context& _ctx) {
                             _call(Tag{}, _ctx);
                           }) {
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

/// Registers every unary procedure in `GroupOrProc` onto a `rfl::rpc::Router`
/// (or compatible router exposing `add<Proc>(fn)`, such as `BasicRouter`) in a
/// single call, enforcing unique wire names and actionable handler signature
/// diagnostics at compile time.
template <class GroupOrProc, class RouterT, class Call>
void bind_router(RouterT& _router, Call&& _call) {
  using Flat = flatten_group_t<GroupOrProc>;
  static_assert(
      !has_duplicate_procedure_names_v<Flat>,
      "rfl::rpc::bind_router: duplicate wire procedure name in procedure group.");
  const auto& call = _call;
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
