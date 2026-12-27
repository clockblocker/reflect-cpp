#ifndef RFL_INTERNAL_DEFAULT_TAG_HPP_
#define RFL_INTERNAL_DEFAULT_TAG_HPP_

#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../DefaultTag.hpp"
#include "../Processors.hpp"
#include "StringLiteral.hpp"

namespace rfl::internal {

template <class T, StringLiteral _discriminator>
struct default_tag_info {
  static constexpr std::size_t count = 0;
};

template <StringLiteral _discriminator, StringLiteral _default_tag>
struct default_tag_info<DefaultTag<_discriminator, _default_tag>,
                        _discriminator> {
  static constexpr std::size_t count = 1;

  static consteval auto get_value() noexcept { return _default_tag; }
};

template <StringLiteral _discriminator>
struct default_tag_info<Processors<>, _discriminator> {
  static constexpr std::size_t count = 0;
};

template <class Head, class... Tail, StringLiteral _discriminator>
struct default_tag_info<Processors<Head, Tail...>, _discriminator> {
 private:
  using HeadInfo = default_tag_info<std::remove_cvref_t<Head>, _discriminator>;
  using TailInfo = default_tag_info<Processors<Tail...>, _discriminator>;

 public:
  static constexpr std::size_t count = HeadInfo::count + TailInfo::count;

  static consteval auto get_value() noexcept {
    if constexpr (HeadInfo::count > 0) {
      return HeadInfo::get_value();
    } else {
      return TailInfo::get_value();
    }
  }
};

template <class ProcessorsType, StringLiteral _discriminator>
inline constexpr std::size_t default_tag_count_v =
    default_tag_info<std::remove_cvref_t<ProcessorsType>,
                     _discriminator>::count;

template <class ProcessorsType, StringLiteral _discriminator>
inline constexpr bool has_default_tag_v =
    default_tag_count_v<ProcessorsType, _discriminator> > 0;

template <class ProcessorsType, StringLiteral _discriminator>
inline constexpr auto default_tag_literal_v =
    default_tag_info<std::remove_cvref_t<ProcessorsType>,
                     _discriminator>::get_value();

/// Scoped internal marker processor injected by `ParserTaggedUnion` /
/// `SchemaBuilder` when `rfl::DefaultTag` supplies a missing discriminator
/// field on a SPECIFIC top-level alternative `TargetOwner` (SIMP-103 / R-P1-1).
/// Scoped strictly to `TargetOwner` so nested structs with a same-named field
/// remain required, and carries `_default_value` so multi-tag `rfl::Literal`
/// fields initialize to the exact requested tag rather than index 0.
template <class TargetOwner, StringLiteral _field_name,
          StringLiteral _default_value>
struct DefaultedTagField {
  static constexpr bool is_marker_processor = true;
  static constexpr bool preserves_bindings = true;
  template <class, class NT>
  static auto process(NT&& _nt) {
    return std::forward<NT>(_nt);
  }
};

template <class T, class Owner, StringLiteral _field_name>
struct defaulted_tag_field_lookup {
  static constexpr bool found = false;
  static constexpr StringLiteral<1> value{""};
};

template <class TargetOwner, StringLiteral _field_name,
          StringLiteral _default_value>
struct defaulted_tag_field_lookup<
    DefaultedTagField<TargetOwner, _field_name, _default_value>, TargetOwner,
    _field_name> {
  static constexpr bool found = true;
  static constexpr auto value = _default_value;
};

template <class Owner, StringLiteral _field_name>
struct defaulted_tag_field_lookup<Processors<>, Owner, _field_name> {
  static constexpr bool found = false;
  static constexpr StringLiteral<1> value{""};
};

template <class Head, class... Tail, class Owner, StringLiteral _field_name>
struct defaulted_tag_field_lookup<Processors<Head, Tail...>, Owner,
                                  _field_name> {
 private:
  using HeadL =
      defaulted_tag_field_lookup<std::remove_cvref_t<Head>, Owner, _field_name>;
  using TailL =
      defaulted_tag_field_lookup<Processors<Tail...>, Owner, _field_name>;

 public:
  static constexpr bool found = HeadL::found || TailL::found;
  static constexpr auto value = []() consteval {
    if constexpr (HeadL::found) {
      return HeadL::value;
    } else {
      return TailL::value;
    }
  }();
};

template <class ProcessorsType, class Owner, StringLiteral _field_name>
inline constexpr bool is_defaulted_tag_field_v =
    defaulted_tag_field_lookup<std::remove_cvref_t<ProcessorsType>,
                               std::remove_cvref_t<Owner>, _field_name>::found;

template <class ProcessorsType, class Owner, StringLiteral _field_name>
inline constexpr auto defaulted_tag_value_v =
    defaulted_tag_field_lookup<std::remove_cvref_t<ProcessorsType>,
                               std::remove_cvref_t<Owner>, _field_name>::value;

template <class ProcessorsType, class TargetOwner, StringLiteral _field_name,
          StringLiteral _default_value>
struct add_defaulted_tag_field {
  using type = Processors<
      ProcessorsType,
      DefaultedTagField<std::remove_cvref_t<TargetOwner>, _field_name,
                        _default_value>>;
};

template <class... Ps, class TargetOwner, StringLiteral _field_name,
          StringLiteral _default_value>
struct add_defaulted_tag_field<Processors<Ps...>, TargetOwner, _field_name,
                               _default_value> {
  using type = Processors<
      Ps..., DefaultedTagField<std::remove_cvref_t<TargetOwner>, _field_name,
                               _default_value>>;
};

template <class ProcessorsType, class TargetOwner, StringLiteral _field_name,
          StringLiteral _default_value>
using add_defaulted_tag_field_t = typename add_defaulted_tag_field<
    std::remove_cvref_t<ProcessorsType>, std::remove_cvref_t<TargetOwner>,
    _field_name, _default_value>::type;

template <class T, class Owner>
struct defaulted_tag_disc_lookup {
  static constexpr bool found = false;
  static constexpr std::string_view value{};
};

template <class TargetOwner, StringLiteral _field_name,
          StringLiteral _default_value>
struct defaulted_tag_disc_lookup<
    DefaultedTagField<TargetOwner, _field_name, _default_value>, TargetOwner> {
  static constexpr bool found = true;
  static constexpr std::string_view value = _field_name.string_view();
};

template <class Head, class... Tail, class Owner>
struct defaulted_tag_disc_lookup<Processors<Head, Tail...>, Owner> {
  using HeadLookup = defaulted_tag_disc_lookup<std::remove_cvref_t<Head>, Owner>;
  using TailLookup = defaulted_tag_disc_lookup<Processors<Tail...>, Owner>;
  static constexpr bool found = HeadLookup::found || TailLookup::found;
  static constexpr std::string_view value =
      HeadLookup::found ? HeadLookup::value : TailLookup::value;
};

template <class ProcessorsType, class Owner>
inline constexpr std::string_view defaulted_tag_discriminator_v =
    defaulted_tag_disc_lookup<std::remove_cvref_t<ProcessorsType>,
                              std::remove_cvref_t<Owner>>::value;

template <class ProcessorsType, class Owner>
inline constexpr bool has_defaulted_tag_for_owner_v =
    defaulted_tag_disc_lookup<std::remove_cvref_t<ProcessorsType>,
                              std::remove_cvref_t<Owner>>::found;

template <class T>
struct has_any_defaulted_tag_field : std::false_type {};

template <class TargetOwner, StringLiteral _field_name,
          StringLiteral _default_value>
struct has_any_defaulted_tag_field<
    DefaultedTagField<TargetOwner, _field_name, _default_value>>
    : std::true_type {};

template <class... Ps>
struct has_any_defaulted_tag_field<Processors<Ps...>>
    : std::bool_constant<
          (has_any_defaulted_tag_field<std::remove_cvref_t<Ps>>::value ||
           ...)> {};

template <class T>
inline constexpr bool has_any_defaulted_tag_field_v =
    has_any_defaulted_tag_field<std::remove_cvref_t<T>>::value;

/// Retargets any `DefaultedTagField<FromOwner, ...>` markers inside
/// `ProcessorsType` to `ToOwner` (used by `ParserReadonly::read` so a
/// `TaggedUnion` alternative wrapped in `rfl::Readonly<NT>` preserves its
/// default-tag behavior at runtime — SIMP-152). Short-circuits when no
/// `DefaultedTagField` is present and preserves unrelated processor qualifiers
/// verbatim (SIMP-155).
template <class T, class FromOwner, class ToOwner,
          bool HasAny = has_any_defaulted_tag_field_v<T>>
struct retarget_defaulted_tag_owner {
  using type = T;
};

template <class FromOwner, class ToOwner, StringLiteral _field_name,
          StringLiteral _default_value>
struct retarget_defaulted_tag_owner<
    DefaultedTagField<FromOwner, _field_name, _default_value>, FromOwner,
    ToOwner, true> {
  using type = DefaultedTagField<ToOwner, _field_name, _default_value>;
};

template <class FromOwner, class ToOwner, StringLiteral _field_name,
          StringLiteral _default_value>
struct retarget_defaulted_tag_owner<
    const DefaultedTagField<FromOwner, _field_name, _default_value>, FromOwner,
    ToOwner, true> {
  using type = DefaultedTagField<ToOwner, _field_name, _default_value>;
};

template <class... Ps, class FromOwner, class ToOwner>
struct retarget_defaulted_tag_owner<Processors<Ps...>, FromOwner, ToOwner,
                                    true> {
  using type = Processors<typename retarget_defaulted_tag_owner<
      Ps, FromOwner, ToOwner>::type...>;
};

template <class ProcessorsType, class FromOwner, class ToOwner>
using retarget_defaulted_tag_owner_t =
    typename retarget_defaulted_tag_owner<std::remove_cvref_t<ProcessorsType>,
                                          std::remove_cvref_t<FromOwner>,
                                          std::remove_cvref_t<ToOwner>>::type;

template <class ProcessorsType,
          bool HasAny = has_any_defaulted_tag_field_v<ProcessorsType>>
struct strip_defaulted_tag_fields {
  using type = std::remove_cvref_t<ProcessorsType>;
};

template <class Acc, class... Remaining>
struct strip_defaulted_tag_fields_impl {
  using type = Acc;
};

template <class... Kept, class Head, class... Tail>
struct strip_defaulted_tag_fields_impl<Processors<Kept...>, Head, Tail...> {
  using CleanHead = std::remove_cvref_t<Head>;
  using next = std::conditional_t<
      has_any_defaulted_tag_field_v<CleanHead>,
      std::conditional_t<
          requires { typename strip_defaulted_tag_fields<CleanHead>::nested_tag; },
          Processors<Kept...,
                     typename strip_defaulted_tag_fields<CleanHead>::type>,
          Processors<Kept...>>,
      Processors<Kept..., Head>>;
  using type = typename strip_defaulted_tag_fields_impl<next, Tail...>::type;
};

template <class... Ps>
struct strip_defaulted_tag_fields<Processors<Ps...>, true> {
  using nested_tag = void;
  using type =
      typename strip_defaulted_tag_fields_impl<Processors<>, Ps...>::type;
};

template <class ProcessorsType>
using strip_defaulted_tag_fields_t =
    typename strip_defaulted_tag_fields<
        std::remove_cvref_t<ProcessorsType>>::type;

}  // namespace rfl::internal

#endif
