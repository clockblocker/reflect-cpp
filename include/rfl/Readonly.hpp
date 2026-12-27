#ifndef RFL_READONLY_HPP_
#define RFL_READONLY_HPP_

#include <compare>
#include <concepts>
#include <cstddef>
#include <initializer_list>
#include <type_traits>
#include <utility>

#include "Field.hpp"
#include "NamedTuple.hpp"
#include "Tuple.hpp"
#include "default.hpp"
#include "internal/Getter.hpp"
#include "internal/StringLiteral.hpp"
#include "internal/bind_to_tuple.hpp"
#include "internal/bool_conv_guard.hpp"
#include "internal/dto_utils.hpp"
#include "internal/find_index.hpp"
#include "internal/ptr_named_tuple_t.hpp"
#include "internal/wire_traits.hpp"
#include "internal/wrap_in_rfl_array_t.hpp"
#include "to_view.hpp"

namespace rfl {

namespace internal {

namespace readonly_detail {

template <class X>
inline constexpr bool is_mutable_rvalue_v =
    !std::is_lvalue_reference_v<X> &&
    !std::is_const_v<std::remove_reference_t<X>> &&
    !std::is_volatile_v<std::remove_reference_t<X>>;

/// Shared field-or-value argument policy used by `ReadonlyNamedTuple`'s
/// forwarding constructor and `ReadonlyBoolLeafParam`.
template <class Arg, class FieldT>
struct arg_info {
  using CleanArg = std::remove_cvref_t<Arg>;
  using CleanField = std::remove_cvref_t<FieldT>;
  using ValT = typename CleanField::Type;
  using RawT = std::remove_cv_t<ValT>;
  static constexpr bool is_wrapped =
      std::same_as<CleanArg, CleanField> ||
      (is_field<CleanArg>::value && !is_field<RawT>::value);
  static constexpr bool name_ok = []() consteval noexcept {
    if constexpr (!is_wrapped) return true;
    else
      return !std::is_volatile_v<std::remove_reference_t<Arg>> &&
             (CleanArg::name_.string_view() == CleanField::name_.string_view());
  }();

  static constexpr decltype(auto) unwrap_src(Arg _a) noexcept {
    if constexpr (is_wrapped &&
                  !std::is_volatile_v<std::remove_reference_t<Arg>>) {
      using RawSrc = typename CleanArg::Type;
      constexpr bool kMove = is_mutable_rvalue_v<Arg> &&
                             !std::is_const_v<RawSrc> &&
                             std::is_constructible_v<RawT, RawSrc&&>;
      if constexpr (kMove) return std::move(_a.value_);
      else return std::as_const(_a.value_);
    } else {
      return static_cast<Arg>(_a);
    }
  }

  using SrcRef = decltype(unwrap_src(std::declval<Arg>()));
  using CleanSrc = std::remove_cvref_t<SrcRef>;
  static constexpr bool forbidden_bool =
      name_ok && is_forbidden_bool_conv_v<ValT, SrcRef>;
  static constexpr bool valid = []() consteval noexcept {
    if constexpr (!name_ok) return false;
    else if constexpr (std::same_as<CleanSrc, Default>)
      return std::is_default_constructible_v<RawT>;
    else if constexpr (std::same_as<CleanSrc, RawT>)
      return std::is_constructible_v<RawT, SrcRef> ||
             (!std::is_volatile_v<std::remove_reference_t<SrcRef>> &&
              std::is_copy_constructible_v<RawT>);
    else
      return std::is_convertible_v<SrcRef, RawT>;
  }();

  template <bool _KeepConstRef>
  static constexpr decltype(auto) make_val(Arg _a) {
    if constexpr (std::same_as<CleanSrc, Default>) return RawT();
    else if constexpr (std::same_as<CleanSrc, RawT>) {
      if constexpr (_KeepConstRef)
        return static_cast<const ValT&>(unwrap_src(static_cast<Arg>(_a)));
      else if constexpr (std::is_constructible_v<RawT, SrcRef>)
        return RawT(unwrap_src(static_cast<Arg>(_a)));
      else
        return RawT(static_cast<const RawT&>(unwrap_src(static_cast<Arg>(_a))));
    } else {
      return static_cast<RawT>(unwrap_src(static_cast<Arg>(_a)));
    }
  }
};

template <class T>
void copy_list_sink(T);

/// Braced-init parameter adapter used ONLY for bool-leaf fields on multi-field
/// constructors so raw/member pointers, explicit-only bool conversions, and
/// nested `std::in_place` / `Commented` bool bypasses are rejected without
/// interfering with native list-initialization on non-bool-leaf fields.
template <class FieldT>
struct ReadonlyBoolLeafParam {
  using ValT = typename std::remove_cvref_t<FieldT>::Type;
  using RawT = std::remove_cv_t<ValT>;
  RawT value_;

  constexpr ReadonlyBoolLeafParam()
    requires std::is_default_constructible_v<RawT>
      : value_() {}

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, ReadonlyBoolLeafParam> &&
             arg_info<U&&, FieldT>::forbidden_bool)
  ReadonlyBoolLeafParam(U&&) = delete;

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, ReadonlyBoolLeafParam> &&
             !arg_info<U&&, FieldT>::forbidden_bool &&
             arg_info<U&&, FieldT>::valid)
  constexpr ReadonlyBoolLeafParam(U&& _v)
      : value_(arg_info<U&&, FieldT>::template make_val<false>(
            std::forward<U>(_v))) {}

  template <class T0, class T1, class... Rest>
    requires(is_forbidden_bool_emplace_v<ValT, T0&&, T1&&, Rest&&...>)
  ReadonlyBoolLeafParam(T0&&, T1&&, Rest&&...) = delete;

  template <class T0, class T1, class... Rest>
    requires(!is_forbidden_bool_emplace_v<ValT, T0&&, T1&&, Rest&&...> &&
             requires(T0&& _a0, T1&& _a1, Rest&&... _rest) {
               copy_list_sink<RawT>({std::forward<T0>(_a0),
                                     std::forward<T1>(_a1),
                                     std::forward<Rest>(_rest)...});
             })
  constexpr ReadonlyBoolLeafParam(T0&& _a0, T1&& _a1, Rest&&... _rest)
      : value_{std::forward<T0>(_a0), std::forward<T1>(_a1),
               std::forward<Rest>(_rest)...} {}

  constexpr ReadonlyBoolLeafParam(const ReadonlyBoolLeafParam&) = default;
  constexpr ReadonlyBoolLeafParam(ReadonlyBoolLeafParam&&) = default;
};

struct no_braced_elem_tag {
  no_braced_elem_tag(const no_braced_elem_tag&) = delete;
};

struct probe_copyable_tag {};

template <class RawT>
inline constexpr bool has_implicit_il_v = []() consteval noexcept {
  if constexpr (!has_bool_leaf_v<RawT> &&
                requires { typename RawT::value_type; }) {
    using Elem = typename RawT::value_type;
    if constexpr (!std::is_void_v<Elem> && !std::is_reference_v<Elem>) {
      return std::is_convertible_v<std::initializer_list<Elem>, RawT> &&
             !std::is_convertible_v<Elem, RawT>;
    } else {
      return false;
    }
  } else {
    return false;
  }
}();

template <class RawT>
struct implicit_il_elem {
  using type = no_braced_elem_tag;
};

template <class RawT>
  requires(has_implicit_il_v<RawT>)
struct implicit_il_elem<RawT> {
  using type = typename RawT::value_type;
};

template <class RawT, bool _Movable>
inline constexpr bool has_braced_value_wrapper_v = []() consteval noexcept {
  if constexpr (!has_bool_leaf_v<RawT> && !has_implicit_il_v<RawT> &&
                requires { typename RawT::value_type; }) {
    using Elem = typename RawT::value_type;
    return !std::is_reference_v<Elem> &&
           !std::same_as<std::remove_cvref_t<Elem>, RawT> &&
           std::is_class_v<std::remove_cvref_t<Elem>> &&
           !std::is_convertible_v<probe_copyable_tag, Elem> &&
           (_Movable ? (std::is_move_constructible_v<Elem> &&
                        std::is_convertible_v<Elem&&, RawT>)
                     : (std::is_copy_constructible_v<Elem> &&
                        std::is_convertible_v<const Elem&, RawT>));
  } else {
    return false;
  }
}();

template <class RawT, bool _Movable>
struct braced_wrapper_elem {
  using type = no_braced_elem_tag;
};

template <class RawT, bool _Movable>
  requires(has_braced_value_wrapper_v<RawT, _Movable>)
struct braced_wrapper_elem<RawT, _Movable> {
  using type = typename RawT::value_type;
};

/// Nested braced-init-only wrapper used by `ReadonlySingleBracedParam` so
/// 1-field wrapper braced-init (`SingleOptPt({{1, 2}})`, `SingleOmVec({{1, 2}})`)
/// works without colliding with 1-element `ReadonlyNamedTuple(ReadonlyNamedTuple&&)`
/// (`SingleOptPt({Pt{1, 2}})`, `SingleOptStr({"hi"})`).
template <class Elem>
struct NestedBracedOnly {
  using IlElem = typename implicit_il_elem<Elem>::type;
  Elem value_;

  constexpr NestedBracedOnly(std::initializer_list<IlElem> _il)
    requires(!std::same_as<IlElem, no_braced_elem_tag>)
      : value_(_il) {}

  template <class T0, class T1, class... Rest>
    requires requires(T0&& _a0, T1&& _a1, Rest&&... _rest) {
      copy_list_sink<Elem>({std::forward<T0>(_a0), std::forward<T1>(_a1),
                            std::forward<Rest>(_rest)...});
    }
  constexpr NestedBracedOnly(T0&& _a0, T1&& _a1, Rest&&... _rest)
      : value_{std::forward<T0>(_a0), std::forward<T1>(_a1),
               std::forward<Rest>(_rest)...} {}

  constexpr NestedBracedOnly(const NestedBracedOnly&) = default;
  constexpr NestedBracedOnly(NestedBracedOnly&&) = default;
};

/// Single-field braced-init parameter adapter for non-bool-leaf classes without
/// an implicit `std::initializer_list` constructor (`SinglePt`, `SingleArr`,
/// `SinglePair`, `SingleCommented`, `SingleOptPt`, `SingleOmVec`), enforcing
/// copy-list-init explicitness so `explicit` constructors remain rejected.
template <class FieldT, bool _Movable>
struct ReadonlySingleBracedParam {
  using ValT = typename std::remove_cvref_t<FieldT>::Type;
  using RawT = std::remove_cv_t<ValT>;
  using WrapElem = typename braced_wrapper_elem<RawT, _Movable>::type;
  RawT value_;

  constexpr ReadonlySingleBracedParam(NestedBracedOnly<WrapElem>&& _e)
    requires(!std::same_as<WrapElem, no_braced_elem_tag>)
      : value_(static_cast<
               std::conditional_t<_Movable, WrapElem&&, const WrapElem&>>(
            _e.value_)) {}

  template <class T0, class T1, class... Rest>
    requires requires(T0&& _a0, T1&& _a1, Rest&&... _rest) {
      copy_list_sink<RawT>({std::forward<T0>(_a0), std::forward<T1>(_a1),
                            std::forward<Rest>(_rest)...});
    }
  constexpr ReadonlySingleBracedParam(T0&& _a0, T1&& _a1, Rest&&... _rest)
      : value_{std::forward<T0>(_a0), std::forward<T1>(_a1),
               std::forward<Rest>(_rest)...} {}

  constexpr ReadonlySingleBracedParam(const ReadonlySingleBracedParam&) =
      default;
  constexpr ReadonlySingleBracedParam(ReadonlySingleBracedParam&&) = default;
};

/// Arity-agnostic parameter adapter for non-bool-leaf fields on multi-field
/// constructors: used directly for scalar fields (avoiding `-Wbraced-scalar-init`)
/// and as the template fallback when `rfl::Field` / `rfl::default_value` is mixed
/// with braced-init-lists at any arity >= 2.
template <class FieldT, bool _Movable>
struct ReadonlyMixedParam {
  using ValT = typename std::remove_cvref_t<FieldT>::Type;
  using RawT = std::remove_cv_t<ValT>;
  using IlElem = typename implicit_il_elem<RawT>::type;
  using WrapElem = typename braced_wrapper_elem<RawT, _Movable>::type;
  using WrapParam =
      std::conditional_t<std::same_as<WrapElem, no_braced_elem_tag> ||
                             !_Movable,
                         const WrapElem&, WrapElem>;
  RawT value_;

  constexpr ReadonlyMixedParam()
    requires requires { copy_list_sink<RawT>({}); }
      : value_() {}

  constexpr ReadonlyMixedParam(std::initializer_list<IlElem> _il)
    requires(!std::same_as<IlElem, no_braced_elem_tag>)
      : value_(_il) {}

  constexpr ReadonlyMixedParam(WrapParam _e)
    requires(!std::same_as<WrapElem, no_braced_elem_tag>)
      : value_(static_cast<
               std::conditional_t<_Movable, WrapElem&&, const WrapElem&>>(_e)) {
  }

  template <class U>
    requires(!std::same_as<std::remove_cvref_t<U>, ReadonlyMixedParam> &&
             !std::same_as<std::remove_cvref_t<U>, WrapElem> &&
             arg_info<U&&, FieldT>::valid)
  constexpr ReadonlyMixedParam(U&& _u)
      : value_(arg_info<U&&, FieldT>::template make_val<!_Movable>(
            std::forward<U>(_u))) {}

  template <class T0, class T1, class... Rest>
    requires requires(T0&& _a0, T1&& _a1, Rest&&... _rest) {
      copy_list_sink<RawT>({std::forward<T0>(_a0), std::forward<T1>(_a1),
                            std::forward<Rest>(_rest)...});
    }
  constexpr ReadonlyMixedParam(T0&& _a0, T1&& _a1, Rest&&... _rest)
      : value_{std::forward<T0>(_a0), std::forward<T1>(_a1),
               std::forward<Rest>(_rest)...} {}

  constexpr ReadonlyMixedParam(const ReadonlyMixedParam&) = default;
  constexpr ReadonlyMixedParam(ReadonlyMixedParam&&) = default;
};

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

struct any_no_lref {
  any_no_lref(std::size_t);
  template <class T>
    requires(!std::is_reference_v<T>)
  operator T() const noexcept;
};

struct any_non_base {
  any_non_base(std::size_t);
  any_non_base(const any_non_base&) = delete;
};

struct any_copyable_non_base {
  any_copyable_non_base(std::size_t);
};

template <class S, std::size_t _Pos, std::size_t _Max>
consteval bool has_false_base_at() noexcept {
  return []<std::size_t... _l, std::size_t... _r>(
             std::index_sequence<_l...>, std::index_sequence<_r...>) {
    return requires {
      S{cpp20::any_base<S>(_l)..., any_non_base(0), cpp20::any(_r)...};
    } || requires {
      S{cpp20::any_base<S>(_l)..., any_copyable_non_base(0), cpp20::any(_r)...};
    };
  }(std::make_index_sequence<_Pos>(),
    std::make_index_sequence<_Max - _Pos - 1>());
}

template <class Derived>
struct readonly_any_base {
  readonly_any_base(std::size_t);
  readonly_any_base(const readonly_any_base&) = delete;
  template <class Base>
    requires(
        std::is_base_of_v<std::remove_cvref_t<Base>,
                          std::remove_cv_t<Derived>> &&
        !std::is_same_v<std::remove_cvref_t<Base>, std::remove_cv_t<Derived>>)
  operator Base() const noexcept;
};

template <class S, std::size_t _Max>
consteval bool has_readonly_base() noexcept {
  return []<std::size_t... _r>(std::index_sequence<_r...>) {
    return requires { S{readonly_any_base<S>(0), cpp20::any(_r)...}; } &&
           !requires { S{any_non_base(0), cpp20::any(_r)...}; };
  }(std::make_index_sequence<_Max - 1>());
}

template <class S, std::size_t _N, std::size_t _Cap>
consteval std::size_t find_agg_max_nondefault() noexcept {
  using Helper = cpp20::CountFieldsHelper<S>;
  if constexpr (Helper::template constructible<_N>())
    return Helper::template expand_and_search<_N, 1>();
  else if constexpr (_N < _Cap)
    return find_agg_max_nondefault<S, _N + 1, _Cap>();
  else
    return 257;
}

#if defined(REFLECT_CPP_C_ARRAYS_OR_INHERITANCE) || \
    defined(REFLECTCPP_C_ARRAYS_OR_INHERITANCE)
inline constexpr bool kAllowCArraysOrInheritance = true;
#else
inline constexpr bool kAllowCArraysOrInheritance = false;
#endif

template <class S, std::size_t _B, std::size_t _Max, std::size_t _I = 0>
consteval bool agg_bases_ok() noexcept {
  if constexpr (_B == 0) return true;
  else if constexpr (_B < _Max)
    return []<std::size_t... _l, std::size_t... _r>(
               std::index_sequence<_l...>, std::index_sequence<_r...>) {
      return requires { S{cpp20::any_empty_base<S>(_l)..., cpp20::any(_r)...}; };
    }(std::make_index_sequence<_B>(), std::make_index_sequence<_Max - _B>());
  else if constexpr (_I >= _B)
    return false;
  else if constexpr ([]<std::size_t... _l, std::size_t... _r>(
                         std::index_sequence<_l...>,
                         std::index_sequence<_r...>) {
                       return requires {
                         S{cpp20::any_empty_base<S>(_l)...,
                           cpp20::any_base<S>(0),
                           cpp20::any_empty_base<S>(_r)...};
                       };
                     }(std::make_index_sequence<_I>(),
                       std::make_index_sequence<_B - _I - 1>()))
    return true;
  else
    return agg_bases_ok<S, _B, _Max, _I + 1>();
}

template <class S, std::size_t _I, std::size_t _Max, std::size_t _Size>
consteval bool has_brace_elided_field_at() noexcept {
  using Helper = cpp20::CountFieldsHelper<S>;
  if constexpr (_Size < 2) return false;
  else if constexpr (Helper::template constructible_with_nested<
                         _I, _Size, _Max - _I - _Size>() &&
                     !Helper::template constructible_with_nested<
                         _I, _Size, _Max - _I - _Size + 1>())
    return true;
  else
    return has_brace_elided_field_at<S, _I, _Max, _Size - 1>();
}

template <class S, std::size_t _Max>
consteval bool agg_no_c_array() noexcept {
  using Helper = cpp20::CountFieldsHelper<S>;
  if constexpr (_Max <= 1) return true;
  else
    return []<std::size_t... _is>(std::index_sequence<_is...>) {
      return ([]<std::size_t _i>() consteval noexcept {
        if constexpr (Helper::template constructible_with_nested<
                          _i, 0, _Max - 1 - _i>())
          return true;
        else if constexpr (Helper::template constructible_with_nested<
                               _i, 1, _Max - 1 - _i>())
          return true;
        else
          return !has_brace_elided_field_at<S, _i, _Max, _Max - _i>();
      }.template operator()<_is>() &&
              ...);
    }(std::make_index_sequence<_Max>());
}

/// Bounded aggregate eligibility check (<= 256 elements) localized to
/// `Readonly`: returns `-1` if `S` cannot be safely reflected in C++20, `0` if
/// safe with zero base classes, or `1` if safe with reflectable inheritance.
/// C++20 structured-binding boundaries (bit-fields, anonymous unions,
/// `const T&` members paired with non-standard-layout siblings, derived
/// aggregates inheriting from a base whose own forwarding ctor accepts
/// `any_non_base` under default mode, and inherited lvalue-ref members or
/// multi-field forwarding-ctor/`std::any` leading members under
/// `REFLECT_CPP_C_ARRAYS_OR_INHERITANCE`) cannot be SFINAE-probed against
/// unmodified core `num_fields.hpp`/`bind_to_tuple.hpp` and require core C++20
/// updates or C++26 reflection.
template <class S, std::size_t _TargetN>
consteval int safe_agg_base_state() noexcept {
  using Helper = cpp20::CountFieldsHelper<S>;
  constexpr std::size_t kCap = (sizeof(S) < 256 ? sizeof(S) : 256);
  if constexpr (!std::is_aggregate_v<S> || std::is_array_v<S> ||
                std::is_union_v<S> || _TargetN > 256)
    return -1;
  else if constexpr (Helper::template constructible<kCap + 1>())
    return -1;
  else {
    constexpr std::size_t kMaxAgg = []() consteval -> std::size_t {
      if constexpr (_TargetN <= kCap &&
                    Helper::template constructible<_TargetN>() &&
                    !Helper::template constructible<_TargetN + 1>())
        return _TargetN;
      else if constexpr (Helper::template constructible<0>())
        return Helper::count_max_args_in_agg_init();
      else
        return find_agg_max_nondefault<S, 1, kCap>();
    }();
    if constexpr (kMaxAgg > 256) return -1;
    else if constexpr (![]<std::size_t... _is>(std::index_sequence<_is...>) {
                         return requires { S{any_no_lref(_is)...}; };
                       }(std::make_index_sequence<kMaxAgg>()))
      return -1;
    else if constexpr (kMaxAgg == 0)
      return 0;
    else if constexpr (!kAllowCArraysOrInheritance)
      return (!has_readonly_base<S, kMaxAgg>() &&
              agg_no_c_array<S, kMaxAgg>())
                 ? 0
                 : -1;
    else {
      constexpr std::size_t kBases = Helper::template base_param_num<kMaxAgg>();
      if constexpr (kBases > 0) {
        if constexpr (has_false_base_at<S, kBases - 1, kMaxAgg>()) {
          return (kMaxAgg == 1 && kBases == 1 && agg_bases_ok<S, 1, 1>() &&
                  Helper::template constructible_with_nested<0, 1, 0>() &&
                  !Helper::template constructible_with_nested<0, 2, 0>())
                     ? 0
                     : -1;
        } else {
          return (agg_bases_ok<S, kBases, kMaxAgg>() &&
                  cpp20::num_fields<S> <= 256)
                     ? 1
                     : -1;
        }
      } else {
        return (cpp20::num_fields<S> <= 256) ? 0 : -1;
      }
    }
  }
}

template <class S, bool _HasBase, class... Ms>
consteval bool members_have_no_ref_fields(MemberTypeList<Ms...>) noexcept {
  if constexpr (sizeof...(Ms) == 0) return true;
  else if constexpr ((!(std::is_trivially_destructible_v<
                            std::remove_cv_t<Ms>> &&
                        ...)) &&
                     std::is_trivially_destructible_v<S>)
    return false;
  else if constexpr ((std::is_copy_constructible_v<std::remove_cv_t<Ms>> &&
                      ...) &&
                     !std::is_constructible_v<S, S&>)
    return false;
  else if constexpr (!_HasBase &&
                     (std::is_standard_layout_v<std::remove_cv_t<Ms>> && ...) &&
                     !std::is_standard_layout_v<S>)
    return false;
  else
    return true;
}

#else

template <class S, std::size_t _TargetN>
consteval int safe_agg_base_state() noexcept {
  return (std::is_aggregate_v<S> && !std::is_array_v<S> && !std::is_union_v<S>)
             ? 0
             : -1;
}

template <class S, bool _HasBase, class... Ms>
consteval bool members_have_no_ref_fields(MemberTypeList<Ms...>) noexcept {
  return true;
}

#endif

}  // namespace readonly_detail

template <class... FieldTypes>
class ReadonlyNamedTuple;

template <class T>
struct is_readonly_named_tuple : std::false_type {};

template <class... FieldTypes>
struct is_readonly_named_tuple<ReadonlyNamedTuple<FieldTypes...>>
    : std::true_type {};

template <class T>
inline constexpr bool is_readonly_named_tuple_v =
    is_readonly_named_tuple<std::remove_cvref_t<T>>::value;

/// Immutable named-tuple DTO exposing strictly `const` field access and
/// `const`-pointer views (`to_view`).
///
/// Semantics:
/// - All field accessors (`get`, `rfl::get`, `values`, `named_tuple`, `apply`,
///   `to_view`, `rfl::to_view`) return `const&` or `const*`, preventing in-place
///   field mutation even through a non-const `ReadonlyNamedTuple` variable.
/// - For value fields (scalars, `std::string`, `std::vector`, nested value
///   structs, `std::optional`, `rfl::Omittable`), C++ `const` propagates deeply.
/// - For pointer/indirection fields (`std::shared_ptr<T>`, `std::unique_ptr<T>`,
///   `rfl::Box<T>`, `rfl::Ref<T>`, `T*`), `const` follows standard C++ shallow
///   constness on the handle (the handle cannot be rebound; pointee mutability
///   follows `T`).
/// - Serialization and JSON Schema match the underlying `rfl::NamedTuple`
///   directly (without emitting OpenAPI `"readOnly": true`, keeping `Readonly`
///   safe for both RPC inputs and outputs).
template <class... FieldTypes>
class ReadonlyNamedTuple {
  using NamedTupleTypeImpl = NamedTuple<FieldTypes...>;
  using FieldsImpl = typename NamedTupleTypeImpl::Fields;

  template <class F>
  using field_val_t = typename std::remove_cvref_t<F>::Type;

  template <std::size_t _Idx>
  using safe_field_t = std::conditional_t<
      (_Idx < sizeof...(FieldTypes)),
      tuple_element_t<
          (_Idx < sizeof...(FieldTypes) ? static_cast<int>(_Idx) : 0),
          std::conditional_t<(sizeof...(FieldTypes) > 0), FieldsImpl,
                             rfl::Tuple<Field<"__rfl_empty__", int>>>>,
      Field<"__rfl_empty__", int>>;

  using SingleIlElem = typename readonly_detail::implicit_il_elem<
      std::remove_cv_t<field_val_t<safe_field_t<0>>>>::type;

  static constexpr bool kAllValuesCopyable =
      (std::is_copy_constructible_v<field_val_t<FieldTypes>> && ...);

  static constexpr bool kAllValuesMovable =
      (std::is_move_constructible_v<field_val_t<FieldTypes>> && ...);

  static constexpr bool kHasNonBoolClassField =
      ((!has_bool_leaf_v<field_val_t<FieldTypes>> &&
        !std::is_scalar_v<std::remove_cv_t<field_val_t<FieldTypes>>>) ||
       ...);

  template <class S>
  static constexpr bool is_single_field_same_value_v =
      (sizeof...(FieldTypes) == 1) &&
      (std::same_as<std::remove_cvref_t<S>,
                    std::remove_cvref_t<field_val_t<FieldTypes>>> &&
       ...);

  template <class S>
  static constexpr bool is_aggregate_candidate_v =
      std::is_class_v<S> && requires { sizeof(S); } &&
      !is_readonly_named_tuple_v<S> && !is_named_tuple<S>::value &&
      !is_field<S>::value && !std::same_as<S, rfl::Tuple<FieldTypes...>> &&
      !wire_traits::is_std_array_v<S> && !wire_traits::is_rfl_array_v<S> &&
      !is_single_field_same_value_v<S> &&
      !(std::is_convertible_v<S, int> && std::is_convertible_v<S, void*>);

  template <class MemberList>
  struct plain_members_match_target_types : std::false_type {};

  template <class... Ms>
    requires(sizeof...(Ms) == sizeof...(FieldTypes))
  struct plain_members_match_target_types<MemberTypeList<Ms...>>
      : std::bool_constant<
            (std::same_as<wrap_in_rfl_array_t<std::remove_cvref_t<Ms>>,
                          field_val_t<FieldTypes>> &&
             ...)> {};

  template <class S>
  static consteval bool is_matching_aggregate() noexcept {
    using Clean = std::remove_cvref_t<S>;
    if constexpr (!is_aggregate_candidate_v<Clean>) return false;
    else {
      constexpr int kBaseState =
          readonly_detail::safe_agg_base_state<Clean, sizeof...(FieldTypes)>();
      if constexpr (kBaseState < 0) return false;
      else {
        using Members = member_type_list_t<Clean>;
        if constexpr (!readonly_detail::members_have_no_ref_fields<
                          Clean, (kBaseState > 0)>(Members{}))
          return false;
        else if constexpr (is_plain_aggregate_member_list(Members{}) &&
                           !plain_members_match_target_types<Members>::value)
          return false;
        else
          return std::same_as<dto_named_tuple_t<Clean>, NamedTupleTypeImpl>;
      }
    }
  }

  template <class SRef>
  static consteval bool can_construct_from_aggregate() noexcept {
    if constexpr (std::is_volatile_v<std::remove_reference_t<SRef>> ||
                  !is_matching_aggregate<SRef>())
      return false;
    else if constexpr (sizeof...(FieldTypes) == 0)
      return true;
    else if constexpr (!kAllValuesMovable && !kAllValuesCopyable)
      return false;
    else {
      constexpr auto kMovable =
          dto_source_field_movable<SRef, sizeof...(FieldTypes)>();
      return [&]<std::size_t... _is>(std::index_sequence<_is...>) consteval {
        return (((kAllValuesMovable && kMovable[_is])
                     ? std::is_move_constructible_v<field_val_t<FieldTypes>>
                     : std::is_copy_constructible_v<field_val_t<FieldTypes>>) &&
                ...);
      }(std::make_index_sequence<sizeof...(FieldTypes)>{});
    }
  }

  template <class... Args>
  static consteval bool is_ctor_arg_candidate() noexcept {
    if constexpr (sizeof...(Args) != sizeof...(FieldTypes) ||
                  sizeof...(FieldTypes) == 0)
      return false;
    else if constexpr (sizeof...(Args) == 1) {
      return ([](auto id) consteval noexcept {
        using Clean = std::remove_cvref_t<typename decltype(id)::type>;
        return !(std::same_as<Clean, ReadonlyNamedTuple> ||
                 (is_named_tuple<Clean>::value &&
                  !is_single_field_same_value_v<Clean>) ||
                 std::same_as<Clean, rfl::Tuple<FieldTypes...>> ||
                 is_matching_aggregate<Clean>());
      }(std::type_identity<Args>{}) &&
              ...);
    } else {
      return true;
    }
  }

  template <bool _Candidate, class... Args>
  struct ctor_args_traits {
    static constexpr bool has_forbidden_bool = false;
    static constexpr bool all_valid = false;
  };

  template <class... Args>
  struct ctor_args_traits<true, Args...> {
    static constexpr bool has_forbidden_bool =
        (readonly_detail::arg_info<Args, FieldTypes>::forbidden_bool || ...);
    static constexpr bool all_valid =
        (readonly_detail::arg_info<Args, FieldTypes>::valid && ...);
  };

  template <class OtherNT, bool _IsRvalue>
  static consteval bool can_construct_from_other_nt() noexcept {
    if constexpr (sizeof...(FieldTypes) == 0 || OtherNT::size() == 0 ||
                  std::same_as<OtherNT, NamedTupleTypeImpl> ||
                  is_single_field_same_value_v<OtherNT>)
      return false;
    else {
      using OtherFields = typename OtherNT::Fields;
      auto check_field = []<class TargetField>() consteval noexcept {
        constexpr int kIdx =
            find_index_or_minus_one<TargetField::name_, OtherFields>();
        if constexpr (kIdx < 0) return 0;
        else {
          using TargetVal = field_val_t<TargetField>;
          using SrcVal = typename tuple_element_t<kIdx, OtherFields>::Type;
          // Match `NamedTuple::retrieve_values`, which applies `std::move` on
          // rvalue sources (producing `const X&&` for `const X` fields).
          using SrcRef = std::conditional_t<_IsRvalue, SrcVal&&, const SrcVal&>;
          if constexpr (is_forbidden_bool_conv_v<TargetVal, SrcRef> ||
                        !std::is_constructible_v<TargetVal, SrcRef>)
            return 0;
          else
            return std::is_same_v<TargetVal, SrcVal> ? 2 : 1;
        }
      };
      constexpr bool kAllOk =
          ((check_field.template operator()<FieldTypes>() > 0) && ...);
      if constexpr (!kAllOk) return false;
      else {
        constexpr bool kExact =
            ((check_field.template operator()<FieldTypes>() == 2) && ...);
        return kExact ? (_IsRvalue ? kAllValuesMovable : kAllValuesCopyable)
                      : kAllValuesMovable;
      }
    }
  }

  template <class T>
  static const T& bind_const_ref(const T& _v) noexcept {
    return _v;
  }

  template <class X>
  static decltype(auto) forward_or_copy_storage(X&& _x) noexcept {
    if constexpr (readonly_detail::is_mutable_rvalue_v<X> && kAllValuesMovable)
      return std::move(_x);
    else
      return std::as_const(_x);
  }

  template <class... Args>
  static NamedTupleTypeImpl make_values_from_args(Args&&... _vals) {
    if constexpr (kAllValuesMovable)
      return NamedTupleTypeImpl(
          readonly_detail::arg_info<Args&&, FieldTypes>::template make_val<
              false>(std::forward<Args>(_vals))...);
    else
      return NamedTupleTypeImpl(bind_const_ref<field_val_t<FieldTypes>>(
          readonly_detail::arg_info<Args&&, FieldTypes>::template make_val<
              true>(std::forward<Args>(_vals)))...);
  }

  template <class FieldT>
  using multi_braced_param_t = std::conditional_t<
      has_bool_leaf_v<field_val_t<FieldT>>,
      readonly_detail::ReadonlyBoolLeafParam<FieldT>&&,
      std::conditional_t<
          std::is_scalar_v<std::remove_cv_t<field_val_t<FieldT>>>,
          readonly_detail::ReadonlyMixedParam<FieldT, kAllValuesMovable>&&,
          std::conditional_t<kAllValuesMovable, field_val_t<FieldT>,
                             const field_val_t<FieldT>&>>>;

  template <class FieldT>
  using mixed_braced_param_t = std::conditional_t<
      has_bool_leaf_v<field_val_t<FieldT>>,
      readonly_detail::ReadonlyBoolLeafParam<FieldT>&&,
      readonly_detail::ReadonlyMixedParam<FieldT, kAllValuesMovable>&&>;

  template <class FieldT, class Param>
  static decltype(auto) extract_param_val(Param&& _v) noexcept {
    if constexpr (kAllValuesMovable) return std::move(_v.value_);
    else
      return bind_const_ref<field_val_t<FieldT>>(std::as_const(_v.value_));
  }

  template <class FieldT, class Param>
  static decltype(auto) extract_braced_val(Param&& _v) noexcept {
    if constexpr (has_bool_leaf_v<field_val_t<FieldT>> ||
                  std::is_scalar_v<std::remove_cv_t<field_val_t<FieldT>>>) {
      return extract_param_val<FieldT>(std::forward<Param>(_v));
    } else if constexpr (kAllValuesMovable) {
      return std::move(_v);
    } else {
      return std::as_const(_v);
    }
  }

  template <class Elem>
  static NamedTupleTypeImpl make_values_from_il(
      std::initializer_list<Elem> _il) {
    using ValT = field_val_t<safe_field_t<0>>;
    using RawT = std::remove_cv_t<ValT>;
    if constexpr (kAllValuesMovable) return NamedTupleTypeImpl(RawT(_il));
    else return NamedTupleTypeImpl(bind_const_ref<ValT>(RawT(_il)));
  }

  template <class Tup>
  static NamedTupleTypeImpl make_values_from_tuple(Tup&& _tup) {
    return [&]<int... _is>(std::integer_sequence<int, _is...>) {
      if constexpr (readonly_detail::is_mutable_rvalue_v<Tup> &&
                    kAllValuesMovable)
        return NamedTupleTypeImpl(std::move(rfl::get<_is>(_tup).value_)...);
      else
        return NamedTupleTypeImpl(std::as_const(rfl::get<_is>(_tup).value_)...);
    }(std::make_integer_sequence<int, sizeof...(FieldTypes)>{});
  }

  template <class S>
  static NamedTupleTypeImpl construct_from_aggregate(S&& _s) {
    if constexpr (sizeof...(FieldTypes) == 0) {
      (void)_s;
      return NamedTupleTypeImpl{};
    } else if constexpr (kAllValuesMovable) {
      return dto_arg_to_named_tuple(std::forward<S>(_s));
    } else {
      auto view = dto_to_view(std::as_const(_s));
      return [&]<std::size_t... _is>(std::index_sequence<_is...>) {
        return NamedTupleTypeImpl(bind_const_ref<field_val_t<FieldTypes>>(
            *rfl::get<static_cast<int>(_is)>(view))...);
      }(std::make_index_sequence<sizeof...(FieldTypes)>{});
    }
  }

  // `NamedTuple::replace(...) const&` takes arguments by value and moves their
  // inner values into target `Field`s, so check both `const SrcVal&` and
  // `SrcVal&&` to catch ref-qualified `explicit operator bool() &&` even on
  // lvalue replacement arguments.
  template <class RepField>
  static consteval bool is_forbidden_replace_field() noexcept {
    using CleanRep = std::remove_cvref_t<RepField>;
    if constexpr (!is_field<CleanRep>::value) return false;
    else {
      using SrcVal = typename CleanRep::Type;
      return ((CleanRep::name_.string_view() ==
                   std::remove_cvref_t<FieldTypes>::name_.string_view() &&
               (is_forbidden_bool_conv_v<field_val_t<FieldTypes>,
                                         const SrcVal&> ||
                is_forbidden_bool_conv_v<field_val_t<FieldTypes>, SrcVal&&>)) ||
              ...);
    }
  }

  template <class Arg>
  static consteval bool is_forbidden_replace_arg() noexcept {
    using CleanArg = std::remove_cvref_t<Arg>;
    auto check_tuple = []<class... Fs>(std::type_identity<rfl::Tuple<Fs...>>)
                           consteval noexcept {
      return (is_forbidden_replace_field<Fs>() || ...);
    };
    if constexpr (is_field<CleanArg>::value)
      return is_forbidden_replace_field<CleanArg>();
    else if constexpr (is_named_tuple<CleanArg>::value)
      return check_tuple(std::type_identity<typename CleanArg::Fields>{});
    else if constexpr (wire_traits::is_rfl_tuple_v<CleanArg>)
      return check_tuple(std::type_identity<CleanArg>{});
    else
      return false;
  }

 public:
  struct RflReadonlyTag {};

  using NamedTupleType = NamedTupleTypeImpl;
  using Fields = typename NamedTupleType::Fields;
  using Names = typename NamedTupleType::Names;
  using Values = typename NamedTupleType::Values;

  ReadonlyNamedTuple()
    requires std::is_default_constructible_v<NamedTupleType>
  = default;

  template <class NT>
    requires(std::same_as<std::remove_cvref_t<NT>, NamedTupleType> &&
             !std::is_volatile_v<std::remove_reference_t<NT>> &&
             ((readonly_detail::is_mutable_rvalue_v<NT> && kAllValuesMovable) ||
              kAllValuesCopyable))
  ReadonlyNamedTuple(NT&& _nt) noexcept(
      (readonly_detail::is_mutable_rvalue_v<NT> && kAllValuesMovable)
          ? std::is_nothrow_move_constructible_v<NamedTupleType>
          : std::is_nothrow_copy_constructible_v<NamedTupleType>)
      : values_(forward_or_copy_storage<NT>(std::forward<NT>(_nt))) {}

  template <class... OtherFieldTypes>
    requires(can_construct_from_other_nt<NamedTuple<OtherFieldTypes...>,
                                         false>())
  ReadonlyNamedTuple(const NamedTuple<OtherFieldTypes...>& _other)
      : values_(_other) {}

  template <class... OtherFieldTypes>
    requires(can_construct_from_other_nt<NamedTuple<OtherFieldTypes...>,
                                         true>())
  ReadonlyNamedTuple(NamedTuple<OtherFieldTypes...>&& _other)
      : values_(std::move(_other)) {}

  template <class... Args>
    requires(ctor_args_traits<is_ctor_arg_candidate<Args...>(),
                              Args&&...>::has_forbidden_bool)
  ReadonlyNamedTuple(Args&&...) = delete;

  template <class... Args>
    requires((kAllValuesMovable || kAllValuesCopyable) &&
             !ctor_args_traits<is_ctor_arg_candidate<Args...>(),
                               Args&&...>::has_forbidden_bool &&
             ctor_args_traits<is_ctor_arg_candidate<Args...>(),
                              Args&&...>::all_valid)
  ReadonlyNamedTuple(Args&&... _vals)
      : values_(make_values_from_args(std::forward<Args>(_vals)...)) {}

  ReadonlyNamedTuple(multi_braced_param_t<FieldTypes>... _vals)
    requires(sizeof...(FieldTypes) >= 2 &&
             (kAllValuesMovable || kAllValuesCopyable))
      : values_(extract_braced_val<FieldTypes>(
            std::forward<multi_braced_param_t<FieldTypes>>(_vals))...) {}

  template <int = 0>
  ReadonlyNamedTuple(mixed_braced_param_t<FieldTypes>... _vals)
    requires(sizeof...(FieldTypes) >= 2 && kHasNonBoolClassField &&
             (kAllValuesMovable || kAllValuesCopyable))
      : values_(extract_param_val<FieldTypes>(
            std::forward<mixed_braced_param_t<FieldTypes>>(_vals))...) {}

  ReadonlyNamedTuple(std::initializer_list<SingleIlElem> _il)
    requires(sizeof...(FieldTypes) == 1 &&
             (kAllValuesMovable || kAllValuesCopyable) &&
             !std::same_as<SingleIlElem,
                           readonly_detail::no_braced_elem_tag>)
      : values_(make_values_from_il(_il)) {}

  ReadonlyNamedTuple(
      readonly_detail::ReadonlySingleBracedParam<safe_field_t<0>,
                                                 kAllValuesMovable>&& _val)
    requires(sizeof...(FieldTypes) == 1 &&
             (kAllValuesMovable || kAllValuesCopyable) &&
             !has_bool_leaf_v<field_val_t<safe_field_t<0>>> &&
             std::is_class_v<
                 std::remove_cv_t<field_val_t<safe_field_t<0>>>> &&
             std::same_as<SingleIlElem, readonly_detail::no_braced_elem_tag>)
      : values_(extract_param_val<safe_field_t<0>>(std::move(_val))) {}

  template <class Tup>
    requires(sizeof...(FieldTypes) > 0 &&
             std::same_as<std::remove_cvref_t<Tup>, rfl::Tuple<FieldTypes...>> &&
             !std::is_volatile_v<std::remove_reference_t<Tup>> &&
             ((readonly_detail::is_mutable_rvalue_v<Tup> &&
               kAllValuesMovable) ||
              kAllValuesCopyable))
  ReadonlyNamedTuple(Tup&& _tup)
      : values_(make_values_from_tuple(std::forward<Tup>(_tup))) {}

  /// Constructs from a reflected aggregate struct whose normalized named tuple
  /// matches `NamedTupleType`.
  template <class S>
    requires(can_construct_from_aggregate<S&&>())
  explicit ReadonlyNamedTuple(S&& _s)
      : values_(construct_from_aggregate(std::forward<S>(_s))) {}

  ReadonlyNamedTuple(const ReadonlyNamedTuple&)
    requires kAllValuesCopyable
  = default;

  ReadonlyNamedTuple(ReadonlyNamedTuple&&) noexcept(
      std::is_nothrow_move_constructible_v<NamedTupleType>)
    requires kAllValuesMovable
  = default;

  ~ReadonlyNamedTuple() = default;

  ReadonlyNamedTuple& operator=(const ReadonlyNamedTuple&) = default;
  ReadonlyNamedTuple& operator=(ReadonlyNamedTuple&&) noexcept(
      std::is_nothrow_move_assignable_v<NamedTupleType>) = default;

  template <int _index>
  const auto& get() const {
    return values_.template get<_index>();
  }

  template <StringLiteral _field_name>
  const auto& get() const {
    return values_.template get<_field_name>();
  }

  template <class Field>
  const auto& get() const {
    return values_.template get<Field>();
  }

  template <StringLiteral _field_name>
  auto get_field() const {
    return values_.template get_field<_field_name>();
  }

  const Values& values() const noexcept { return values_.values(); }

  Fields fields() const { return values_.fields(); }

  const NamedTupleType& named_tuple() const noexcept { return values_; }

  template <typename F>
  void apply(F&& _f) const {
    values_.apply(std::forward<F>(_f));
  }

  /// Returns a zero-copy view of `const` pointers to every field.
  auto to_view() const& { return rfl::to_view(values_); }
  void to_view() const&& = delete;

  /// Functional non-mutating replacement returning a new `ReadonlyNamedTuple`.
  template <class... Args>
    requires(sizeof...(FieldTypes) > 0 && sizeof...(Args) > 0 &&
             !(is_forbidden_replace_arg<Args&&>() || ...))
  auto replace(Args&&... _args) const {
    return ReadonlyNamedTuple<FieldTypes...>(
        values_.replace(std::forward<Args>(_args)...));
  }

  /// Functional non-mutating extension returning a new `ReadonlyNamedTuple`.
  template <class... Args>
  auto add(Args&&... _args) const {
    auto next = values_.add(std::forward<Args>(_args)...);
    return wrap_readonly_nt(std::move(next));
  }

  static constexpr std::size_t size() noexcept {
    return NamedTupleType::size();
  }

  std::size_t num_fields() const noexcept { return values_.num_fields(); }

  static constexpr int pos_extra_fields() noexcept {
    return NamedTupleType::pos_extra_fields();
  }

  bool operator==(const ReadonlyNamedTuple& _other) const {
    if constexpr (sizeof...(FieldTypes) == 0) {
      return true;
    } else {
      return values_ == _other.values_;
    }
  }

  auto operator<=>(const ReadonlyNamedTuple& _other) const {
    if constexpr (sizeof...(FieldTypes) == 0) {
      return std::strong_ordering::equal;
    } else {
      return values_ <=> _other.values_;
    }
  }

 private:
  template <class... NewFields>
  static ReadonlyNamedTuple<NewFields...> wrap_readonly_nt(
      NamedTuple<NewFields...>&& _nt) {
    return ReadonlyNamedTuple<NewFields...>(std::move(_nt));
  }

  NamedTupleType values_;
};

template <class... FieldTypes>
struct Getter<ReadonlyNamedTuple<FieldTypes...>> {
  using RoType = ReadonlyNamedTuple<FieldTypes...>;

  template <int _index>
  static inline const auto& get(const RoType& _tup) {
    return _tup.template get<_index>();
  }

  template <StringLiteral _field_name>
  static inline const auto& get(const RoType& _tup) {
    return _tup.template get<_field_name>();
  }

  template <class Field>
  static inline const auto& get(const RoType& _tup) {
    return _tup.template get<Field>();
  }

  template <int _index>
  static inline const auto& get_const(const RoType& _tup) {
    return _tup.template get<_index>();
  }

  template <StringLiteral _field_name>
  static inline const auto& get_const(const RoType& _tup) {
    return _tup.template get<_field_name>();
  }

  template <class Field>
  static inline const auto& get_const(const RoType& _tup) {
    return _tup.template get<Field>();
  }
};

template <class NT>
struct readonly_from_nt;

template <class... FieldTypes>
struct readonly_from_nt<NamedTuple<FieldTypes...>> {
  using type = ReadonlyNamedTuple<FieldTypes...>;
};

template <class... FieldTypes>
auto constify_view_ptrs(const NamedTuple<FieldTypes...>& _view) {
  if constexpr (sizeof...(FieldTypes) == 0) {
    return NamedTuple<>{};
  } else {
    return [&]<int... _is>(std::integer_sequence<int, _is...>) {
      return NamedTuple<Field<
          FieldTypes::name_,
          const std::remove_pointer_t<typename FieldTypes::Type>*>...>(
          static_cast<
              const std::remove_pointer_t<typename FieldTypes::Type>*>(
              rfl::get<_is>(_view))...);
    }(std::make_integer_sequence<int, sizeof...(FieldTypes)>());
  }
}

}  // namespace internal

/// Produces an immutable DTO wrapper around a reflected struct,
/// `rfl::NamedTuple`, or existing `rfl::Readonly<T>`.
///
/// - Idempotent: `rfl::Readonly<rfl::Readonly<T>>` is identical to
///   `rfl::Readonly<T>`.
/// - Composes seamlessly with `rfl::Pick`, `rfl::Omit`, `rfl::Extend`,
///   `rfl::Partial`, `rfl::Required`, serialization, validation, and schema
///   generation.
template <class T>
using Readonly =
    typename internal::readonly_from_nt<internal::dto_named_tuple_t<T>>::type;

/// Constructs an owned `rfl::Readonly<T>` from `_t` (copying from lvalues and
/// raw pointers, and moving from non-pointer rvalues).
template <class T>
auto readonly(T&& _t) -> Readonly<std::remove_cvref_t<T>> {
  if constexpr (std::is_pointer_v<std::remove_cvref_t<T>>) {
    return readonly(std::as_const(*_t));
  } else if constexpr (internal::is_readonly_named_tuple_v<T>) {
    return std::forward<T>(_t);
  } else if constexpr (internal::HasReadonlyNamedTuple<T>) {
    using Result = Readonly<std::remove_cvref_t<T>>;
    return Result(std::as_const(_t).named_tuple());
  } else {
    using Result = Readonly<std::remove_cvref_t<T>>;
    return Result(std::forward<T>(_t));
  }
}

/// Returns a zero-copy view of `const` pointers to every field of `_t`.
/// Peels raw pointers before binding `const&` and const-qualifies every
/// resulting field pointer (including members reached via `rfl::Flatten<T*>`).
template <class T>
auto to_readonly_view(const T& _t) {
  if constexpr (std::is_pointer_v<std::remove_cvref_t<T>>) {
    return to_readonly_view(*_t);
  } else {
    return internal::constify_view_ptrs(internal::dto_to_view(_t));
  }
}

template <class T>
  requires(!std::is_pointer_v<std::remove_cvref_t<T>>)
void to_readonly_view(const T&&) = delete;

}  // namespace rfl

#endif  // RFL_READONLY_HPP_
