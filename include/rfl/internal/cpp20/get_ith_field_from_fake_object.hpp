#ifndef RFL_INTERNAL_CPP20_GET_ITH_FIELD_FROM_FAKE_OBJECT_HPP_
#define RFL_INTERNAL_CPP20_GET_ITH_FIELD_FROM_FAKE_OBJECT_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

#include <cstddef>
#include <type_traits>
#include <utility>

#include "../../always_false.hpp"
#include "bind_to_tuple.hpp"
#include "get_fake_object.hpp"
#include "num_fields.hpp"

namespace rfl::internal::cpp20 {

template <std::size_t _i, class Ptr>
struct IndexedFieldPtr {
  Ptr ptr_;
};

template <class Seq, class... Ptrs>
struct FieldPtrPack;

template <std::size_t... _is, class... Ptrs>
struct FieldPtrPack<std::index_sequence<_is...>, Ptrs...>
    : IndexedFieldPtr<_is, Ptrs>... {};

template <class... Refs>
constexpr auto make_field_ptr_pack_from_refs(Refs&... _refs) noexcept {
  return FieldPtrPack<std::index_sequence_for<Refs...>, Refs*...>{{&_refs}...};
}

template <std::size_t _i, class Ptr>
constexpr Ptr select_field_ptr(const IndexedFieldPtr<_i, Ptr>& _p) noexcept {
  return _p.ptr_;
}

template <class T, std::size_t n>
struct field_extractor {
  template <class U>
  static consteval auto get_ptrs(U& _obj) {
    if constexpr (n == 0 || n > 256) {
      static_assert(
          rfl::always_false_v<T>,
          "\n\nThis error occurs for one of two reasons:\n\n"
          "1) You have created a struct with more than 256 fields, which is "
          "unsupported. Please split up your struct into several "
          "smaller structs and then use rfl::Flatten<...> to combine them. "
          "Refer "
          "to the documentation on rfl::Flatten<...> for details.\n\n"
          "2) You have added a custom constructor to your struct, which you "
          "shouldn't do either. Please refer to the sections on custom "
          "classes or custom parsers in the documentation "
          "for solutions to this problem.\n\n");
    } else {
      return apply_to_fields_impl<U, n>(
          _obj, [](auto&... _refs) constexpr noexcept {
            return rfl::internal::cpp20::make_field_ptr_pack_from_refs(
                _refs...);
          });
    }
  }

  template <int _i, class U>
  static consteval auto get_ptr(U& _obj) {
    if constexpr (n == 0 || n > 256) {
      return get_ptrs(_obj);
    } else {
      static_assert(_i >= 0, "N out of bounds.");
      static_assert(static_cast<std::size_t>(_i) < n, "N out of bounds.");
      if constexpr (_i >= 0 && static_cast<std::size_t>(_i) < n) {
        return rfl::internal::cpp20::select_field_ptr<
            static_cast<std::size_t>(_i)>(get_ptrs(_obj));
      }
    }
  }
};

template <class T, class U>
consteval auto get_field_ptrs(U& _obj) {
  return field_extractor<T, num_fields<T>>::get_ptrs(_obj);
}

template <class T>
consteval auto get_field_ptrs_from_fake_object() {
  using Type = std::remove_cvref_t<T>;
  return get_field_ptrs<Type>(get_fake_object<Type>());
}

template <class T, int _i, class U>
consteval auto get_ith_field_ptr(U& _obj) {
  return field_extractor<T, num_fields<T>>::template get_ptr<_i>(_obj);
}

template <class T, int _i>
consteval auto get_ith_field_from_fake_object() {
  return get_ith_field_ptr<T, _i>(get_fake_object<std::remove_cvref_t<T>>());
}

/// Returns whether the i-th field of T is declared const. Implemented by
/// inspecting the type that get_ith_field_ptr deduces from a non-const T,
/// where structured-binding references inherit the field's cv-qualification.
///
/// Only available on MSVC: the implementation requires constructing a local
/// T{} inside `consteval`, which forces T (and every field) to be a
/// constexpr literal type. Settings structs in reflect-cpp routinely contain
/// `std::string`, which is not a literal type on older standard libraries
/// (e.g. libstdc++ shipped with GCC 11), so on GCC/Clang this check is
/// skipped — the name-based with<"name">() path then falls through to
/// `rfl::replace`, which will fail to assign into a const member.
#ifdef _MSC_VER
template <class T, int _i>
consteval bool ith_field_is_const() {
  std::remove_cvref_t<T> _obj{};
  using FieldRef = decltype(*get_ith_field_ptr<T, _i>(_obj));
  return std::is_const_v<std::remove_reference_t<FieldRef>>;
}
#endif

}  // namespace rfl::internal::cpp20

#endif
#endif
