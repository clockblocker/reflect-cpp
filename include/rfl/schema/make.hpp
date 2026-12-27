#ifndef RFL_SCHEMA_MAKE_HPP_
#define RFL_SCHEMA_MAKE_HPP_

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Generic.hpp"
#include "../Metadata.hpp"
#include "../NamedTuple.hpp"
#include "../Processors.hpp"
#include "../Ref.hpp"
#include "../SchemaName.hpp"
#include "../SchemaOverride.hpp"
#include "../TaggedUnion.hpp"
#include "../Variant.hpp"
#include "../always_false.hpp"
#include "../config.hpp"
#include "../enums.hpp"
#include "../internal/add_tags_to_variants_v.hpp"
#include "../internal/all_fields.hpp"
#include "../internal/default_tag.hpp"
#include "../internal/doc_hooks_fwd.hpp"
#include "../internal/durations_as_count_v.hpp"
#include "../internal/enums/is_scoped_enum.hpp"
#include "../internal/has_default_val_v.hpp"
#include "../internal/has_fields.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/integer_bounds_v.hpp"
#include "../internal/is_array.hpp"
#include "../internal/is_basic_type.hpp"
#include "../internal/is_bitset.hpp"
#include "../internal/is_default_val_v.hpp"
#include "../internal/is_deprecated.hpp"
#include "../internal/is_description.hpp"
#include "../internal/is_literal.hpp"
#include "../internal/is_named_tuple.hpp"
#include "../internal/is_validator.hpp"
#include "../internal/no_extra_fields_v.hpp"
#include "../internal/no_field_names_v.hpp"
#include "../internal/no_optionals_v.hpp"
#include "../internal/nth_element_t.hpp"
#include "../internal/ptr_named_tuple_t.hpp"
#include "../internal/tag_t.hpp"
#include "../internal/to_ptr_named_tuple.hpp"
#include "../internal/to_std_array.hpp"
#include "../internal/underlying_enums_v.hpp"
#include "../internal/unwrap_field.hpp"
#include "../internal/variants_as_one_of_v.hpp"
#include "../named_tuple_t.hpp"
#include "../parsing/TaggedUnionWrapper.hpp"
#include "../parsing/VariantAlternativeWrapper.hpp"
#include "../parsing/detail/duration_repr.hpp"
#include "../parsing/is_required.hpp"
#include "../parsing/is_string_map.hpp"
#include "../parsing/is_vector_like.hpp"
#include "../parsing/make_type_name.hpp"
#include "../parsing/schema/Definition.hpp"
#include "../parsing/schema/Policy.hpp"
#include "../parsing/schema/Type.hpp"
#include "../parsing/schema/ValidationType.hpp"
#include "../parsing/schema/ValidatorSchemaType.hpp"
#include "../parsing/schema/default_to_generic.hpp"
#include "../parsing/ParserExpected.hpp"
#include "../parsing/ParserResult.hpp"
#include "../parsing/tagged_union_wrapper_no_ptr.hpp"
#include "../to_view.hpp"
#include "../wire.hpp"

namespace rfl::schema {

namespace detail {

/// Scoped schema-only marker processor injected by `build_tagged_union` on
/// non-selected alternatives when `rfl::DefaultTag` is active and the
/// alternative's discriminator would otherwise become optional (e.g. under
/// `rfl::DefaultIfMissing` or `WireMetadata` defaulting, SIMP-269). Stripped
/// on field descent so nested/standalone occurrences retain normal rules.
template <class TargetOwner, internal::StringLiteral _field_name>
struct RequiredTagField {
  static constexpr bool is_marker_processor = true;
  static constexpr bool preserves_bindings = true;
  template <class, class NT>
  static auto process(NT&& _nt) {
    return std::forward<NT>(_nt);
  }
};

template <class T, class Owner, internal::StringLiteral _field_name>
struct required_tag_field_lookup : std::false_type {};

template <class TargetOwner, internal::StringLiteral _field_name>
struct required_tag_field_lookup<RequiredTagField<TargetOwner, _field_name>,
                                 TargetOwner, _field_name> : std::true_type {};

template <class Head, class... Tail, class Owner,
          internal::StringLiteral _field_name>
struct required_tag_field_lookup<Processors<Head, Tail...>, Owner, _field_name>
    : std::bool_constant<
          required_tag_field_lookup<std::remove_cvref_t<Head>, Owner,
                                    _field_name>::value ||
          required_tag_field_lookup<Processors<Tail...>, Owner,
                                    _field_name>::value> {};

template <class ProcessorsType, class Owner,
          internal::StringLiteral _field_name>
inline constexpr bool is_required_tag_field_v =
    required_tag_field_lookup<std::remove_cvref_t<ProcessorsType>,
                              std::remove_cvref_t<Owner>, _field_name>::value;

template <class T, class Owner>
struct required_tag_disc_lookup {
  static constexpr bool found = false;
  static constexpr std::string_view value{};
};

template <class TargetOwner, internal::StringLiteral _field_name>
struct required_tag_disc_lookup<RequiredTagField<TargetOwner, _field_name>,
                                TargetOwner> {
  static constexpr bool found = true;
  static constexpr std::string_view value = _field_name.string_view();
};

template <class Head, class... Tail, class Owner>
struct required_tag_disc_lookup<Processors<Head, Tail...>, Owner> {
  using HeadL = required_tag_disc_lookup<std::remove_cvref_t<Head>, Owner>;
  using TailL = required_tag_disc_lookup<Processors<Tail...>, Owner>;
  static constexpr bool found = HeadL::found || TailL::found;
  static constexpr std::string_view value =
      HeadL::found ? HeadL::value : TailL::value;
};

template <class ProcessorsType, class Owner>
inline constexpr bool has_required_tag_for_owner_v =
    required_tag_disc_lookup<std::remove_cvref_t<ProcessorsType>,
                             std::remove_cvref_t<Owner>>::found;

template <class ProcessorsType, class Owner>
inline constexpr std::string_view required_tag_discriminator_v =
    required_tag_disc_lookup<std::remove_cvref_t<ProcessorsType>,
                             std::remove_cvref_t<Owner>>::value;

template <class T>
struct has_any_required_tag_field : std::false_type {};

template <class TargetOwner, internal::StringLiteral _field_name>
struct has_any_required_tag_field<RequiredTagField<TargetOwner, _field_name>>
    : std::true_type {};

template <class... Ps>
struct has_any_required_tag_field<Processors<Ps...>>
    : std::bool_constant<
          (has_any_required_tag_field<std::remove_cvref_t<Ps>>::value || ...)> {
};

template <class T>
inline constexpr bool has_any_required_tag_field_v =
    has_any_required_tag_field<std::remove_cvref_t<T>>::value;

template <class ProcessorsType, class TargetOwner,
          internal::StringLiteral _field_name>
struct add_required_tag_field {
  using type =
      Processors<ProcessorsType,
                 RequiredTagField<std::remove_cvref_t<TargetOwner>,
                                  _field_name>>;
};

template <class... Ps, class TargetOwner, internal::StringLiteral _field_name>
struct add_required_tag_field<Processors<Ps...>, TargetOwner, _field_name> {
  using type =
      Processors<Ps...,
                 RequiredTagField<std::remove_cvref_t<TargetOwner>,
                                  _field_name>>;
};

template <class ProcessorsType, class TargetOwner,
          internal::StringLiteral _field_name>
using add_required_tag_field_t = typename add_required_tag_field<
    std::remove_cvref_t<ProcessorsType>, std::remove_cvref_t<TargetOwner>,
    _field_name>::type;

template <class ProcessorsType,
          bool HasAny = has_any_required_tag_field_v<ProcessorsType>>
struct strip_required_tag_fields {
  using type = std::remove_cvref_t<ProcessorsType>;
};

template <class Acc, class... Remaining>
struct strip_required_tag_fields_impl {
  using type = Acc;
};

template <class... Kept, class Head, class... Tail>
struct strip_required_tag_fields_impl<Processors<Kept...>, Head, Tail...> {
  using CleanHead = std::remove_cvref_t<Head>;
  using next = std::conditional_t<
      has_any_required_tag_field_v<CleanHead>,
      std::conditional_t<
          requires {
            typename strip_required_tag_fields<CleanHead>::nested_tag;
          },
          Processors<Kept...,
                     typename strip_required_tag_fields<CleanHead>::type>,
          Processors<Kept...>>,
      Processors<Kept..., Head>>;
  using type = typename strip_required_tag_fields_impl<next, Tail...>::type;
};

template <class... Ps>
struct strip_required_tag_fields<Processors<Ps...>, true> {
  using nested_tag = void;
  using type =
      typename strip_required_tag_fields_impl<Processors<>, Ps...>::type;
};

template <class ProcessorsType>
using strip_schema_tag_fields_t = typename strip_required_tag_fields<
    internal::strip_defaulted_tag_fields_t<ProcessorsType>>::type;

struct NoLegacyHook {
  template <class U, class ProcessorsType>
  static constexpr bool is_custom() noexcept {
    return false;
  }
};

template <parsing::schema::Policy Pol, bool SkipRead, bool SkipWrite>
consteval bool should_omit_field() noexcept {
  if constexpr (Pol.direction == parsing::schema::DirectionMode::output) {
    return SkipWrite;
  } else if constexpr (Pol.direction ==
                       parsing::schema::DirectionMode::bidirectional) {
    return SkipRead && SkipWrite;
  } else {
    return SkipRead;
  }
}

template <class T>
inline constexpr bool is_bounded_integer_v = []() {
  using U = std::remove_cvref_t<T>;
  return std::is_integral_v<U> && sizeof(U) <= sizeof(std::int64_t) &&
         !std::is_same_v<U, bool> && !std::is_same_v<U, char> &&
         !std::is_same_v<U, wchar_t> && !std::is_same_v<U, char8_t> &&
         !std::is_same_v<U, char16_t> && !std::is_same_v<U, char32_t>;
}();

template <class T, class ProcessorsType>
struct WireRecordFor {
  using type = wire::Record<T, ProcessorsType>;
};

template <class T, class... Ps>
struct WireRecordFor<T, Processors<Ps...>> {
  using type = wire::Record<T, Ps...>;
};

template <class T, class ProcessorsType>
using wire_record_t = typename WireRecordFor<T, ProcessorsType>::type;

template <internal::StringLiteral Disc, class Alt>
consteval auto wrap_tagged_union_alt() {
  using U = std::remove_cvref_t<Alt>;
  if constexpr (named_tuple_t<U>::Names::template contains<Disc>()) {
    return std::type_identity<U>{};
  } else {
    using TagType = std::remove_cvref_t<internal::tag_t<Disc, U>>;
    if constexpr (internal::has_fields<U>()) {
      return std::type_identity<
          parsing::TaggedUnionWrapperWithFields<U, TagType, Disc>>{};
    } else {
      return std::type_identity<
          parsing::TaggedUnionWrapperNoFields<U, TagType, Disc>>{};
    }
  }
}

template <internal::StringLiteral Disc, class Alt>
using wrap_tagged_union_alt_t =
    typename decltype(wrap_tagged_union_alt<Disc, Alt>())::type;

template <parsing::schema::Policy Pol, class U, class ProcessorsType,
          class BuildFn>
parsing::schema::Type invoke_schema_override(
    std::map<std::string, parsing::schema::Type>* _definitions,
    BuildFn&& _build) {
  if constexpr (requires {
                  SchemaOverride<U>::template to_schema<Pol, ProcessorsType>(
                      _definitions, _build);
                }) {
    return SchemaOverride<U>::template to_schema<Pol, ProcessorsType>(
        _definitions, std::forward<BuildFn>(_build));
  } else if constexpr (requires {
                         SchemaOverride<U>::template to_schema<ProcessorsType>(
                             _definitions);
                       }) {
    return SchemaOverride<U>::template to_schema<ProcessorsType>(_definitions);
  } else {
    return SchemaOverride<U>::to_schema(_definitions);
  }
}

template <parsing::schema::Policy Pol, class ProcessorsType,
          class Hook = NoLegacyHook>
struct SchemaBuilder {
  using Type = parsing::schema::Type;
  using ValidationType = parsing::schema::ValidationType;
  using DocHooks = internal::DocSchemaHooks<
      internal::explicit_doc_policy_t<ProcessorsType>>;

  template <class T>
  static Type build(std::map<std::string, Type>* _definitions) {
    using U = std::remove_cvref_t<T>;
    namespace sd = parsing::schema::detail;

    if constexpr (SchemaOverride<U>::enabled) {
      const auto rec = [_definitions]<class Child>() -> Type {
        return build<Child>(_definitions);
      };
      return invoke_schema_override<Pol, U, ProcessorsType>(_definitions, rec);

    } else if constexpr (Hook::template is_custom<U, ProcessorsType>()) {
      return Hook::template to_schema<U, ProcessorsType>(_definitions);

    } else if constexpr (internal::is_named_tuple<U>::value) {
      return build_standalone_named_tuple<U>(_definitions);

    } else if constexpr (internal::is_bitset_v<U>) {
      return build_bitset<U>(_definitions);

    } else if constexpr (internal::is_basic_type_v<U>) {
      return build_basic_type<U>();

    } else if constexpr (std::is_same_v<U, Bytestring>) {
      return Type{Type::Bytestring{}};

    } else if constexpr (std::is_same_v<U, Vectorstring>) {
      return Type{Type::Vectorstring{}};

    } else if constexpr (parsing::is_string_map_v<U>) {
      using ValueType = std::remove_cvref_t<typename U::value_type::second_type>;
      return Type{Type::StringMap{Ref<Type>::make(build<ValueType>(_definitions))}};

    } else if constexpr (parsing::is_vector_like_v<U>) {
      if constexpr (sd::treat_as_map<U, ProcessorsType>()) {
        using ValueType =
            std::remove_cvref_t<typename U::value_type::second_type>;
        return Type{
            Type::StringMap{Ref<Type>::make(build<ValueType>(_definitions))}};
      } else {
        using ElemType = std::remove_cvref_t<typename U::value_type>;
        return Type{Type::TypedArray{
            .type_ = Ref<Type>::make(build<ElemType>(_definitions))}};
      }

    } else if constexpr (sd::is_shared_ptr_v<U> || sd::is_unique_ptr_v<U>) {
      using ElemType = std::remove_cvref_t<typename U::element_type>;
      return Type{Type::Optional{Ref<Type>::make(build<ElemType>(_definitions))}};

    } else if constexpr (sd::is_optional_v<U>) {
      using ElemType = std::remove_cvref_t<typename U::value_type>;
      return Type{Type::Optional{Ref<Type>::make(build<ElemType>(_definitions))}};

    } else if constexpr (sd::is_box_v<U>) {
      using ElemType =
          std::remove_cvref_t<typename sd::is_box_t<U>::element_type>;
      return build<ElemType>(_definitions);

    } else if constexpr (sd::is_ref_v<U>) {
      using ElemType =
          std::remove_cvref_t<typename sd::is_ref_t<U>::element_type>;
      return build<ElemType>(_definitions);

    } else if constexpr (sd::is_std_variant_v<U>) {
      return build_std_variant<U>(_definitions);

    } else if constexpr (sd::is_rfl_variant_v<U>) {
      return build_rfl_variant<U>(_definitions);

    } else if constexpr (sd::is_tagged_union_v<U>) {
      return build_tagged_union<U>(_definitions);

    } else if constexpr (sd::is_direct_presence_wrapper<U>() &&
                         internal::UnwrapField<U>::presence ==
                             internal::PresenceMode::omittable &&
                         requires { typename U::Type; }) {
      using ElemType = std::remove_cvref_t<typename U::Type>;
      auto inner = build<ElemType>(_definitions);
      if constexpr (Pol.schemaful) {
        return Type{Type::Optional{Ref<Type>::make(std::move(inner))}};
      }
      return inner;

    } else if constexpr (sd::is_direct_presence_wrapper<U>() &&
                         internal::UnwrapField<U>::presence ==
                             internal::PresenceMode::present &&
                         requires { typename U::Type; }) {
      using ElemType = std::remove_cvref_t<typename U::Type>;
      return build<ElemType>(_definitions);

    } else if constexpr (parsing::is_result_v<U>) {
      return build<std::remove_cvref_t<typename U::value_type>>(_definitions);

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)
    } else if constexpr (parsing::is_expected_v<U>) {
      using ValueType = typename U::value_type;
      using ErrorType = typename U::error_type;
      using WrappedErrorType = NamedTuple<Field<"error", ErrorType>>;
      using VariantType = rfl::Variant<ValueType, WrappedErrorType>;
      return build<VariantType>(_definitions);
#endif

    } else if constexpr (sd::is_duration_v<U>) {
      if constexpr (internal::durations_as_count_v<ProcessorsType>) {
        return build<typename U::rep>(_definitions);
      } else {
        return build<parsing::detail::RType>(_definitions);
      }

    } else if constexpr (std::is_same_v<U, std::filesystem::path>) {
      return build<std::string>(_definitions);

    } else if constexpr (sd::is_skip_wrapper_v<U> &&
                         !internal::has_read_reflector<U> &&
                         !internal::has_write_reflector<U>) {
      static_assert(Pol.allow_skip,
                    "rfl::Skip is unsupported by this schema policy.");
      return build<typename U::Type>(_definitions);

    } else if constexpr (sd::is_span_v<U>) {
      using ElemType = std::remove_cvref_t<typename U::element_type>;
      if constexpr (std::is_same_v<ElemType, std::byte>) {
        return build<Bytestring>(_definitions);
      } else if constexpr (std::is_same_v<ElemType, char>) {
        return build<std::string>(_definitions);
      } else if constexpr (U::extent != std::dynamic_extent) {
        return build<std::array<ElemType, U::extent>>(_definitions);
      } else {
        return build<std::vector<ElemType>>(_definitions);
      }

    } else if constexpr (sd::is_time_point_v<U>) {
      return build<std::string>(_definitions);

    } else if constexpr (internal::is_direct_default_val_v<U> &&
                         !internal::has_read_reflector<U> &&
                         !internal::has_write_reflector<U>) {
      using InnerType = std::remove_cvref_t<typename U::Type>;
      return Type{Type::DefaultVal{
          .type_ = Ref<Type>::make(build<InnerType>(_definitions)),
          .default_value_ = std::nullopt}};

    } else if constexpr (sd::is_reference_wrapper_v<U>) {
      return build<typename U::type>(_definitions);

    } else if constexpr (sd::is_std_array_v<U>) {
      using Info = sd::is_std_array_t<U>;
      return Type{Type::FixedSizeTypedArray{
          .size_ = Info::size,
          .type_ = Ref<Type>::make(
              build<typename Info::element_type>(_definitions))}};

    } else if constexpr (internal::is_array<U>::value) {
      return build<typename U::StdArrayType>(_definitions);

    } else if constexpr (sd::is_std_tuple_v<U> || sd::is_rfl_tuple_v<U>) {
      return build_tuple<U>(_definitions);

    } else if constexpr (sd::is_pair_v<U>) {
      return build_tuple<
          std::tuple<typename U::first_type, typename U::second_type>>(
          _definitions);

    } else if constexpr (internal::enums::is_non_byte_enum<U>) {
      if constexpr (internal::has_read_reflector<U> ||
                    internal::has_write_reflector<U>) {
        return make_reference<U>(_definitions);
      } else {
        if constexpr (internal::has_schema_name_v<U>) {
          const auto name = internal::get_schema_name<U>();
          if (!name.empty()) {
            const auto& key = parsing::definition_key<U, ProcessorsType>(name);
            if (_definitions->find(key) == _definitions->end()) {
              auto s = build_enum<U>();
              if constexpr (DocHooks::template kHasStructDoc<U>) {
                auto desc = DocHooks::template struct_doc<U>();
                if (!desc.empty()) {
                  s = parsing::schema::wrap_description(std::move(s),
                                                        std::move(desc));
                }
              }
              (*_definitions)[key] = std::move(s);
            }
            return Type{Type::Reference{name}};
          }
        }
        return build_enum<U>();
      }

    } else if constexpr (std::is_same_v<U, std::wstring> ||
                         std::is_same_v<U, std::string_view>) {
      return build<std::string>(_definitions);

    } else if constexpr (internal::is_commented_wrapper_v<U> &&
                         !internal::has_read_reflector<U> &&
                         !internal::has_write_reflector<U>) {
      return build<typename U::Type>(_definitions);

    } else if constexpr (std::is_pointer_v<U>) {
      return build<std::remove_cvref_t<std::remove_pointer_t<U>>>(_definitions);

    } else if constexpr (std::is_array_v<U> && std::extent_v<U> > 0) {
      return build<internal::to_std_array_t<U>>(_definitions);

    } else if constexpr (sd::is_atomic_v<U>) {
      return build<typename U::value_type>(_definitions);

    } else if constexpr (std::is_same_v<U, std::atomic_flag>) {
      return build<bool>(_definitions);

    } else if constexpr (internal::is_description_v<U> &&
                         !internal::has_read_reflector<U> &&
                         !internal::has_write_reflector<U>) {
      return parsing::schema::wrap_description(
          build<typename U::Type>(_definitions), typename U::Content().str());

    } else if constexpr (internal::is_deprecated_v<U> &&
                         !internal::has_read_reflector<U> &&
                         !internal::has_write_reflector<U>) {
      return parsing::schema::wrap_deprecated(
          build<typename U::Type>(_definitions),
          typename U::DeprecationMessage().str(),
          std::optional<std::string>(typename U::Content().str()));

    } else if constexpr (internal::is_value_wrapper_v<U> &&
                         !internal::has_read_reflector<U> &&
                         !internal::has_write_reflector<U>) {
      return build<typename U::Type>(_definitions);

    } else if constexpr (std::is_class_v<U> && std::is_aggregate_v<U>) {
      return make_reference<U>(_definitions);

    } else if constexpr (internal::is_literal<U>::value) {
      using LitInfo = wire::LiteralInfo<U>;
      std::vector<std::string> values;
      values.reserve(LitInfo::size);
      for (const auto name : LitInfo::names) {
        values.emplace_back(name);
      }
      return Type{Type::Literal{.values_ = std::move(values)}};

    } else if constexpr (internal::is_validator<U>::value) {
      return build_validated<U>(_definitions);

    } else if constexpr (std::is_same_v<U, Generic>) {
      static_assert(Pol.allow_generic,
                    "rfl::Generic is unsupported by this schema policy.");
      if constexpr (internal::variants_as_one_of_v<ProcessorsType>) {
        // rfl::Generic's alternatives overlap (1 is both an integer and a
        // number), so its schema stays anyOf even under VariantsAsOneOf.
        using StrippedP = internal::remove_variants_as_one_of_t<ProcessorsType>;
        return SchemaBuilder<Pol, StrippedP, Hook>::template build<Generic>(
            _definitions);
      } else {
        return make_reference<Generic>(_definitions);
      }

    } else if constexpr (internal::has_reflection_type_v<U> ||
                         internal::has_read_reflector<U> ||
                         internal::has_write_reflector<U> ||
                         internal::HasReadonlyNamedTuple<U>) {
      return make_reference<U>(_definitions);

    } else if constexpr (std::is_same_v<U, std::byte>) {
      static_assert(always_false_v<U>,
                    "std::byte is not directly serializable as an enum; use "
                    "rfl::Bytestring (std::vector<std::byte>) or specialize "
                    "rfl::Reflector<std::byte>.");
      return Type{};

    } else {
      static_assert(always_false_v<U>, "Unsupported type.");
      return Type{};
    }
  }

 private:
  template <class U>
  static Type build_validated(std::map<std::string, Type>* _definitions) {
    using ReflectionType = std::remove_cvref_t<typename U::ReflectionType>;
    using ValType = std::remove_cvref_t<typename U::ValidationType>;
    using HookTraits =
        parsing::schema::detail::ValidatorSchemaTypeTraits<ValType,
                                                           ReflectionType>;
    static_assert(
        HookTraits::count <= 1,
        "At most one validator in rfl::AllOf / rfl::Validator may define "
        "to_schema_type().");
    auto base_type = [&]() -> Type {
      if constexpr (HookTraits::count == 1) {
        return HookTraits::invoke(_definitions);
      } else {
        return build<ReflectionType>(_definitions);
      }
    }();
    return Type{Type::Validated{
        .type_ = Ref<Type>::make(std::move(base_type)),
        .validation_ = ValType::template to_schema<ReflectionType>()}};
  }

  struct FieldSchemaDecision {
    bool has_any_skip = false;
    bool emit_field = false;
    bool emit_extra = false;
    bool positional_null = false;
    bool emit_meta_default = false;
    bool is_required = false;

    constexpr bool same_emitted_schema(
        const FieldSchemaDecision& o) const noexcept {
      return emit_field == o.emit_field && emit_extra == o.emit_extra &&
             positional_null == o.positional_null &&
             emit_meta_default == o.emit_meta_default &&
             is_required == o.is_required;
    }
  };

  template <class Owner, bool HasView, class NamedTupleType, std::size_t I,
            class TagOwner, class... FieldTypes>
  static consteval FieldSchemaDecision resolve_field_schema_decision() noexcept {
    constexpr bool no_field_names =
        !Pol.force_field_names && internal::no_field_names_v<ProcessorsType>;
    constexpr bool all_required =
        Pol.all_required || internal::no_optionals_v<ProcessorsType>;
    using F = internal::nth_element_t<I, FieldTypes...>;
    using U = std::remove_cvref_t<typename F::Type>;
    using Rules = wire::Rules<U, ProcessorsType, all_required,
                              Pol.ignore_empty_containers>;
    constexpr bool meta_default =
        !std::is_void_v<Owner> &&
        wire::meta_default_at<Owner, NamedTupleType, I, ProcessorsType>();
    constexpr bool meta_skip_read =
        !std::is_void_v<Owner> &&
        wire::meta_skip_read_at<Owner, NamedTupleType, I, ProcessorsType>();
    constexpr bool meta_skip_write =
        !std::is_void_v<Owner> &&
        wire::meta_skip_write_at<Owner, NamedTupleType, I, ProcessorsType>();
    constexpr bool defaulted_tag =
        !std::is_void_v<TagOwner> &&
        internal::is_defaulted_tag_field_v<ProcessorsType, TagOwner, F::name_>;
    constexpr bool required_tag =
        !std::is_void_v<TagOwner> &&
        is_required_tag_field_v<ProcessorsType, TagOwner, F::name_>;
    constexpr bool eff_skip_read =
        Rules::skip_read || meta_skip_read ||
        (!std::is_void_v<Owner> &&
         wire::skip_input_at<Owner, NamedTupleType, I, ProcessorsType>());
    constexpr bool eff_skip_write = Rules::skip_write || meta_skip_write;
    constexpr bool omit =
        should_omit_field<Pol, eff_skip_read, eff_skip_write>();
    constexpr bool emit_field = !Rules::extra && (!omit || no_field_names);
    constexpr bool emit_extra = Rules::extra && !no_field_names && !omit;
    constexpr bool positional_null =
        emit_field && no_field_names &&
        Pol.direction == parsing::schema::DirectionMode::output &&
        eff_skip_write;
    using ChildProcs = strip_schema_tag_fields_t<ProcessorsType>;
    bool emit_meta_default = false;
    if constexpr (emit_field && !positional_null && Pol.emit_defaults &&
                  (meta_default || meta_skip_read) && !required_tag &&
                  !internal::is_default_val_v<U>) {
      if constexpr (HasView) {
        emit_meta_default = parsing::schema::detail::can_emit_default_node<
            U, ChildProcs, Hook>();
      } else if constexpr (std::is_default_constructible_v<U> &&
                           parsing::is_required<U, false>()) {
        emit_meta_default = parsing::schema::detail::can_emit_default_node<
            U, ChildProcs, Hook>();
      }
    }
    constexpr bool is_required =
        emit_field && !no_field_names &&
        (Pol.direction == parsing::schema::DirectionMode::output
             ? (!eff_skip_write && (all_required || !Rules::presence_optional))
             : (required_tag
                    ? !eff_skip_read
                    : (Rules::required && !eff_skip_read && !meta_default &&
                       !defaulted_tag)));
    return FieldSchemaDecision{
        .has_any_skip = eff_skip_read || eff_skip_write,
        .emit_field = emit_field,
        .emit_extra = emit_extra,
        .positional_null = positional_null,
        .emit_meta_default = emit_meta_default,
        .is_required = is_required,
    };
  }

  template <class Owner>
  static std::string append_tag_suffix(std::string _name) {
    if constexpr (internal::has_defaulted_tag_for_owner_v<ProcessorsType,
                                                          Owner>) {
      _name += "__default_tag_";
      parsing::append_encoded_discriminator(
          _name,
          internal::defaulted_tag_discriminator_v<ProcessorsType, Owner>);
    } else if constexpr (has_required_tag_for_owner_v<ProcessorsType, Owner>) {
      _name += "__required_tag_";
      parsing::append_encoded_discriminator(
          _name, required_tag_discriminator_v<ProcessorsType, Owner>);
    }
    return _name;
  }

  template <class Owner, class NT, internal::StringLiteral Disc>
  static consteval bool nt_has_optional_tag_field() noexcept {
    return []<class... FieldTypes>(
               std::type_identity<NamedTuple<FieldTypes...>>) consteval {
      return []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
        auto check_one = []<std::size_t I>() consteval -> bool {
          using F = internal::nth_element_t<I, FieldTypes...>;
          if constexpr (F::name_ == Disc) {
            constexpr auto dec = resolve_field_schema_decision<
                Owner, false, NT, I, Owner, FieldTypes...>();
            return dec.emit_field && !dec.is_required;
          } else {
            return false;
          }
        };
        return (false || ... || check_one.template operator()<Is>());
      }(std::make_index_sequence<sizeof...(FieldTypes)>{});
    }(std::type_identity<NT>{});
  }

  template <class Wrapped, internal::StringLiteral Disc>
  static consteval bool tag_field_needs_required_override() noexcept {
    if constexpr (SchemaOverride<Wrapped>::enabled) {
      return false;
    } else if constexpr (internal::is_named_tuple<Wrapped>::value) {
      return nt_has_optional_tag_field<Wrapped, Wrapped, Disc>();
    } else if constexpr (internal::HasReadonlyNamedTuple<Wrapped> &&
                         !internal::has_read_reflector<Wrapped> &&
                         !internal::has_write_reflector<Wrapped> &&
                         !internal::has_reflection_type_v<Wrapped>) {
      using NT = internal::readonly_named_tuple_t<Wrapped>;
      return nt_has_optional_tag_field<Wrapped, NT, Disc>();
    } else if constexpr (std::is_class_v<Wrapped> &&
                         std::is_aggregate_v<Wrapped> &&
                         !internal::has_read_reflector<Wrapped> &&
                         !internal::has_write_reflector<Wrapped> &&
                         !internal::has_reflection_type_v<Wrapped>) {
      using Rec = wire_record_t<Wrapped, ProcessorsType>;
      return nt_has_optional_tag_field<Wrapped, typename Rec::NamedTupleType,
                                       Disc>();
    } else {
      return internal::default_if_missing_v<ProcessorsType>;
    }
  }

  template <class NT>
  static Type build_standalone_named_tuple(
      std::map<std::string, Type>* _definitions) {
    const auto build_inline = [&]() {
      DocHooks::template assert_valid_docs<NT>();
      const auto doc_lookup = DocHooks::template make_lookup<NT>();
      // Pass Owner = NT to match NamedTupleParser::read/write, wire::Record<NT>,
      // and for_each_field<NT> (SIMP-138).
      auto s = build_named_tuple<NT, void, void, 0, NT>(
          _definitions, nullptr, doc_lookup, {});
      if constexpr (DocHooks::template kHasStructDoc<NT>) {
        auto desc = DocHooks::template struct_doc<NT>();
        if (!desc.empty()) {
          s = parsing::schema::wrap_description(std::move(s), std::move(desc));
        }
      }
      return s;
    };
    if constexpr (internal::has_schema_name_v<NT>) {
      const auto base_name = internal::get_schema_name<NT>();
      if (!base_name.empty()) {
        const auto name = append_tag_suffix<NT>(base_name);
        const auto& key = parsing::definition_key<NT, ProcessorsType>(name);
        if (_definitions->find(key) == _definitions->end()) {
          (*_definitions)[key] = Type{Type::Integer{}};
          (*_definitions)[key] = build_inline();
        }
        return Type{Type::Reference{name}};
      }
    }
    return build_inline();
  }

  template <class RoType, class NT>
  static consteval bool readonly_diverges_from_bare_nt() noexcept {
    // Evaluate both bare NT and RoType in the CURRENT SchemaBuilder under
    // TagOwner = RoType so shared suffixed definitions (TaggedUnion<NT> +
    // TaggedUnion<Readonly<NT>>) compare actual emitted decisions without
    // losing active DefaultedTagField markers (SIMP-150).
    return []<class... FieldTypes>(
               std::type_identity<NamedTuple<FieldTypes...>>) consteval {
      return []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
        return (false || ... ||
                !resolve_field_schema_decision<NT, false, NT, Is, RoType,
                                               FieldTypes...>()
                     .same_emitted_schema(
                         resolve_field_schema_decision<RoType, false, NT, Is,
                                                       RoType,
                                                       FieldTypes...>()));
      }(std::make_index_sequence<sizeof...(FieldTypes)>{});
    }(std::type_identity<NT>{});
  }

  template <class RoType>
  static Type build_readonly_named_tuple(
      std::map<std::string, Type>* _definitions) {
    using NT = internal::readonly_named_tuple_t<RoType>;
    constexpr bool kRoHasDirectDocs =
        DocHooks::template kHasReadonlyDirectDocs<RoType>;
    using DocOwner = std::conditional_t<kRoHasDirectDocs, RoType, NT>;
    const auto build_inline = [&]() {
      // Keep Owner = RoType regardless of DocPolicy so WireMetadata<Readonly>
      // and wire::skip_input<View> traits remain invariant under NoDocs
      // (SIMP-117(5) / SIMP-243).
      DocHooks::template assert_valid_docs<DocOwner>();
      const auto doc_lookup = DocHooks::template make_lookup<DocOwner>();
      auto s = build_named_tuple<RoType, void, void, 0, NT>(
          _definitions, nullptr, doc_lookup, {});
      if constexpr (DocHooks::template kHasStructDoc<DocOwner>) {
        auto desc = DocHooks::template struct_doc<DocOwner>();
        if (!desc.empty()) {
          s = parsing::schema::wrap_description(std::move(s), std::move(desc));
        }
      }
      return s;
    };
    if constexpr (internal::has_schema_name_v<RoType>) {
      const auto base_name = internal::get_schema_name<RoType>();
      if (!base_name.empty()) {
        const auto name = append_tag_suffix<RoType>(base_name);
        const auto& key = parsing::definition_key<RoType, ProcessorsType>(name);
        if (_definitions->find(key) == _definitions->end()) {
          (*_definitions)[key] = Type{Type::Integer{}};
          (*_definitions)[key] = build_inline();
        }
        return Type{Type::Reference{name}};
      }
    }
    if constexpr (internal::is_schema_readonly_v<RoType> &&
                  internal::has_schema_name_v<NT>) {
      const auto base_name = internal::get_schema_name<NT>();
      if (!base_name.empty()) {
        const auto name = append_tag_suffix<RoType>(base_name);
        // SIMP-127 / SIMP-135(5) / SIMP-136 / SIMP-140 / SIMP-150: Share NT's
        // private definition key when bare NT and Readonly<NT> emit the exact
        // same schema under the active Policy, Processors, and DocHooks. Split
        // onto an explicit private key for RoType whenever direct Readonly
        // docs, WireMetadata, or wire::skip_input<RoType> causes a
        // policy-visible divergence.
        constexpr bool kDiverges =
            kRoHasDirectDocs || readonly_diverges_from_bare_nt<RoType, NT>();
        std::string key;
        if constexpr (!kDiverges) {
          key = parsing::definition_key<NT, ProcessorsType>(name);
        } else {
          key = parsing::make_private_definition_key<RoType>(name);
        }
        if (_definitions->find(key) == _definitions->end()) {
          (*_definitions)[key] = Type{Type::Integer{}};
          (*_definitions)[key] = build_inline();
        }
        return Type{Type::Reference{name}};
      }
    }
    if constexpr (internal::is_schema_readonly_v<RoType>) {
      // Unnamed library `rfl::Readonly<T>` (`ReadonlyNamedTuple<...>`) stays
      // inline like `rfl::NamedTuple`, matching `resolved_schema_name` == ""
      // (SIMP-266 / Research P1-2).
      return build_inline();
    } else {
      // SIMP-243: Unnamed custom structural views (including alias-free and
      // self-recursive views) register a cycle-breaking placeholder in
      // _definitions and emit a named $ref.
      const auto base_name = parsing::make_type_name<RoType, ProcessorsType>();
      const std::string name = append_tag_suffix<RoType>(base_name);
      const auto& key = parsing::definition_key<RoType, ProcessorsType>(name);
      if (_definitions->find(key) == _definitions->end()) {
        (*_definitions)[key] = Type{Type::Integer{}};
        (*_definitions)[key] = build_inline();
      }
      return Type{Type::Reference{name}};
    }
  }

  template <class U>
  static Type build_basic_type() {
    if constexpr (std::is_same_v<U, bool>) {
      return Type{Type::Boolean{}};

    } else if constexpr (is_bounded_integer_v<U> &&
                         internal::integer_bounds_v<ProcessorsType> &&
                         !Pol.schemaful) {
      return Type{Type::BoundedInteger{
          .minimum_ = std::is_unsigned_v<U>
                          ? std::int64_t{0}
                          : static_cast<std::int64_t>(
                                (std::numeric_limits<U>::min)()),
          .maximum_ = static_cast<std::uint64_t>(
              (std::numeric_limits<U>::max)())}};

    } else if constexpr (std::is_same_v<U, std::int32_t>) {
      return Type{Type::Int32{}};

    } else if constexpr (std::is_same_v<U, std::int64_t>) {
      return Type{Type::Int64{}};

    } else if constexpr (std::is_same_v<U, std::uint32_t>) {
      return Type{Type::UInt32{}};

    } else if constexpr (std::is_same_v<U, std::uint64_t>) {
      return Type{Type::UInt64{}};

    } else if constexpr (std::is_integral_v<U>) {
      return Type{Type::Integer{}};

    } else if constexpr (std::is_same_v<U, float>) {
      return Type{Type::Float{}};

    } else if constexpr (std::is_floating_point_v<U>) {
      return Type{Type::Double{}};

    } else if constexpr (std::is_same_v<U, std::string>) {
      return Type{Type::String{}};

    } else {
      static_assert(always_false_v<U>, "Unsupported basic type.");
      return Type{};
    }
  }

  template <class BitsetType>
  static Type build_bitset(std::map<std::string, Type>* _definitions) {
    return [&]<std::size_t N>(std::type_identity<std::bitset<N>>) -> Type {
      if constexpr (Pol.bitset_mode == parsing::schema::BitsetMode::bytestring) {
        return build<Bytestring>(_definitions);
      } else {
        // Unlike $, the final assertion also rejects a trailing newline.
        return Type{Type::Validated{
            .type_ = Ref<Type>::make(Type{Type::String{}}),
            .validation_ = ValidationType{ValidationType::Regex{
                "^[01]{" + std::to_string(N) + "}(?![\\s\\S])"}}}};
      }
    }(std::type_identity<BitsetType>{});
  }

  template <class U>
  static Type build_enum() {
    using EnumInfo = wire::Enum<U>;
    if constexpr (internal::underlying_enums_v<ProcessorsType> ||
                  Pol.schemaful) {
      return Type{Type::Integer{}};
    } else if constexpr (EnumInfo::is_flag) {
      return Type{Type::String{}};
    } else if constexpr (config::enum_descriptions<U>::has_descriptions) {
      auto described = Type::DescribedLiteral{};
      if constexpr (internal::has_custom_enum_names_v<U, ProcessorsType>) {
        for (const auto& [wire_name, value] :
             internal::get_cached_unique_enum_wire_names_with_transform<
                 U, internal::enum_name_transform_v<ProcessorsType>>()) {
          const auto desc = config::enum_descriptions<U>::get(value);
          described.values_.push_back(
              Type::DescribedLiteral::ValueWithDescription{
                  .value_ = wire_name, .description_ = std::string(desc)});
        }
      } else {
        described.values_.reserve(EnumInfo::size);
        for (std::size_t i = 0; i < EnumInfo::size; ++i) {
          const auto desc =
              config::enum_descriptions<U>::get(EnumInfo::values[i]);
          described.values_.push_back(
              Type::DescribedLiteral::ValueWithDescription{
                  .value_ = std::string(EnumInfo::names[i]),
                  .description_ = std::string(desc)});
        }
      }
      return Type{std::move(described)};
    } else if constexpr (internal::has_custom_enum_names_v<U, ProcessorsType>) {
      const auto& unique =
          internal::get_cached_unique_enum_wire_names_with_transform<
              U, internal::enum_name_transform_v<ProcessorsType>>();
      std::vector<std::string> values;
      values.reserve(unique.size());
      for (const auto& [wire_name, _] : unique) {
        values.push_back(wire_name);
      }
      return Type{Type::Literal{.values_ = std::move(values)}};
    } else {
      std::vector<std::string> values;
      values.reserve(EnumInfo::size);
      for (std::size_t i = 0; i < EnumInfo::size; ++i) {
        values.emplace_back(EnumInfo::names[i]);
      }
      return Type{Type::Literal{.values_ = std::move(values)}};
    }
  }

  template <class TupleType>
  static Type build_tuple(std::map<std::string, Type>* _definitions) {
    constexpr std::size_t n = rfl::tuple_size_v<TupleType>;
    std::vector<Type> types;
    types.reserve(n);
    [&]<std::size_t... Is>(std::index_sequence<Is...>) {
      (types.emplace_back(build<rfl::tuple_element_t<Is, TupleType>>(
           _definitions)),
       ...);
    }(std::make_index_sequence<n>{});
    return Type{Type::Tuple{.types_ = std::move(types)}};
  }

  template <class... AlternativeTypes>
  static Type build_variant_alts(std::map<std::string, Type>* _definitions) {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      std::vector<Type> types;
      types.reserve(sizeof...(AlternativeTypes));
      (types.emplace_back(
           build_named_tuple<void, void, void, 0,
                             NamedTuple<std::remove_cvref_t<AlternativeTypes>>>(
               _definitions, nullptr, {}, {})),
       ...);
      return Type{Type::AnyOf{
          .types_ = std::move(types),
          .mutually_exclusive_ = internal::variants_as_one_of_v<ProcessorsType>}};

    } else if constexpr (!Pol.schemaful &&
                         (internal::add_tags_to_variants_v<ProcessorsType> ||
                          internal::add_namespaced_tags_to_variants_v<
                              ProcessorsType>)) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      return build_variant_alts<parsing::VariantAlternativeWrapper<
          AlternativeTypes, remove_namespaces>...>(_definitions);

    } else {
      std::vector<Type> types;
      types.reserve(sizeof...(AlternativeTypes));
      (types.emplace_back(build<AlternativeTypes>(_definitions)), ...);
      return Type{Type::AnyOf{
          .types_ = std::move(types),
          .mutually_exclusive_ = internal::variants_as_one_of_v<ProcessorsType>}};
    }
  }

  template <class VariantType>
  static Type build_std_variant(std::map<std::string, Type>* _definitions) {
    return [&]<class... Alts>(std::type_identity<std::variant<Alts...>>) {
      return build_variant_alts<Alts...>(_definitions);
    }(std::type_identity<VariantType>{});
  }

  template <class VariantType>
  static Type build_rfl_variant(std::map<std::string, Type>* _definitions) {
    return [&]<class... Alts>(std::type_identity<Variant<Alts...>>) {
      return build_variant_alts<Alts...>(_definitions);
    }(std::type_identity<VariantType>{});
  }

  template <class TaggedUnionType>
  static Type build_tagged_union(std::map<std::string, Type>* _definitions) {
    return [&]<internal::StringLiteral Disc, class... Alts>(
               std::type_identity<TaggedUnion<Disc, Alts...>>) -> Type {
      using TagInfo = wire::TaggedUnionInfo<TaggedUnion<Disc, Alts...>>;
      static_assert(
          internal::default_tag_count_v<ProcessorsType, Disc> <= 1,
          "Duplicate rfl::DefaultTag processors for the same discriminator "
          "are not allowed.");
      if constexpr (internal::has_default_tag_v<ProcessorsType, Disc>) {
        static_assert(
            !internal::no_field_names_v<ProcessorsType>,
            "rfl::DefaultTag cannot be combined with rfl::NoFieldNames.");
        constexpr auto kDefTag =
            internal::default_tag_literal_v<ProcessorsType, Disc>;
        constexpr bool kDefTagMatches = [&]() consteval {
          for (const auto& e : TagInfo::entries) {
            if (e.name == kDefTag.string_view()) {
              return true;
            }
          }
          return false;
        }();
        static_assert(
            kDefTagMatches,
            "rfl::DefaultTag value does not match any alternative tag in "
            "rfl::TaggedUnion.");
      }
      if constexpr (Pol.schemaful) {
        return build_variant_alts<Alts...>(_definitions);
      } else {
        std::vector<Type> types;
        types.reserve(TagInfo::num_alternatives);
        const auto build_alt = [&]<class Alt>() {
          using Wrapped =
              parsing::tagged_union_wrapper_no_ptr_t<
                  wrap_tagged_union_alt_t<Disc, Alt>>;
          if constexpr (internal::has_default_tag_v<ProcessorsType, Disc> &&
                        Pol.direction !=
                            parsing::schema::DirectionMode::output) {
            constexpr auto kDefTag =
                internal::default_tag_literal_v<ProcessorsType, Disc>;
            using AltTag = std::remove_cvref_t<internal::tag_t<Disc, Alt>>;
            if constexpr (AltTag::template contains<kDefTag>()) {
              using AugP = internal::add_defaulted_tag_field_t<
                  ProcessorsType, Wrapped, Disc, kDefTag>;
              types.emplace_back(
                  SchemaBuilder<Pol, AugP, Hook>::template build<Wrapped>(
                      _definitions));
              return;
            } else if constexpr (tag_field_needs_required_override<Wrapped,
                                                                   Disc>()) {
              // SIMP-269: Keep discriminator required on every non-selected
              // alternative so `{}` matches only the defaulted branch in oneOf.
              using ReqP =
                  add_required_tag_field_t<ProcessorsType, Wrapped, Disc>;
              types.emplace_back(
                  SchemaBuilder<Pol, ReqP, Hook>::template build<Wrapped>(
                      _definitions));
              return;
            }
          }
          types.emplace_back(build<Wrapped>(_definitions));
        };
        (build_alt.template operator()<Alts>(), ...);
        return Type{Type::AnyOf{.types_ = std::move(types),
                                .mutually_exclusive_ = true}};
      }
    }(std::type_identity<TaggedUnionType>{});
  }

  template <class U>
  static Type make_reference(std::map<std::string, Type>* _definitions) {
    // SIMP-243: Reflector / ReflectionType retain higher precedence than
    // HasReadonlyNamedTuple structural views.
    if constexpr (!internal::has_read_reflector<U> &&
                  !internal::has_write_reflector<U> &&
                  !internal::has_reflection_type_v<U> &&
                  internal::HasReadonlyNamedTuple<U>) {
      return build_readonly_named_tuple<U>(_definitions);
    } else {
      const auto base_name = parsing::make_type_name<U, ProcessorsType>();
      const std::string name = append_tag_suffix<U>(base_name);
      const auto& key = parsing::definition_key<U, ProcessorsType>(name);

      if (_definitions->find(key) == _definitions->end()) {
        // Placeholder breaks cycles in self- or mutually-recursive schemas.
        (*_definitions)[key] = Type{Type::Integer{}};

        using MetaType = internal::metadata_target_t<U>;

        if constexpr (Pol.direction == parsing::schema::DirectionMode::output &&
                      internal::has_write_reflector<U>) {
          using Output = std::remove_cvref_t<typename Reflector<U>::ReflType>;
          (*_definitions)[key] = build<Output>(_definitions);
        } else if constexpr (internal::has_read_reflector<U>) {
          using Input = std::remove_cvref_t<typename Reflector<U>::ReflType>;
          (*_definitions)[key] = build<Input>(_definitions);
        } else if constexpr (internal::has_write_reflector<U>) {
          using Output = std::remove_cvref_t<typename Reflector<U>::ReflType>;
          (*_definitions)[key] = build<Output>(_definitions);
        } else if constexpr (internal::has_reflection_type_v<U>) {
          using Input = std::remove_cvref_t<typename U::ReflectionType>;
          (*_definitions)[key] = build<Input>(_definitions);
        } else {
          using Rec = wire_record_t<U, ProcessorsType>;
          using NamedTupleType = typename Rec::NamedTupleType;
          using DefaultsType = parsing::tagged_union_wrapper_no_ptr_t<U>;

          constexpr bool kHasDirectDocs =
              DocHooks::template kHasDirectDocs<MetaType>;
          constexpr bool kHasFlattenDocs =
              DocHooks::template kHasFlattenDocs<MetaType>;
          using FlattenOwner =
              std::conditional_t<kHasFlattenDocs, MetaType, void>;

          using Bindings =
              wire::BindingProjection<U, NamedTupleType, ProcessorsType>;
          internal::FieldDocLookup doc_lookup;
          std::span<const std::string_view> raw_names_span;
          if constexpr (kHasDirectDocs) {
            DocHooks::template assert_valid_docs<MetaType>();
            doc_lookup = DocHooks::template make_lookup<MetaType>();
          }
          if constexpr (kHasDirectDocs || kHasFlattenDocs) {
            if constexpr (!internal::all_marker_processors_v<ProcessorsType> ||
                          internal::metadata_has_field_renames_v<MetaType>) {
              if constexpr (Bindings::size > 0U) {
                raw_names_span = Bindings::raw_names;
              }
            }
          }
          constexpr std::size_t kFieldOffset = Bindings::field_offset;

          using EffectiveMeta = internal::effective_meta_target_t<U>;
          constexpr bool kNeedSchemaDefaults =
              Pol.emit_defaults &&
              (internal::has_default_val_v<U> ||
               ((internal::effective_struct_default_if_missing_v<U> ||
                 internal::metadata_has_field_defaults_v<EffectiveMeta> ||
                 internal::metadata_has_field_skip_read_v<EffectiveMeta>) &&
                std::is_default_constructible_v<DefaultsType>));
          if constexpr (kNeedSchemaDefaults) {
            static_assert(
                requires { DefaultsType{}; },
                "A struct with rfl::DefaultVal fields must be "
                "default-constructible, because the default values "
                "come from a default-constructed instance.");
            auto defaults = DefaultsType{};
            auto view = ProcessorsType::template process<DefaultsType>(
                to_view(defaults));
            (*_definitions)[key] =
                build_named_tuple<U, decltype(view), FlattenOwner, kFieldOffset,
                                  NamedTupleType>(_definitions, &view,
                                                  doc_lookup, raw_names_span);
          } else {
            (*_definitions)[key] =
                build_named_tuple<U, void, FlattenOwner, kFieldOffset,
                                  NamedTupleType>(_definitions, nullptr,
                                                  doc_lookup, raw_names_span);
          }
        }

        if constexpr (DocHooks::template kHasStructDoc<MetaType>) {
          auto desc = DocHooks::template struct_doc<MetaType>();
          if (!desc.empty()) {
            (*_definitions)[key] = parsing::schema::wrap_description(
                std::move((*_definitions)[key]), std::move(desc));
          }
        }
      }
      return Type{Type::Reference{name}};
    }
  }

  // SIMP-162/166: Private helper invoked only inside default-emission branches
  // so `emit_defaults=false` never instantiates default conversion machinery,
  // and non-Literal inner types short-circuit via `internal::is_literal<Inner>`.
  template <class Owner, class F>
  static std::optional<Generic> make_defaulted_tag_generic() {
    if constexpr (!std::is_void_v<Owner> &&
                  Pol.direction != parsing::schema::DirectionMode::output &&
                  internal::is_defaulted_tag_field_v<ProcessorsType, Owner,
                                                     F::name_>) {
      using U = std::remove_cvref_t<typename F::Type>;
      using Inner = typename internal::UnwrapField<U>::Inner;
      if constexpr (internal::is_literal<Inner>::value) {
        using ChildProcs = strip_schema_tag_fields_t<ProcessorsType>;
        constexpr auto tag_val =
            internal::defaulted_tag_value_v<ProcessorsType, Owner, F::name_>;
        if constexpr (Inner::template contains<tag_val>() &&
                      std::is_constructible_v<U, Inner>) {
          return parsing::schema::default_to_generic<ChildProcs, Pol>(
              Inner::template from_name<tag_val>());
        }
      }
    }
    return std::nullopt;
  }

  template <class Owner, class View, class FlattenOwner,
            std::size_t _flatten_offset, class NamedTupleType, std::size_t I,
            class SchemaType, class... FieldTypes>
  static void add_named_tuple_field(
      std::map<std::string, Type>* _definitions, SchemaType* _schema,
      View* _view, const internal::FieldDocLookup& _doc_lookup,
      const std::span<const std::string_view> _raw_names) {
    constexpr bool no_field_names =
        !Pol.force_field_names && internal::no_field_names_v<ProcessorsType>;
    using F = internal::nth_element_t<I, FieldTypes...>;
    using U = std::remove_cvref_t<typename F::Type>;
    constexpr auto dec = resolve_field_schema_decision<
        Owner, !std::is_same_v<View, void>, NamedTupleType, I, Owner,
        FieldTypes...>();
    static_assert(
        Pol.allow_skip || !dec.has_any_skip,
        "rfl::Skip / WireMetadata skip_read / skip_write / wire::skip_input "
        "is unsupported by this schema policy.");

    if constexpr (dec.emit_field) {
      // Strip top-level DefaultedTagField / RequiredTagField markers on field
      // descent so self-recursive alternatives keep child rules scoped
      // (SIMP-110 / SIMP-117(2) / SIMP-269).
      using ChildProcs = strip_schema_tag_fields_t<ProcessorsType>;
      auto s = [&]() {
        if constexpr (dec.positional_null) {
          return Type{Type::Null{}};
        } else {
          return SchemaBuilder<Pol, ChildProcs, Hook>::template build<U>(
              _definitions);
        }
      }();
      if constexpr (Pol.emit_defaults && !dec.positional_null &&
                    !std::is_same_v<View, void> &&
                    parsing::schema::detail::can_emit_default<
                        U, ChildProcs, Hook>()) {
        if (auto tag_def = make_defaulted_tag_generic<Owner, F>();
            tag_def.has_value()) {
          parsing::schema::set_default_value(std::move(*tag_def), &s);
        } else if (_view != nullptr) {
          parsing::schema::set_default_value(
              parsing::schema::default_to_generic<ChildProcs, Pol>(
                  internal::get_default_val(*rfl::get<I>(*_view)).get()),
              &s);
        }
      } else if constexpr (dec.emit_meta_default) {
        std::optional<Generic> def_val =
            make_defaulted_tag_generic<Owner, F>();
        if (!def_val.has_value()) {
          if constexpr (!std::is_same_v<View, void>) {
            using SlotT = std::remove_cvref_t<decltype(rfl::get<I>(*_view))>;
            if constexpr (std::is_pointer_v<SlotT>) {
              if (_view != nullptr && rfl::get<I>(*_view) != nullptr) {
                const auto& val = *rfl::get<I>(*_view);
                if constexpr (parsing::is_required<U, false>()) {
                  def_val =
                      parsing::schema::default_to_generic<ChildProcs, Pol>(val);
                } else {
                  def_val = parsing::schema::default_to_generic_if_non_empty<
                      ChildProcs, Pol>(val);
                }
              }
            }
          } else {
            def_val = parsing::schema::default_to_generic<ChildProcs, Pol>(U{});
          }
        }
        if (def_val.has_value()) {
          s = parsing::schema::wrap_default_val(std::move(s),
                                                std::move(def_val));
        }
      }

      constexpr bool kHasFlattenFallback =
          ProcessorsType::preserves_bindings &&
          !std::is_void_v<FlattenOwner> && I >= _flatten_offset;
      if (_doc_lookup.has_any_docs() || kHasFlattenFallback) {
        const auto raw_name =
            I < _raw_names.size() ? _raw_names[I] : std::string_view{};
        auto doc =
            DocHooks::resolve_from_lookup(_doc_lookup, F::name(), raw_name);
        if constexpr (!std::is_void_v<Owner>) {
          if (!doc.has_value() || doc->description.empty() ||
              doc->deprecation_message.empty()) {
            const auto alias = DocHooks::template field_raw_alias_for<
                internal::metadata_target_t<Owner>>(
                I, _flatten_offset, ProcessorsType::preserves_bindings,
                F::name(), raw_name, _doc_lookup.wire_meta,
                _doc_lookup.legacy_meta);
            if (!alias.empty()) {
              const auto alias_doc =
                  DocHooks::resolve_from_lookup(_doc_lookup, F::name(), alias);
              doc = DocHooks::merge_fallback(doc, alias_doc);
            }
          }
        }
        if constexpr (kHasFlattenFallback) {
          if (!doc.has_value() || doc->description.empty() ||
              doc->deprecation_message.empty()) {
            const auto sub_doc = DocHooks::template resolve_flattened_doc<
                FlattenOwner, I - _flatten_offset>(F::name(), raw_name);
            doc = DocHooks::merge_fallback(doc, sub_doc);
          }
        }
        if (doc.has_value() &&
            (!doc->description.empty() || !doc->deprecation_message.empty())) {
          parsing::schema::apply_field_doc(&s, doc->description,
                                           doc->deprecation_message);
        }
      }

      if constexpr (no_field_names) {
        _schema->types_.emplace_back(std::move(s));
      } else {
        _schema->types_.insert(std::string(F::name()), std::move(s));
        if constexpr (dec.is_required) {
          _schema->required_.emplace_back(F::name());
        }
      }
    }
  }

  template <class Owner, class View, class FlattenOwner,
            std::size_t _flatten_offset, class... FieldTypes>
  static Type build_named_tuple_impl(
      std::map<std::string, Type>* _definitions, View* _view,
      const internal::FieldDocLookup& _doc_lookup,
      const std::span<const std::string_view> _raw_names) {
    constexpr bool no_field_names =
        !Pol.force_field_names && internal::no_field_names_v<ProcessorsType>;
    using NT = NamedTuple<FieldTypes...>;

    static_assert(NT::pos_extra_fields() == -1 || !no_field_names,
                  "You cannot use the rfl::NoFieldNames processor if you are "
                  "including rfl::ExtraFields.");

    using SchemaType =
        std::conditional_t<no_field_names, Type::Tuple, Type::Object>;
    SchemaType schema;

    constexpr std::size_t n = sizeof...(FieldTypes);
    if constexpr (n > 0) {
      schema.types_.reserve(n);
    } else if constexpr (!std::is_void_v<Owner>) {
      using EffectiveMeta = internal::effective_meta_target_t<Owner>;
      if constexpr (internal::metadata_needs_wire_processing_v<EffectiveMeta>) {
        (void)wire::meta_any_default_or_skip_read_v<Owner, NT, ProcessorsType>;
      }
    }

    [&]<std::size_t... Is>(std::index_sequence<Is...>) {
      (add_named_tuple_field<Owner, View, FlattenOwner, _flatten_offset, NT, Is,
                             SchemaType, FieldTypes...>(
           _definitions, &schema, _view, _doc_lookup, _raw_names),
       ...);
    }(std::make_index_sequence<n>{});

    if constexpr (!no_field_names) {
      if constexpr (NT::pos_extra_fields() != -1) {
        constexpr std::size_t extra_idx =
            static_cast<std::size_t>(NT::pos_extra_fields());
        using F = internal::nth_element_t<extra_idx, FieldTypes...>;
        using RawFieldT = std::remove_cvref_t<typename F::Type>;
        constexpr auto extra_dec = resolve_field_schema_decision<
            Owner, !std::is_same_v<View, void>, NT, extra_idx, Owner,
            FieldTypes...>();
        if constexpr (extra_dec.emit_extra) {
          using ExtraFieldsType = typename internal::UnwrapField<
              std::remove_pointer_t<RawFieldT>>::Inner;
          using U = std::remove_cvref_t<typename ExtraFieldsType::Type>;
          using ChildProcs = strip_schema_tag_fields_t<ProcessorsType>;
          schema.additional_properties_ = std::make_shared<Type>(
              SchemaBuilder<Pol, ChildProcs, Hook>::template build<U>(
                  _definitions));
        } else if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
          schema.additional_properties_ = false;
        }
      } else if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
        schema.additional_properties_ = false;
      }
    }

    return Type{std::move(schema)};
  }

  template <class Owner, class View, class FlattenOwner,
            std::size_t _flatten_offset, class NamedTupleType>
  static Type build_named_tuple(
      std::map<std::string, Type>* _definitions, View* _view,
      const internal::FieldDocLookup& _doc_lookup = {},
      const std::span<const std::string_view> _raw_names = {}) {
    return [&]<class... FieldTypes>(
               std::type_identity<NamedTuple<FieldTypes...>>) -> Type {
      return build_named_tuple_impl<Owner, View, FlattenOwner, _flatten_offset,
                                    FieldTypes...>(_definitions, _view,
                                                   _doc_lookup, _raw_names);
    }(std::type_identity<NamedTupleType>{});
  }

 public:
  template <class Owner, class View, class NamedTupleType>
  static Type build_named_tuple(std::map<std::string, Type>* _definitions,
                                View* _view) {
    return build_named_tuple<Owner, View, void, 0, NamedTupleType>(
        _definitions, _view, {}, {});
  }
};

}  // namespace detail

/// Codec-free schema generator parameterized by an explicit `Policy` NTTP.
/// Instantiates zero Reader, Writer, or Parser templates and works cleanly
/// under `-DREFLECTCPP_JSON=OFF`.
template <parsing::schema::Policy Pol, class T, class... Ps>
parsing::schema::Definition make_with_policy() {
  std::map<std::string, parsing::schema::Type> definitions;
  auto root =
      detail::SchemaBuilder<Pol, Processors<Ps...>>::template build<T>(
          &definitions);
  parsing::schema::finalize_definition_names(definitions);
  return parsing::schema::Definition{.root_ = std::move(root),
                                     .definitions_ = std::move(definitions)};
}

/// Primary codec-free schema generator using `kDefaultPolicy`.
/// Instantiates zero Reader, Writer, or Parser templates and works cleanly
/// under `-DREFLECTCPP_JSON=OFF`.
template <class T, class... Ps>
parsing::schema::Definition make() {
  return make_with_policy<parsing::schema::kDefaultPolicy, T, Ps...>();
}

}  // namespace rfl::schema

#endif
