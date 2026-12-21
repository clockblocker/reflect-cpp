#ifndef RFL_MEMBERS_HPP_
#define RFL_MEMBERS_HPP_

/// Lightweight public raw-aggregate member count, direct C++ member identifier
/// names, and direct member-reference traversal (`rfl::member_count_v<T>`,
/// `rfl::member_names<T>()`, `rfl::apply_to_members(obj, fn)`).
///
/// Key properties:
/// - Opt-in, standalone header: pulls neither `rfl::NamedTuple`, nor JSON DOM,
///   nor schema generation, nor internal serializer buffers.
/// - Direct C++ aggregate members vs. wire-processed fields:
///   `rfl::member_names<T>()` returns the **direct C++ aggregate member
///   identifiers** as declared on `T`, intentionally distinct from
///   wire-processed field names (`rfl::field_names_t<T>`, `rfl::fields<T>()`).
///   - `rfl::Rename<...>` members keep their declared C++ member identifier
///     (preserving 1:1 arity with `rfl::member_count_v<T>` and
///     `rfl::apply_to_members`), ignoring `rfl::Rename`, wire metadata, and
///     naming processors.
///   - Structs with direct `rfl::Flatten<...>` members are rejected by
///     constraint in `rfl::member_names<T>()` so `rfl::member_names<T>().size()
///     == rfl::member_count_v<T>` always matches `rfl::apply_to_members` arity
///     without ambiguity between unflattened C++ members and flattened wire
///     fields. Use `rfl::field_names_t<T>` or `rfl::fields<T>()` when flattened
///     or wire-processed names are needed.
/// - Qt macro safety: avoids bare `slots`/`signals`/`emit` identifiers.

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "internal/bind_to_tuple.hpp"
#include "internal/is_flatten_field.hpp"
#include "num_fields.hpp"
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
#if __has_include("internal/cpp20/FieldNameCache.hpp")
#define RFL_INTERNAL_MEMBERS_HAS_FIELD_NAME_CACHE 1
#include "internal/cpp20/FieldNameCache.hpp"
#else
#define RFL_INTERNAL_MEMBERS_HAS_FIELD_NAME_CACHE 0
#include "internal/cpp20/get_field_names.hpp"
#include "internal/cpp20/get_ith_field_from_fake_object.hpp"
#endif
#else
#include <meta>
#include "internal/cpp26/get_members.hpp"
#endif

namespace rfl {

namespace internal {

template <class T>
inline constexpr bool is_direct_aggregate_v =
    std::is_class_v<std::remove_cvref_t<T>> &&
    std::is_aggregate_v<std::remove_cvref_t<T>> &&
    !std::is_union_v<std::remove_cvref_t<T>>;

template <class T>
inline constexpr bool direct_aggregate_arity_supported_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (!is_direct_aggregate_v<U>) {
    return false;
  } else {
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
    return rfl::num_fields<U> <= 256U;
#else
    return true;
#endif
  }
}();

struct DirectMemberFlattenDetector {
  template <class... Fs>
  constexpr auto operator()(const Fs&...) const noexcept
      -> std::bool_constant<
          (false || ... ||
           is_flatten_field<std::remove_cvref_t<Fs>>::value)> {
    return {};
  }
};

template <class T>
inline constexpr bool has_direct_flatten_member_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (!direct_aggregate_arity_supported_v<U>) {
    return false;
  } else {
    constexpr std::size_t kN = rfl::num_fields<U>;
    if constexpr (kN == 0U) {
      return false;
    } else {
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
      return decltype(cpp20::apply_to_fields_impl<const U, kN>(
          std::declval<const U&>(), DirectMemberFlattenDetector{}))::value;
#else
      return decltype(cpp26::apply_to_fields(
          std::declval<const U&>(), DirectMemberFlattenDetector{}))::value;
#endif
    }
  }
}();

#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wundefined-var-template"
#pragma clang diagnostic ignored "-Wundefined-inline"
#pragma clang diagnostic ignored "-Wundefined-internal"
#endif

#if !defined(REFLECTCPP_USE_CPP26_REFLECTION) && \
    (!RFL_INTERNAL_MEMBERS_HAS_FIELD_NAME_CACHE || \
     (!defined(__clang__) && !defined(__GNUC__)))
template <class Type, std::size_t... _is>
#if defined(__GNUC__) && !defined(__clang__)
[[gnu::no_sanitize_undefined]]
#endif
consteval std::array<std::string_view, sizeof...(_is)>
extract_raw_member_names_per_field(std::index_sequence<_is...>) {
  constexpr auto ptrs = cpp20::get_field_ptrs_from_fake_object<Type>();
#if defined(__clang__)
  return {cpp20::get_field_name_str_view<
      Type, cpp20::wrap(cpp20::select_field_ptr<_is>(ptrs))>()...};
#else
  return {cpp20::get_field_name_str_view<
      Type, cpp20::select_field_ptr<_is>(ptrs)>()...};
#endif
}
#endif

template <class Type>
#if defined(__GNUC__) && !defined(__clang__)
[[gnu::no_sanitize_undefined]]
#endif
consteval std::array<std::string_view, rfl::num_fields<Type>>
compute_raw_member_names() {
  constexpr std::size_t kN = rfl::num_fields<Type>;
  if constexpr (kN == 0U) {
    return std::array<std::string_view, 0>{};
  } else {
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
#if RFL_INTERNAL_MEMBERS_HAS_FIELD_NAME_CACHE && \
    (defined(__clang__) || defined(__GNUC__))
    constexpr auto kMeta = cpp20::apply_to_fields_impl<const Type, kN>(
        cpp20::get_fake_object<Type>(), cpp20::MakeFieldMetaPack{});
    return cpp20::extract_and_validate_field_names<kMeta.ptrs, kN>();
#else
    return extract_raw_member_names_per_field<Type>(
        std::make_index_sequence<kN>{});
#endif
#else
    constexpr auto members = std::define_static_array(cpp26::get_members<Type>());
    std::array<std::string_view, kN> out{};
    std::size_t pos = 0U;
    template for (constexpr auto m : members) {
      out[pos++] = std::meta::identifier_of(m);
    }
    return out;
#endif
  }
}

template <class T>
struct RawMemberNameCache {
  using Type = std::remove_cvref_t<T>;
  static constexpr std::array<std::string_view, rfl::num_fields<Type>> kViews =
      compute_raw_member_names<Type>();
};

#ifdef __clang__
#pragma clang diagnostic pop
#endif

}  // namespace internal

/// Number of direct C++ data members of aggregate type `T` (ignoring cv-ref
/// qualifiers and without flattening `rfl::Flatten<...>` members).
template <class T>
  requires(internal::is_direct_aggregate_v<T>)
inline constexpr std::size_t member_count_v =
    rfl::num_fields<std::remove_cvref_t<T>>;

/// Returns a `constexpr std::array<std::string_view, member_count_v<T>>` of the
/// **direct C++ aggregate member identifiers** of `T` in declaration order.
///
/// Distinct from wire-processed field names (`rfl::field_names_t<T>`,
/// `rfl::fields<T>()`):
/// - `rfl::Rename<...>` members yield their C++ member identifier, not the
///   renamed wire key; wire metadata and naming processors are ignored.
/// - Direct `rfl::Flatten<...>` members are rejected by constraint so
///   `member_names<T>().size() == member_count_v<T>` always matches
///   `rfl::apply_to_members` arity.
template <class T>
  requires(internal::direct_aggregate_arity_supported_v<T> &&
           !internal::has_direct_flatten_member_v<T>)
[[nodiscard]] constexpr std::array<std::string_view, member_count_v<T>>
member_names() noexcept {
  return internal::RawMemberNameCache<std::remove_cvref_t<T>>::kViews;
}

/// Invokes `_fn(member_ref...)` with references to all direct C++ data members
/// of aggregate `_obj` in declaration order without materializing
/// `rfl::NamedTuple` or `std::tuple`.
///
/// Preserves constness (`const T&` forwards `const Member&...`; mutable `T&`
/// forwards `Member&...`) and composes cleanly for nested 2..4-struct zips.
template <class T, class Fn>
  requires(internal::direct_aggregate_arity_supported_v<T>)
constexpr decltype(auto) apply_to_members(T&& _obj, Fn&& _fn) {
  return internal::apply_to_fields(_obj, std::forward<Fn>(_fn));
}

}  // namespace rfl

#ifdef RFL_INTERNAL_MEMBERS_HAS_FIELD_NAME_CACHE
#undef RFL_INTERNAL_MEMBERS_HAS_FIELD_NAME_CACHE
#endif

#endif
