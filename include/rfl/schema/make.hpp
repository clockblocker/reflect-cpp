#ifndef RFL_SCHEMA_MAKE_HPP_
#define RFL_SCHEMA_MAKE_HPP_

#include <bitset>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Generic.hpp"
#include "../NamedTuple.hpp"
#include "../Processors.hpp"
#include "../Ref.hpp"
#include "../SchemaOverride.hpp"
#include "../TaggedUnion.hpp"
#include "../Variant.hpp"
#include "../always_false.hpp"
#include "../config.hpp"
#include "../internal/add_tags_to_variants_v.hpp"
#include "../internal/all_fields.hpp"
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
#include "../parsing/schema/default_to_generic.hpp"
#include "../parsing/ParserExpected.hpp"
#include "../parsing/ParserResult.hpp"
#include "../parsing/tagged_union_wrapper_no_ptr.hpp"
#include "../to_view.hpp"
#include "../wire.hpp"

namespace rfl::schema {

namespace detail {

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
      return build_named_tuple<U, void, U>(_definitions, nullptr);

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
          typename U::DeprecationMessage().str(), typename U::Content().str());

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
      using ReflectionType = std::remove_cvref_t<typename U::ReflectionType>;
      using ValType = std::remove_cvref_t<typename U::ValidationType>;
      return Type{Type::Validated{
          .type_ = Ref<Type>::make(build<ReflectionType>(_definitions)),
          .validation_ = ValType::template to_schema<ReflectionType>()}};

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
      described.values_.reserve(EnumInfo::size);
      for (std::size_t i = 0; i < EnumInfo::size; ++i) {
        const auto desc =
            config::enum_descriptions<U>::get(EnumInfo::values[i]);
        described.values_.push_back(
            Type::DescribedLiteral::ValueWithDescription{
                .value_ = std::string(EnumInfo::names[i]),
                .description_ = std::string(desc)});
      }
      return Type{std::move(described)};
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
           build_named_tuple<void, void,
                             NamedTuple<std::remove_cvref_t<AlternativeTypes>>>(
               _definitions, nullptr)),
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
      if constexpr (Pol.schemaful) {
        return build_variant_alts<Alts...>(_definitions);
      } else {
        std::vector<Type> types;
        types.reserve(TagInfo::num_alternatives);
        (types.emplace_back(
             build<parsing::tagged_union_wrapper_no_ptr_t<
                 wrap_tagged_union_alt_t<Disc, Alts>>>(_definitions)),
         ...);
        return Type{Type::AnyOf{.types_ = std::move(types),
                                .mutually_exclusive_ = true}};
      }
    }(std::type_identity<TaggedUnionType>{});
  }

  template <class U>
  static Type make_reference(std::map<std::string, Type>* _definitions) {
    const auto name = parsing::make_type_name<U>();

    if (_definitions->find(name) == _definitions->end()) {
      // Placeholder breaks cycles in self- or mutually-recursive schemas.
      (*_definitions)[name] = Type{Type::Integer{}};

      if constexpr (Pol.direction == parsing::schema::DirectionMode::output &&
                    internal::has_write_reflector<U>) {
        using Output = std::remove_cvref_t<typename Reflector<U>::ReflType>;
        (*_definitions)[name] = build<Output>(_definitions);
      } else if constexpr (internal::has_read_reflector<U>) {
        using Input = std::remove_cvref_t<typename Reflector<U>::ReflType>;
        (*_definitions)[name] = build<Input>(_definitions);
      } else if constexpr (internal::has_write_reflector<U>) {
        using Output = std::remove_cvref_t<typename Reflector<U>::ReflType>;
        (*_definitions)[name] = build<Output>(_definitions);
      } else if constexpr (internal::has_reflection_type_v<U>) {
        using Input = std::remove_cvref_t<typename U::ReflectionType>;
        (*_definitions)[name] = build<Input>(_definitions);
      } else if constexpr (internal::HasReadonlyNamedTuple<U>) {
        using NamedTupleType = internal::readonly_named_tuple_t<U>;
        (*_definitions)[name] =
            build_named_tuple<U, void, NamedTupleType>(_definitions, nullptr);
      } else {
        using Rec = wire_record_t<U, ProcessorsType>;
        using NamedTupleType = typename Rec::NamedTupleType;
        using DefaultsType = parsing::tagged_union_wrapper_no_ptr_t<U>;
        if constexpr (Pol.emit_defaults && internal::has_default_val_v<U>) {
          static_assert(
              requires { DefaultsType{}; },
              "A struct with rfl::DefaultVal fields must be "
              "default-constructible, because the default values "
              "come from a default-constructed instance.");
          auto defaults = DefaultsType{};
          auto view =
              ProcessorsType::template process<DefaultsType>(to_view(defaults));
          (*_definitions)[name] =
              build_named_tuple<U, decltype(view), NamedTupleType>(_definitions,
                                                                   &view);
        } else {
          (*_definitions)[name] =
              build_named_tuple<U, void, NamedTupleType>(_definitions, nullptr);
        }
      }
    }
    return Type{Type::Reference{name}};
  }

  template <class Owner, class View, std::size_t I, class SchemaType,
            class... FieldTypes>
  static void add_named_tuple_field(std::map<std::string, Type>* _definitions,
                                    SchemaType* _schema, View* _view) {
    constexpr bool no_field_names =
        !Pol.force_field_names && internal::no_field_names_v<ProcessorsType>;
    constexpr bool all_required =
        Pol.all_required || internal::no_optionals_v<ProcessorsType>;
    using F = internal::nth_element_t<I, FieldTypes...>;
    using U = std::remove_cvref_t<typename F::Type>;
    using Rules = wire::Rules<U, ProcessorsType, all_required,
                              Pol.ignore_empty_containers>;
    constexpr bool skip_read =
        Rules::skip_read ||
        (!std::is_same_v<Owner, void> &&
         wire::skip_input_at<Owner, NamedTuple<FieldTypes...>, I,
                             ProcessorsType>());
    constexpr bool skip_write = Rules::skip_write;
    static_assert(
        Pol.allow_skip || !(skip_read || skip_write),
        "rfl::Skip is unsupported by this schema policy.");
    constexpr bool omit_field =
        should_omit_field<Pol, skip_read, skip_write>();

    if constexpr (!Rules::extra && (!omit_field || no_field_names)) {
      auto s = [&]() {
        if constexpr (no_field_names &&
                      Pol.direction == parsing::schema::DirectionMode::output &&
                      skip_write) {
          return Type{Type::Null{}};
        } else {
          return build<U>(_definitions);
        }
      }();
      if constexpr (Pol.emit_defaults && !std::is_same_v<View, void> &&
                    parsing::schema::detail::can_emit_default<
                        U, ProcessorsType, Hook>()) {
        parsing::schema::set_default_value(
            parsing::schema::default_to_generic<ProcessorsType, Pol>(
                internal::get_default_val(*rfl::get<I>(*_view)).get()),
            &s);
      }
      if constexpr (no_field_names) {
        _schema->types_.emplace_back(std::move(s));
      } else {
        _schema->types_.insert(std::string(F::name()), std::move(s));
        constexpr bool is_req = []() consteval {
          if constexpr (Pol.direction ==
                        parsing::schema::DirectionMode::output) {
            return !Rules::extra && !skip_write &&
                   (all_required || !Rules::presence_optional);
          } else {
            return Rules::required && !skip_read;
          }
        }();
        if constexpr (is_req) {
          _schema->required_.emplace_back(F::name());
        }
      }
    }
  }

  template <class Owner, class View, class... FieldTypes>
  static Type build_named_tuple_impl(std::map<std::string, Type>* _definitions,
                                     View* _view) {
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
    }

    [&]<std::size_t... Is>(std::index_sequence<Is...>) {
      (add_named_tuple_field<Owner, View, Is, SchemaType, FieldTypes...>(
           _definitions, &schema, _view),
       ...);
    }(std::make_index_sequence<n>{});

    if constexpr (!no_field_names) {
      if constexpr (NT::pos_extra_fields() != -1) {
        constexpr std::size_t extra_idx =
            static_cast<std::size_t>(NT::pos_extra_fields());
        using F = internal::nth_element_t<extra_idx, FieldTypes...>;
        using RawFieldT = std::remove_cvref_t<typename F::Type>;
        constexpr bool all_required =
            Pol.all_required || internal::no_optionals_v<ProcessorsType>;
        using ExtraRules = wire::Rules<RawFieldT, ProcessorsType, all_required,
                                       Pol.ignore_empty_containers>;
        constexpr bool skip_extra_read =
            ExtraRules::skip_read ||
            (!std::is_same_v<Owner, void> &&
             wire::skip_input_at<Owner, NT, extra_idx, ProcessorsType>());
        constexpr bool omit_extra =
            should_omit_field<Pol, skip_extra_read, ExtraRules::skip_write>();
        if constexpr (!omit_extra) {
          using ExtraFieldsType = typename internal::UnwrapField<
              std::remove_pointer_t<RawFieldT>>::Inner;
          using U = std::remove_cvref_t<typename ExtraFieldsType::Type>;
          schema.additional_properties_ =
              std::make_shared<Type>(build<U>(_definitions));
        } else if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
          schema.additional_properties_ = false;
        }
      } else if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
        schema.additional_properties_ = false;
      }
    }

    return Type{std::move(schema)};
  }

 public:
  template <class Owner, class View, class NamedTupleType>
  static Type build_named_tuple(std::map<std::string, Type>* _definitions,
                                View* _view) {
    return [&]<class... FieldTypes>(
               std::type_identity<NamedTuple<FieldTypes...>>) -> Type {
      return build_named_tuple_impl<Owner, View, FieldTypes...>(_definitions,
                                                                _view);
    }(std::type_identity<NamedTupleType>{});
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
