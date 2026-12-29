#ifndef RFL_PARSING_DETAIL_VARIANT_PARSER_HPP_
#define RFL_PARSING_DETAIL_VARIANT_PARSER_HPP_

#include <cstddef>
#include <type_traits>
#include <utility>

#include "../../NamedTuple.hpp"
#include "../../Result.hpp"
#include "../../Variant.hpp"
#include "../../internal/add_tags_to_variants_v.hpp"
#include "../../internal/all_fields.hpp"
#include "../../internal/to_ptr_field.hpp"
#include "../../visit.hpp"
#include "../FieldVariantParser.hpp"
#include "../Parent.hpp"
#include "../Parser_base.hpp"
#include "../VariantAlternativeWrapper.hpp"
#include "../schemaful/IsSchemafulReader.hpp"
#include "../schemaful/IsSchemafulWriter.hpp"
#include "../schemaful/VariantReader.hpp"
#include "untagged_variant.hpp"

namespace rfl::parsing::detail {

/// Shared implementation behind `ParserVariant` (`std::variant`) and
/// `ParserRflVariant` (`rfl::Variant`), keeping `Variant.hpp` completely
/// untouched.
template <class Adapter, class R, class W, class ProcessorsType,
          class... AlternativeTypes>
class VariantParserImpl {
  using VariantType = typename Adapter::template Variant<AlternativeTypes...>;

  template <class T>
  using ptr_field_t =
      decltype(internal::to_ptr_field(std::declval<const T&>()));

  using ParentType = Parent<W>;

 public:
  using InputVarType = typename R::InputVarType;

  static Result<VariantType> read(const R& _r, const InputVarType& _var) {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      if constexpr (schemaful::IsSchemafulReader<R>) {
        using WrappedType = rfl::Variant<NamedTuple<AlternativeTypes>...>;
        return guarded_parser_read<Parser<R, W, WrappedType, ProcessorsType>>(
                   _r, _var)
            .transform([](auto&& _variant) -> VariantType {
              return std::move(_variant).visit([](auto&& _named_tuple) {
                return VariantType(std::move(
                    std::move(_named_tuple).fields().template get<0>()));
              });
            });

      } else if constexpr (Adapter::is_rfl) {
        return FieldVariantParser<R, W, ProcessorsType,
                                  AlternativeTypes...>::read(_r, _var);

      } else {
        const auto wrap = [](auto&& _v) {
          return VariantType(std::move(_v));
        };
        const auto to_target_variant = [&](auto&& _v) {
          return rfl::visit(wrap, std::move(_v));
        };
        return FieldVariantParser<R, W, ProcessorsType,
                                  AlternativeTypes...>::read(_r, _var)
            .transform(to_target_variant);
      }

    } else if constexpr (schemaful::IsSchemafulReader<R>) {
      using V = schemaful::VariantReader<R, W, VariantType, ProcessorsType,
                                         AlternativeTypes...>;
      return _r.to_union(_var).and_then([&](const auto& _u) {
        return _r.template read_union<VariantType, V>(_u);
      });

    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      using FieldVariantType = rfl::Variant<
          VariantAlternativeWrapper<AlternativeTypes, remove_namespaces>...>;
      const auto from_field_variant = [](auto&& _field) -> VariantType {
        return std::move(_field.value());
      };
      return guarded_parser_read<
                 Parser<R, W, FieldVariantType, ProcessorsType>>(_r, _var)
          .transform([&](FieldVariantType&& _f) {
            return _f.visit(from_field_variant);
          });

    } else {
      return UntaggedVariantReader<VariantType, R, W, ProcessorsType,
                                   AlternativeTypes...>::read(_r, _var);
    }
  }

  template <class P>
  static void write(const W& _w, const VariantType& _variant,
                    const P& _parent) {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      if constexpr (schemaful::IsSchemafulWriter<W>) {
        using WrappedType = rfl::Variant<
            NamedTuple<Field<AlternativeTypes::name_,
                             const typename AlternativeTypes::Type*>>...>;
        const auto to_wrapped = [](const auto& _v) -> WrappedType {
          return Adapter::visit(
              [](const auto& _field) -> WrappedType {
                return make_named_tuple(internal::to_ptr_field(_field));
              },
              _v);
        };
        Parser<R, W, WrappedType, ProcessorsType>::write(
            _w, to_wrapped(_variant), _parent);

      } else if constexpr (Adapter::is_rfl) {
        FieldVariantParser<R, W, ProcessorsType, AlternativeTypes...>::write(
            _w, _variant, _parent);

      } else {
        const auto wrap = [](const auto& _v) {
          return rfl::Variant<ptr_field_t<AlternativeTypes>...>(
              internal::to_ptr_field(_v));
        };
        const auto to_rfl_variant = [&](const auto& _v) {
          return Adapter::visit(wrap, _v);
        };
        FieldVariantParser<
            R, W, ProcessorsType,
            ptr_field_t<AlternativeTypes>...>::write(_w,
                                                     to_rfl_variant(_variant),
                                                     _parent);
      }

    } else if constexpr (schemaful::IsSchemafulWriter<W>) {
      Adapter::visit(
          [&](const auto& _v) {
            using Type = std::remove_cvref_t<decltype(_v)>;
            auto u = ParentType::add_union(_w, _parent);
            using UnionType = typename ParentType::template Union<decltype(u)>;
            auto p = UnionType{
                .index_ = static_cast<std::size_t>(_variant.index()),
                .union_ = &u};
            Parser<R, W, Type, ProcessorsType>::write(_w, _v, p);
          },
          _variant);

    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      using FieldVariantType =
          rfl::Variant<VariantAlternativeWrapper<const AlternativeTypes*,
                                                 remove_namespaces>...>;
      const auto to_field_variant =
          []<class T>(const T& _t) -> FieldVariantType {
        return VariantAlternativeWrapper<const T*, remove_namespaces>(&_t);
      };
      Parser<R, W, FieldVariantType, ProcessorsType>::write(
          _w, Adapter::visit(to_field_variant, _variant), _parent);

    } else {
      const auto handle = [&](const auto& _v) {
        using Type = std::remove_cvref_t<decltype(_v)>;
        Parser<R, W, Type, ProcessorsType>::write(_w, _v, _parent);
      };
      Adapter::visit(handle, _variant);
    }
  }
};

}  // namespace rfl::parsing::detail

#endif
