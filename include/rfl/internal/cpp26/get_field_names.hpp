#ifndef RFL_INTERNAL_CPP26_GETFIELDNAMES_HPP_
#define RFL_INTERNAL_CPP26_GETFIELDNAMES_HPP_

#ifdef REFLECTCPP_USE_CPP26_REFLECTION

#include <array>
#include <cstddef>
#include <format>
#include <functional>
#include <meta>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../../Literal.hpp"
#include "../../Tuple.hpp"
#include "../StringLiteral.hpp"
#include "../concat_literals.hpp"
#include "../is_flatten_field.hpp"
#include "../is_rename.hpp"
#include "bind_to_tuple.hpp"
#include "get_members.hpp"

namespace rfl::internal::cpp26 {

template <class T>
consteval auto get_field_names();

template <class T, class FieldName>
consteval auto get_field_names_impl() {
  using Type = std::remove_cvref_t<std::remove_pointer_t<T>>;
  if constexpr (is_rename_v<Type>) {
    using Name = typename Type::Name;
    return Name();
  } else if constexpr (is_flatten_field_v<Type>) {
    return get_field_names<std::remove_cvref_t<typename Type::Type>>();
  } else {
    return FieldName();
  }
}

template <auto _i, auto _j>
consteval bool is_same() {
  static_assert(_i == _j, "Mismatched lengths");
  return _i == _j;
}

template <class T>
consteval auto get_field_names() {
  using Type = std::remove_cvref_t<T>;
  if constexpr (std::is_pointer_v<Type>) {
    return get_field_names<std::remove_pointer_t<Type>>();
  } else {
    constexpr auto members = std::define_static_array(get_members<Type>());

    using TupleT = decltype(bind_to_tuple(std::declval<Type&>()));

    static_assert(is_same<members.size(), tuple_size_v<TupleT>>(),
                  "Number of members and tuple size mismatch");

    constexpr auto [... is] = std::make_index_sequence<members.size()>();

    return concat_literals(
        get_field_names_impl<
            tuple_element_t<is, TupleT>,
            Literal<
                StringLiteral<std::meta::identifier_of(members[is]).size() + 1>(
                    std::meta::identifier_of(members[is]))>>()...);
  }
}

template <class T>
struct strip_all_ptrs_cpp26 {
  using type = std::remove_cvref_t<T>;
};

template <class T>
struct strip_all_ptrs_cpp26<T*> {
  using type = typename strip_all_ptrs_cpp26<std::remove_cvref_t<T>>::type;
};

template <class T>
using strip_all_ptrs_cpp26_t =
    typename strip_all_ptrs_cpp26<std::remove_cvref_t<T>>::type;

template <class T>
struct FieldNameViewsCacheCpp26;

template <class T>
consteval std::size_t flattened_field_count_cpp26() {
  return FieldNameViewsCacheCpp26<strip_all_ptrs_cpp26_t<T>>::kCount;
}

template <class T>
struct FieldNameViewsCacheCpp26 {
  static consteval std::size_t compute_count() {
    constexpr auto members = std::define_static_array(get_members<T>());
    std::size_t count = 0;
    template for (constexpr auto m : members) {
      using FieldType = std::remove_cvref_t<decltype(std::declval<T&>().[:m:])>;
      if constexpr (is_flatten_field<FieldType>::value) {
        count += flattened_field_count_cpp26<typename FieldType::Type>();
      } else {
        ++count;
      }
    }
    return count;
  }

  static constexpr std::size_t kCount = compute_count();

  static consteval std::array<std::string_view, kCount> compute_views() {
    std::array<std::string_view, kCount> out{};
    [[maybe_unused]] std::size_t pos = 0;
    constexpr auto members = std::define_static_array(get_members<T>());
    template for (constexpr auto m : members) {
      using FieldType = std::remove_cvref_t<decltype(std::declval<T&>().[:m:])>;
      if constexpr (is_flatten_field<FieldType>::value) {
        constexpr auto& sub = FieldNameViewsCacheCpp26<
            strip_all_ptrs_cpp26_t<typename FieldType::Type>>::kViews;
        for (const auto sv : sub) {
          out[pos++] = sv;
        }
      } else if constexpr (is_rename<FieldType>::value) {
        out[pos++] = FieldType::name_.string_view();
      } else {
        out[pos++] = std::meta::identifier_of(m);
      }
    }
    return out;
  }

  static constexpr std::array<std::string_view, kCount> kViews =
      compute_views();
};

template <class T>
consteval auto get_field_name_views() {
  return FieldNameViewsCacheCpp26<strip_all_ptrs_cpp26_t<T>>::kViews;
}

}  // namespace rfl::internal::cpp26

#endif
#endif
