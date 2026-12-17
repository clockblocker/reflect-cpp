#ifndef RFL_INTERNAL_DTO_UTILS_HPP_
#define RFL_INTERNAL_DTO_UTILS_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Field.hpp"
#include "../NamedTuple.hpp"
#include "../Processors.hpp"
#include "../Tuple.hpp"
#include "../named_tuple_t.hpp"
#include "../to_view.hpp"
#include "StringLiteral.hpp"
#include "find_index.hpp"
#include "is_field.hpp"
#include "is_named_tuple.hpp"
#include "no_duplicate_field_names.hpp"
#include "nth_element_t.hpp"

namespace rfl::internal {

/// Normalizes a reflected struct, `rfl::NamedTuple`, `rfl::Field`, or wrapper
/// DTO (such as `rfl::Readonly<T>`) to its underlying `rfl::NamedTuple<...>`.
template <class T>
struct dto_named_tuple {
  using type = rfl::named_tuple_t<T>;
};

template <class... FieldTypes>
struct dto_named_tuple<NamedTuple<FieldTypes...>> {
  using type = NamedTuple<FieldTypes...>;
};

template <StringLiteral _name, class V>
struct dto_named_tuple<Field<_name, V>> {
  using type = NamedTuple<Field<_name, V>>;
};

template <class T>
using dto_named_tuple_t = typename dto_named_tuple<std::remove_cvref_t<T>>::type;

/// Produces a pointer view aligned with `dto_named_tuple_t<T>` (including
/// `rfl::Metadata<T>` wire renames when `T` is a reflected struct).
template <class T>
auto dto_to_view(T& _t) {
  using CleanT = std::remove_cvref_t<T>;
  if constexpr (is_named_tuple_v<CleanT> ||
                requires { typename CleanT::RflReadonlyTag; }) {
    return rfl::to_view(_t);
  } else {
    return Processors<>::template process<CleanT>(rfl::to_view(_t));
  }
}

template <StringLiteral... _names>
constexpr bool dto_names_unique() noexcept {
  if constexpr (sizeof...(_names) <= 1) {
    return true;
  } else {
    return has_no_duplicate_names<sizeof...(_names)>(
        std::array<std::string_view, sizeof...(_names)>{
            {_names.string_view()...}});
  }
}

template <StringLiteral _target, StringLiteral... _names>
constexpr bool dto_name_in_pack() noexcept {
  return ((_target == _names) || ...);
}

template <StringLiteral _name, class Fields>
constexpr bool dto_field_exists() noexcept {
  return find_index_or_minus_one<_name, Fields>() != -1;
}

template <class Fields, int _idx>
struct dto_safe_tuple_element {
  using type = Field<"__rfl_invalid_dto_field__", int>;
};

template <class Fields, int _idx>
  requires(_idx >= 0)
struct dto_safe_tuple_element<Fields, _idx> {
  using type = tuple_element_t<_idx, Fields>;
};

template <class Fields, StringLiteral _name>
struct dto_pick_one_field {
  static constexpr int kIdx = find_index_or_minus_one<_name, Fields>();
  static_assert(kIdx != -1,
                "rfl::Pick: field name does not exist on the source type.");
  using type = typename dto_safe_tuple_element<Fields, kIdx>::type;
};

template <class... NTs>
struct dto_concat_named_tuples;

template <>
struct dto_concat_named_tuples<> {
  using type = NamedTuple<>;
};

template <class... Fs>
struct dto_concat_named_tuples<NamedTuple<Fs...>> {
  using type = NamedTuple<Fs...>;
};

template <class... Fs1, class... Fs2, class... Rest>
struct dto_concat_named_tuples<NamedTuple<Fs1...>, NamedTuple<Fs2...>, Rest...>
    : dto_concat_named_tuples<NamedTuple<Fs1..., Fs2...>, Rest...> {};

template <class... NTs>
using dto_concat_named_tuples_t = typename dto_concat_named_tuples<NTs...>::type;

template <class NT, StringLiteral... _names>
struct dto_pick_impl;

template <class... FieldTypes, StringLiteral... _names>
struct dto_pick_impl<NamedTuple<FieldTypes...>, _names...> {
  static_assert(dto_names_unique<_names...>(),
                "rfl::Pick: duplicate field name specified.");
  using Fields = Tuple<FieldTypes...>;
  using type =
      NamedTuple<typename dto_pick_one_field<Fields, _names>::type...>;
};

template <class NT, StringLiteral... _names>
struct dto_omit_impl;

template <class... FieldTypes, StringLiteral... _names>
struct dto_omit_impl<NamedTuple<FieldTypes...>, _names...> {
  static_assert(dto_names_unique<_names...>(),
                "rfl::Omit: duplicate field name specified.");
  using Fields = Tuple<FieldTypes...>;
  static_assert((dto_field_exists<_names, Fields>() && ...),
                "rfl::Omit: one or more field names do not exist on the source "
                "type.");
  using type = dto_concat_named_tuples_t<std::conditional_t<
      dto_name_in_pack<FieldTypes::name_, _names...>(), NamedTuple<>,
      NamedTuple<FieldTypes>>...>;
};

template <class BaseNT, class... Exts>
struct dto_extend_impl {
  using Combined =
      dto_concat_named_tuples_t<BaseNT, dto_named_tuple_t<Exts>...>;
  static_assert(
      no_duplicate_field_names<typename Combined::Fields>(),
      "rfl::Extend: duplicate field name collision; use rfl::Omit first to "
      "replace an existing field.");
  using type = Combined;
};

template <bool _move, class TargetField, class ViewT>
TargetField dto_extract_field_from_view(const ViewT& _view) {
  constexpr int kIdx =
      find_index<TargetField::name_, typename ViewT::Fields>();
  auto* ptr = rfl::get<kIdx>(_view);
  using Pointee = std::remove_pointer_t<decltype(ptr)>;
  if constexpr (_move && !std::is_const_v<Pointee>) {
    return TargetField(std::move(*ptr));
  } else {
    return TargetField(*ptr);
  }
}

template <class TargetNT, bool _move, class ViewT>
TargetNT dto_project_values_from_view(const ViewT& _view) {
  if constexpr (TargetNT::size() == 0) {
    return TargetNT{};
  } else {
    return [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      return TargetNT(
          dto_extract_field_from_view<
              _move, tuple_element_t<_is, typename TargetNT::Fields>>(
              _view)...);
    }(std::make_index_sequence<TargetNT::size()>{});
  }
}

template <class ViewT, StringLiteral... _names>
auto dto_pick_view_from_view(const ViewT& _view) {
  using Fields = typename ViewT::Fields;
  static_assert(dto_names_unique<_names...>(),
                "rfl::pick_view: duplicate field name specified.");
  static_assert((dto_field_exists<_names, Fields>() && ...),
                "rfl::pick_view: one or more field names do not exist on the "
                "source type.");
  if constexpr (sizeof...(_names) == 0) {
    return NamedTuple<>{};
  } else {
    return NamedTuple<
        typename dto_pick_one_field<Fields, _names>::type...>(
        rfl::get<find_index<_names, Fields>()>(_view)...);
  }
}

template <class ViewT, StringLiteral... _names>
auto dto_omit_view_from_view(const ViewT& _view) {
  using ResultView = typename dto_omit_impl<ViewT, _names...>::type;
  if constexpr (ResultView::size() == 0) {
    return NamedTuple<>{};
  } else {
    return [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      return ResultView(
          rfl::get<find_index<
              tuple_element_t<_is, typename ResultView::Fields>::name_,
              typename ViewT::Fields>()>(_view)...);
    }(std::make_index_sequence<ResultView::size()>{});
  }
}

template <class Arg>
auto dto_arg_to_named_tuple(Arg&& _arg) {
  using Clean = std::remove_cvref_t<Arg>;
  if constexpr (is_named_tuple_v<Clean>) {
    return std::forward<Arg>(_arg);
  } else if constexpr (requires { typename Clean::RflReadonlyTag; }) {
    return _arg.named_tuple();
  } else if constexpr (is_field_v<Clean>) {
    return NamedTuple<Clean>(std::forward<Arg>(_arg));
  } else {
    using TargetNT = dto_named_tuple_t<Clean>;
    constexpr bool kMove = !std::is_lvalue_reference_v<Arg>;
    auto view = dto_to_view(_arg);
    return dto_project_values_from_view<TargetNT, kMove>(view);
  }
}

template <class TargetNT, class... NTs>
TargetNT dto_merge_named_tuples(NTs&&... _nts) {
  if constexpr (TargetNT::size() == 0) {
    return TargetNT{};
  } else {
    auto combined = rfl::tuple_cat(std::forward<NTs>(_nts).fields()...);
    return TargetNT(std::move(combined));
  }
}

}  // namespace rfl::internal

#endif  // RFL_INTERNAL_DTO_UTILS_HPP_
