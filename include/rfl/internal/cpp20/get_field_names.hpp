#ifndef RFL_INTERNAL_CPP20_GETFIELDNAMES_HPP_
#define RFL_INTERNAL_CPP20_GETFIELDNAMES_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../../Literal.hpp"
#include "../StringLiteral.hpp"
#include "../is_flatten_field.hpp"
#include "../is_rename.hpp"
#include "../lit_name.hpp"
#include "get_ith_field_from_fake_object.hpp"
#include "num_fields.hpp"

#if __GNUC__
#ifndef __clang__
#pragma GCC system_header
#endif
#endif

namespace rfl::internal::cpp20 {

template <class T>
struct Wrapper {
  using Type = T;
  T v;
};

template <class T>
Wrapper(T) -> Wrapper<T>;

template <class Ptr>
using field_type_from_ptr_t = std::remove_cvref_t<std::remove_pointer_t<Ptr>>;

template <StringLiteral... _names>
struct FieldNameList {
  using LiteralType = rfl::Literal<_names...>;
};

template <StringLiteral... _names1, StringLiteral... _names2>
consteval auto operator+(FieldNameList<_names1...>, FieldNameList<_names2...>) {
  return FieldNameList<_names1..., _names2...>{};
}

// Single owner for compiler `__PRETTY_FUNCTION__` / `__FUNCSIG__` member-name
// slicing (shared by `get_field_name_str_lit` and `get_raw_field_name_from_ptr`).
consteval std::string_view extract_field_name_from_sig(
    std::string_view func_name) noexcept {
#if defined(__clang__)
  const auto split = func_name.substr(0, func_name.size() - 2);
  return split.substr(split.find_last_of(":.") + 1);
#elif defined(__GNUC__)
  const auto split = func_name.substr(0, func_name.size() - 2);
  return split.substr(split.find_last_of(":") + 1);
#elif defined(_MSC_VER)
  const auto split = func_name.substr(0, func_name.size() - 7);
  return split.substr(split.rfind("->") + 2);
#else
  static_assert(false,
                "You are using an unsupported compiler. Please use GCC, Clang "
                "or MSVC or switch to the rfl::Field-syntax.");
  return {};
#endif
}

// Single per-field function template collapsing get_field_name ->
// get_field_name_str_lit -> get_field_name_str_view -> to_str_lit lambda and
// avoiding per-field rfl::Literal<SingleName> class instantiations.
// NOTE: Do NOT mark `noexcept`: MSVC __FUNCSIG__ suffix length (`>(void)`,
// 7 chars) depends on the exact signature without `noexcept`.
template <auto ptr>
consteval auto get_field_name_str_lit() {
#if defined(__clang__)
  using Type = field_type_from_ptr_t<
      typename std::remove_cvref_t<decltype(ptr)>::Type>;
#else
  using Type = field_type_from_ptr_t<decltype(ptr)>;
#endif
  if constexpr (is_rename_v<Type>) {
    return lit_name_v<rename_name_t<Type>>;
  } else {
#if defined(_MSC_VER) && !defined(__clang__)
    constexpr std::string_view func_name{__FUNCSIG__, sizeof(__FUNCSIG__) - 1};
#else
    constexpr std::string_view func_name{__PRETTY_FUNCTION__,
                                         sizeof(__PRETTY_FUNCTION__) - 1};
#endif
    constexpr auto name = extract_field_name_from_sig(func_name);
    return StringLiteral<name.size() + 1>(name);
  }
}

// Extracts the raw C++ member name (ignoring `rfl::Rename<...>`) for
// documentation alias resolution. Uses deduced `auto` return (not typedef
// `std::string_view`) and no `noexcept` to keep GCC/MSVC signatures canonical.
template <auto ptr>
consteval auto get_raw_field_name_from_ptr() {
#if defined(_MSC_VER) && !defined(__clang__)
  constexpr std::string_view func_name{__FUNCSIG__, sizeof(__FUNCSIG__) - 1};
#else
  constexpr std::string_view func_name{__PRETTY_FUNCTION__,
                                       sizeof(__PRETTY_FUNCTION__) - 1};
#endif
  return extract_field_name_from_sig(func_name);
}

#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wundefined-var-template"
#pragma clang diagnostic ignored "-Wundefined-inline"
#endif

template <class T, std::size_t _idx>
#if defined(__GNUC__) && !defined(__clang__)
[[gnu::no_sanitize_undefined]]
#endif
consteval std::string_view get_raw_field_name_view() noexcept {
#if defined(__clang__)
  return get_raw_field_name_from_ptr<
      Wrapper{get_ith_field_from_fake_object<T, _idx>()}>();
#else
  return get_raw_field_name_from_ptr<
      get_ith_field_from_fake_object<T, _idx>()>();
#endif
}

template <class T>
#if __GNUC__
#ifndef __clang__
[[gnu::no_sanitize_undefined]]
#endif
#endif
consteval auto get_field_name_list();

template <auto ptr>
consteval auto get_field_name_or_flatten() {
#if defined(__clang__)
  using Type = field_type_from_ptr_t<
      typename std::remove_cvref_t<decltype(ptr)>::Type>;
#else
  using Type = field_type_from_ptr_t<decltype(ptr)>;
#endif
  if constexpr (is_rename_v<Type>) {
    return FieldNameList<lit_name_v<rename_name_t<Type>>>{};
  } else if constexpr (is_flatten_field_v<Type>) {
    return get_field_name_list<unwrap_flatten_t<Type>>();
  } else {
    return FieldNameList<get_field_name_str_lit<ptr>()>{};
  }
}

template <class T, std::size_t... _is, class... Ptrs>
#if __GNUC__
#ifndef __clang__
[[gnu::no_sanitize_undefined]]
#endif
#endif
consteval auto get_field_name_list_from_pack(
    std::type_identity<FieldPtrPack<std::index_sequence<_is...>, Ptrs...>>) {
  constexpr auto ptrs = get_field_ptrs_from_fake_object<T>();
  constexpr bool has_flatten =
      (false || ... ||
       (!is_rename_v<field_type_from_ptr_t<Ptrs>> &&
        is_flatten_field_v<field_type_from_ptr_t<Ptrs>>));
#if defined(__clang__)
  if constexpr (!has_flatten) {
    return FieldNameList<get_field_name_str_lit<Wrapper<Ptrs>{
        static_cast<const IndexedFieldPtr<_is, Ptrs>&>(ptrs).ptr_}>()...>{};
  } else {
    return (... + get_field_name_or_flatten<Wrapper<Ptrs>{
                      static_cast<const IndexedFieldPtr<_is, Ptrs>&>(ptrs)
                          .ptr_}>());
  }
#else
  if constexpr (!has_flatten) {
    return FieldNameList<get_field_name_str_lit<
        static_cast<const IndexedFieldPtr<_is, Ptrs>&>(ptrs).ptr_>()...>{};
  } else {
    return (... + get_field_name_or_flatten<
                      static_cast<const IndexedFieldPtr<_is, Ptrs>&>(ptrs)
                          .ptr_>());
  }
#endif
}

template <class T>
#if __GNUC__
#ifndef __clang__
[[gnu::no_sanitize_undefined]]
#endif
#endif
consteval auto get_field_name_list() {
  using Type = std::remove_cvref_t<T>;
  if constexpr (std::is_pointer_v<Type>) {
    return get_field_name_list<std::remove_pointer_t<Type>>();
  } else if constexpr (num_fields<Type> == 0) {
    return FieldNameList<>{};
  } else {
    using PackType = decltype(get_field_ptrs_from_fake_object<Type>());
    return get_field_name_list_from_pack<Type>(std::type_identity<PackType>{});
  }
}

template <class T>
#if __GNUC__
#ifndef __clang__
[[gnu::no_sanitize_undefined]]
#endif
#endif
consteval auto get_field_names() {
  using List = decltype(get_field_name_list<T>());
  return typename List::LiteralType();
}

#ifdef __clang__
#pragma clang diagnostic pop
#endif

}  // namespace rfl::internal::cpp20

#endif
#endif
