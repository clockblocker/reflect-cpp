#ifndef RFL_INTERNAL_DTO_UTILS_HPP_
#define RFL_INTERNAL_DTO_UTILS_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Field.hpp"
#include "../Flatten.hpp"
#include "../NamedTuple.hpp"
#include "../Processors.hpp"
#include "../Tuple.hpp"
#include "../default.hpp"
#include "../from_named_tuple.hpp"
#include "../named_tuple_t.hpp"
#include "../to_view.hpp"
#include "StringLiteral.hpp"
#include "bool_conv_guard.hpp"
#include "find_index.hpp"
#include "is_empty.hpp"
#include "is_extra_fields.hpp"
#include "is_field.hpp"
#include "is_flatten_field.hpp"
#include "is_named_tuple.hpp"
#include "no_duplicate_field_names.hpp"
#include "nth_element_t.hpp"
#include "ptr_tuple_t.hpp"
#include "remove_fields.hpp"
#include "to_ptr_named_tuple.hpp"
#include "unwrap_field.hpp"

namespace rfl {
template <class T>
class Omittable;
template <class T>
struct Present;
}  // namespace rfl

namespace rfl::internal {

/// Normalizes a reflected struct, `rfl::NamedTuple`, `rfl::Field`, wrapper
/// DTO (such as `rfl::Readonly<T>`), or pointer thereto to its underlying
/// `rfl::NamedTuple<...>`.
template <class T>
struct dto_named_tuple {
  using type = rfl::named_tuple_t<T>;
};

template <class T>
struct dto_named_tuple<T*> : dto_named_tuple<std::remove_cvref_t<T>> {};

template <class... FieldTypes>
struct dto_named_tuple<NamedTuple<FieldTypes...>> {
  using type = NamedTuple<FieldTypes...>;
};

template <StringLiteral _name, class V>
struct dto_named_tuple<Field<_name, V>> {
  using type = NamedTuple<Field<_name, V>>;
};

template <HasReadonlyNamedTuple T>
struct dto_named_tuple<T> {
  using type = readonly_named_tuple_t<T>;
};

template <class T>
using dto_named_tuple_t = typename dto_named_tuple<std::remove_cvref_t<T>>::type;

/// Produces a pointer view aligned with `dto_named_tuple_t<T>` (peeling raw
/// pointers first so `Field*`, `NamedTuple**`, `Readonly*`, and aggregate
/// pointers normalize identically to their pointees without reflecting
/// `Field::value_` as `"value_"`).
template <class T>
auto dto_to_view(T& _t) {
  using CleanT = std::remove_cvref_t<T>;
  if constexpr (std::is_pointer_v<CleanT>) {
    return dto_to_view(*_t);
  } else if constexpr (is_field<CleanT>::value) {
    using ValT = std::conditional_t<std::is_const_v<T>,
                                    const typename CleanT::Type,
                                    typename CleanT::Type>;
    return NamedTuple<Field<CleanT::name_, ValT*>>(&_t.value_);
  } else if constexpr (is_named_tuple<CleanT>::value ||
                       HasReadonlyNamedTuple<CleanT>) {
    return rfl::to_view(_t);
  } else {
    return Processors<>::template process<CleanT>(rfl::to_view(_t));
  }
}

template <class ViewNT>
struct DtoViewNames;

template <class... FieldTypes>
struct DtoViewNames<NamedTuple<FieldTypes...>> {
  static constexpr std::size_t kSize = sizeof...(FieldTypes);
  static constexpr std::array<std::string_view, (kSize > 0 ? kSize : 1)>
      kNames = []() consteval {
        if constexpr (kSize == 0) {
          return std::array<std::string_view, 1>{};
        } else {
          return FieldNamesArray<Tuple<FieldTypes...>>::kNames;
        }
      }();
};

template <class T>
struct dto_flatten_deref_info {
  using Type = std::remove_cvref_t<T>;
  static constexpr bool via_pointer = false;
};

template <class T>
struct dto_flatten_deref_info<T*> {
  using inner = dto_flatten_deref_info<std::remove_cvref_t<T>>;
  using Type = typename inner::Type;
  static constexpr bool via_pointer = true;
};

template <class T>
struct dto_flatten_deref_info<Flatten<T>> {
  using inner = dto_flatten_deref_info<std::remove_cvref_t<T>>;
  using Type = typename inner::Type;
  static constexpr bool via_pointer = inner::via_pointer;
};

template <class T, bool _owned, std::size_t _N>
consteval void dto_fill_field_ownership(std::array<bool, _N>& _out,
                                        std::size_t& _pos) noexcept {
  using Clean = std::remove_cvref_t<T>;
  if constexpr (std::is_pointer_v<Clean>) {
    dto_fill_field_ownership<std::remove_pointer_t<Clean>, false>(_out, _pos);
  } else if constexpr (is_field<Clean>::value) {
    if (_pos < _N) {
      _out[_pos++] = _owned && !std::is_const_v<typename Clean::Type>;
    }
  } else if constexpr (HasReadonlyNamedTuple<Clean>) {
    constexpr std::size_t kRoSize = readonly_named_tuple_t<Clean>::size();
    for (std::size_t i = 0; i < kRoSize && _pos < _N; ++i) {
      _out[_pos++] = false;
    }
  } else if constexpr (is_named_tuple<Clean>::value) {
    if constexpr (Clean::size() > 0) {
      [&]<std::size_t... _is>(std::index_sequence<_is...>) consteval {
        ((_pos < _N
              ? (_out[_pos++] =
                     _owned &&
                     !std::is_const_v<typename tuple_element_t<
                         static_cast<int>(_is), typename Clean::Fields>::Type>)
              : false),
         ...);
      }(std::make_index_sequence<Clean::size()>{});
    }
  } else if constexpr (is_empty<Clean>()) {
    // Contributes 0 fields.
  } else {
    using PtrTuple = ptr_tuple_t<Clean>;
    constexpr std::size_t kMembers = rfl::tuple_size_v<PtrTuple>;
    auto visit_member = [&]<std::size_t _i>() consteval {
      using ElemPtr = tuple_element_t<static_cast<int>(_i), PtrTuple>;
      using Pointee = std::remove_pointer_t<ElemPtr>;
      using Member = std::remove_cvref_t<Pointee>;
      constexpr bool kMemberOwned = _owned && !std::is_const_v<Pointee>;
      if constexpr (is_flatten_field<Member>::value) {
        using Info = dto_flatten_deref_info<Member>;
        dto_fill_field_ownership<typename Info::Type,
                                 (kMemberOwned && !Info::via_pointer)>(_out,
                                                                       _pos);
      } else if constexpr (is_field<Member>::value) {
        if (_pos < _N) {
          _out[_pos++] =
              kMemberOwned && !std::is_const_v<typename Member::Type>;
        }
      } else {
        if (_pos < _N) {
          _out[_pos++] = kMemberOwned;
        }
      }
    };
    [&]<std::size_t... _is>(std::index_sequence<_is...>) consteval {
      (visit_member.template operator()<_is>(), ...);
    }(std::make_index_sequence<kMembers>{});
  }
}

template <class Src, std::size_t _view_size>
consteval std::array<bool, (_view_size > 0 ? _view_size : 1)>
dto_source_field_movable() noexcept {
  constexpr std::size_t kArrN = (_view_size > 0 ? _view_size : 1);
  std::array<bool, kArrN> out{};
  constexpr bool kSrcMovable =
      !std::is_lvalue_reference_v<Src> &&
      !std::is_const_v<std::remove_reference_t<Src>>;
  if constexpr (kSrcMovable && _view_size > 0) {
    std::size_t pos = 0;
    dto_fill_field_ownership<std::remove_cvref_t<Src>, true>(out, pos);
  }
  return out;
}

template <class Src, class ViewNT, std::size_t _field_idx>
inline constexpr bool dto_field_can_move_v =
    dto_source_field_movable<Src, DtoViewNames<ViewNT>::kSize>()[_field_idx];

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
  using Impl = remove_fields<NamedTuple<FieldTypes...>, _names...>;
  static constexpr auto kPlan = Impl::kPlan;
  using type = typename Impl::type;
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

template <class TargetField, bool _can_move, std::size_t _field_idx,
          class ViewNT>
auto dto_extract_field_at(const ViewNT& _view) {
  using TargetVal = std::remove_cv_t<typename TargetField::Type>;
  auto* ptr = rfl::get<static_cast<int>(_field_idx)>(_view);
  using Pointee = std::remove_pointer_t<decltype(ptr)>;
  using CleanPointee = std::remove_cv_t<Pointee>;
  if constexpr (std::is_same_v<CleanPointee, Default>) {
    static_assert(
        std::is_default_constructible_v<TargetVal>,
        "rfl::default_value requires a default-constructible target field.");
    return TargetField(TargetVal());
  } else {
    constexpr bool kMove = _can_move && !std::is_const_v<Pointee>;
    using SrcRef = std::conditional_t<kMove, Pointee&&, const Pointee&>;
    auto forward_src = [&]() -> SrcRef {
      if constexpr (kMove) {
        return std::move(*ptr);
      } else {
        return std::as_const(*ptr);
      }
    };
    if constexpr (std::is_same_v<CleanPointee, TargetVal>) {
      return TargetField(forward_src());
    } else {
      static_assert(
          !is_forbidden_bool_conv_v<TargetVal, SrcRef>,
          "rfl::as / rfl::replace refuses pointer-to-bool or explicit bool "
          "conversion (such as raw pointer / member pointer / rfl::Omittable / "
          "std::optional -> bool); dereference or unwrap the value explicitly "
          "first.");
      if constexpr (!is_forbidden_bool_conv_v<TargetVal, SrcRef>) {
        if constexpr (std::is_convertible_v<SrcRef, TargetVal> ||
                      (!has_bool_leaf_v<TargetVal> &&
                       std::is_constructible_v<TargetVal, SrcRef>)) {
          return TargetField(static_cast<TargetVal>(forward_src()));
        } else {
          return TargetField(forward_src());
        }
      }
    }
  }
}

template <class CleanT, class RequiredNT>
CleanT dto_finalize_target(RequiredNT&& _nt) {
  if constexpr (is_named_tuple<CleanT>::value) {
    return std::move(_nt);
  } else if constexpr (HasReadonlyNamedTuple<CleanT>) {
    return CleanT(std::move(_nt));
  } else {
    return from_named_tuple<CleanT>(std::move(_nt));
  }
}

template <class TargetNT, class Src, class ViewT>
TargetNT dto_project_values_from_view(const ViewT& _view) {
  if constexpr (TargetNT::size() == 0) {
    return TargetNT{};
  } else {
    return [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      auto extract_one = [&]<std::size_t _i>() {
        using TargetField =
            tuple_element_t<static_cast<int>(_i), typename TargetNT::Fields>;
        constexpr std::size_t kSrcIdx = static_cast<std::size_t>(
            find_index<TargetField::name_, typename ViewT::Fields>());
        constexpr bool kCanMove = dto_field_can_move_v<Src, ViewT, kSrcIdx>;
        return dto_extract_field_at<TargetField, kCanMove, kSrcIdx>(_view);
      };
      return TargetNT(extract_one.template operator()<_is>()...);
    }(std::make_index_sequence<TargetNT::size()>{});
  }
}

template <class ViewT, StringLiteral... _names>
auto dto_pick_view_from_view(const ViewT& _view) {
  using Fields = typename ViewT::Fields;
  constexpr bool kValid =
      dto_names_unique<_names...>() &&
      (dto_field_exists<_names, Fields>() && ...);
  static_assert(dto_names_unique<_names...>(),
                "rfl::pick_view: duplicate field name specified.");
  static_assert((dto_field_exists<_names, Fields>() && ...),
                "rfl::pick_view: one or more field names do not exist on the "
                "source type.");
  if constexpr (!kValid) {
    return NamedTuple<>{};
  } else if constexpr (sizeof...(_names) == 0) {
    return NamedTuple<>{};
  } else {
    return NamedTuple<
        typename dto_pick_one_field<Fields, _names>::type...>(
        rfl::get<find_index<_names, Fields>()>(_view)...);
  }
}

template <class ViewT, StringLiteral... _names>
auto dto_omit_view_from_view(const ViewT& _view) {
  using OmitImpl = dto_omit_impl<ViewT, _names...>;
  using ResultView = typename OmitImpl::type;
  if constexpr (ResultView::size() == 0) {
    return NamedTuple<>{};
  } else {
    return [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      return ResultView(
          rfl::get<static_cast<int>(OmitImpl::kPlan.kept_indices[_is])>(
              _view)...);
    }(std::make_index_sequence<ResultView::size()>{});
  }
}

template <class Arg>
auto dto_arg_to_named_tuple(Arg&& _arg) {
  using Clean = std::remove_cvref_t<Arg>;
  if constexpr (is_named_tuple<Clean>::value) {
    return std::forward<Arg>(_arg);
  } else if constexpr (HasReadonlyNamedTuple<Clean>) {
    return std::as_const(_arg).named_tuple();
  } else if constexpr (is_field<Clean>::value) {
    return NamedTuple<Clean>(std::forward<Arg>(_arg));
  } else {
    using TargetNT = dto_named_tuple_t<Clean>;
    auto view = dto_to_view(_arg);
    using ViewT = decltype(view);
    if constexpr (TargetNT::size() == 0) {
      return TargetNT{};
    } else {
      return [&]<std::size_t... _is>(std::index_sequence<_is...>) {
        return TargetNT(
            dto_extract_field_at<
                tuple_element_t<static_cast<int>(_is),
                                typename TargetNT::Fields>,
                dto_field_can_move_v<Arg&&, ViewT, _is>, _is>(view)...);
      }(std::make_index_sequence<TargetNT::size()>{});
    }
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

/// Shared presence-wrapper stripper driven by `rfl::internal::UnwrapField`:
/// strips outer presence/default modifiers (`Omittable`, `Present`,
/// `DefaultVal`) while generically preserving all transparent `UnwrapField`
/// wrappers (`Description`, `Deprecated`, `Rename`, `Commented`, `Attribute`,
/// `Short`, `Positional`, and any future passthrough wrapper).
template <class T>
struct strip_presence_wrappers {
  using type = std::remove_cvref_t<T>;
};

template <class T>
using strip_presence_wrappers_t =
    typename strip_presence_wrappers<std::remove_cvref_t<T>>::type;

template <class T>
struct strip_presence_wrappers<Omittable<T>>
    : strip_presence_wrappers<std::remove_cvref_t<T>> {};

template <class T>
struct strip_presence_wrappers<Present<T>>
    : strip_presence_wrappers<std::remove_cvref_t<T>> {};

template <class T>
struct strip_presence_wrappers<DefaultVal<T>>
    : strip_presence_wrappers<std::remove_cvref_t<T>> {};

template <template <class> class W, class T>
  requires(!std::is_same_v<W<T>, Omittable<T>> &&
           !std::is_same_v<W<T>, Present<T>> &&
           !std::is_same_v<W<T>, DefaultVal<T>> &&
           (UnwrapField<W<T>>::is_wrapper || UnwrapField<W<T>>::is_commented))
struct strip_presence_wrappers<W<T>> {
  using type = W<strip_presence_wrappers_t<T>>;
};

template <template <StringLiteral, class> class W, StringLiteral S, class T>
  requires(UnwrapField<W<S, T>>::is_wrapper)
struct strip_presence_wrappers<W<S, T>> {
  using type = W<S, strip_presence_wrappers_t<T>>;
};

template <template <StringLiteral, StringLiteral, class> class W,
          StringLiteral S1, StringLiteral S2, class T>
  requires(UnwrapField<W<S1, S2, T>>::is_wrapper)
struct strip_presence_wrappers<W<S1, S2, T>> {
  using type = W<S1, S2, strip_presence_wrappers_t<T>>;
};

/// Shared guard for DTO presence transforms (`rfl::Partial`, `rfl::Required`):
/// leave `ExtraFields` and `Skip*` fields untouched.
template <class V>
inline constexpr bool dto_should_preserve_field_v =
    is_extra_fields_v<std::remove_cvref_t<V>> ||
    UnwrapField<std::remove_cvref_t<V>>::skip_read ||
    UnwrapField<std::remove_cvref_t<V>>::skip_write;

}  // namespace rfl::internal

#endif  // RFL_INTERNAL_DTO_UTILS_HPP_
