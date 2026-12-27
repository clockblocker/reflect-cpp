#ifndef RFL_RPC_INTERNAL_PROCEDURETRAITS_HPP_
#define RFL_RPC_INTERNAL_PROCEDURETRAITS_HPP_

#include <concepts>
#include <cstddef>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>

#include "../../Result.hpp"
#include "../../TaggedUnion.hpp"
#include "../../always_false.hpp"
#include "../../internal/StringLiteral.hpp"
#include "../../internal/get_type_name.hpp"

namespace rfl::rpc {

struct Context;

template <class Success, class... Errors>
class Outcome;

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
  static constexpr rfl::internal::StringLiteral discriminator_literal = "_tag";
  static constexpr std::string_view discriminator =
      discriminator_literal.string_view();
};

template <rfl::internal::StringLiteral Disc, class First, class... Rest>
struct ExtractOutputTraits<TaggedUnion<Disc, First, Rest...>> {
  using Success = First;
  using Errors = std::tuple<Rest...>;
  static constexpr rfl::internal::StringLiteral discriminator_literal = Disc;
  static constexpr std::string_view discriminator =
      discriminator_literal.string_view();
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
  using type =
      typename ExtractOutputTraits<typename TraitsOutput<P>::type>::Success;
};

template <class P>
  requires requires { typename P::Success; }
struct TraitsSuccess<P> {
  using type = typename P::Success;
};

template <class P>
  requires(!requires { typename P::Success; } &&
           requires { typename P::Chunk; })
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
  using type =
      typename ExtractOutputTraits<typename TraitsOutput<P>::type>::Errors;
};

template <class P>
  requires requires { typename P::Errors; }
struct TraitsErrors<P> {
  using type = typename P::Errors;
};

template <class P>
concept HasConstexprStringViewName =
    requires { P::name; } && requires {
      typename std::integral_constant<std::size_t, P::name.string_view().size()>;
    };

template <class P>
concept HasConstexprConvertibleName =
    requires { P::name; } &&
    std::convertible_to<decltype(P::name), std::string_view> && requires {
      typename std::integral_constant<std::size_t,
                                      std::string_view(P::name).size()>;
    };

template <class P>
concept HasConstexprNameView =
    HasConstexprStringViewName<P> || HasConstexprConvertibleName<P>;

template <class P, bool HasName = requires { P::name; },
          bool HasConstexprName = HasConstexprNameView<P>>
struct ProcedureNameStorage {
  static constexpr auto kFullLit = rfl::internal::get_type_name<P>();
  static constexpr std::string_view kView = []() consteval {
    const std::string_view full = kFullLit.string_view();
    const auto tmpl = full.find('<');
    const auto prefix =
        tmpl == std::string_view::npos ? full : full.substr(0, tmpl);
    const auto sep = prefix.rfind("::");
    return sep == std::string_view::npos ? full : full.substr(sep + 2);
  }();
};

template <class P>
struct ProcedureNameStorage<P, true, true> {
  static constexpr std::string_view kView = []() consteval {
    if constexpr (HasConstexprStringViewName<P>) {
      return P::name.string_view();
    } else {
      return std::string_view(P::name);
    }
  }();
};

template <class P>
struct ProcedureNameStorage<P, true, false> {
  static_assert(
      rfl::always_false_v<P>,
      "Compile-time RPC APIs (ProcedureTraits::name, for_each_procedure, "
      "has_duplicate_procedure_names, bind_group) require Procedure::name to "
      "be constexpr; declare `static constexpr` or use runtime "
      "`procedure_name_view<P>()`.");
  static constexpr std::string_view kView{};
};

/// Returns a static-storage-duration view of a Procedure's unqualified wire
/// name (using `Procedure::name` when present, else unqualified C++ type name).
template <class Procedure>
std::string_view procedure_name_view() {
  using P = std::remove_cvref_t<Procedure>;
  if constexpr (requires { P::name; }) {
    if constexpr (HasConstexprNameView<P>) {
      return ProcedureNameStorage<P, true, true>::kView;
    } else if constexpr (requires { P::name.str(); }) {
      static const std::string kName = P::name.str();
      return kName;
    } else {
      static const std::string kName(P::name);
      return kName;
    }
  } else {
    return ProcedureNameStorage<P, false, false>::kView;
  }
}

template <class Procedure>
std::string procedure_name() {
  return std::string(procedure_name_view<Procedure>());
}

template <class Procedure>
using procedure_payload_t =
    typename TraitsPayload<std::remove_cvref_t<Procedure>>::type;

template <class Procedure>
using procedure_output_t =
    typename TraitsOutput<std::remove_cvref_t<Procedure>>::type;

template <class Procedure>
using procedure_success_t =
    typename TraitsSuccess<std::remove_cvref_t<Procedure>>::type;

template <class Procedure>
using procedure_chunk_t =
    typename TraitsChunk<std::remove_cvref_t<Procedure>>::type;

template <class Procedure>
using procedure_errors_t =
    typename TraitsErrors<std::remove_cvref_t<Procedure>>::type;

template <class Procedure>
consteval auto procedure_discriminator_literal() noexcept {
  return ExtractOutputTraits<procedure_output_t<Procedure>>::
      discriminator_literal;
}

template <class Success, class ErrorsTuple>
struct OutcomeForTuple;

template <class Success, class... Es>
struct OutcomeForTuple<Success, std::tuple<Es...>> {
  using type = Outcome<Success, Es...>;
};

template <class Procedure>
using procedure_outcome_t =
    typename OutcomeForTuple<procedure_success_t<Procedure>,
                             procedure_errors_t<Procedure>>::type;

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
struct CallableTraits<R (*)(Args...) noexcept>
    : CallableTraits<R (*)(Args...)> {};

template <class R, class... Args>
struct CallableTraits<R(Args...)> : CallableTraits<R (*)(Args...)> {};

template <class R, class... Args>
struct CallableTraits<R(Args...) noexcept> : CallableTraits<R (*)(Args...)> {};

template <class R, class... Args>
struct CallableTraits<R (&)(Args...)> : CallableTraits<R (*)(Args...)> {};

template <class R, class... Args>
struct CallableTraits<R (&)(Args...) noexcept>
    : CallableTraits<R (*)(Args...)> {};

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

template <class R, class C, class... Args>
struct CallableTraits<R (C::*)(Args...) &> : CallableTraits<R (*)(Args...)> {};

template <class R, class C, class... Args>
struct CallableTraits<R (C::*)(Args...) const&>
    : CallableTraits<R (*)(Args...)> {};

template <class R, class C, class... Args>
struct CallableTraits<R (C::*)(Args...) & noexcept>
    : CallableTraits<R (*)(Args...)> {};

template <class R, class C, class... Args>
struct CallableTraits<R (C::*)(Args...) const& noexcept>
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

}  // namespace internal
}  // namespace rfl::rpc

#endif  // RFL_RPC_INTERNAL_PROCEDURETRAITS_HPP_
