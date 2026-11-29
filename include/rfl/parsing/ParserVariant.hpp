#ifndef RFL_PARSING_PARSER_VARIANT_HPP_
#define RFL_PARSING_PARSER_VARIANT_HPP_

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../Field.hpp"
#include "../NamedTuple.hpp"
#include "../Result.hpp"
#include "../Tuple.hpp"
#include "../Variant.hpp"
#include "../internal/add_tags_to_variants_v.hpp"
#include "../internal/all_fields.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/default_if_null_v.hpp"
#include "../internal/no_duplicate_field_names.hpp"
#include "../internal/to_ptr_field.hpp"
#include "../internal/variants_as_one_of_v.hpp"
#include "../make_named_tuple.hpp"
#include "../visit.hpp"
#include "FieldVariantParser.hpp"
#include "Parser_base.hpp"
#include "VariantAlternativeWrapper.hpp"
#include "is_nullable.hpp"
#include "schema/Type.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "schemaful/VariantReader.hpp"
#include "to_single_error_message.hpp"
#include "variant_alternative_helpers.hpp"

namespace rfl::parsing {

template <class T>
struct is_variant : std::false_type {};

template <class... AlternativeTypes>
struct is_variant<std::variant<AlternativeTypes...>> : std::true_type {};

template <class T>
constexpr bool is_variant_v = is_variant<std::remove_cvref_t<T>>::value;

template <class VariantType, std::size_t _i, class AltType>
RFL_ALWAYS_INLINE bool emplace_std_variant_if_present(
    std::optional<VariantType>* _result,
    std::optional<AltType>&& _alt) noexcept {
  if (_alt) {
    _result->emplace(std::in_place_index<_i>, std::move(*_alt));
    return true;
  }
  return false;
}

template <class R, class W, class T, class ProcessorsType>
class ParserVariant;

/**
 * @brief Partial specialization of ParserVariant for std::variant.
 *
 * This class handles the parsing and serialization of std::variant types,
 * dispatching to the appropriate parser logic based on the reader/writer
 * capabilities and the presence of schema-related processors.
 */
template <class R, class W, class... AlternativeTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W, std::variant<AlternativeTypes...>>
class ParserVariant<R, W, std::variant<AlternativeTypes...>, ProcessorsType> {
 public:
  using InputVarType = typename R::InputVarType;

  /**
   * @brief Reads a variant from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed variant or an error.
   */
  static Result<std::variant<AlternativeTypes...>> read(
      const R& _r, const InputVarType& _var) noexcept {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      if constexpr (schemaful::IsSchemafulReader<R>) {
        using WrappedType = rfl::Variant<NamedTuple<AlternativeTypes>...>;
        return Parser<R, W, WrappedType, ProcessorsType>::read(_r, _var)
            .transform(
                [](auto&& _variant) -> std::variant<AlternativeTypes...> {
                  return std::move(_variant).visit([](auto&& _named_tuple) {
                    return std::variant<AlternativeTypes...>(std::move(
                        std::move(_named_tuple).fields().template get<0>()));
                  });
                });

      } else {
        const auto wrap = [](auto&& _v) {
          return std::variant<AlternativeTypes...>(std::move(_v));
        };
        const auto to_std_variant = [&](auto&& _v) {
          return rfl::visit(wrap, std::move(_v));
        };
        return FieldVariantParser<R, W, ProcessorsType,
                                  AlternativeTypes...>::read(_r, _var)
            .transform(to_std_variant);
      }

    } else if constexpr (schemaful::IsSchemafulReader<R>) {
      using V =
          schemaful::VariantReader<R, W, std::variant<AlternativeTypes...>,
                                   ProcessorsType, AlternativeTypes...>;
      return _r.to_union(_var).and_then([&](const auto& _u) {
        return _r.template read_union<std::variant<AlternativeTypes...>, V>(_u);
      });

    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      using FieldVariantType = rfl::Variant<
          VariantAlternativeWrapper<AlternativeTypes, remove_namespaces>...>;
      const auto from_field_variant =
          [](auto&& _field) -> std::variant<AlternativeTypes...> {
        return std::move(_field.value());
      };
      return Parser<R, W, FieldVariantType, ProcessorsType>::read(_r, _var)
          .transform([&](FieldVariantType&& _f) {
            return _f.visit(from_field_variant);
          });

    } else {
      return read_untagged_variant(
          _r, _var, std::make_index_sequence<sizeof...(AlternativeTypes)>());
    }
  }

  /**
   * @brief Writes a variant to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _variant The variant to write.
   * @param _parent The parent object to write into.
   */
  template <class P>
  static void write(const W& _w,
                    const std::variant<AlternativeTypes...>& _variant,
                    const P& _parent) {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      if constexpr (schemaful::IsSchemafulWriter<W>) {
        using WrappedType = rfl::Variant<
            NamedTuple<Field<AlternativeTypes::name_,
                             const typename AlternativeTypes::Type*>>...>;
        const auto to_wrapped = [](const auto& _variant) -> WrappedType {
          return std::visit(
              [](const auto& _field) -> WrappedType {
                return make_named_tuple(internal::to_ptr_field(_field));
              },
              _variant);
        };
        Parser<R, W, WrappedType, ProcessorsType>::write(
            _w, to_wrapped(_variant), _parent);

      } else {
        static_assert(
            internal::no_duplicate_field_names<
                rfl::Tuple<AlternativeTypes...>>(),
            "Externally tagged variants cannot have duplicate field "
            "names.");
        std::visit(VariantFieldWriter<R, W, ProcessorsType, P>{_w, _parent},
                   _variant);
      }

    } else if constexpr (schemaful::IsSchemafulWriter<W>) {
      std::visit(SchemafulVariantAlternativeWriter<R, W, ProcessorsType, P>{
                     _w, _parent, static_cast<std::size_t>(_variant.index())},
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
          _w, std::visit(to_field_variant, _variant), _parent);

    } else {
      std::visit(VariantAlternativeWriter<R, W, ProcessorsType, P>{_w, _parent},
                 _variant);
    }
  }

  /**
   * @brief Generates a schema for the variant.
   *
   * @param _definitions The map of definitions to add the schema to.
   * @return The generated schema type.
   */
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      return FieldVariantParser<R, W, ProcessorsType,
                                AlternativeTypes...>::to_schema(_definitions);

    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      using FieldVariantType = rfl::Variant<
          VariantAlternativeWrapper<AlternativeTypes, remove_namespaces>...>;
      return Parser<R, W, FieldVariantType, ProcessorsType>::to_schema(
          _definitions);

    } else {
      std::vector<schema::Type> types;
      types.reserve(sizeof...(AlternativeTypes));
      (types.emplace_back(
           variant_alternative_to_schema<R, W, AlternativeTypes,
                                         ProcessorsType>(_definitions)),
       ...);
      return schema::Type{schema::Type::AnyOf{
          .types_ = std::move(types),
          .mutually_exclusive_ =
              internal::variants_as_one_of_v<ProcessorsType>}};
    }
  }

 private:
  template <std::size_t... _is>
  static Result<std::variant<AlternativeTypes...>> read_untagged_variant(
      const R& _r, const InputVarType& _var,
      std::index_sequence<_is...>) noexcept {
    std::optional<std::variant<AlternativeTypes...>> result;
    std::vector<std::string> errors;
    constexpr bool skip_non_nullable_on_null =
        internal::default_if_null_v<ProcessorsType> &&
        (is_nullable_v<AlternativeTypes> || ...);
    const bool is_null = skip_non_nullable_on_null && _r.is_empty(_var);
    const bool matched =
        ((!(is_null && !is_nullable_v<std::remove_cvref_t<AlternativeTypes>>) &&
          emplace_std_variant_if_present<std::variant<AlternativeTypes...>,
                                         _is>(
              &result,
              try_read_variant_alternative<R, W, AlternativeTypes,
                                           ProcessorsType>(
                  _r, _var, &errors, sizeof...(AlternativeTypes)))) ||
         ...);
    if (matched && result) [[likely]] {
      return std::move(*result);
    }
    return error(
        to_single_error_message(errors,
                                "Could not parse the variant. Each of the "
                                "possible alternatives failed "
                                "for the following reasons: ",
                                100000), ErrorKind::invalid_value);
  }
};

}  // namespace rfl::parsing

#endif
