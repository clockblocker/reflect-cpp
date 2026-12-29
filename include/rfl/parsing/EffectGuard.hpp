#ifndef RFL_PARSING_EFFECTGUARD_HPP_
#define RFL_PARSING_EFFECTGUARD_HPP_

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../internal/bind_to_tuple.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/is_flatten_field.hpp"
#include "../internal/unwrap_field.hpp"
#ifdef REFLECTCPP_USE_CPP26_REFLECTION
#include <meta>
#else
#include "../internal/cpp20/num_fields.hpp"
#endif

namespace rfl {
template <auto> struct EqualTo;
template <auto> struct NotEqualTo;
template <auto> struct Minimum;
template <auto> struct ExclusiveMinimum;
template <auto> struct Maximum;
template <auto> struct ExclusiveMaximum;
template <class> struct Size;
template <class, class...> struct AllOf;
template <class, class...> struct AnyOf;
template <class, class...> struct OneOf;
template <class> class Object;
template <class> class ExtraFields;
}  // namespace rfl

namespace rfl::parsing {

namespace effect_guard_detail {

template <class T> inline constexpr bool is_std_vector_default_v = false;
template <class E>
inline constexpr bool
    is_std_vector_default_v<std::vector<E, std::allocator<E>>> = true;

template <class T> inline constexpr bool is_std_optional_v = false;
template <class E> inline constexpr bool is_std_optional_v<std::optional<E>> = true;

template <class T> inline constexpr bool is_std_unique_ptr_default_v = false;
template <class E>
inline constexpr bool
    is_std_unique_ptr_default_v<std::unique_ptr<E, std::default_delete<E>>> = true;

template <class T> inline constexpr bool is_std_shared_ptr_v = false;
template <class E> inline constexpr bool is_std_shared_ptr_v<std::shared_ptr<E>> = true;

template <class T> inline constexpr bool is_std_map_default_v = false;
template <class K, class V>
inline constexpr bool is_std_map_default_v<
    std::map<K, V, std::less<K>, std::allocator<std::pair<const K, V>>>> =
    std::is_arithmetic_v<K> || std::is_same_v<K, std::string>;
template <class K, class V>
inline constexpr bool is_std_map_default_v<
    std::map<K, V, std::less<void>, std::allocator<std::pair<const K, V>>>> =
    std::is_arithmetic_v<K> || std::is_same_v<K, std::string>;

template <class T> inline constexpr bool is_std_umap_default_v = false;
template <class K, class V>
inline constexpr bool is_std_umap_default_v<
    std::unordered_map<K, V, std::hash<K>, std::equal_to<K>,
                       std::allocator<std::pair<const K, V>>>> =
    std::is_arithmetic_v<K> || std::is_same_v<K, std::string>;

template <class T> inline constexpr bool is_rfl_object_or_extra_v = false;
template <class V> inline constexpr bool is_rfl_object_or_extra_v<Object<V>> = true;
template <class V>
inline constexpr bool is_rfl_object_or_extra_v<ExtraFields<V>> = true;

template <class C, class ValT>
struct is_pure_constraint : std::false_type {};

template <auto Threshold, class ValT>
inline constexpr bool is_pure_arith_cmp_v =
    std::is_arithmetic_v<ValT> &&
    std::is_arithmetic_v<std::remove_cvref_t<decltype(Threshold)>>;

#define RFL_EG_PURE_CMP(Name)                                           \
  template <auto T_, class V_>                                          \
  struct is_pure_constraint<Name<T_>, V_>                               \
      : std::bool_constant<is_pure_arith_cmp_v<T_, V_>> {};
RFL_EG_PURE_CMP(EqualTo)
RFL_EG_PURE_CMP(NotEqualTo)
RFL_EG_PURE_CMP(Minimum)
RFL_EG_PURE_CMP(ExclusiveMinimum)
RFL_EG_PURE_CMP(Maximum)
RFL_EG_PURE_CMP(ExclusiveMaximum)
#undef RFL_EG_PURE_CMP

template <class InnerV, class ValT>
struct is_pure_constraint<Size<InnerV>, ValT>
    : std::bool_constant<
          (std::is_same_v<ValT, std::string> ||
           is_std_vector_default_v<ValT>) &&
          is_pure_constraint<InnerV, std::size_t>::value> {};

#define RFL_EG_PURE_COMB(Name)                                          \
  template <class C_, class... Cs_, class V_>                           \
  struct is_pure_constraint<Name<C_, Cs_...>, V_>                       \
      : std::bool_constant<is_pure_constraint<C_, V_>::value &&         \
                           (is_pure_constraint<Cs_, V_>::value && ...)> {};
RFL_EG_PURE_COMB(AllOf)
RFL_EG_PURE_COMB(AnyOf)
RFL_EG_PURE_COMB(OneOf)
#undef RFL_EG_PURE_COMB

template <class Derived>
struct any_base_val {
  template <class Base>
    requires(std::is_base_of_v<std::remove_cvref_t<Base>,
                               std::remove_cv_t<Derived>> &&
             !std::is_same_v<std::remove_cvref_t<Base>,
                             std::remove_cv_t<Derived>>)
  operator Base() const noexcept;
};

template <class...> struct first_of { using type = void; };
template <class F0, class... Rest> struct first_of<F0, Rest...> { using type = F0; };

#ifndef REFLECTCPP_USE_CPP26_REFLECTION
template <class U>
consteval bool within_agg_arg_bound() noexcept {
  if constexpr (sizeof(U) >= 256U) {
    return !internal::cpp20::CountFieldsHelper<U>::template constructible<
        257U>();
  } else {
    return !internal::cpp20::CountFieldsHelper<U>::template constructible<
        sizeof(U) + 1U>();
  }
}
#endif

template <class U, class... Fs>
consteval bool aggregate_no_base_no_user_dtor_impl(
    internal::MemberTypeList<Fs...>) noexcept {
  constexpr std::size_t N = sizeof...(Fs);
  if constexpr (!requires { U{std::declval<Fs&&>()...}; } ||
                requires { U{any_base_val<U>{}}; } ||
                requires { U{any_base_val<U>{}, std::declval<Fs&&>()...}; } ||
                requires { U{{}, std::declval<Fs&&>()...}; }) {
    return false;
  } else {
    if constexpr (N > 0U) {
      using F0 = typename first_of<Fs...>::type;
      if constexpr (requires {
                      U{std::declval<F0&&>(), std::declval<Fs&&>()...};
                    }) {
        return false;
      }
    }
#ifdef REFLECTCPP_USE_CPP26_REFLECTION
    if constexpr (!std::meta::bases_of(^^U, std::meta::access_context::unchecked())
                       .empty()) {
      return false;
    }
#else
    if constexpr (N <= sizeof(U) && within_agg_arg_bound<U>() &&
                  internal::cpp20::CountFieldsHelper<
                      U>::template constructible<N>()) {
      constexpr std::size_t kMaxAgg =
          internal::cpp20::CountFieldsHelper<U>::count_max_args_in_agg_init();
      if constexpr (internal::cpp20::CountFieldsHelper<
                        U>::template has_n_base_param<1U, kMaxAgg>()) {
        return false;
      }
    }
#endif
    if constexpr ((std::is_trivially_destructible_v<Fs> && ...)) {
      return std::is_trivially_destructible_v<U>;
    } else {
      return ((!std::is_nothrow_copy_constructible_v<Fs> &&
               !std::is_nothrow_constructible_v<Fs, std::remove_const_t<Fs>&>) ||
              ...) &&
             std::is_nothrow_move_constructible_v<U>;
    }
  }
}

template <class T>
struct is_std_array : std::false_type {};
template <class E, std::size_t N>
struct is_std_array<std::array<E, N>> : std::true_type {};

template <class T>
struct is_std_pair : std::false_type {};
template <class A, class B>
struct is_std_pair<std::pair<A, B>> : std::true_type {};

template <class T>
struct is_std_tuple : std::false_type {};
template <class... Ts>
struct is_std_tuple<std::tuple<Ts...>> : std::true_type {};

#ifndef REFLECTCPP_USE_CPP26_REFLECTION
template <class U>
struct AnyInitArg {
  constexpr AnyInitArg(std::size_t) noexcept {}
  template <class T>
    requires(!std::is_same_v<std::remove_cvref_t<T>, U> &&
             !std::is_base_of_v<std::remove_cvref_t<T>, U>)
  operator T() const noexcept;
};

/// Bounded-block empty-brace probe rejecting brace-elided C-arrays
/// (`NonReflectableBuf`, `BufNsdmi`, `Wide256WithBuf`, etc.) without invoking
/// `U{{any_type}}` (`vector(initializer_list)`): `N <= 16` executes in 1 probe
/// (`O(1)`), and `N <= 256` executes at most `ceil(N / 16) <= 16` probes at
/// recursion depth 1.
template <class U, std::size_t L, std::size_t K, std::size_t R>
consteval bool constructible_with_k_empty_braces_at() noexcept {
  return []<std::size_t... ls, std::size_t... rs>(std::index_sequence<ls...>,
                                                  std::index_sequence<rs...>) {
    if constexpr (K == 1U) { return requires { U{AnyInitArg<U>(ls)..., {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 2U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 3U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 4U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 5U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 6U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 7U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 8U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 9U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, {}, {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 10U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 11U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 12U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 13U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 14U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else if constexpr (K == 15U) { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
    else { return requires { U{AnyInitArg<U>(ls)..., {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, AnyInitArg<U>(rs)...}; }; }
  }(std::make_index_sequence<L>{}, std::make_index_sequence<R>{});
}

#if !defined(REFLECT_CPP_C_ARRAYS_OR_INHERITANCE) && \
    !defined(REFLECTCPP_C_ARRAYS_OR_INHERITANCE)
template <class U, std::size_t kMaxAgg, bool Def0>
consteval bool all_empty_brace_slots_valid() noexcept {
  constexpr std::size_t kStart = Def0 ? 0U : 1U;
  if constexpr (kMaxAgg <= kStart) {
    return true;
  } else {
    constexpr std::size_t kCount = kMaxAgg - kStart;
    constexpr std::size_t kBlocks = (kCount + 15U) / 16U;
    return []<std::size_t... Bs>(std::index_sequence<Bs...>) {
      return ([]<std::size_t B>() consteval {
        constexpr std::size_t kL = kStart + B * 16U;
        constexpr std::size_t kRem = kMaxAgg - kL;
        constexpr std::size_t kK = kRem < 16U ? kRem : 16U;
        return constructible_with_k_empty_braces_at<U, kL, kK, kMaxAgg - kL - kK>();
      }.template operator()<Bs>() && ...);
    }(std::make_index_sequence<kBlocks>{});
  }
}
#endif
#endif

// Conservative C++20/23 trade-offs: `!std::is_move_assignable_v<U>` rejects
// `int&`, `int&&`, and `const` bit-fields in O(1) before `num_fields` (at the
// cost of conservatively declining aggregates with `const` data members); the
// `kDef0 || kDef1` gate conservatively declines aggregates with >=2 leading
// non-default-constructible non-array members. Both only trigger safe fallback.
template <class U>
consteval bool is_decomposable_plain_aggregate_prefix() noexcept {
  if constexpr (!std::is_class_v<U> || !std::is_aggregate_v<U> ||
                !std::is_move_assignable_v<U> ||
                std::is_polymorphic_v<U> || std::is_union_v<U> ||
                internal::has_read_reflector<U> ||
                internal::has_reflection_type_v<U>) {
    return false;
  } else if constexpr (requires { U{any_base_val<U>{}}; }) {
    return false;
  } else {
#ifdef REFLECTCPP_USE_CPP26_REFLECTION
    if constexpr (!std::meta::bases_of(^^U, std::meta::access_context::unchecked())
                       .empty()) {
      return false;
    } else {
      for (const auto m : std::meta::nonstatic_data_members_of(
               ^^U, std::meta::access_context::unchecked())) {
        if (std::meta::is_bit_field(m) ||
            std::meta::is_volatile(std::meta::type_of(m))) {
          return false;
        }
      }
      return true;
    }
#else
    if constexpr (!within_agg_arg_bound<U>()) {
      return false;
    } else {
      constexpr bool kDef0 =
          internal::cpp20::CountFieldsHelper<U>::template constructible<0U>();
      constexpr bool kDef1 =
          !kDef0 &&
          internal::cpp20::CountFieldsHelper<U>::template constructible<1U>();
      if constexpr (!kDef0 && !kDef1) {
        return false;
      } else {
        constexpr std::size_t kMaxAgg =
            internal::cpp20::CountFieldsHelper<U>::count_max_args_in_agg_init();
        if constexpr ((kMaxAgg == 0U && !std::is_empty_v<U>) ||
                      kMaxAgg > 256U ||
                      internal::cpp20::CountFieldsHelper<
                          U>::template has_n_base_param<1U, kMaxAgg>() ||
                      constructible_with_k_empty_braces_at<U, kMaxAgg, 1U,
                                                           0U>()) {
          return false;
        }
#if !defined(REFLECT_CPP_C_ARRAYS_OR_INHERITANCE) && \
    !defined(REFLECTCPP_C_ARRAYS_OR_INHERITANCE)
        else if constexpr (!all_empty_brace_slots_valid<U, kMaxAgg, kDef0>()) {
          return false;
        }
#endif
        else {
          return decltype(internal::cpp20::apply_to_fields(
              std::declval<U&>(), internal::cpp20::BitfieldFreeTag{}))::value;
        }
      }
    }
#endif
  }
}

template <class T>
consteval bool compute_aggregate_tree_no_own_user_ctor_or_dtor() noexcept;

template <class F>
consteval bool flattened_member_no_own_user_ctor_or_dtor() noexcept {
  using U = std::remove_cvref_t<F>;
  if constexpr (internal::is_flatten_field<U>::value) {
    using Sub = internal::unwrap_flatten_t<U>;
    return compute_aggregate_tree_no_own_user_ctor_or_dtor<Sub>();
  } else if constexpr (internal::is_value_wrapper_v<U> ||
                       internal::is_commented_wrapper_v<U>) {
    return flattened_member_no_own_user_ctor_or_dtor<
        typename internal::UnwrapField<U>::Inner>();
  } else {
    return true;
  }
}

template <class... Fs>
consteval bool all_flattened_members_no_own_user_ctor_or_dtor(
    internal::MemberTypeList<Fs...>) noexcept {
  return (flattened_member_no_own_user_ctor_or_dtor<Fs>() && ...);
}

template <class T>
consteval bool compute_aggregate_tree_no_own_user_ctor_or_dtor() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (!is_decomposable_plain_aggregate_prefix<U>()) {
    return false;
  } else if constexpr (!aggregate_no_base_no_user_dtor_impl<U>(
                           internal::member_type_list_t<U>{})) {
    return false;
  } else {
    return all_flattened_members_no_own_user_ctor_or_dtor(
        internal::member_type_list_t<U>{});
  }
}

template <class R, class U>
consteval bool reader_has_custom_ctor() noexcept {
  if constexpr (requires { R::template has_custom_constructor<U>; }) {
    return R::template has_custom_constructor<U>;
  } else {
    return false;
  }
}

template <class T>
consteval bool is_known_pure_movable_non_aggregate() noexcept {
  using U = std::remove_cvref_t<T>;
  return (std::is_trivially_move_constructible_v<U> &&
          std::is_trivially_destructible_v<U>) ||
         std::is_same_v<U, std::string> ||
         is_std_vector_default_v<U> ||
         is_std_unique_ptr_default_v<U> ||
         is_std_shared_ptr_v<U> ||
         is_std_map_default_v<U> ||
         is_std_umap_default_v<U> ||
         is_rfl_object_or_extra_v<U>;
}

}  // namespace effect_guard_detail

template <class ValidatorT>
inline constexpr bool is_pure_validator_constraints_v = []() consteval {
  using U = std::remove_cvref_t<ValidatorT>;
  if constexpr (requires {
                  typename U::ValueType;
                  typename U::ValidationType;
                }) {
    return effect_guard_detail::is_pure_constraint<
        typename U::ValidationType,
        std::remove_cvref_t<typename U::ValueType>>::value;
  } else {
    return false;
  }
}();

template <class T>
consteval bool aggregate_has_no_own_user_ctor_or_dtor() noexcept {
  return effect_guard_detail::compute_aggregate_tree_no_own_user_ctor_or_dtor<
      T>();
}

template <class T>
inline constexpr bool is_provably_pure_default_init_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  return (std::is_trivially_default_constructible_v<U> &&
          std::is_trivially_destructible_v<U>) ||
         std::is_same_v<U, std::string> ||
         effect_guard_detail::is_std_optional_v<U> ||
         effect_guard_detail::is_std_vector_default_v<U> ||
         effect_guard_detail::is_std_unique_ptr_default_v<U> ||
         effect_guard_detail::is_std_shared_ptr_v<U> ||
         effect_guard_detail::is_std_map_default_v<U> ||
         effect_guard_detail::is_std_umap_default_v<U> ||
         effect_guard_detail::is_rfl_object_or_extra_v<U>;
}();

template <class VecType>
inline constexpr bool is_standard_vector_container_v =
    effect_guard_detail::is_std_vector_default_v<std::remove_cvref_t<VecType>>;

template <class MapType>
inline constexpr bool is_standard_map_container_v =
    effect_guard_detail::is_std_map_default_v<std::remove_cvref_t<MapType>> ||
    effect_guard_detail::is_std_umap_default_v<std::remove_cvref_t<MapType>> ||
    effect_guard_detail::is_rfl_object_or_extra_v<std::remove_cvref_t<MapType>>;

}  // namespace rfl::parsing

#endif
